#!/usr/bin/env python3
"""Automated coverage check for the generated 3D model library.

Enumerates every content entry that needs a visual from the content packs
(assets/data/*.json and the ship stage ids in src/Space/ShipSystem.cpp),
then asserts that assets/models/manifest.json has a model for each one, that
the model carries the parts the runtime rigs/places, and that every referenced
.dmesh file exists, parses, and contains valid finite geometry with in-range
indices. Fails non-zero with a named list of gaps so a missing model cannot
land unnoticed; also fails on orphan .dmesh files not listed in the manifest.

Run:  python3 scripts/check_models.py
"""
import hashlib
import json
import math
import pathlib
import re
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA = ROOT / "assets" / "data"
MODELS = ROOT / "assets" / "models"
sys.path.insert(0, str(ROOT / "tools"))
from model_world import PROP_IDS  # noqa: E402

MAGIC = b"DMSH"
VERSION = 2
MESH_BASE = 64
HEADER = struct.Struct("<4sIIII6fI")        # 48 bytes
PART_HEADER = struct.Struct("<24s16sII6f")  # 72 bytes
VERTEX = struct.Struct("<14f")              # 56 bytes (material id)
INDEX = struct.Struct("<I")

HUMANOID = ("torso", "head", "arm_l", "arm_r", "leg_l", "leg_r")
BEAST = ("torso", "head", "leg_l", "leg_r", "leg_bl", "leg_br")
MAIN = ("main",)


def load(name):
    return json.loads((DATA / name).read_text())


def main():
    errors = []
    expected = {}  # model id -> (category, required roles)

    def req(mid, category, roles=MAIN):
        expected[mid] = (category, tuple(roles))

    catalogues = load("catalogues.json")
    classes = load("classes.json")["classes"]
    loot = load("loot_tables.json")
    items = load("items.json")
    ship_src = (ROOT / "src" / "Space" / "ShipSystem.cpp").read_text()
    ship_ids = re.findall(r'add\("(ship_[a-z_]+)"', ship_src)

    req("player", "player", HUMANOID)
    for row in classes:
        req("class:" + row["id"], "class", HUMANOID)
    for row in catalogues["enemyArchetypes"]:
        eid = row["id"]
        req("enemy:" + eid, "enemy", BEAST if eid == "stalker" else HUMANOID)
    for row in catalogues["bossPatterns"]:
        req("boss:" + row["id"], "boss", HUMANOID)
    for row in catalogues["factions"]:
        req("npc:" + row["id"], "npc", HUMANOID)
    for row in loot["weapons"]:
        req("weapon:" + row["id"], "weapon")
    # Reference sculpted held weapon for the Crusader hero (first/third person).
    req("weapon:oathblade", "weapon")
    for row in catalogues["tools"]:
        req("tool:" + row["id"], "tool")
    for row in catalogues["rods"]:
        req("rod:" + row["id"], "rod")
    for pid in PROP_IDS:
        req("prop:" + pid, "prop")
    for row in catalogues["nodes"]:
        req("node:" + row["id"], "node")
    for row in items["gems"]:
        req("gem:" + row["id"], "gem")
    for row in catalogues["buildings"]:
        req("building:" + row["id"], "building")
    for row in catalogues["vehicles"]:
        req("vehicle:" + row["id"], "vehicle")
    for sid in ship_ids:
        req("ship:" + sid, "ship")
    for row in catalogues["pets"]:
        req("pet:" + row["id"], "pet")
    for row in catalogues["animals"]:
        req("animal:" + row["id"], "animal")
    for row in catalogues["quarry"]:
        req("quarry:" + row["id"], "quarry")

    # Opening slice: shovel, Oakhaven buildings, town NPCs and tutorial mobs.
    opening = load("opening.json")
    req("tool:shovel", "tool")
    for row in opening["buildings"]:
        req("building:" + row["id"], "building")
    for row in opening["npcs"]:
        req("townnpc:" + row["id"], "townnpc", HUMANOID)
    for row in opening["mobs"]:
        # Opening mob variants share a sculpted model; the boar-family bodies
        # use the six-part quadruped rig, other opening mobs stay single-mesh.
        model = row.get("model", row["id"])
        rig = BEAST if row.get("family") == "Boar" or row["id"] == "boar" else MAIN
        req("mob:" + model, "mob", rig)

    manifest_path = MODELS / "manifest.json"
    if not manifest_path.exists():
        print("::error::assets/models/manifest.json is missing (run python3 tools/build_models.py)")
        return 1
    manifest = json.loads(manifest_path.read_text())
    if manifest.get("format") != "dionite-models-v1" or manifest.get("version") != VERSION:
        errors.append(f"manifest format/version mismatch: {manifest.get('format')} v{manifest.get('version')}")
    if manifest.get("meshBase") != MESH_BASE:
        errors.append(f"manifest meshBase {manifest.get('meshBase')} != {MESH_BASE}")

    rows = manifest.get("models", [])
    by_id = {}
    referenced_files = set()
    for row in rows:
        mid = row.get("id")
        if not mid or not row.get("file"):
            errors.append(f"malformed manifest row: {row}")
            continue
        if mid in by_id:
            errors.append(f"duplicate manifest id: {mid}")
        by_id[mid] = row
        if row["file"] in referenced_files:
            errors.append(f"model file reused by two entries: {row['file']}")
        referenced_files.add(row["file"])

    # 1. Coverage: every content entry has a model with the expected parts.
    missing = sorted(set(expected) - set(by_id))
    for mid in missing:
        errors.append(f"no model for {expected[mid][0]} '{mid}'")
    extra = sorted(set(by_id) - set(expected))
    for mid in extra:
        errors.append(f"manifest model '{mid}' has no matching content entry")

    # 2. Per-model files: parse .dmesh, check geometry, roles and counts.
    total_verts = 0
    total_tris = 0
    total_parts = 0
    header = manifest.get("partCount")
    disk_files = {p.name for p in MODELS.glob("*.dmesh")}
    for name in sorted(disk_files - referenced_files):
        errors.append(f"orphan model file not in manifest: {name}")
    for name in sorted(referenced_files - disk_files):
        errors.append(f"manifest file missing on disk: {name}")

    mesh_index = 0
    mat_hist = {}
    shape_owners = {}
    for mid, row in by_id.items():
        path = MODELS / row["file"]
        if not path.exists():
            continue  # already reported above
        blob = path.read_bytes()
        if len(blob) < HEADER.size:
            errors.append(f"{mid}: file is truncated ({len(blob)} bytes)")
            continue
        (magic, version, part_count, total_v, total_i, minx, miny, minz,
         maxx, maxy, maxz, _reserved) = HEADER.unpack_from(blob, 0)
        if magic != MAGIC or version != VERSION:
            errors.append(f"{mid}: bad header magic/version")
            continue
        if part_count <= 0 or total_v <= 0 or total_i <= 0 or total_i % 3 != 0:
            errors.append(f"{mid}: empty or malformed geometry counts")
            continue
        manifest_parts = [p.get("role") for p in row.get("parts", [])]
        if len(manifest_parts) != part_count:
            errors.append(f"{mid}: manifest lists {len(manifest_parts)} parts, file has {part_count}")
        offset = HEADER.size
        parts = []
        for pi in range(part_count):
            if offset + PART_HEADER.size > len(blob):
                errors.append(f"{mid}: part {pi} header is truncated")
                break
            (pname, prole, vcount, icount, pminx, pminy, pminz,
             pmaxx, pmaxy, pmaxz) = PART_HEADER.unpack_from(blob, offset)
            offset += PART_HEADER.size
            pname = pname.split(b"\0", 1)[0].decode("utf-8", "replace")
            prole = prole.split(b"\0", 1)[0].decode("utf-8", "replace")
            parts.append((pname, prole, vcount, icount))
            if pi < len(manifest_parts) and prole != manifest_parts[pi]:
                errors.append(f"{mid}: part {pi} role '{prole}' != manifest '{manifest_parts[pi]}'")
        expect_size = HEADER.size + part_count * PART_HEADER.size \
            + total_v * VERTEX.size + total_i * INDEX.size
        if len(blob) != expect_size:
            errors.append(f"{mid}: file size {len(blob)} != expected {expect_size}")
            continue
        if sum(p[2] for p in parts) != total_v or sum(p[3] for p in parts) != total_i:
            errors.append(f"{mid}: part counts do not add up to the header totals")
            continue
        if not all(math.isfinite(v) for v in (minx, miny, minz, maxx, maxy, maxz)) \
                or minx > maxx or miny > maxy or minz > maxz:
            errors.append(f"{mid}: invalid model bounds")

        roles = {p[1] for p in parts}
        want_cat, want_roles = expected.get(mid, (None, ()))
        for role in want_roles:
            if role not in roles:
                errors.append(f"{mid}: missing rig part '{role}'")

        # Vertex block: all parts share the file's global vertex / index order.
        vert_off = offset
        idx_off = offset + total_v * VERTEX.size
        bad_vertex = 0
        shape = hashlib.sha1()
        for vi in range(total_v):
            vals = VERTEX.unpack_from(blob, vert_off + vi * VERTEX.size)
            if not all(math.isfinite(x) for x in vals):
                bad_vertex += 1
                continue
            shape.update(struct.pack("<6f", *(round(x, 2) for x in vals[0:6])))
            r, g, b, a, emissive, material = vals[8:14]
            if material < -1e-4 or material > 11.0001 or abs(material - round(material)) > 1e-3:
                bad_vertex += 1
            mat_hist[int(round(material))] = mat_hist.get(int(round(material)), 0) + 1
            if not (-1e-4 <= r <= 1.0001 and -1e-4 <= g <= 1.0001 and
                    -1e-4 <= b <= 1.0001 and -1e-4 <= a <= 1.0001):
                bad_vertex += 1
            if emissive < -1e-4 or emissive > 8.0:
                bad_vertex += 1
        if bad_vertex:
            errors.append(f"{mid}: {bad_vertex} invalid vertices (non-finite/colour/emissive)")
        base = 0
        for _name, role, vcount, icount in parts:
            if vcount <= 0 or icount <= 0 or icount % 3 != 0 or vcount > 65535:
                errors.append(f"{mid}/{role}: invalid geometry counts")
            bad_idx = 0
            for k in range(icount):
                (idx,) = INDEX.unpack_from(blob, idx_off + (base + k) * INDEX.size)
                if idx >= vcount:
                    bad_idx += 1
            if bad_idx:
                errors.append(f"{mid}/{role}: {bad_idx} out-of-range indices")
            base += icount
            mesh_index += 1
        digest = shape.hexdigest()
        if digest in shape_owners:
            errors.append(f"{mid}: geometry is identical to '{shape_owners[digest]}' "
                          "(every model needs its own geometry)")
        else:
            shape_owners[digest] = mid
        total_parts += part_count
        total_verts += total_v
        total_tris += total_i // 3
        exp_category = expected.get(mid, (row.get("category"), ()))[0]
        if exp_category and row.get("category") != exp_category:
            errors.append(f"{mid}: category '{row.get('category')}' != '{exp_category}'")

    # 3. Manifest totals must match what the files contain.
    if manifest.get("modelCount") != len(rows):
        errors.append(f"manifest modelCount {manifest.get('modelCount')} != {len(rows)} rows")
    if mesh_index != rows and not errors:
        pass
    if manifest.get("partCount") != total_parts:
        errors.append(f"manifest partCount {manifest.get('partCount')} != {total_parts} parsed parts")
    if manifest.get("vertexCount") != total_verts:
        errors.append(f"manifest vertexCount {manifest.get('vertexCount')} != {total_verts}")
    if manifest.get("triangleCount") != total_tris:
        errors.append(f"manifest triangleCount {manifest.get('triangleCount')} != {total_tris}")
    cats = {}
    for row in rows:
        cats[row.get("category", "?")] = cats.get(row.get("category", "?"), 0) + 1
    if manifest.get("categories") != dict(sorted(cats.items())):
        errors.append("manifest categories do not match its rows")

    if errors:
        for err in errors:
            print("::error::models: " + err)
        print(f"MODELS FAILED: {len(errors)} problem(s)")
        return 1
    summary = ", ".join(f"{k} {v}" for k, v in sorted(cats.items()))
    print(f"MODELS OK: {len(rows)} models, {total_parts} parts, "
          f"{total_verts} vertices, {total_tris} triangles, {len(referenced_files)} files "
          f"({summary}); every content entry resolves to a loadable model")
    from model_kit import MATERIAL_NAMES
    mats = ", ".join(f"{MATERIAL_NAMES.get(k, str(k))} {v}"
                     for k, v in sorted(mat_hist.items()))
    print(f"MATERIALS: {mats}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
