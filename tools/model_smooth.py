"""Smooth-mesh toolkit for the Dionite 3D model pipeline.

This module is the "real model" route next to the primitive shape kit in
model_kit.py.  It builds curved, sculpted geometry with true smooth normals
instead of boxes and cones:

  * catmull()      smooth spline resampling of spines and profiles
  * lathe()        surface of revolution with elliptical scaling and smooth
                   (Catmull-Rom sampled) profiles
  * loft()         swept surface along a curved spine: every ring is a
                   superellipse / custom cross-section function, with metre
                   UVs and closed ends
  * sweep()        variable-radius tube along a spline (limbs, tusks, tails,
                   fingers, bristles)
  * torus()        elliptical ring with a smooth tube (bands, rims, trims)
  * ellipsoid()    smooth oval body / joint / eye
  * subdivide()    Catmull-Clark subdivision surface for quad cages
  * warp()         sculpting pass: pushes vertices with a function of position
  * bake()         turns raw (verts, uvs, faces) geometry into the 56-byte
                   model_kit vertex stream with position-keyed smooth normals
                   or crease-angle split normals, metre UVs and materials.

Raw geometry is a triple ``(verts, uvs, faces)`` where ``verts`` is a list of
(x, y, z), ``uvs`` a list of (u, v) and ``faces`` a list of index tuples
(triangles or quads, counter-clockwise seen from outside).

Every generator keeps the same local axis conventions as model_kit:
+Y up, +Z forward, +X right; all sizes are metres and UVs are metres so the
photo-scan material textures keep a consistent world texel density.
"""
import math

from model_kit import _rot, _v, _norm, TAU

# ---------------------------------------------------------------------------
# Raw geometry helpers
# ---------------------------------------------------------------------------


def empty_geo():
    return ([], [], [])


def merge_geo(geos):
    verts, uvs, faces = [], [], []
    for gv, guv, gf in geos:
        base = len(verts)
        verts.extend(gv)
        uvs.extend(guv)
        faces.extend(tuple(base + i for i in f) for f in gf)
    return verts, uvs, faces


def xform_geo(geo, offset=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0)):
    """Translate, rotate and scale raw geometry (normals are baked later)."""
    verts, uvs, faces = geo
    ox, oy, oz = offset
    sx, sy, sz = scale
    out = []
    for x, y, z in verts:
        p = _rot((x * sx, y * sy, z * sz), rot)
        out.append((p[0] + ox, p[1] + oy, p[2] + oz))
    return out, list(uvs), [tuple(f) for f in faces]


def mirror_x(geo):
    """Mirror geometry across the YZ plane and fix winding."""
    verts, uvs, faces = geo
    v = [(-x, y, z) for x, y, z in verts]
    f = [tuple(reversed(face)) for face in faces]
    return v, list(uvs), f


def warp(geo, fn):
    """Sculpt a raw mesh: ``fn(x, y, z) -> (x, y, z)`` for every vertex."""
    verts, uvs, faces = geo
    return [fn(x, y, z) for x, y, z in verts], list(uvs), [tuple(f) for f in faces]


def _sub3(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _add3(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def _mul3(a, k):
    return (a[0] * k, a[1] * k, a[2] * k)


def _dot3(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross3(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def catmull(points, samples=6, closed=False):
    """Uniform Catmull-Rom spline through control points (works for any dim)."""
    pts = [tuple(float(c) for c in p) for p in points]
    n = len(pts)
    if n < 2 or samples <= 1:
        return list(pts)
    dim = len(pts[0])
    out = []
    segs = n if closed else n - 1
    for i in range(segs):
        if closed:
            p0, p1, p2, p3 = pts[(i - 1) % n], pts[i], pts[(i + 1) % n], pts[(i + 2) % n]
        else:
            p0 = pts[max(0, i - 1)]
            p1 = pts[i]
            p2 = pts[i + 1]
            p3 = pts[min(n - 1, i + 2)]
        last = samples - 1 if i == segs - 1 and not closed else samples
        for k in range(last):
            t = k / float(samples)
            t2 = t * t
            t3 = t2 * t
            q = []
            for d in range(dim):
                a = 2.0 * p1[d]
                b = p2[d] - p0[d]
                c = 2.0 * p0[d] - 5.0 * p1[d] + 4.0 * p2[d] - p3[d]
                e = -p0[d] + 3.0 * p1[d] - 3.0 * p2[d] + p3[d]
                q.append(0.5 * (a + b * t + c * t2 + e * t3))
            out.append(tuple(q))
    if not closed:
        out.append(pts[-1])
    return out


def _clean_faces(verts, faces, eps=1e-12):
    """Drop zero-area triangles and repeated indices from a raw face list."""
    out = []
    for face in faces:
        # Fan-triangulate quads / n-gons.
        if len(face) < 3:
            continue
        for k in range(1, len(face) - 1):
            tri = (face[0], face[k], face[k + 1])
            if len(set(tri)) < 3:
                continue
            a, b, c = verts[tri[0]], verts[tri[1]], verts[tri[2]]
            n = _cross3(_sub3(b, a), _sub3(c, a))
            if n[0] * n[0] + n[1] * n[1] + n[2] * n[2] > eps:
                out.append(tri)
    return out


# ---------------------------------------------------------------------------
# Generators
# ---------------------------------------------------------------------------


def smooth_profile(profile, samples=4):
    """Resample a 2D profile [(r, y), ...] with Catmull-Rom for curved walls."""
    return catmull(profile, samples=samples)


def lathe(profile, seg=28, sx=1.0, sy=1.0, sz=1.0, center=(0.0, 0.0, 0.0),
          uv_radius=None):
    """Surface of revolution around +Y.

    ``profile`` is [(radius, y), ...] ordered from bottom to top.  A point
    with radius 0 becomes a pole.  ``sx``/``sz`` make an elliptical lathe and
    ``sy`` scales height; ``center`` offsets the result.  UVs are in metres.
    """
    seg = max(6, int(seg))
    cx, cy, cz = center
    mean_r = uv_radius
    if mean_r is None:
        radii = [abs(p[0]) for p in profile if abs(p[0]) > 1e-6]
        mean_r = sum(radii) / len(radii) if radii else 1.0
    mean_r *= 0.5 * (abs(sx) + abs(sz))
    verts, uvs, faces = [], [], []
    ring_len = seg + 1
    arc_v = 0.0
    prev = None
    for ri, (r, y) in enumerate(profile):
        if prev is not None:
            dr = (r - prev[0]) * 0.5 * (abs(sx) + abs(sz))
            dy = (y - prev[1]) * abs(sy)
            arc_v += math.sqrt(dr * dr + dy * dy)
        prev = (r, y)
        for s in range(ring_len):
            th = float(s) / seg * TAU
            ct, st = math.cos(th), math.sin(th)
            verts.append((cx + sx * r * ct, cy + sy * y, cz + sz * r * st))
            uvs.append((float(s) / seg * TAU * mean_r, arc_v))
    for ri in range(len(profile) - 1):
        for s in range(seg):
            a = ri * ring_len + s
            b = a + 1
            c = (ri + 1) * ring_len + s + 1
            d = (ri + 1) * ring_len + s
            faces.append((a, d, c))
            faces.append((a, c, b))
    return verts, uvs, _clean_faces(verts, faces)


def ellipsoid(radii=(0.5, 0.5, 0.5), seg=24, rings=14, center=(0.0, 0.0, 0.0)):
    """Smooth UV ellipsoid centred on ``center``."""
    rx, ry, rz = radii
    # lathe's y grows with the profile index, so order the rings from the
    # bottom pole (-ry) up to the top pole (+ry) to keep faces outward-facing.
    prof = [(math.sin(math.pi * i / rings), -math.cos(math.pi * i / rings))
            for i in range(rings + 1)]
    mean_r = (rx + rz) * 0.5
    return lathe(prof, seg=seg, sx=rx, sy=ry, sz=rz, center=center, uv_radius=mean_r)


def _normal_frames(spine, ref):
    """Per-point right-handed frames (side, up, tangent) along a spine."""
    n = len(spine)
    tangents = []
    for i in range(n):
        if i == 0:
            t = _sub3(spine[1], spine[0])
        elif i == n - 1:
            t = _sub3(spine[-1], spine[-2])
        else:
            t = _sub3(spine[i + 1], spine[i - 1])
        tangents.append(_norm(t))
    frames = []
    for t in tangents:
        r = ref
        side = _cross3(r, t)
        ln = math.sqrt(_dot3(side, side))
        if ln < 1e-4:
            # Pick any other reference perpendicular to the tangent.
            r = (1.0, 0.0, 0.0) if abs(t[0]) < 0.8 else (0.0, 0.0, 1.0)
            side = _cross3(r, t)
            ln = math.sqrt(_dot3(side, side))
        side = _mul3(side, 1.0 / max(ln, 1e-9))
        up = _norm(_cross3(t, side))
        frames.append((side, up, t))
    return frames


def _as_section(section):
    if callable(section):
        d = section
    else:
        d = lambda t: section  # noqa: E731
    return d


def _superellipse(theta, rx, ry, exp):
    c, s = math.cos(theta), math.sin(theta)
    e = 2.0 / max(0.4, exp)
    a = math.copysign(abs(c) ** e, c) * rx
    b = math.copysign(abs(s) ** e, s) * ry
    return a, b


def loft(spine, section_fn, seg=28, ref=(0.0, 0.0, 1.0), steps=None, closed=False,
         cap_start=True, cap_end=True):
    """Sweep a closed cross-section along a curved spine.

    ``spine`` is a list of control points.  When ``steps`` is given the spine
    is resampled with Catmull-Rom to ``steps + 1`` rings (use ``steps`` >= 3
    times the number of control points for a smooth curve).  When ``closed``
    the spine is a closed loop (sections meet at both ends and no caps are
    added).

    ``section_fn(t)`` returns a dict for the ring at t in [0, 1]:
      rx, ry      half extents along the frame side / up axes (metres)
      exp         superellipse exponent (2 = ellipse, >2 = squarer)
      side, up    centre offset of the ring on the frame axes
      twist       section rotation in radians
      point       optional callable(theta, t) -> (a, b) in metres that
                  replaces the superellipse section entirely
    """
    if steps:
        spine = catmull(spine, samples=steps, closed=closed)
    elif len(spine) < 2:
        raise ValueError("loft spine needs at least two points")
    rings = len(spine)
    frames = _normal_frames(spine if not closed else spine + [spine[0]], ref)[:rings] \
        if closed else _normal_frames(spine, ref)
    get_section = _as_section(section_fn)
    # Arc length for v, and mean circumference for u.
    arc = [0.0]
    for i in range(1, rings):
        d = _sub3(spine[i], spine[i - 1])
        arc.append(arc[-1] + math.sqrt(_dot3(d, d)))
    if closed:
        d = _sub3(spine[0], spine[-1])
        total_v = arc[-1] + math.sqrt(_dot3(d, d))
    else:
        total_v = arc[-1]
    samples = []
    circ_sum = 0.0
    for i in range(rings):
        t = float(i) / (rings - 1)
        s = get_section(t) or {}
        rx = float(s.get("rx", 0.1))
        ry = float(s.get("ry", 0.1))
        circ_sum += math.pi * (rx + ry)
        samples.append((s, rx, ry))
    mean_u = (circ_sum / rings) if rings else 1.0
    verts, uvs, faces = [], [], []
    ring_len = seg + 1
    for i in range(rings):
        s, rx, ry = samples[i]
        side_axis, up_axis, _tan = frames[i]
        exp = float(s.get("exp", 2.0))
        side_off = float(s.get("side", 0.0))
        up_off = float(s.get("up", 0.0))
        twist = float(s.get("twist", 0.0))
        point_fn = s.get("point")
        c0, s0 = math.cos(twist), math.sin(twist)
        t = float(i) / (rings - 1)
        for k in range(ring_len):
            th = float(k) / seg * TAU
            if point_fn is not None:
                a, b = point_fn(th, t)
            else:
                a, b = _superellipse(th, rx, ry, exp)
            a2 = a * c0 - b * s0 + side_off
            b2 = a * s0 + b * c0 + up_off
            p = _add3(spine[i], _add3(_mul3(side_axis, a2), _mul3(up_axis, b2)))
            verts.append(p)
            uvs.append((float(k) / seg * mean_u, arc[i]))
    ring_count = rings if closed else rings - 1
    for i in range(ring_count):
        i2 = (i + 1) % rings
        for k in range(seg):
            a = i * ring_len + k
            b = a + 1
            d = i2 * ring_len + k
            c = d + 1
            faces.append((a, b, c))
            faces.append((a, c, d))
    faces = _clean_faces(verts, faces)
    if not closed:
        if cap_start:
            s, rx, ry = samples[0]
            side_axis, up_axis, tan = frames[0]
            side_off = float(s.get("side", 0.0))
            up_off = float(s.get("up", 0.0))
            center = _add3(spine[0], _add3(_mul3(side_axis, side_off),
                                           _mul3(up_axis, up_off)))
            ci = len(verts)
            verts.append(center)
            uvs.append((mean_u * 0.5, 0.0))
            for k in range(seg):
                a = k
                b = k + 1
                faces.append((ci, b, a))
        if cap_end:
            s, rx, ry = samples[-1]
            side_axis, up_axis, tan = frames[-1]
            side_off = float(s.get("side", 0.0))
            up_off = float(s.get("up", 0.0))
            center = _add3(spine[-1], _add3(_mul3(side_axis, side_off),
                                            _mul3(up_axis, up_off)))
            ci = len(verts)
            verts.append(center)
            uvs.append((mean_u * 0.5, total_v))
            base = (rings - 1) * ring_len
            for k in range(seg):
                a = base + k
                b = base + k + 1
                faces.append((ci, a, b))
    return verts, uvs, _clean_faces(verts, faces)


def sweep(points, radii, seg=12, steps=None, ref=(0.0, 0.0, 1.0), flatten=1.0,
          cap_start=True, cap_end=True, exp=2.0):
    """Variable-radius tube along a spline.

    ``points`` are spine control points; ``radii`` is either a list of scalars
    (circular section, ``flatten`` scales the up axis) or a list of (rx, ry)
    pairs.  Returns raw geometry.
    """
    pts = catmull(points, samples=steps, closed=False) if steps else list(points)
    rr = []
    for r in radii:
        if isinstance(r, (tuple, list)):
            rr.append((float(r[0]), float(r[1])))
        else:
            rr.append((float(r), float(r) * flatten))
    rr_smooth = catmull(rr, samples=max(2, int(math.ceil(len(pts) / max(1, len(rr) - 1)))))
    rr_smooth = [(max(1e-4, a), max(1e-4, b)) for a, b in rr_smooth]

    def section(t):
        f = t * (len(rr_smooth) - 1)
        i = min(len(rr_smooth) - 2, int(f))
        u = f - i
        a = rr_smooth[i][0] + (rr_smooth[i + 1][0] - rr_smooth[i][0]) * u
        b = rr_smooth[i][1] + (rr_smooth[i + 1][1] - rr_smooth[i][1]) * u
        return {"rx": a, "ry": b, "exp": exp}

    return loft(pts, section, seg=seg, ref=ref, cap_start=cap_start,
                cap_end=cap_end)


def torus(center=(0.0, 0.0, 0.0), rx=0.5, rz=0.5, tube_r=0.05, seg=32,
          tube_seg=10):
    """Ring in the XZ plane around ``center`` with an elliptical centre line."""
    cx, cy, cz = center
    verts, uvs, faces = [], [], []
    cols = seg + 1
    rows = tube_seg + 1
    for s in range(cols):
        th = float(s) / seg * TAU
        ct, st = math.cos(th), math.sin(th)
        for k in range(rows):
            ph = float(k) / tube_seg * TAU
            cp, sp = math.cos(ph), math.sin(ph)
            p = (cx + (rx + tube_r * cp) * ct, cy + tube_r * sp,
                 cz + (rz + tube_r * cp) * st)
            verts.append(p)
            uvs.append((float(s) / seg * TAU * 0.5 * (rx + rz),
                        float(k) / tube_seg * TAU * tube_r))
    for s in range(seg):
        for k in range(tube_seg):
            a = s * rows + k
            b = a + 1
            c = (s + 1) * rows + k + 1
            d = (s + 1) * rows + k
            faces.append((a, b, c))
            faces.append((a, c, d))
    return verts, uvs, _clean_faces(verts, faces)


def subdivide(geo, levels=1):
    """Catmull-Clark subdivision surface on quad/tri/n-gon cages.

    Boundary vertices are kept on the boundary (linear boundary rule) so a
    subdivided patch does not shrink away from its open edge.  UVs are
    subdivided with the same weights as positions.
    """
    verts, uvs, faces = geo
    for _ in range(max(0, int(levels))):
        nv, nuv = len(verts), len(uvs)
        face_pts = []
        for fi, f in enumerate(faces):
            n = len(f)
            fp = tuple(sum(verts[i][d] for i in f) / n for d in range(3))
            fuv = tuple(sum(uvs[i][d] for i in f) / n for d in range(2))
            face_pts.append((fp, fuv))
        edge_faces = {}
        edge_verts = {}
        for fi, f in enumerate(faces):
            n = len(f)
            for k in range(n):
                a, b = f[k], f[(k + 1) % n]
                key = (a, b) if a < b else (b, a)
                edge_faces.setdefault(key, []).append(fi)
                edge_verts.setdefault(key, (a, b))
        edge_pts = {}
        for key, fl in edge_faces.items():
            a, b = edge_verts[key]
            mid = tuple((verts[a][d] + verts[b][d]) * 0.5 for d in range(3))
            muv = tuple((uvs[a][d] + uvs[b][d]) * 0.5 for d in range(2))
            if len(fl) == 2:
                f0 = face_pts[fl[0]][0]
                f1 = face_pts[fl[1]][0]
                p = tuple((verts[a][d] + verts[b][d] + f0[d] + f1[d]) * 0.25
                          for d in range(3))
                u0 = face_pts[fl[0]][1]
                u1 = face_pts[fl[1]][1]
                uv = tuple((uvs[a][d] + uvs[b][d] + u0[d] + u1[d]) * 0.25 for d in range(2))
            else:
                p, uv = mid, muv
            edge_pts[key] = (p, uv)
        vert_faces = {}
        vert_edges = {}
        for fi, f in enumerate(faces):
            n = len(f)
            for k in range(n):
                v = f[k]
                vert_faces.setdefault(v, []).append(fi)
                a, b = f[k - 1], f[(k + 1) % n]
                k1 = (v, a) if v < a else (a, v)
                k2 = (v, b) if v < b else (b, v)
                vert_edges.setdefault(v, []).append((k1, k2))
        new_verts, new_uvs = [], []
        for vi in range(nv):
            p = verts[vi]
            uv = uvs[vi]
            fl = vert_faces.get(vi, [])
            boundary_edges = []
            for k1, k2 in vert_edges.get(vi, []):
                if len(edge_faces.get(k1, [])) != 2:
                    boundary_edges.append(k1)
                if len(edge_faces.get(k2, [])) != 2:
                    boundary_edges.append(k2)
            if len(boundary_edges) >= 2:
                # Boundary rule: midpoint of the two boundary edge midpoints.
                m1 = edge_pts[boundary_edges[0]][0]
                m2 = edge_pts[boundary_edges[-1]][0]
                np_ = tuple((m1[d] + m2[d] + p[d] * 2.0) * 0.25 for d in range(3))
                nuv_ = tuple((edge_pts[boundary_edges[0]][1][d] +
                              edge_pts[boundary_edges[-1]][1][d] + uv[d] * 2.0) * 0.25
                             for d in range(2))
            elif len(fl) >= 3:
                n = float(len(fl))
                F = [sum(face_pts[fi][0][d] for fi in fl) / n for d in range(3)]
                Fu = [sum(face_pts[fi][1][d] for fi in fl) / n for d in range(2)]
                R = [0.0, 0.0, 0.0]
                Ru = [0.0, 0.0]
                seen = set()
                for k1, k2 in vert_edges.get(vi, []):
                    for key in (k1, k2):
                        if key in seen:
                            continue
                        seen.add(key)
                        ep = edge_pts[key][0]
                        euv = edge_pts[key][1]
                        for d in range(3):
                            R[d] += (p[d] + ep[d]) * 0.5
                        for d in range(2):
                            Ru[d] += (uv[d] + euv[d]) * 0.5
                cnt = max(1, len(seen))
                R = [c / cnt for c in R]
                Ru = [c / cnt for c in Ru]
                np_ = tuple((F[d] + 2.0 * R[d] + (n - 3.0) * p[d]) / n for d in range(3))
                nuv_ = tuple((Fu[d] + 2.0 * Ru[d] + (n - 3.0) * uv[d]) / n for d in range(2))
            else:
                np_, nuv_ = p, uv
            new_verts.append(np_)
            new_uvs.append(nuv_)
        edge_index = {}
        face_index = {}
        for key, (p, uv) in edge_pts.items():
            edge_index[key] = len(new_verts)
            new_verts.append(p)
            new_uvs.append(uv)
        for fi, (p, uv) in enumerate(face_pts):
            face_index[fi] = len(new_verts)
            new_verts.append(p)
            new_uvs.append(uv)
        new_faces = []
        for fi, f in enumerate(faces):
            n = len(f)
            for k in range(n):
                v = f[k]
                prev_v = f[k - 1]
                next_v = f[(k + 1) % n]
                k1 = (v, prev_v) if v < prev_v else (prev_v, v)
                k2 = (v, next_v) if v < next_v else (next_v, v)
                # Keep the parent face's winding: corner -> next edge ->
                # face point -> previous edge (k2 is the outgoing edge here).
                new_faces.append((v, edge_index[k2], face_index[fi], edge_index[k1]))
        verts, uvs, faces = new_verts, new_uvs, new_faces
    return verts, uvs, faces


# ---------------------------------------------------------------------------
# Normals + bake
# ---------------------------------------------------------------------------


def _face_normal(a, b, c):
    u = _sub3(b, a)
    v = _sub3(c, a)
    n = _cross3(u, v)
    return n


def _smooth_normals_by_position(verts, faces):
    """Area-weighted smooth normals shared across vertices at the same point.

    Keying by rounded position makes the normals seamless across UV seams and
    keeps smooth shading even when a seam column is duplicated for UVs.
    """
    acc = {}
    for a, b, c in faces:
        n = _face_normal(verts[a], verts[b], verts[c])
        if n[0] == 0.0 and n[1] == 0.0 and n[2] == 0.0:
            continue
        for idx in (a, b, c):
            key = (round(verts[idx][0], 5), round(verts[idx][1], 5), round(verts[idx][2], 5))
            s = acc.get(key)
            if s is None:
                acc[key] = [n[0], n[1], n[2]]
            else:
                s[0] += n[0]
                s[1] += n[1]
                s[2] += n[2]
    out = []
    for p in verts:
        key = (round(p[0], 5), round(p[1], 5), round(p[2], 5))
        s = acc.get(key, [0.0, 1.0, 0.0])
        out.append(_norm(s))
    return out


def _crease_corner_normals(verts, faces, crease_deg):
    """Per-face-corner normals split where the dihedral angle exceeds crease."""
    cos_limit = math.cos(math.radians(crease_deg))
    fn = []
    for a, b, c in faces:
        fn.append(_norm(_face_normal(verts[a], verts[b], verts[c])))
    by_pos = {}
    for fi, f in enumerate(faces):
        for idx in f:
            key = (round(verts[idx][0], 5), round(verts[idx][1], 5), round(verts[idx][2], 5))
            by_pos.setdefault(key, []).append(fi)
    corner = []
    for fi, f in enumerate(faces):
        face_n = fn[fi]
        tri = []
        for idx in f:
            key = (round(verts[idx][0], 5), round(verts[idx][1], 5), round(verts[idx][2], 5))
            s = [0.0, 0.0, 0.0]
            for other in by_pos.get(key, ()):
                on = fn[other]
                if on[0] * face_n[0] + on[1] * face_n[1] + on[2] * face_n[2] >= cos_limit:
                    s[0] += on[0]
                    s[1] += on[1]
                    s[2] += on[2]
            tri.append(_norm(s))
        corner.append(tri)
    return corner


def bake(geo, color=(0.8, 0.8, 0.8), mat=0, emissive=0.0, crease_deg=None,
         color_fn=None, alpha=1.0, smooth=True):
    """Bake raw geometry into model_kit vertex tuples + triangle indices.

    ``color_fn(x, y, z) -> (r, g, b)`` lets a sculpt shade itself (darker
    creases, lighter ridges); ``mat`` is the model_kit material id.  When
    ``crease_deg`` is given, hard edges sharper than that split their
    normals; otherwise normals are fully smooth across shared positions.
    """
    verts, uvs, faces = geo
    if not faces:
        return [], []
    # Accept quad / n-gon cages (for example straight from subdivide()) by
    # fan-triangulating every polygon first.
    if any(len(f) != 3 for f in faces):
        tris = []
        for f in faces:
            for k in range(1, len(f) - 1):
                a, b, c = f[0], f[k], f[k + 1]
                if a != b and b != c and a != c:
                    tris.append((a, b, c))
        faces = tris
    if not uvs or len(uvs) != len(verts):
        uvs = [(0.0, 0.0)] * len(verts)
    out_verts, out_idx = [], []

    def vcol(p):
        if color_fn is not None:
            c = color_fn(p[0], p[1], p[2])
            return (float(c[0]), float(c[1]), float(c[2]))
        return color

    if not smooth:
        for fi, f in enumerate(faces):
            fn = _norm(_face_normal(verts[f[0]], verts[f[1]], verts[f[2]]))
            for idx in f:
                out_verts.append(_v(verts[idx], fn, uvs[idx], vcol(verts[idx]), emissive, mat))
        out_idx = list(range(len(out_verts)))
        return out_verts, out_idx

    if crease_deg is None:
        normals = _smooth_normals_by_position(verts, faces)
        for i, p in enumerate(verts):
            out_verts.append(_v(p, normals[i], uvs[i], vcol(p), emissive, mat))
        for a, b, c in faces:
            out_idx.extend((a, b, c))
        return out_verts, out_idx

    corner_normals = _crease_corner_normals(verts, faces, crease_deg)
    for fi, f in enumerate(faces):
        for k, idx in enumerate(f):
            out_idx.append(len(out_verts))
            out_verts.append(_v(verts[idx], corner_normals[fi][k], uvs[idx],
                                vcol(verts[idx]), emissive, mat))
    return out_verts, out_idx


def geometry_size(geo):
    verts, _uvs, faces = geo
    return len(verts), len(faces)
