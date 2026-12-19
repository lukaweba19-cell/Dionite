#!/usr/bin/env python3
"""Dionite 3D model pipeline.

Run from the repository root:

    python3 tools/build_models.py

It reads the content packs in assets/data, builds one low-poly 3D model for
every content entity that needs a visual, and writes binary .dmesh files plus
assets/models/manifest.json. Re-running is deterministic and removes stale
.dmesh files. The format is documented in docs/MODEL-PIPELINE.md.
"""
import json
import pathlib
import re
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from model_builders import _hash  # noqa: E402
from model_builders import (BEAST_ROLES, HUMANOID_ROLES, build_beast,  # noqa: E402
                            build_rod, build_shovel, build_tool, build_weapon)
from model_hero import build_humanoid, build_opening_mob  # noqa: E402
from model_import import find_override  # noqa: E402
from model_kit import Part  # noqa: E402
from model_sculpt import (build_sculpted_boar, build_sculpted_hero,  # noqa: E402
                          build_sculpted_oathblade)
from model_town import build_town_building  # noqa: E402
from model_world import (CREATURE_KINDS, FAMILY_COLORS, PROP_IDS,  # noqa: E402
                         build_building, build_creature, build_gem_model,
                         build_node, build_prop, build_ship, build_vehicle)

ROOT = HERE.parent
DATA = ROOT / "assets" / "data"
OUT = ROOT / "assets" / "models"
OVERRIDES = ROOT / "assets" / "models_src"  # authored .obj/.gltf/.glb overrides
MESH_BASE = 64  # DI_MODEL_MESH_BASE in src/Game/Snapshot.h
DMESH_VERSION = 2
MAGIC = b"DMSH"
HEADER = struct.Struct("<4sIIII6fI")        # 52 bytes
PART_HEADER = struct.Struct("<24s16sII6f")  # 72 bytes
VERTEX = struct.Struct("<14f")              # 56 bytes (material id appended)
INDEX = struct.Struct("<I")


# ---------------------------------------------------------------------------
# Character design specs
# ---------------------------------------------------------------------------

PLAYER_SPEC = {
    "primary": "#7f8aa0", "secondary": "#333a4c", "metal": "#aeb6c4",
    "accent": "#d8a94e",     "glow": "#ffd88a", "skin": "#c99872", "cloak": "#64242c", "jewel": "#24638f",
    "bulk": 1.05, "headgear": "helm", "shoulders": "plate", "cape": True,
}

CLASS_SPECS = {
    "crusader": {
        "primary": "#7d889b", "secondary": "#3a1016", "metal": "#98a3b4",
        "accent": "#d6a23e", "glow": "#ffe19a", "skin": "#b98a64", "cloak": "#5c1220",
        "jewel": "#2a6a9a",
        "bulk": 1.12, "headgear": "helm", "shoulders": "plate", "cape": True,
    },
    "necromancer": {
        "primary": "#3a2a52", "secondary": "#c8bfa4", "metal": "#7a7f90",
        "accent": "#7fe8a0", "glow": "#7dffb0", "skin": "#cfc8b8", "cloak": "#22182e",
        "bulk": 1.0, "headgear": "skull", "shoulders": "spikes", "robe": True, "cape": True,
    },
    "sorcerer": {
        "primary": "#2a3f8a", "secondary": "#1a2450", "metal": "#c8a84e",
        "accent": "#e8c66a", "glow": "#7ed8ff", "skin": "#d2a37c", "cloak": "#18224a",
        "bulk": 1.0, "headgear": "hat", "shoulders": "plain", "robe": True, "cape": True,
    },
    "ranger": {
        "primary": "#3f6b3a", "secondary": "#5a3f28", "metal": "#9ca3a8",
        "accent": "#c8a85a", "glow": "#b8ff9a", "skin": "#d2a37c", "cloak": "#2a4a32",
        "bulk": 1.0, "headgear": "hood", "shoulders": "plain", "backpack": "quiver",
    },
    "monk": {
        "primary": "#d87a2a", "secondary": "#8a4a18", "metal": "#c8b070",
        "accent": "#f0d48a", "glow": "#ffe6a0", "skin": "#c89868", "cloak": "#a85a1e",
        "bulk": 1.02, "headgear": "bald", "shoulders": "plain", "robe": True,
    },
    "barbarian": {
        "primary": "#7a4a2e", "secondary": "#3a3028", "metal": "#8a8f9c",
        "accent": "#c8c0b0", "glow": "#ff9a5a", "skin": "#c08a62", "cloak": "#5a3a24",
        "bulk": 1.24, "headgear": "horns", "shoulders": "fur",
    },
    "artificer": {
        "primary": "#8a6a3a", "secondary": "#3a3a44", "metal": "#b9c0ce",
        "accent": "#e0a23a", "glow": "#7ee8ff", "skin": "#d2a37c", "cloak": "#4a3a2a",
        "bulk": 1.06, "headgear": "goggles", "shoulders": "plate", "backpack": "tank",
    },
    "warden": {
        "primary": "#4a6a3a", "secondary": "#5c4028", "metal": "#8a9a7a",
        "accent": "#d8b25c", "glow": "#ffcf7a", "skin": "#c89c74", "cloak": "#3a5a36",
        "bulk": 1.08, "headgear": "antlers", "shoulders": "fur", "cape": True,
    },
    "corsair": {
        "primary": "#1e3050", "secondary": "#c8b490", "metal": "#c8a84e",
        "accent": "#e8c66a", "glow": "#ffd88a", "skin": "#d2a37c", "cloak": "#16243c",
        "bulk": 1.0, "headgear": "tricorn", "shoulders": "plain", "cape": True,
    },
    "voidwalker": {
        "primary": "#201a38", "secondary": "#3a2a6a", "metal": "#6a5aa8",
        "accent": "#b58cff", "glow": "#c89aff", "skin": "#9a8ac0", "cloak": "#140f26",
        "bulk": 1.02, "headgear": "void", "shoulders": "spikes", "robe": True, "tentacles": True,
    },
    "echo_knight": {
        "primary": "#3a6a72", "secondary": "#22323c", "metal": "#a8c8cc",
        "accent": "#8ff0e8", "glow": "#a8fff4", "skin": "#b8d0d0", "cloak": "#2a4a52",
        "bulk": 1.1, "headgear": "cracked", "shoulders": "plate", "cape": True,
    },
    "alchemist": {
        "primary": "#4a7a4a", "secondary": "#d8d0b8", "metal": "#9ca3a8",
        "accent": "#e0d8a0", "glow": "#9aff7a", "skin": "#d2a37c", "cloak": "#3a5a3a",
        "bulk": 1.0, "headgear": "mask", "shoulders": "plain", "backpack": "flasks",
    },
}

ENEMY_SPECS = {
    "grunt": {
        "primary": "#6a4a3a", "secondary": "#3a2a22", "metal": "#8a8f9c",
        "accent": "#c8a85a", "glow": "#ffd24a", "skin": "#7fa35a", "cloak": "#3a2a22",
        "bulk": 0.94, "headgear": "bare", "shoulders": "plain", "ears": True,
    },
    "brute": {
        "primary": "#6a503a", "secondary": "#3a2c20", "metal": "#6a6e78",
        "accent": "#c0b8a0", "glow": "#ff8a40", "skin": "#8a6a4a", "cloak": "#3a2c20",
        "bulk": 1.34, "headgear": "horns", "shoulders": "spikes",
    },
    "ranged": {
        "primary": "#4a443a", "secondary": "#c8c0a8", "metal": "#8a8f9c",
        "accent": "#8ff0a0", "glow": "#7dffb0", "skin": "#c8c0a8", "cloak": "#2e2a24",
        "bulk": 1.0, "headgear": "skull", "shoulders": "plain", "robe": True,
    },
}

# Stalker is a beast; bosses are large humanoids.
BOSS_SPECS = {
    "verdant_boss_patterns": {
        "primary": "#5a4a2e", "secondary": "#3f6a2e", "metal": "#8a7a4a",
        "accent": "#8fd85a", "glow": "#ffd24a", "skin": "#7a6a3a", "cloak": "#2f4a24",
        "bulk": 1.36, "headgear": "antlers", "shoulders": "fur", "vines": True,
    },
    "ashen_boss_patterns": {
        "primary": "#33221e", "secondary": "#5a1e16", "metal": "#4a3a34",
        "accent": "#ff7a2a", "glow": "#ff9a3a", "skin": "#3a2a26", "cloak": "#5a1e14",
        "bulk": 1.34, "headgear": "horns", "shoulders": "spikes", "cape": True,
    },
    "drowned_boss_patterns": {
        "primary": "#1a3a4a", "secondary": "#2f5a3a", "metal": "#6a8a8e",
        "accent": "#5ae8d8", "glow": "#7afff0", "skin": "#3a6a6a", "cloak": "#102a34",
        "bulk": 1.28, "headgear": "crown", "shoulders": "spikes", "robe": True, "tentacles": True,
    },
    "frozen_boss_patterns": {
        "primary": "#b8d0e8", "secondary": "#3a5a8a", "metal": "#e0f0ff",
        "accent": "#7ed8ff", "glow": "#a8f0ff", "skin": "#8ab0d0", "cloak": "#2a4a7a",
        "bulk": 1.24, "headgear": "crown", "shoulders": "plate", "cape": True,
    },
    "sky_boss_patterns": {
        "primary": "#d8d8e8", "secondary": "#5a4a8a", "metal": "#f0d878",
        "accent": "#ffe66a", "glow": "#c8a0ff", "skin": "#c8b8d8", "cloak": "#3a2e6a",
        "bulk": 1.18, "headgear": "crown", "shoulders": "plate", "cape": True,
    },
}

TOWN_NPC_SPECS = {
    "mara": {
        "primary": "#3f6b4a", "secondary": "#6b4a2e", "metal": "#c8a84e",
        "accent": "#e8c66a", "glow": "#ffe19a", "skin": "#d2a37c", "cloak": "#2f5238",
        "bulk": 0.98, "headgear": "hood", "shoulders": "plain", "backpack": "pack",
    },
    "aldric": {
        "primary": "#33476a", "secondary": "#1f2c44", "metal": "#c0c8d4",
        "accent": "#d8ac50", "glow": "#ffd88a", "skin": "#c89c74", "cloak": "#22304a",
        "bulk": 1.10, "headgear": "helm", "shoulders": "plate", "cape": True,
    },
    "brann": {
        "primary": "#7a4a2a", "secondary": "#3a2e26", "metal": "#8a8f9c",
        "accent": "#e0a23a", "glow": "#ffb05a", "skin": "#c08a62", "cloak": "#5a3a24",
        "bulk": 1.16, "headgear": "bald", "shoulders": "fur", "backpack": "pack",
    },
    "vex": {
        "primary": "#3a6a70", "secondary": "#2a2c34", "metal": "#d08a3a",
        "accent": "#e0b060", "glow": "#7ee8ff", "skin": "#c89c74", "cloak": "#2a4a50",
        "bulk": 1.02, "headgear": "goggles", "shoulders": "plate", "backpack": "tank",
    },
    "elowen": {
        "primary": "#5a3a7a", "secondary": "#d8cdb4", "metal": "#c8a84e",
        "accent": "#e8c66a", "glow": "#d8b0ff", "skin": "#d9b898", "cloak": "#3a2a54",
        "bulk": 0.96, "headgear": "hat", "shoulders": "plain", "robe": True, "cape": True,
    },
}

NPC_SPECS = {
    "verdant_circle": {
        "primary": "#3f6b3a", "secondary": "#7a5a34", "metal": "#9cb08a",
        "accent": "#d8c46a", "glow": "#b8ff9a", "skin": "#c89c74", "cloak": "#2f5230",
        "headgear": "antlers", "shoulders": "fur", "robe": True,
    },
    "ashguild": {
        "primary": "#3a3030", "secondary": "#8a3a24", "metal": "#8a8f9c",
        "accent": "#e0a23a", "glow": "#ff9a4a", "skin": "#c8906a", "cloak": "#2a2020",
        "bulk": 1.1, "headgear": "goggles", "shoulders": "plate",
    },
    "tidewardens": {
        "primary": "#1e4a5a", "secondary": "#c8c0a8", "metal": "#b9c0ce",
        "accent": "#e0c46a", "glow": "#7ed8ff", "skin": "#d2a37c", "cloak": "#163844",
        "headgear": "tricorn", "shoulders": "plain", "cape": True,
    },
    "starfarers": {
        "primary": "#d8d8e0", "secondary": "#e07a24", "metal": "#8a94a8",
        "accent": "#e0a23a", "glow": "#7ee8ff", "skin": "#c89c74", "cloak": "#2a3448",
        "bulk": 1.08, "headgear": "helm", "shoulders": "plate", "backpack": "tank",
    },
    "night_market": {
        "primary": "#3a2a4a", "secondary": "#1c1626", "metal": "#a88a4a",
        "accent": "#d8b25c", "glow": "#ffd27a", "skin": "#b8906a", "cloak": "#241a30",
        "headgear": "hood", "shoulders": "plain", "cape": True, "backpack": "pack",
    },
}


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------


def load(name):
    return json.loads((DATA / name).read_text())


def write_dmesh(path, parts):
    """Serialise parts to the documented compact binary format."""
    total_v = sum(len(p.verts) for p in parts)
    total_i = sum(len(p.idx) for p in parts)
    minv = [1e9, 1e9, 1e9]
    maxv = [-1e9, -1e9, -1e9]
    for p in parts:
        for v in p.verts:
            for k in range(3):
                minv[k] = min(minv[k], v[k])
                maxv[k] = max(maxv[k], v[k])
    if total_v == 0 or total_i == 0:
        raise ValueError(f"{path.name}: empty model")
    chunks = [HEADER.pack(MAGIC, DMESH_VERSION, len(parts), total_v, total_i,
                          minv[0], minv[1], minv[2], maxv[0], maxv[1], maxv[2], 0)]
    for p in parts:
        if not p.verts or not p.idx:
            raise ValueError(f"{path.name}: part {p.name} is empty")
        if len(p.verts) > 65535:
            raise ValueError(f"{path.name}: part {p.name} exceeds 65535 vertices")
        for i in p.idx:
            if i >= len(p.verts):
                raise ValueError(f"{path.name}: index out of range")
        pmin = [1e9, 1e9, 1e9]
        pmax = [-1e9, -1e9, -1e9]
        for v in p.verts:
            for k in range(3):
                pmin[k] = min(pmin[k], v[k])
                pmax[k] = max(pmax[k], v[k])
        name = p.name.encode()[:23]
        role = p.role.encode()[:15]
        chunks.append(PART_HEADER.pack(name, role, len(p.verts), len(p.idx),
                                       pmin[0], pmin[1], pmin[2],
                                       pmax[0], pmax[1], pmax[2]))
    from model_kit import classify_material
    for p in parts:
        for v in p.verts:
            if len(v) == 13:
                v = tuple(v) + (float(classify_material(v[8:11], v[12])),)
            chunks.append(VERTEX.pack(*v))
    for p in parts:
        for i in p.idx:
            chunks.append(INDEX.pack(i))
    path.write_bytes(b"".join(chunks))
    return total_v, total_i // 3


def main():
    catalogues = load("catalogues.json")
    classes = load("classes.json")["classes"]
    loot = load("loot_tables.json")
    items = load("items.json")
    ship_src = (ROOT / "src" / "Space" / "ShipSystem.cpp").read_text()
    ship_ids = re.findall(r'add\("(ship_[a-z_]+)"', ship_src)

    models = []  # (id, category, [Part])
    overrides = []  # (id, source file)

    def add(mid, category, parts):
        # Authored models in assets/models_src take priority over the built-in
        # builder for the same model id (see tools/model_import.py).
        over_parts, over_src = find_override(mid, OVERRIDES)
        if over_parts:
            models.append((mid, category, over_parts))
            overrides.append((mid, over_src.name))
            return
        models.append((mid, category, parts))

    # Reference sculpted models: the hero (player + default Crusader class)
    # and the opening boar use the smooth-mesh pipeline; every other model
    # keeps its existing builder until it is hand-rebuilt the same way.
    add("player", "player", build_sculpted_hero(PLAYER_SPEC, "player"))
    for row in classes:
        cid = row["id"]
        if cid == "crusader":
            add(f"class:{cid}", "class", build_sculpted_hero(CLASS_SPECS[cid], f"class:{cid}"))
        else:
            add(f"class:{cid}", "class", build_humanoid(CLASS_SPECS[cid], f"class:{cid}"))

    for row in catalogues["enemyArchetypes"]:
        eid = row["id"]
        if eid == "stalker":
            add(f"enemy:{eid}", "enemy", build_beast({
                "primary": "#3a2e4a", "secondary": "#221a2e", "glow": "#ff5ad8",
                "accent": "#c8c8d8", "bulk": 1.0,
            }))
        else:
            add(f"enemy:{eid}", "enemy", build_humanoid(ENEMY_SPECS[eid], f"enemy:{eid}"))

    for row in catalogues["bossPatterns"]:
        bid = row["id"]
        add(f"boss:{bid}", "boss", build_humanoid(BOSS_SPECS[bid], f"boss:{bid}"))

    for row in catalogues["factions"]:
        fid = row["id"]
        add(f"npc:{fid}", "npc", build_humanoid(NPC_SPECS[fid], f"npc:{fid}"))

    for row in loot["weapons"]:
        add(f"weapon:{row['id']}", "weapon", build_weapon(row["id"], row))
    # Reference sculpted held weapon for the Crusader hero (first-person / third-person / preview).
    add("weapon:oathblade", "weapon", build_sculpted_oathblade())

    for row in catalogues["tools"]:
        add(f"tool:{row['id']}", "tool", build_tool(row["id"], int(row.get("family", 0)),
                                                    int(row.get("tier", 1))))

    for row in catalogues["rods"]:
        add(f"rod:{row['id']}", "rod", build_rod(row["id"], row))

    for pid in PROP_IDS:
        add(f"prop:{pid}", "prop", build_prop(pid))

    for row in catalogues["nodes"]:
        add(f"node:{row['id']}", "node", build_node(row))

    for row in items["gems"]:
        add(f"gem:{row['id']}", "gem", build_gem_model(row))

    for row in catalogues["buildings"]:
        add(f"building:{row['id']}", "building", build_building(row))

    for row in catalogues["vehicles"]:
        add(f"vehicle:{row['id']}", "vehicle", build_vehicle(row))

    for sid in ship_ids:
        add(f"ship:{sid}", "ship", build_ship(sid))

    # ---- opening slice: shovel, town buildings, town NPCs, tutorial mobs ----
    opening = load("opening.json")
    add("tool:shovel", "tool", build_shovel())
    for row in opening["buildings"]:
        add(f"building:{row['id']}", "building", build_town_building(str(row["id"])))
    for row in opening["npcs"]:
        nid = str(row["id"])
        add(f"townnpc:{nid}", "townnpc", build_humanoid(TOWN_NPC_SPECS[nid], f"townnpc:{nid}"))
    mob_models = set()
    for row in opening["mobs"]:
        # Stat variants share the sculpt of their base model (for example an
        # alpha boar renders the existing boar mesh scaled up in the runtime).
        mid = str(row.get("model", row["id"]))
        if mid in mob_models:
            continue
        mob_models.add(mid)
        parts = build_sculpted_boar() if mid == "boar" else build_opening_mob(mid)
        add(f"mob:{mid}", "mob", parts)

    def creature_parts(family, variant, size, row):
        color = FAMILY_COLORS.get(family, "#8a8a94")
        return build_creature(family, color, size, variant, str(row["id"]))

    for i, row in enumerate(catalogues["pets"]):
        family = str(row.get("family", "Wolf"))
        add(f"pet:{row['id']}", "pet", creature_parts(family, i % 4, 0.60 + 0.04 * (i % 3), row))

    for i, row in enumerate(catalogues["animals"]):
        family = str(row.get("family", "Deer"))
        small = family in ("Hare", "Moth", "Falcon", "Cat", "Fox")
        big = family in ("Bear", "Ox", "Boar", "Ram")
        size = 0.62 if small else (1.10 if big else 0.86)
        size += 0.05 * (i % 4)
        add(f"animal:{row['id']}", "animal", creature_parts(family, i % 4, size, row))

    for i, row in enumerate(catalogues["quarry"]):
        family = str(row.get("family", "Beast"))
        size = 0.95 + 0.06 * (i % 5)
        add(f"quarry:{row['id']}", "quarry", creature_parts(family, i % 4, size, row))

    # ---- write files ------------------------------------------------------
    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.glob("*.dmesh"):
        old.unlink()
    manifest_models = []
    total_verts = 0
    total_tris = 0
    total_parts = 0
    cats = {}
    for idx, (mid, category, parts) in enumerate(models):
        fname = re.sub(r"[^a-z0-9]+", "_", mid.lower()).strip("_") + ".dmesh"
        verts, tris = write_dmesh(OUT / fname, parts)
        total_verts += verts
        total_tris += tris
        total_parts += len(parts)
        cats[category] = cats.get(category, 0) + 1
        manifest_models.append({
            "id": mid,
            "category": category,
            "file": fname,
            "parts": [{"name": p.name, "role": p.role} for p in parts],
        })
    manifest = {
        "format": "dionite-models-v1",
        "version": DMESH_VERSION,
        "generator": "tools/build_models.py",
        "meshBase": MESH_BASE,
        "modelCount": len(manifest_models),
        "partCount": total_parts,
        "vertexCount": total_verts,
        "triangleCount": total_tris,
        "categories": dict(sorted(cats.items())),
        "models": manifest_models,
    }
    (OUT / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    print(f"MODELS BUILT: {len(manifest_models)} models, {total_parts} parts, "
          f"{total_verts} vertices, {total_tris} triangles -> {OUT.relative_to(ROOT)}")
    for category, count in sorted(cats.items()):
        print(f"  {category:9s} {count}")
    if overrides:
        print(f"IMPORTED OVERRIDES: {len(overrides)} from {OVERRIDES.relative_to(ROOT)}")
        for mid, src in overrides:
            print(f"  {mid} <- {src}")


if __name__ == "__main__":
    main()
