"""Geometry kit for the Dionite 3D model pipeline.

Pure-Python mesh builders with flat/smooth normals, metre-scaled UVs,
per-vertex colour, an emissive weight and a per-vertex material id. Every
builder returns (vertices, indices) where a vertex is
(px, py, pz, nx, ny, nz, u, v, r, g, b, a, emissive, material). The binary
.dmesh writer lives in tools/build_models.py; the format is documented in
docs/MODEL-PIPELINE.md.

Material ids pick the photo-scan albedo + normal + roughness pair the Metal
shader samples for a surface:
  0 none (plain vertex colour + procedural grain)
  1 stone  2 plaster  3 wood  4 roof  5 metal  6 fabric  7 leather
  8 bark   9 leaves  10 rock  11 dirt
"""
import math

TAU = math.pi * 2.0

# Material ids (must match docs/MODEL-PIPELINE.md and the shader material table)
MAT_NONE = 0
MAT_STONE = 1
MAT_PLASTER = 2
MAT_WOOD = 3
MAT_ROOF = 4
MAT_METAL = 5
MAT_FABRIC = 6
MAT_LEATHER = 7
MAT_BARK = 8
MAT_LEAVES = 9
MAT_ROCK = 10
MAT_DIRT = 11
MATERIAL_COUNT = 12

MATERIAL_NAMES = {
    MAT_NONE: "none", MAT_STONE: "stone", MAT_PLASTER: "plaster",
    MAT_WOOD: "wood", MAT_ROOF: "roof", MAT_METAL: "metal",
    MAT_FABRIC: "fabric", MAT_LEATHER: "leather", MAT_BARK: "bark",
    MAT_LEAVES: "leaves", MAT_ROCK: "rock", MAT_DIRT: "dirt",
}
MATERIAL_IDS = {v: k for k, v in MATERIAL_NAMES.items()}


# ---------------------------------------------------------------------------
# Colour helpers
# ---------------------------------------------------------------------------


def hex_rgb(value):
    if isinstance(value, (tuple, list)):
        return (float(value[0]), float(value[1]), float(value[2]))
    s = str(value).lstrip("#")
    return (int(s[0:2], 16) / 255.0, int(s[2:4], 16) / 255.0, int(s[4:6], 16) / 255.0)


def shade(color, k):
    return (min(1.0, color[0] * k), min(1.0, color[1] * k), min(1.0, color[2] * k))


def mix(a, b, t):
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)


def classify_material(color, emissive=0.0):
    """Pick a plausible surface material from an authored palette colour.

    Builders pass an explicit ``mat=`` wherever the material matters; this
    fallback keeps every legacy model on a sensible photo texture instead of
    flat colour.
    """
    if emissive >= 0.45:
        return MAT_NONE
    r, g, b = color
    mx = max(r, g, b)
    mn = min(r, g, b)
    v = mx
    s = 0.0 if mx < 1e-6 else (mx - mn) / mx
    if mx - mn < 1e-6:
        h = 0.0
    elif mx == r:
        h = (60.0 * ((g - b) / (mx - mn))) % 360.0
    elif mx == g:
        h = 60.0 * ((b - r) / (mx - mn)) + 120.0
    else:
        h = 60.0 * ((r - g) / (mx - mn)) + 240.0
    if s < 0.16:
        if v < 0.24:
            return MAT_METAL
        if v > 0.78:
            return MAT_PLASTER
        return MAT_STONE
    if h < 20.0 or h >= 340.0:
        return MAT_ROOF if v < 0.72 else MAT_FABRIC
    if h < 48.0:
        if v > 0.76 and s < 0.45:
            return MAT_LEATHER
        return MAT_WOOD if v < 0.72 else MAT_LEATHER
    if h < 72.0:
        return MAT_METAL if v > 0.62 else MAT_WOOD
    if h < 165.0:
        return MAT_LEAVES if (s > 0.38 and v < 0.62) else MAT_FABRIC
    if h < 265.0:
        return MAT_FABRIC if s > 0.22 else MAT_STONE
    return MAT_FABRIC


def _v(p, n, uv, color, emissive, mat=None):
    if mat is None:
        mat = classify_material(color, emissive)
    return (p[0], p[1], p[2], n[0], n[1], n[2], uv[0], uv[1],
            color[0], color[1], color[2], 1.0, float(emissive), float(mat))


def _norm(v):
    ln = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if ln < 1e-9:
        return (0.0, 1.0, 0.0)
    return (v[0] / ln, v[1] / ln, v[2] / ln)


def _rot(v, rot):
    x, y, z = v
    ax, ay, az = rot
    if ax:
        c, s = math.cos(ax), math.sin(ax)
        y, z = y * c - z * s, y * s + z * c
    if ay:
        c, s = math.cos(ay), math.sin(ay)
        x, z = x * c + z * s, -x * s + z * c
    if az:
        c, s = math.cos(az), math.sin(az)
        x, y = x * c - y * s, x * s + y * c
    return (x, y, z)


def merge(geoms):
    verts, idx = [], []
    for g in geoms:
        base = len(verts)
        verts.extend(g[0])
        idx.extend(base + i for i in g[1])
    return verts, idx


def transform(geom, offset=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0)):
    """Translate, rotate and scale a (vertices, indices) mesh."""
    verts, idx = geom
    ox, oy, oz = offset
    sx, sy, sz = scale
    out = []
    for v in verts:
        p = _rot((v[0] * sx, v[1] * sy, v[2] * sz), rot)
        n = _norm(_rot((v[3] / sx, v[4] / sy, v[5] / sz), rot))
        out.append((p[0] + ox, p[1] + oy, p[2] + oz, n[0], n[1], n[2],
                    v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13]))
    return out, list(idx)


def with_material(geom, mat):
    """Return a copy of a geometry with every vertex material overridden."""
    verts, idx = geom
    out = []
    for v in verts:
        out.append(v[:13] + (float(mat),))
    return out, list(idx)


# ---------------------------------------------------------------------------
# Base primitives (all centered on the origin unless noted)
# ---------------------------------------------------------------------------

def make_box(size=(1.0, 1.0, 1.0), color=(0.8, 0.8, 0.8), emissive=0.0, mat=None):
    """Axis-aligned box of full extent (w, h, d), flat face normals, UVs in metres."""
    w, h, d = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
    faces = [
        (((-w, -h, d), (w, -h, d), (w, h, d), (-w, h, d)), (0, 0, 1), (size[0], size[1])),
        (((w, -h, -d), (-w, -h, -d), (-w, h, -d), (w, h, -d)), (0, 0, -1), (size[0], size[1])),
        (((w, -h, d), (w, -h, -d), (w, h, -d), (w, h, d)), (1, 0, 0), (size[2], size[1])),
        (((-w, -h, -d), (-w, -h, d), (-w, h, d), (-w, h, -d)), (-1, 0, 0), (size[2], size[1])),
        (((-w, h, d), (w, h, d), (w, h, -d), (-w, h, -d)), (0, 1, 0), (size[0], size[2])),
        (((-w, -h, -d), (w, -h, -d), (w, -h, d), (-w, -h, d)), (0, -1, 0), (size[0], size[2])),
    ]
    verts, idx = [], []
    for corners, n, (uw, uh) in faces:
        base = len(verts)
        uvs = [(0.0, 0.0), (uw, 0.0), (uw, uh), (0.0, uh)]
        for p, uv in zip(corners, uvs):
            verts.append(_v(p, n, uv, color, emissive, mat))
        idx.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return verts, idx


def make_cyl(r0, r1, height, seg=12, color=(0.8, 0.8, 0.8), emissive=0.0,
             sx=1.0, sz=1.0, caps=True, mat=None):
    """Surface of revolution along +Y from y=0 (radius r0) to y=height (r1)."""
    seg = max(3, int(seg))
    slope = (r0 - r1) / max(1e-5, abs(height)) if height else 0.0
    nlen = math.sqrt(1.0 + slope * slope)
    nr, ny = 1.0 / nlen, slope / nlen
    verts, idx = [], []
    apex_top = r1 < 1e-5
    apex_bot = r0 < 1e-5
    top_ring, bot_ring = [], []
    circ = TAU * max(r0, r1) * (abs(sx) + abs(sz)) * 0.5
    uv_scale = max(0.2, circ / TAU)
    if not apex_top:
        for s in range(seg + 1):
            a = float(s) / seg * TAU
            ca, sa = math.cos(a), math.sin(a)
            n = _norm((ca * nr / sx, ny, sa * nr / sz))
            p = (ca * r1 * sx, height, sa * r1 * sz)
            top_ring.append(len(verts))
            verts.append(_v(p, n, (circ * float(s) / seg, height + uv_scale), color, emissive, mat))
    if not apex_bot:
        for s in range(seg + 1):
            a = float(s) / seg * TAU
            ca, sa = math.cos(a), math.sin(a)
            n = _norm((ca * nr / sx, ny, sa * nr / sz))
            p = (ca * r0 * sx, 0.0, sa * r0 * sz)
            bot_ring.append(len(verts))
            verts.append(_v(p, n, (circ * float(s) / seg, 0.0), color, emissive, mat))
    for s in range(seg):
        if not apex_bot and not apex_top:
            a, b = bot_ring[s], bot_ring[s + 1]
            c, d = top_ring[s + 1], top_ring[s]
            idx.extend([a, b, c, a, c, d])
        elif apex_top and not apex_bot:
            a, b = bot_ring[s], bot_ring[s + 1]
            a0 = (s + 0.5) / seg * TAU
            n = _norm((math.cos(a0) * nr / sx, ny, math.sin(a0) * nr / sz))
            apex = len(verts)
            verts.append(_v((0.0, height, 0.0), n, (circ * (s + 0.5) / seg, height + uv_scale),
                            color, emissive, mat))
            idx.extend([a, b, apex])
        elif apex_bot and not apex_top:
            a, b = top_ring[s], top_ring[s + 1]
            a0 = (s + 0.5) / seg * TAU
            n = _norm((math.cos(a0) * nr / sx, ny, math.sin(a0) * nr / sz))
            apex = len(verts)
            verts.append(_v((0.0, 0.0, 0.0), n, (circ * (s + 0.5) / seg, 0.0),
                            color, emissive, mat))
            idx.extend([apex, b, a])
    if caps:
        if not apex_bot:
            base = len(verts)
            verts.append(_v((0.0, 0.0, 0.0), (0, -1, 0), (0.0, 0.0), color, emissive, mat))
            ring = []
            for s in range(seg):
                ang = float(s) / seg * TAU
                ring.append(len(verts))
                verts.append(_v((math.cos(ang) * r0 * sx, 0.0, math.sin(ang) * r0 * sz),
                                (0, -1, 0),
                                (math.cos(ang) * r0 * sx, math.sin(ang) * r0 * sz),
                                color, emissive, mat))
            for s in range(seg):
                idx.extend([base, ring[(s + 1) % seg], ring[s]])
        if not apex_top:
            base = len(verts)
            verts.append(_v((0.0, height, 0.0), (0, 1, 0), (0.0, 0.0), color, emissive, mat))
            ring = []
            for s in range(seg):
                ang = float(s) / seg * TAU
                ring.append(len(verts))
                verts.append(_v((math.cos(ang) * r1 * sx, height, math.sin(ang) * r1 * sz),
                                (0, 1, 0),
                                (math.cos(ang) * r1 * sx, math.sin(ang) * r1 * sz),
                                color, emissive, mat))
            for s in range(seg):
                idx.extend([base, ring[s], ring[(s + 1) % seg]])
    return verts, idx


def make_cone(radius, height, seg=10, color=(0.8, 0.8, 0.8), emissive=0.0, sx=1.0, sz=1.0, mat=None):
    return make_cyl(radius, 0.0, height, seg=seg, color=color, emissive=emissive,
                    sx=sx, sz=sz, mat=mat)


def make_sphere(radius, seg=12, rings=8, color=(0.8, 0.8, 0.8), emissive=0.0, mat=None):
    """UV sphere centered on the origin with smooth normals, UVs in metres."""
    seg = max(4, int(seg))
    rings = max(2, int(rings))
    verts, idx = [], []
    for r in range(rings + 1):
        phi = float(r) / rings * math.pi
        sp, cp = math.sin(phi), math.cos(phi)
        for s in range(seg + 1):
            theta = float(s) / seg * TAU
            p = (sp * math.cos(theta) * radius, cp * radius, sp * math.sin(theta) * radius)
            n = _norm((sp * math.cos(theta), cp, sp * math.sin(theta)))
            uv = (float(s) / seg * TAU * radius, phi * radius)
            verts.append(_v(p, n, uv, color, emissive, mat))
    stride = seg + 1
    for r in range(rings):
        for s in range(seg):
            a = r * stride + s
            b = a + 1
            c = (r + 1) * stride + s + 1
            d = (r + 1) * stride + s
            idx.extend([a, b, c, a, c, d])
    return verts, idx


def make_gem(radius, height, color, emissive=0.3, seg=8, mat=None):
    """Faceted double-pointed crystal (bipyramid)."""
    top = make_cone(radius, height * 0.55, seg=seg, color=color, emissive=emissive, mat=mat)
    bottom = transform(make_cone(radius, height * 0.45, seg=seg, color=color, emissive=emissive, mat=mat),
                       rot=(math.pi, 0.0, 0.0))
    return merge([top, bottom])


# ---------------------------------------------------------------------------
# Part container
# ---------------------------------------------------------------------------


class Part:
    def __init__(self, name, role, material=None):
        self.name = name
        self.role = role
        self.material = material  # optional default/override material id
        self.verts = []
        self.idx = []

    def _apply_material(self, verts):
        if self.material is None:
            return verts
        return [v[:13] + (float(self.material),) for v in verts]

    def add(self, geom):
        verts, idx = geom
        verts = self._apply_material(verts)
        base = len(self.verts)
        self.verts.extend(verts)
        self.idx.extend(base + i for i in idx)
        return self

    def place(self, geom, offset=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0)):
        return self.add(transform(geom, offset, rot, scale))

    def place_mat(self, geom, mat, offset=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0),
                  scale=(1.0, 1.0, 1.0)):
        """Place a geometry with an explicit material override."""
        return self.add(transform(with_material(geom, mat), offset, rot, scale))
