#!/usr/bin/env python3
"""Self-test for the smooth-mesh route, the OBJ/glTF importer and the two
hand-sculpted reference models (hero and opening boar).

Runs without network or third-party packages; writes only to a temp dir.
"""
import base64
import json
import math
import pathlib
import struct
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import model_import  # noqa: E402
import model_kit  # noqa: E402
import model_smooth as sm  # noqa: E402

CHECKS = 0


def ok(cond, msg):
    global CHECKS
    CHECKS += 1
    if not cond:
        print(f"FAIL: {msg}")
        sys.exit(1)


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _norm(v):
    return math.sqrt(_dot(v, v))


def check_geometry(name, geo, manifold=False):
    """Validate a raw geometry: finite, triangulated, UV'd, watertight and
    wound so its signed volume is positive (outward-facing)."""
    verts, uvs, faces = geo
    ok(len(verts) > 0 and len(uvs) == len(verts) and len(faces) > 0,
       f"{name}: geometry has vertices, UVs and faces")
    ok(all(len(f) >= 3 for f in faces), f"{name}: faces are polygons (tri/quad/n-gon)")
    ok(all(0 <= i < len(verts) for f in faces for i in f), f"{name}: indices in range")
    ok(all(math.isfinite(c) for p in verts for c in p), f"{name}: positions finite")
    ok(any(abs(u) > 1e-4 or abs(v) > 1e-4 for u, v in uvs), f"{name}: UVs are authored")
    tris = [(f[0], f[k], f[k + 1]) for f in faces for k in range(1, len(f) - 1)]
    vol = 0.0
    for a, b, c in tris:
        pa, pb, pc = verts[a], verts[b], verts[c]
        vol += _dot(pa, _cross(pb, pc)) / 6.0
    ok(vol > 1e-4, f"{name}: outward-facing winding (signed volume {vol:.4f})")
    if manifold:
        edges = {}
        for f in faces:
            for k in range(len(f)):
                e = (f[k], f[(k + 1) % len(f)])
                key = (min(e), max(e))
                edges[key] = edges.get(key, 0) + 1
        open_edges = sum(1 for n in edges.values() if n != 2)
        ok(open_edges == 0, f"{name}: closed manifold surface ({open_edges} non-manifold edges)")
    return verts, uvs, faces


def smoothness_report(verts, idx):
    """Mean angle (degrees) between world normals of vertices joined by an edge."""
    normals = [v[3:6] for v in verts]
    ok(all(abs(_norm(n) - 1.0) < 0.02 for n in normals), "baked normals are unit length")
    dirs = set((round(n[0], 2), round(n[1], 2), round(n[2], 2)) for n in normals)
    ang, count = 0.0, 0
    for t in range(0, len(idx) - 2, 3):
        for a, b in ((idx[t], idx[t + 1]), (idx[t + 1], idx[t + 2]), (idx[t + 2], idx[t])):
            na, nb = normals[a], normals[b]
            d = max(-1.0, min(1.0, _dot(na, nb)))
            ang += math.degrees(math.acos(d))
            count += 1
    return len(dirs), ang / max(1, count)


def test_smooth():
    prof = sm.smooth_profile([(0.0, 0.0), (0.10, 0.02), (0.17, 0.10), (0.15, 0.22),
                              (0.07, 0.31), (0.0, 0.34)], samples=4)
    lat = sm.lathe(prof, seg=28)
    check_geometry("lathe", lat)
    verts, _uvs, faces = lat
    radii = set(round(math.hypot(p[0], p[2]), 4) for p in verts)
    ok(len(radii) >= 15, f"lathe has a curved silhouette ({len(radii)} distinct ring radii)")
    v, i = sm.bake(lat, color=(0.5, 0.6, 0.7), mat=model_kit.MAT_METAL)
    dirs, mean_ang = smoothness_report(v, i)
    ok(dirs > 80 and mean_ang < 25.0, f"lathe bake is smooth ({dirs} directions, {mean_ang:.1f} deg)")

    spine = [(0.0, -0.4, 0.0), (0.05, -0.1, 0.05), (-0.04, 0.25, -0.02), (0.0, 0.55, 0.0)]
    fn = lambda t: {"rx": 0.18 * (1.0 - 0.55 * t), "ry": 0.14 * (1.0 - 0.4 * t), "exp": 2.2}
    lft = sm.loft(spine, fn, seg=24, steps=14)
    check_geometry("loft", lft)
    lv, lu, lf = lft
    ok(len({round(p[1], 4) for p in lv}) > 40, "loft follows a curved spine")
    v, i = sm.bake(lft, color=(0.6, 0.5, 0.4), mat=model_kit.MAT_LEATHER)
    dirs, mean_ang = smoothness_report(v, i)
    ok(dirs > 80 and mean_ang < 25.0, f"loft bake is smooth ({dirs} directions, {mean_ang:.1f} deg)")

    sw = sm.sweep([(0.0, 0.0, 0.0), (0.1, 0.2, 0.1), (0.0, 0.45, 0.25)],
                  [(0.08, 0.06), (0.10, 0.07), (0.05, 0.04)], seg=14, steps=6)
    check_geometry("sweep", sw)
    tor = sm.torus((0.0, 0.0, 0.0), 0.4, 0.35, 0.06, seg=32, tube_seg=10)
    check_geometry("torus", tor)
    ell = sm.ellipsoid((0.3, 0.5, 0.2), seg=20, rings=12)
    check_geometry("ellipsoid", ell)
    mir = sm.mirror_x(ell)
    mv, _mu, _mf = mir
    mirrored = sorted((round(-p[0], 5), round(p[1], 5), round(p[2], 5)) for p in ell[0])
    ok(sorted((round(p[0], 5), round(p[1], 5), round(p[2], 5)) for p in mv) == mirrored,
       "mirror_x produces X-mirrored geometry")
    merged = sm.merge_geo([ell, mir])
    ok(len(merged[0]) == 2 * len(ell[0]), "merge_geo concatenates geometry")

    # Catmull-Clark subdivision of a quad box: curved corners, more faces.
    bv = [(x, y, z) for x in (-0.5, 0.5) for y in (-0.5, 0.5) for z in (-0.5, 0.5)]
    quads = [(4, 5, 1, 0), (3, 7, 6, 2), (2, 6, 4, 0), (7, 3, 1, 5), (1, 3, 2, 0), (6, 7, 5, 4)]
    cage = (bv, [(float(k), float(k)) for k in range(8)], quads)
    sub = sm.subdivide(cage, levels=2)
    sv, _su, sf = sub
    sub_tris = sm.bake(sub, color=(0.7, 0.7, 0.7), mat=model_kit.MAT_LEATHER)
    check_geometry("subdivided cube", sub, manifold=True)
    ok(len(sv) == 98 and len(sf) == 96, f"subdivide(2) turns a cube cage into 98 verts / 96 quads (got {len(sv)}/{len(sf)})")
    ok(all(abs(c) <= 0.5 + 1e-6 for p in sv for c in p), "subdivided cage stays inside the cage bounds")
    ok(len(set((round(p[0], 3), round(p[1], 3), round(p[2], 3)) for p in sv)) == len(sv),
       "subdivided cage positions are unique")
    b = sm.bake(sub, color=(0.7, 0.7, 0.7), mat=model_kit.MAT_LEATHER, crease_deg=40.0)
    ok(len(b[0]) > len(sv), "crease_deg splits corner normals for hard-edged cages")

    def grad(x, y, z):
        return (0.3 + 0.5 * (y + 0.5), 0.4, 0.2)
    bv2, _bi2 = sm.bake(lat, mat=model_kit.MAT_FABRIC, color_fn=grad)
    ok(len({round(v[8], 2) for v in bv2}) > 5, "color_fn shades the baked vertices")


def write_test_obj(tmp):
    obj = tmp / "hero_test.obj"
    mtl = tmp / "hero_test.mtl"
    mtl.write_text("newmtl leather\nKd 0.30 0.20 0.10\nnewmtl metal\nKd 0.60 0.60 0.70\n")
    obj.write_text(
        "mtllib hero_test.mtl\n"
        "o torso\n"
        "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\n"
        "vt 0 0\nvt 1 0\nvt 0 1\nvt 1 1\n"
        "vn 0 0 1\n"
        "usemtl leather\n"
        "f 1/1/1 2/2/1 3/3/1\n"
        "f 2/2/1 4/4/1 3/3/1\n"
        "o head\n"
        "v 2 0 0\nv 3 0 0\nv 2 1 0\n"
        "vt 0 0\nvt 1 0\nvt 0 1\n"
        "vn 0 0 1\n"
        "usemtl metal\n"
        "f 5/5/2 6/6/2 7/7/2\n"
    )
    return obj


def test_obj(tmp):
    obj = write_test_obj(tmp)
    parts = model_import.load_obj_parts(obj)
    by_role = {p.role: p for p in parts}
    ok(set(by_role) == {"torso", "head"}, f"OBJ groups map to rig role parts (got {sorted(by_role)})")
    torso, head = by_role["torso"], by_role["head"]
    ok(len(torso.verts) == 4 and len(torso.idx) == 6, "OBJ torso has 4 verts / 2 triangles")
    ok(all(int(round(v[13])) == model_kit.MAT_LEATHER for v in torso.verts and torso.verts),
       "OBJ usemtl leather resolves to the leather material")
    ok(all(int(round(v[13])) == model_kit.MAT_METAL for v in head.verts),
       "OBJ usemtl metal resolves to the metal material")
    ok(all(abs(v[6]) <= 1.0 and abs(v[7]) <= 1.0 for v in torso.verts), "OBJ UVs are kept")
    ok(all(abs(v[3]) < 1e-6 and abs(v[4]) < 1e-6 and abs(v[5] - 1.0) < 1e-6 for v in torso.verts),
       "OBJ vertex normals are kept")
    ok(head.verts[0][0] == 2.0 and head.verts[1][0] == 3.0, "OBJ second group keeps absolute vertices")

    params = {"color": "#336699", "material": "leather", "scale": 2.0, "offset": [0.0, 1.0, 0.0]}
    scaled = model_import.load_obj_parts(obj, params=params)
    sb = {p.role: p for p in scaled}
    col = model_kit.hex_rgb("#336699")
    ok(all(abs(v[8] - col[0]) < 1e-4 and abs(v[9] - col[1]) < 1e-4 and abs(v[10] - col[2]) < 1e-4
           for v in sb["torso"].verts), "sidecar color overrides imported vertex colour")
    ok(all(int(round(v[13])) == model_kit.MAT_LEATHER for v in sb["head"].verts),
       "sidecar material overrides every part")
    ok(abs(sb["torso"].verts[1][0] - 2.0) < 1e-5 and abs(sb["torso"].verts[1][1] - 1.0) < 1e-5,
       "sidecar scale + offset transform imported positions")

    # Pipeline override discovery by model-id slug.
    src = tmp / "src"
    src.mkdir()
    (src / "class_crusader.obj").write_text(obj.read_text())
    (src / "hero_test.mtl").write_text((tmp / "hero_test.mtl").read_text())
    (src / "hero_test.mtl").rename(src / "hero_test.mtl")
    (src / "class_crusader.mtl").write_text((tmp / "hero_test.mtl").read_text())
    (src / "class_crusader.obj").write_text(obj.read_text().replace("mtllib hero_test.mtl", "mtllib class_crusader.mtl"))
    (src / "class_crusader.json").write_text('{"material": "metal", "scale": 1.5}')
    parts, path = model_import.find_override("class:crusader", src)
    ok(parts is not None and path is not None and path.name == "class_crusader.obj",
       "find_override locates <slug>.obj for a model id with a colon")
    ok(all(int(round(v[13])) == model_kit.MAT_METAL for p in parts for v in p.verts),
       "find_override applies the JSON sidecar material")
    none_parts, none_path = model_import.find_override("mob:boar", src)
    ok(none_parts is None and none_path is None, "find_override returns none for an id without an override")


def build_gltf_payload():
    pos = [0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0]
    nrm = [0.0, 0.0, 1.0] * 4
    uvs = [0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 1.0, 1.0]
    idx = [0, 1, 2, 0, 2, 3]
    pb = struct.pack("<12f", *pos)
    nb = struct.pack("<12f", *nrm)
    ub = struct.pack("<8f", *uvs)
    ib = struct.pack("<6H", *idx)
    blob = pb + nb + ub + ib
    views = [
        {"buffer": 0, "byteOffset": 0, "byteLength": len(pb)},
        {"buffer": 0, "byteOffset": len(pb), "byteLength": len(nb)},
        {"buffer": 0, "byteOffset": len(pb) + len(nb), "byteLength": len(ub)},
        {"buffer": 0, "byteOffset": len(pb) + len(nb) + len(ub), "byteLength": len(ib)},
    ]
    accessors = [
        {"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3",
         "min": [0.0, 0.0, 0.0], "max": [1.0, 1.0, 0.0]},
        {"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3"},
        {"bufferView": 2, "componentType": 5126, "count": 4, "type": "VEC2"},
        {"bufferView": 3, "componentType": 5123, "count": 6, "type": "SCALAR"},
    ]
    doc = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0, 1]}],
        "nodes": [
            {"name": "torso", "mesh": 0, "translation": [2.0, 3.0, 0.0], "scale": [2.0, 2.0, 2.0]},
            {"name": "main", "mesh": 0, "translation": [-1.0, 0.0, 0.0]},
        ],
        "meshes": [{"name": "quad", "primitives": [
            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0}
        ]}],
        "materials": [{"name": "leather",
                       "pbrMetallicRoughness": {"baseColorFactor": [0.30, 0.20, 0.10, 1.0]}}],
        "bufferViews": views,
        "accessors": accessors,
        "buffers": [{"byteLength": len(blob)}],
    }
    return doc, blob


def test_gltf(tmp):
    doc, blob = build_gltf_payload()
    # (a) .gltf with a data-URI buffer
    gltf = tmp / "quad.gltf"
    doc_uri = json.loads(json.dumps(doc))
    doc_uri["buffers"][0]["uri"] = "data:application/octet-stream;base64," + base64.b64encode(blob).decode()
    gltf.write_text(json.dumps(doc_uri))
    parts = model_import.load_gltf_parts(gltf)
    by_role = {p.role: p for p in parts}
    ok(set(by_role) == {"torso", "main"}, f"glTF nodes map to rig roles (got {sorted(by_role)})")
    torso, main = by_role["torso"], by_role["main"]
    ok(len(torso.verts) == 4 and len(torso.idx) == 6, "glTF quad is triangulated into 2 triangles")
    ok(abs(torso.verts[1][0] - 4.0) < 1e-5 and abs(torso.verts[1][1] - 3.0) < 1e-5,
       "glTF node TRS translation + scale transform positions (got %.3f, %.3f)" %
       (torso.verts[1][0], torso.verts[1][1]))
    ok(abs(main.verts[1][0] - 0.0) < 1e-5, "glTF second node keeps its own transform")
    ok(all(abs(v[3]) < 1e-5 and abs(v[4]) < 1e-5 and abs(v[5] - 1.0) < 1e-5 for v in torso.verts),
       "glTF normals survive uniform scale")
    ok(all(int(round(v[13])) == model_kit.MAT_LEATHER for v in torso.verts),
       "glTF material name 'leather' resolves to the leather material")
    col = [v[8] for v in torso.verts]
    ok(max(col) - min(col) < 1e-5, "glTF baseColorFactor gives a uniform vertex colour")

    # (b) .glb with embedded BIN chunk
    glb = tmp / "quad.glb"
    js = json.dumps(doc).encode()
    js += b" " * ((4 - len(js) % 4) % 4)
    bn = blob + b"\x00" * ((4 - len(blob) % 4) % 4)
    total = 12 + 8 + len(js) + 8 + len(bn)
    with open(glb, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A) + js)
        f.write(struct.pack("<II", len(bn), 0x004E4942) + bn)
    gparts = model_import.load_gltf_parts(glb)
    gb = {p.role: p for p in gparts}
    ok(set(gb) == {"torso", "main"} and len(gb["torso"].verts) == 4 and len(gb["torso"].idx) == 6,
       "GLB importer loads the embedded buffer and builds the same parts")
    ok(abs(gb["torso"].verts[1][0] - 4.0) < 1e-5, "GLB node transform matches the glTF version")

    src = tmp / "glb_src"
    src.mkdir()
    (src / "mob_boar.glb").write_bytes(glb.read_bytes())
    (src / "mob_boar.json").write_text('{"material": "fabric"}')
    parts2, path2 = model_import.find_override("mob:boar", src)
    ok(parts2 is not None and path2.suffix == ".glb" and
       all(int(round(v[13])) == model_kit.MAT_FABRIC for p in parts2 for v in p.verts),
       "find_override loads <slug>.glb with its sidecar")


# ---------------------------------------------------------------------------
# Built reference models: parse .dmesh and assert sculpted quality.
# ---------------------------------------------------------------------------
HEADER = struct.Struct("<4sIIII6fI")
PART_HEADER = struct.Struct("<24s16sII6f")
VERTEX = struct.Struct("<14f")
INDEX = struct.Struct("<I")


def read_dmesh(model_id):
    path = ROOT / "assets" / "models" / (model_import.model_slug(model_id) + ".dmesh")
    data = path.read_bytes()
    magic, version, nparts, tv, ti, *_rest = HEADER.unpack_from(data, 0)
    ok(magic == b"DMSH" and version == 2, f"{model_id}: .dmesh header is v2")
    off = HEADER.size
    parts = []
    for _ in range(nparts):
        name, role, nv, ni, *rest = PART_HEADER.unpack_from(data, off)
        off += PART_HEADER.size
        tup = rest
        parts.append({"role": role.split(b"\x00")[0].decode(),
                      "nv": nv, "ni": ni,
                      "min": tup[0:3], "max": tup[3:6], "verts": [], "idx": []})
    for p in parts:
        p["verts"] = [VERTEX.unpack_from(data, off + k * VERTEX.size) for k in range(p["nv"])]
        off += p["nv"] * VERTEX.size
    for p in parts:
        p["idx"] = [INDEX.unpack_from(data, off + k * INDEX.size)[0] for k in range(p["ni"])]
        off += p["ni"] * INDEX.size
    ok(off == len(data) and tv == sum(p["nv"] for p in parts) and ti == sum(p["ni"] for p in parts),
       f"{model_id}: .dmesh size/counts agree ({nv_sum(parts)} verts, {ti} indices)")
    return parts


def nv_sum(parts):
    return sum(p["nv"] for p in parts)


def inspect_part(p, label, checks):
    v, idx = p["verts"], p["idx"]
    normals = [t[3:6] for t in v]
    max_err = max(abs(_norm(n) - 1.0) for n in normals)
    ok(max_err < 0.02, f"{label}: normals are unit length (max error {max_err:.4f})")
    dirs = set((round(n[0], 2), round(n[1], 2), round(n[2], 2)) for n in normals)
    checks.append((len(dirs), len(v)))
    cols = set((round(t[8], 2), round(t[9], 2), round(t[10], 2)) for t in v)
    mats = set(int(round(t[13])) for t in v)
    uv_u = [t[6] for t in v]
    uv_v = [t[7] for t in v]
    return dirs, cols, mats, (max(uv_u) - min(uv_u), max(uv_v) - min(uv_v))


def test_reference_models():
    man = json.loads((ROOT / "assets" / "models" / "manifest.json").read_text())
    rows = {r["id"]: r for r in man["models"]} if isinstance(man, dict) and "models" in man else {}
    ok(bool(rows) and "player" in rows and "mob:boar" in rows and "weapon:oathblade" in rows,
       "manifest lists player, mob:boar and weapon:oathblade")
    ok(len(rows) == 525, f"manifest keeps all 525 models (got {len(rows)})")

    # --- hero ---------------------------------------------------------------
    hero = read_dmesh("player")
    roles = [p["role"] for p in hero]
    ok(roles == ["torso", "head", "arm_l", "arm_r", "leg_l", "leg_r"],
       f"hero keeps the 6-part humanoid rig roles {roles}")
    by_role = {p["role"]: p for p in hero}
    ok(by_role["torso"]["nv"] >= 8000 and by_role["head"]["nv"] >= 3000 and
       by_role["arm_r"]["nv"] >= 1500 and by_role["leg_l"]["nv"] >= 2500,
       "hero parts are dense sculpted meshes (%d torso, %d head, %d arm, %d leg verts)" %
       (by_role["torso"]["nv"], by_role["head"]["nv"], by_role["arm_r"]["nv"], by_role["leg_l"]["nv"]))
    all_mats = set()
    dense = 0
    for p in hero:
        dirs, cols, mats, uvspan = inspect_part(p, "hero " + p["role"], [])
        ok(len(dirs) > 400, f"hero {p['role']}: curved surface has {len(dirs)} distinct normal directions")
        ok(len(cols) > 20, f"hero {p['role']}: vertex shading varies across the surface ({len(cols)} tones)")
        ok(uvspan[0] > 0.05 and uvspan[1] > 0.05, f"hero {p['role']}: UVs span the part {uvspan}")
        ok(p["ni"] % 3 == 0 and max(p["idx"]) < p["nv"], f"hero {p['role']}: index buffer valid")
        all_mats |= mats
        dense += 1
    ok({model_kit.MAT_METAL, model_kit.MAT_FABRIC, model_kit.MAT_LEATHER} <= all_mats,
       f"hero uses metal, fabric and leather materials ({sorted(all_mats)})")
    # Arc-length sanity: hero is ~1.9 m tall overall from legs to helmet.
    ymin = min(by_role[r]["min"][1] for r in roles)
    ymax = max(by_role[r]["max"][1] for r in roles)
    ok(ymin < -0.7 and by_role["head"]["max"][1] > 0.45, "hero proportions: legs hang to the ankle, head and helm reach above the neck")

    crus = read_dmesh("class:crusader")
    ok(len(crus) == 6 and sum(p["nv"] for p in crus) >= 35000,
       "class:crusader also uses the sculpted hero rig")

    # --- boar ---------------------------------------------------------------
    boar = read_dmesh("mob:boar")
    boar_roles = ["torso", "head", "leg_l", "leg_r", "leg_bl", "leg_br"]
    ok([p["role"] for p in boar] == boar_roles,
       f"boar uses the six-part quadruped rig {boar_roles}")
    by_role_b = {p["role"]: p for p in boar}
    boar_rig = {"torso": (0.0, 0.90, -0.10), "head": (0.0, 0.98, 0.62),
                "leg_l": (-0.265, 0.80, 0.30), "leg_r": (0.265, 0.80, 0.30),
                "leg_bl": (-0.275, 0.80, -0.56), "leg_br": (0.275, 0.80, -0.56)}
    bnv = nv_sum(boar)
    bni = sum(p["ni"] for p in boar)
    ok(bnv >= 18000 and bni // 3 >= 30000,
       f"boar is a dense sculpted mesh ({bnv} verts, {bni // 3} tris)")
    ok(by_role_b["torso"]["nv"] >= 6000 and by_role_b["head"]["nv"] >= 6000 and
       all(by_role_b[r]["nv"] >= 1200 for r in ("leg_l", "leg_r", "leg_bl", "leg_br")),
       "boar torso, head and four legs are dense sculpted parts")
    bdirs, bcols, bmats = set(), set(), set()
    for p in boar:
        dirs, cols, mats, uvspan = inspect_part(p, "boar " + p["role"], [])
        ok(len(dirs) > 150, f"boar {p['role']}: curved surface has {len(dirs)} distinct normal directions")
        ok(len(cols) > 12, f"boar {p['role']}: vertex shading varies ({len(cols)} tones)")
        ok(uvspan[0] > 0.05 and uvspan[1] > 0.05, f"boar {p['role']}: UVs span the part {uvspan}")
        ok(p["ni"] % 3 == 0 and max(p["idx"]) < p["nv"], f"boar {p['role']}: index buffer valid")
        bdirs |= dirs; bcols |= cols; bmats |= mats
    ok(len(bdirs) > 1200, f"boar surface has {len(bdirs)} distinct normal directions")
    ok(len(bcols) > 20, f"boar vertex shading varies across the hide ({len(bcols)} tones)")
    ok({model_kit.MAT_LEATHER, model_kit.MAT_METAL} <= bmats,
       f"boar uses leather hide and metal collar/tusks ({sorted(bmats)})")
    # Assemble the parts at their rig pivots for the silhouette checks.
    bmin = [1e9, 1e9, 1e9]; bmax = [-1e9, -1e9, -1e9]
    for p in boar:
        piv = boar_rig[p["role"]]
        for k in range(3):
            bmin[k] = min(bmin[k], p["min"][k] + piv[k])
            bmax[k] = max(bmax[k], p["max"][k] + piv[k])
    size = [bmax[k] - bmin[k] for k in range(3)]
    ok(size[2] > 2.0 and size[1] > 1.4 and size[0] > 0.6,
       f"boar proportions: long body, tall hump/mane, four legs (bounds {size[0]:.2f} x {size[1]:.2f} x {size[2]:.2f} m)")
    ok(bmin[1] > -0.05 and bmin[1] < 0.05, "boar hooves rest on the ground plane")
    ok(by_role_b["leg_l"]["min"][1] + boar_rig["leg_l"][1] > -0.05 and
       by_role_b["head"]["max"][2] + boar_rig["head"][2] > 1.4,
       "boar pivots keep hooves grounded and head forward of the torso")

    scav = read_dmesh("mob:scavenger")
    ok(sum(p["nv"] for p in scav) < bnv, "other opening mob (scavenger) was not bulk-regenerated into the boar sculpt")

    # --- sculpted held weapon (Crusader Oathblade) --------------------------
    blade = read_dmesh("weapon:oathblade")
    ok([p["role"] for p in blade] == ["main"], "sculpted Oathblade is one held 'main' part")
    wp = blade[0]
    ok(wp["nv"] >= 4000 and wp["ni"] // 3 >= 4000,
       f"Oathblade is a dense sculpted mesh ({wp['nv']} verts, {wp['ni'] // 3} tris)")
    dirs, cols, mats, uvspan = inspect_part(wp, "oathblade", [])
    ok(len(dirs) > 300, f"Oathblade surface has {len(dirs)} distinct normal directions")
    ok(len(cols) > 20, f"Oathblade shading varies along blade, guard, grip and pommel ({len(cols)} tones)")
    ok(uvspan[0] > 0.05 and uvspan[1] > 0.05, f"Oathblade UVs span the weapon {uvspan}")
    ok(wp["ni"] % 3 == 0 and max(wp["idx"]) < wp["nv"], "Oathblade index buffer valid")
    ok({model_kit.MAT_METAL, model_kit.MAT_LEATHER, model_kit.MAT_NONE} <= mats,
       f"Oathblade uses metal blade/guard, leather grip and gem material ({sorted(mats)})")
    ok(wp["min"][1] < -0.15 and wp["max"][1] > 1.0 and wp["max"][0] > 0.2,
       "Oathblade has a pommel below the grip, a curved crossguard wider than the blade and a long blade above (+Y)")
    ok(any(abs(v[0]) > 0.24 for v in wp["verts"]) and
       any(abs(v[2]) < 0.06 and v[1] > 1.0 for v in wp["verts"]),
       "Oathblade guard sweeps wide with corner fins and the blade tapers to the tip")


def main():
    test_smooth()
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        test_obj(tmp)
        test_gltf(tmp)
    test_reference_models()
    print(f"MODEL PIPELINE OK: {CHECKS} checks (smooth mesh, OBJ/glTF import, hero + boar reference sculpts)")


if __name__ == "__main__":
    main()
