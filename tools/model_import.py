"""Import externally authored 3D models into the Dionite model pipeline.

The model library is built from compact 56-byte-vertex ``.dmesh`` files.  This
module lets models authored outside the procedural kit (Blender, MeshLab, any
DCC tool) enter that pipeline unchanged in style:

  * OBJ (``.obj`` + optional ``.mtl``)  - ``v``, ``vt``, ``vn``, ``f`` (tri,
    quad and n-gon, positive and negative indices), ``o``/``g`` groups,
    ``usemtl`` and basic ``mtllib`` colours.
  * glTF 2.0 (``.gltf`` + external/data-URI buffers, and ``.glb``) - node
    hierarchy with matrix or TRS transforms, triangle/strip/fan primitives,
    POSITION / NORMAL / TEXCOORD_0, all index component types, per-material
    PBR base colour and material names.

Imported geometry is converted into the same ``(vertices, indices)`` 56-byte
vertex stream as every other model, so the Metal renderer, the rig roles and
the material textures light it exactly like the built-in models.

Naming convention for parts: ``o``/``g`` in OBJ or node/mesh names in glTF
that match a rig role ("torso", "head", "arm_l", "arm_r", "leg_l", "leg_r",
"leg_bl", "leg_br", "main") become parts with that role, which lets an
imported humanoid or beast animate through the existing runtime rig.  Other
names are grouped into a single ``main`` part.

File naming for the build pipeline: put an override next to the models as
``assets/models_src/<slug>.(obj|gltf|glb)`` where ``<slug>`` is the model id
with every run of non-alphanumerics replaced by ``_`` (for example
``class_crusader.obj`` or ``mob_boar.glb``).  An optional sidecar JSON with the
same stem can set ``{"color": "#hex", "material": "leather", "scale": 1.0,
"offset": [x, y, z], "rotate": [rx, ry, rz], "unitsToMetres": 1.0}``.
"""
import base64
import json
import math
import pathlib
import re
import struct

from model_kit import (MAT_NONE, MATERIAL_IDS, Part, classify_material, hex_rgb)

ROLES = ("torso", "head", "arm_l", "arm_r", "leg_l", "leg_r", "leg_bl",
         "leg_br", "main")


def _norm3(v):
    ln = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if ln < 1e-12:
        return (0.0, 1.0, 0.0)
    return (v[0] / ln, v[1] / ln, v[2] / ln)


def _mat_from_name(name, fallback=MAT_NONE):
    if not name:
        return fallback
    key = re.sub(r"[^a-z0-9]+", "_", str(name).lower()).strip("_")
    key = key.replace("mat_", "").replace("material_", "")
    for suffix in ("_diff", "_diffuse", "_albedo", "_basecolor", "_base_color"):
        if key.endswith(suffix):
            key = key[: -len(suffix)]
    if key in MATERIAL_IDS:
        return MATERIAL_IDS[key]
    return fallback


def _to_rgb(value, default=(0.8, 0.8, 0.8)):
    if value is None:
        return default
    try:
        r, g, b = float(value[0]), float(value[1]), float(value[2])
        return (max(0.0, min(1.0, r)), max(0.0, min(1.0, g)), max(0.0, min(1.0, b)))
    except (TypeError, ValueError, IndexError):
        return default


def _apply_params(verts, normals, uvs, params):
    scale = float(params.get("scale", 1.0)) * float(params.get("unitsToMetres", 1.0))
    ox, oy, oz = (params.get("offset") or (0.0, 0.0, 0.0))[:3]
    rx, ry, rz = (params.get("rotate") or (0.0, 0.0, 0.0))[:3]
    out_v, out_n = [], []
    for p in verts:
        x, y, z = p[0] * scale, p[1] * scale, p[2] * scale
        if rx:
            c, s = math.cos(rx), math.sin(rx)
            y, z = y * c - z * s, y * s + z * c
        if ry:
            c, s = math.cos(ry), math.sin(ry)
            x, z = x * c + z * s, -x * s + z * c
        if rz:
            c, s = math.cos(rz), math.sin(rz)
            x, y = x * c - y * s, x * s + y * c
        out_v.append((x + ox, y + oy, z + oz))
    inv = (1.0 / scale) if abs(scale) > 1e-9 else 1.0
    for n in normals:
        x, y, z = n
        if rx:
            c, s = math.cos(rx), math.sin(rx)
            y, z = y * c - z * s, y * s + z * c
        if ry:
            c, s = math.cos(ry), math.sin(ry)
            x, z = x * c + z * s, -x * s + z * c
        if rz:
            c, s = math.cos(rz), math.sin(rz)
            x, y = x * c - y * s, x * s + y * c
        out_n.append(_norm3((x * inv, y * inv, z * inv)))
    return out_v, out_n, uvs


def _smooth_normals(verts, faces):
    acc = {}
    for a, b, c in faces:
        u = (verts[b][0] - verts[a][0], verts[b][1] - verts[a][1], verts[b][2] - verts[a][2])
        v = (verts[c][0] - verts[a][0], verts[c][1] - verts[a][1], verts[c][2] - verts[a][2])
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        for idx in (a, b, c):
            s = acc.setdefault(idx, [0.0, 0.0, 0.0])
            s[0] += n[0]
            s[1] += n[1]
            s[2] += n[2]
    return [_norm3(acc.get(i, (0.0, 0.0, 1.0))) for i in range(len(verts))]


def _planar_uv(p, scale=1.0):
    return (p[0] * scale, p[1] * scale)


def _triangulate(poly):
    """Fan-triangulate a polygon index list (OBJ/glTF primitive faces)."""
    if len(poly) == 3:
        return [tuple(poly)]
    out = []
    for k in range(1, len(poly) - 1):
        out.append((poly[0], poly[k], poly[k + 1]))
    return out


def _build_parts(groups, params, default_color=(0.8, 0.8, 0.8),
                 default_mat=None, default_role="main"):
    """Turn importer groups into model_kit Parts.

    ``groups`` maps part/role name -> {"verts": [...], "uvs": [...],
    "normals": [...] or None, "faces": [(i0, i1, i2), ...],
    "colors": [...], "materials": [...], "emissive": [...] }.
    """
    parts = {}
    order = []
    override_color = hex_rgb(params["color"]) if params.get("color") else None
    override_mat = _mat_from_name(params.get("material"), default_mat) \
        if params.get("material") else default_mat

    for gname, g in groups.items():
        role = gname if gname in ROLES else default_role
        pname = role if role == gname else (gname or role)
        key = (role, pname)
        verts = g.get("verts", [])
        if not verts or not g.get("faces"):
            continue
        normals = g.get("normals")
        if not normals or len(normals) != len(verts):
            normals = _smooth_normals(verts, g["faces"])
        uvs = g.get("uvs")
        if not uvs or len(uvs) != len(verts):
            uvs = [_planar_uv(p) for p in verts]
        mats = g.get("materials") or [default_mat if default_mat is not None else MAT_NONE] * len(verts)
        cols = g.get("colors") or [default_color] * len(verts)
        emis = g.get("emissive") or [0.0] * len(verts)
        v2, n2, uv2 = _apply_params(verts, normals, uvs, params)
        part = parts.get(key)
        if part is None:
            part = Part(pname, role)
            parts[key] = part
            order.append(key)
        base = len(part.verts)
        for i, p in enumerate(v2):
            color = override_color if override_color is not None else cols[i]
            mat = override_mat if override_mat is not None else mats[i]
            if mat is None:
                mat = classify_material(color, emis[i])
            part.verts.append((p[0], p[1], p[2], n2[i][0], n2[i][1], n2[i][2],
                               uv2[i][0], uv2[i][1], color[0], color[1], color[2],
                               1.0, float(emis[i]), float(mat)))
        for a, b, c in g["faces"]:
            part.idx.extend((base + a, base + b, base + c))
    return [parts[k] for k in order if parts[k].verts]


# ---------------------------------------------------------------------------
# OBJ
# ---------------------------------------------------------------------------


def _parse_mtl(path):
    """Read a minimal .mtl file -> {name: {"kd": rgb, "name": name}}."""
    mats = {}
    if not path.exists():
        return mats
    cur = None
    for raw in path.read_text(errors="replace").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        if parts[0] == "newmtl" and len(parts) > 1:
            cur = parts[1]
            mats[cur] = {"kd": (0.8, 0.8, 0.8), "ke": 0.0}
        elif cur and parts[0] == "Kd" and len(parts) >= 4:
            mats[cur]["kd"] = _to_rgb(parts[1:4])
        elif cur and parts[0] == "Ke" and len(parts) >= 4:
            kd = _to_rgb(parts[1:4])
            mats[cur]["ke"] = max(kd[:3])
    return mats


def load_obj_parts(path, params=None, default_role="main"):
    """Load an OBJ file into model_kit Parts (with .mtl material support)."""
    path = pathlib.Path(path)
    params = dict(params or {})
    mtl_mats = {}
    mtl_dir = path.parent
    lines = path.read_text(errors="replace").splitlines()
    for raw in lines:
        s = raw.strip()
        if s.startswith("mtllib "):
            mtl_mats.update(_parse_mtl(mtl_dir / s.split(None, 1)[1].strip()))
    v_all, vt_all, vn_all = [], [], []
    groups = {}
    cur_group = "main"
    cur_mtl = None
    cur_faces = []  # (group, mtl, vert/triples list)

    def group(name):
        g = groups.get(name)
        if g is None:
            g = {"verts": [], "uvs": [], "normals": [], "faces": [],
                 "colors": [], "materials": [], "emissive": []}
            groups[name] = g
        return g

    for raw in lines:
        s = raw.strip()
        if not s or s.startswith("#"):
            continue
        tok = s.split()
        if tok[0] == "v" and len(tok) >= 4:
            v_all.append((float(tok[1]), float(tok[2]), float(tok[3])))
        elif tok[0] == "vt" and len(tok) >= 3:
            vt_all.append((float(tok[1]), float(tok[2])))
        elif tok[0] == "vn" and len(tok) >= 4:
            vn_all.append(_norm3((float(tok[1]), float(tok[2]), float(tok[3]))))
        elif tok[0] == "usemtl" and len(tok) > 1:
            cur_mtl = tok[1]
        elif tok[0] in ("o", "g") and len(tok) > 1:
            cur_group = tok[1]
        elif tok[0] == "f" and len(tok) > 3:
            corners = []
            for item in tok[1:]:
                bits = item.split("/")
                vi = int(bits[0])
                vi = vi - 1 if vi > 0 else len(v_all) + vi
                ti = None
                ni = None
                if len(bits) > 1 and bits[1]:
                    ti = int(bits[1])
                    ti = ti - 1 if ti > 0 else len(vt_all) + ti
                if len(bits) > 2 and bits[2]:
                    ni = int(bits[2])
                    ni = ni - 1 if ni > 0 else len(vn_all) + ni
                corners.append((vi, ti, ni))
            cur_faces.append((cur_group, cur_mtl, corners))

    # Every face corner becomes a vertex entry (handles UV/normal seams).
    face_id_cache = {}
    for gname, mtl, corners in cur_faces:
        g = group(gname)
        mtl_info = mtl_mats.get(mtl)
        kd = mtl_info["kd"] if mtl_info else (0.8, 0.8, 0.8)
        ke = float(mtl_info["ke"]) if mtl_info else 0.0
        mat = _mat_from_name(mtl, None)
        if mat is None:
            mat = classify_material(kd, ke)
        poly = []
        for vi, ti, ni in corners:
            key = (gname, mtl, vi, ti, ni)
            idx = face_id_cache.get(key)
            if idx is None:
                idx = len(g["verts"])
                face_id_cache[key] = idx
                p = v_all[vi]
                g["verts"].append(p)
                g["uvs"].append(vt_all[ti] if ti is not None and ti < len(vt_all) else (0.0, 0.0))
                g["normals"].append(vn_all[ni] if ni is not None and ni < len(vn_all) else None)
                g["colors"].append(kd)
                g["materials"].append(mat)
                g["emissive"].append(ke)
            poly.append(idx)
        g["faces"].extend(_triangulate(poly))

    # Fill missing normals once for the whole group.
    for g in groups.values():
        if any(n is None for n in g["normals"]):
            sm = _smooth_normals(g["verts"], g["faces"])
            g["normals"] = [sm[i] if g["normals"][i] is None else g["normals"][i]
                            for i in range(len(g["verts"]))]
    # Drop sidecar-only entries like colour; handled by _build_parts.
    params_no_mat = dict(params)
    default_color = hex_rgb(params["color"]) if params.get("color") else (0.8, 0.8, 0.8)
    default_mat = _mat_from_name(params.get("material"), None) if params.get("material") else None
    parts = _build_parts(groups, params_no_mat, default_color=default_color,
                         default_mat=default_mat, default_role=default_role)
    return parts


# ---------------------------------------------------------------------------
# glTF 2.0 / GLB
# ---------------------------------------------------------------------------

_COMPONENT = {
    5120: ("b", 1), 5121: ("B", 1), 5122: ("h", 2),
    5123: ("H", 2), 5125: ("I", 4), 5126: ("f", 4),
}
_NCOMP = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def _read_glb(path):
    data = pathlib.Path(path).read_bytes()
    if len(data) < 20 or data[:4] != b"glTF":
        raise ValueError(f"{path}: not a GLB file")
    _version, _length = struct.unpack_from("<II", data, 4)
    off = 12
    doc = None
    bin_chunk = None
    while off + 8 <= len(data):
        clen, ctype = struct.unpack_from("<I4s", data, off)
        body = data[off + 8:off + 8 + clen]
        if ctype == b"JSON":
            doc = json.loads(body.decode("utf-8"))
        elif ctype[:3] == b"BIN":
            bin_chunk = body
        off += 8 + clen + ((4 - clen % 4) % 4)
    if doc is None:
        raise ValueError(f"{path}: GLB has no JSON chunk")
    return doc, bin_chunk


def _gltf_buffers(path, doc, glb_bin):
    buffers = []
    for i, buf in enumerate(doc.get("buffers", [])):
        uri = buf.get("uri")
        if uri is None:
            if glb_bin is None:
                raise ValueError(f"{path}: buffer {i} has no uri and no GLB binary chunk")
            buffers.append(glb_bin)
        elif uri.startswith("data:"):
            payload = uri.split(",", 1)[1]
            buffers.append(base64.b64decode(payload))
        else:
            from urllib.parse import unquote
            buffers.append((path.parent / unquote(uri)).read_bytes())
    return buffers


def _read_accessor(doc, buffers, index):
    acc = doc["accessors"][index]
    bv = doc["bufferViews"][acc["bufferView"]]
    buf = buffers[bv["buffer"]]
    comp_fmt, comp_size = _COMPONENT[acc["componentType"]]
    ncomp = _NCOMP[acc["type"]]
    count = int(acc["count"])
    base = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
    stride = int(bv.get("byteStride", comp_size * ncomp))
    fmt = "<" + comp_fmt * ncomp
    out = []
    for i in range(count):
        vals = struct.unpack_from(fmt, buf, base + i * stride)
        out.append(vals[0] if ncomp == 1 else vals)
    if acc.get("normalized") and acc["componentType"] in (5121, 5123):
        div = 255.0 if acc["componentType"] == 5121 else 65535.0
        out = [tuple(c / div for c in v) if isinstance(v, tuple) else v / div for v in out]
    return out


def _mat4_identity():
    return [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0,
            0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0]


def _mat4_mul(a, b):
    # Column-major 4x4 multiply: out = a * b
    out = [0.0] * 16
    for c in range(4):
        for r in range(4):
            out[c * 4 + r] = sum(a[k * 4 + r] * b[c * 4 + k] for k in range(4))
    return out


def _trs_matrix(node):
    if "matrix" in node:
        return [float(x) for x in node["matrix"]]
    t = node.get("translation", [0.0, 0.0, 0.0])
    q = node.get("rotation", [0.0, 0.0, 0.0, 1.0])
    s = node.get("scale", [1.0, 1.0, 1.0])
    x, y, z, w = q
    xx, yy, zz = x * x, y * y, z * z
    xy, xz, yz = x * y, x * z, y * z
    wx, wy, wz = w * x, w * y, w * z
    r = [1 - 2 * (yy + zz), 2 * (xy + wz), 2 * (xz - wy), 0.0,
         2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx), 0.0,
         2 * (xz + wy), 2 * (yz - wx), 1 - 2 * (xx + yy), 0.0,
         0.0, 0.0, 0.0, 1.0]
    for c in range(3):
        for row in range(3):
            r[c * 4 + row] *= s[c]
    r[12], r[13], r[14] = t
    return r


def _apply_matrix(m, p):
    return (m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12],
            m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13],
            m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14])


def _apply_matrix_normal(m, n):
    # Inverse-transpose of the upper 3x3 for non-uniform scale.
    a, b, c = m[0], m[4], m[8]
    d, e, f = m[1], m[5], m[9]
    g, h, i = m[2], m[6], m[10]
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    if abs(det) < 1e-12:
        return _norm3(n)
    inv = ((e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det,
           (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
           (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det)
    return _norm3((inv[0] * n[0] + inv[3] * n[1] + inv[6] * n[2],
                   inv[1] * n[0] + inv[4] * n[1] + inv[7] * n[2],
                   inv[2] * n[0] + inv[5] * n[1] + inv[8] * n[2]))


def load_gltf_parts(path, params=None, default_role="main"):
    """Load a .gltf or .glb file into model_kit Parts."""
    path = pathlib.Path(path)
    params = dict(params or {})
    if path.suffix.lower() == ".glb":
        doc, glb_bin = _read_glb(path)
    else:
        doc = json.loads(path.read_text())
        glb_bin = None
    buffers = _gltf_buffers(path, doc, glb_bin)
    accessors_cache = {}

    def accessor(index):
        if index not in accessors_cache:
            accessors_cache[index] = _read_accessor(doc, buffers, index)
        return accessors_cache[index]

    scenes = doc.get("scenes")
    if scenes:
        roots = scenes[doc.get("scene", 0)].get("nodes", [])
    else:
        children = set()
        for n in doc.get("nodes", []):
            children.update(n.get("children", []))
        roots = [i for i in range(len(doc.get("nodes", []))) if i not in children]

    groups = {}

    def add_primitive(node_name, mesh_name, prim, world):
        attrs = prim.get("attributes", {})
        if "POSITION" not in attrs:
            return
        pos = accessor(attrs["POSITION"])
        nrm = accessor(attrs["NORMAL"]) if "NORMAL" in attrs else None
        uv = accessor(attrs["TEXCOORD_0"]) if "TEXCOORD_0" in attrs else None
        mode = prim.get("mode", 4)
        if "indices" in prim:
            idx = [int(i) for i in accessor(prim["indices"])]
        else:
            idx = list(range(len(pos)))
        tris = []
        if mode == 4:
            for k in range(0, len(idx) - 2, 3):
                tris.append((idx[k], idx[k + 1], idx[k + 2]))
        elif mode == 5:
            for k in range(1, len(idx) - 1):
                tris.append((idx[0], idx[k], idx[k + 1]) if k % 2 else (idx[0], idx[k + 1], idx[k]))
        elif mode == 6:
            for k in range(1, len(idx) - 1):
                tris.append((idx[0], idx[k], idx[k + 1]))
        else:
            return
        if not tris:
            return
        mat_def = doc.get("materials", [])[prim["material"]] if "material" in prim else None
        base_col = (0.8, 0.8, 0.8)
        mat_id = None
        emissive = 0.0
        if mat_def is not None:
            pbr = mat_def.get("pbrMetallicRoughness", {})
            if "baseColorFactor" in pbr:
                base_col = _to_rgb(pbr["baseColorFactor"])
            mat_id = _mat_from_name(mat_def.get("name", ""), None)
            if mat_id is None:
                mat_id = classify_material(base_col, 0.0)
            em = mat_def.get("emissiveFactor")
            if em:
                emissive = max(_to_rgb(em))
        if params.get("color"):
            base_col = hex_rgb(params["color"])
        if params.get("material"):
            mat_id = _mat_from_name(params["material"], mat_id)

        # glTF UV origin is top-left; the shader samples with v up, so flip.
        gname = node_name if node_name in ROLES else (mesh_name if mesh_name in ROLES else "main")
        g = groups.setdefault(gname, {"verts": [], "uvs": [], "normals": [], "faces": [],
                                      "colors": [], "materials": [], "emissive": []})
        base = len(g["verts"])
        for i, p in enumerate(pos):
            wp = _apply_matrix(world, p)
            wn = _apply_matrix_normal(world, nrm[i]) if nrm and i < len(nrm) else None
            if nrm:
                g["normals"].append(wn)
            else:
                g["normals"].append(None)
            g["verts"].append(wp)
            if uv and i < len(uv):
                g["uvs"].append((uv[i][0], 1.0 - uv[i][1]))
            else:
                g["uvs"].append(_planar_uv(wp))
            g["colors"].append(base_col)
            g["materials"].append(mat_id)
            g["emissive"].append(emissive)
        for a, b, c in tris:
            g["faces"].append((base + a, base + b, base + c))

    nodes = doc.get("nodes", [])
    meshes = doc.get("meshes", [])

    def visit(node_index, parent):
        node = nodes[node_index]
        world = _mat4_mul(parent, _trs_matrix(node))
        node_name = str(node.get("name", ""))
        if "mesh" in node:
            mesh = meshes[node["mesh"]]
            mesh_name = str(mesh.get("name", ""))
            for prim in mesh.get("primitives", []):
                add_primitive(node_name, mesh_name, prim, world)
        for child in node.get("children", []):
            visit(child, world)

    ident = _mat4_identity()
    for root in roots:
        visit(root, ident)
    if not nodes:
        # Meshes without a node hierarchy: identity transforms, by index.
        for mi, mesh in enumerate(meshes):
            for prim in mesh.get("primitives", []):
                add_primitive(str(mesh.get("name", f"mesh{mi}")), "", prim, ident)

    for g in groups.values():
        if any(n is None for n in g["normals"]):
            sm = _smooth_normals(g["verts"], g["faces"])
            g["normals"] = [sm[i] if g["normals"][i] is None else g["normals"][i]
                            for i in range(len(g["verts"]))]
    default_color = hex_rgb(params["color"]) if params.get("color") else (0.8, 0.8, 0.8)
    default_mat = _mat_from_name(params.get("material"), None) if params.get("material") else None
    return _build_parts(groups, params, default_color=default_color,
                        default_mat=default_mat, default_role=default_role)


def load_parts(path, params=None, default_role="main"):
    """Dispatch by extension: .obj, .gltf or .glb -> list[model_kit.Part]."""
    path = pathlib.Path(path)
    ext = path.suffix.lower()
    if ext == ".obj":
        return load_obj_parts(path, params=params, default_role=default_role)
    if ext in (".gltf", ".glb"):
        return load_gltf_parts(path, params=params, default_role=default_role)
    raise ValueError(f"unsupported model format: {path.name} (use .obj, .gltf or .glb)")


def model_slug(model_id):
    return re.sub(r"[^a-z0-9]+", "_", str(model_id).lower()).strip("_")


def find_override(model_id, base_dir):
    """Find an authored model override for a model id under ``base_dir``.

    Returns ``(parts, source_path)`` or ``(None, None)`` when the id has no
    override.  Accepts ``<slug>.obj``, ``<slug>.gltf`` or ``<slug>.glb`` and an
    optional ``<slug>.json`` parameter sidecar.
    """
    base = pathlib.Path(base_dir)
    if not base.is_dir():
        return None, None
    slug = model_slug(model_id)
    for ext in (".glb", ".gltf", ".obj"):
        src = base / (slug + ext)
        if src.exists():
            params = {}
            sidecar = base / (slug + ".json")
            if sidecar.exists():
                try:
                    params = json.loads(sidecar.read_text())
                except (OSError, ValueError):
                    params = {}
            return load_parts(src, params=params), src
    return None, None
