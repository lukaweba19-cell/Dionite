#!/usr/bin/env python3
"""Validate Dionite content packs before they can be loaded by the core.

The manifest is the single list of packs the game treats as authoritative. A
pack must parse, expose its declared arrays, use unique stable string ids, and
cross-reference the other packs correctly. Content that fails here never reaches
a booted runtime.
"""
import json
import pathlib
import sys

ROOT = pathlib.Path("assets/data")
errors = []


def fail(message):
    errors.append(message)


def load(path):
    try:
        return json.loads(path.read_text())
    except Exception as exc:  # noqa: BLE001 - reported as a content error
        fail(f"{path}: {exc}")
        return None


def unique_ids(rows, where):
    seen = set()
    for row in rows:
        if not isinstance(row, dict):
            fail(f"{where}: row is not an object")
            continue
        ident = row.get("id")
        if not isinstance(ident, str) or not ident:
            fail(f"{where}: row has no string id")
            continue
        if ident in seen:
            fail(f"{where}: duplicate id {ident!r}")
        seen.add(ident)
        if "name" in row and (not isinstance(row["name"], str) or not row["name"]):
            fail(f"{where}: {ident!r} has an invalid name")
    return seen


manifest_path = ROOT / "manifest.json"
if not manifest_path.exists():
    fail(f"{manifest_path}: missing content manifest")
    manifest = {}
else:
    manifest = load(manifest_path) or {}

if manifest.get("$schema") != "dionite-content-manifest-v1":
    fail(f"{manifest_path}: unexpected $schema")
if not isinstance(manifest.get("version"), int):
    fail(f"{manifest_path}: version must be an integer")
packs = manifest.get("packs")
if not isinstance(packs, list) or not packs:
    fail(f"{manifest_path}: packs must be a non-empty array")
    packs = []

docs = {}
for pack in packs:
    if not isinstance(pack, dict):
        fail(f"{manifest_path}: pack entry is not an object")
        continue
    file_name = pack.get("file")
    if not isinstance(file_name, str) or not file_name:
        fail(f"{manifest_path}: pack has no file")
        continue
    path = ROOT / file_name
    if not path.exists():
        fail(f"{path}: declared pack is missing")
        continue
    doc = load(path)
    if doc is None:
        continue
    docs[pack.get("id", file_name)] = doc

    if isinstance(pack.get("root"), str):
        rows = doc.get(pack["root"])
        if not isinstance(rows, list) or not rows:
            fail(f"{path}: {pack['root']} must be a non-empty array")
        else:
            unique_ids(rows, f"{path}:{pack['root']}")
    for array_name in pack.get("arrays", []):
        rows = doc.get(array_name)
        if not isinstance(rows, list) or not rows:
            fail(f"{path}: {array_name} must be a non-empty array")
        else:
            unique_ids(rows, f"{path}:{array_name}")

# Cross-pack invariants that must hold before a build is accepted.
classes = docs.get("classes", {}).get("classes", [])
biomes = docs.get("biomes", {}).get("biomes", [])
bosses = docs.get("biomes", {}).get("bosses", [])
class_ids = {row.get("id") for row in classes if isinstance(row, dict)}
biome_ids = {row.get("id") for row in biomes if isinstance(row, dict)}

per_class = docs.get("classes", {}).get("perClassSkillCount")
total = docs.get("classes", {}).get("totalSkills")
if isinstance(per_class, int) and isinstance(total, int) and classes:
    if total != per_class * len(classes):
        fail(f"classes.json: totalSkills {total} != {per_class} x {len(classes)}")

for boss in bosses:
    if isinstance(boss, dict) and boss.get("biome") not in biome_ids:
        fail(f"biomes.json: boss {boss.get('id')!r} references unknown biome {boss.get('biome')!r}")

# Skill behaviours: one authored verb per skill, with the parameters that verb
# consumes. The runtime refuses to boot without a complete, valid table.
skills = docs.get("catalogues", {}).get("skills", [])
behaviours = docs.get("skill_behaviours", {}).get("behaviours", [])
verbs = {
    "projectile", "nova", "beam", "chain", "melee", "dash", "heal", "shield",
    "buff", "dot", "passive",
}
passive_stats = {
    "healthMax", "dmgPct", "critChance", "defenseFlat", "manaMax", "lifesteal",
    "fireRatePct", "allRes",
}
skill_ids = {row.get("id") for row in skills if isinstance(row, dict)}
behaviour_ids = {row.get("id") for row in behaviours if isinstance(row, dict)}
missing_behaviour = sorted(skill_ids - behaviour_ids)
extra_behaviour = sorted(behaviour_ids - skill_ids)
if missing_behaviour:
    fail(f"skill_behaviours.json: {len(missing_behaviour)} skills have no behaviour, "
         f"e.g. {missing_behaviour[:3]}")
if extra_behaviour:
    fail(f"skill_behaviours.json: unknown skill ids {extra_behaviour[:3]}")
for row in behaviours:
    if not isinstance(row, dict):
        continue
    ident = row.get("id")
    verb = row.get("verb")
    if verb not in verbs:
        fail(f"skill_behaviours.json: {ident!r} has unknown verb {verb!r}")
        continue
    if not isinstance(row.get("projectiles"), int) or not 1 <= row["projectiles"] <= 6:
        fail(f"skill_behaviours.json: {ident!r} has invalid projectiles")
    if not isinstance(row.get("speed"), (int, float)) or not 8 <= row["speed"] <= 60:
        fail(f"skill_behaviours.json: {ident!r} has invalid speed")
    if not isinstance(row.get("pierce"), int) or not 0 <= row["pierce"] <= 6:
        fail(f"skill_behaviours.json: {ident!r} has invalid pierce")
    if not isinstance(row.get("spread"), (int, float)) or not 0 <= row["spread"] <= 0.3:
        fail(f"skill_behaviours.json: {ident!r} has invalid spread")
    blast = row.get("blastRadius")
    if not isinstance(blast, (int, float)) or not 1 <= blast <= 12:
        fail(f"skill_behaviours.json: {ident!r} has invalid blastRadius")
    if verb == "heal" and not 0.05 <= row.get("healPct", 0) <= 0.6:
        fail(f"skill_behaviours.json: {ident!r} has invalid healPct")
    if verb == "shield" and not 0.5 <= row.get("shieldSeconds", 0) <= 8:
        fail(f"skill_behaviours.json: {ident!r} has invalid shieldSeconds")
    if verb == "chain" and not 1 <= row.get("chains", 0) <= 6:
        fail(f"skill_behaviours.json: {ident!r} has invalid chains")
    if verb == "dash" and not 2 <= row.get("dashDistance", 0) <= 20:
        fail(f"skill_behaviours.json: {ident!r} has invalid dashDistance")
    if verb == "buff" and (row.get("buffDamagePct", 0) <= 0 or
                           row.get("buffSeconds", 0) < 1):
        fail(f"skill_behaviours.json: {ident!r} has invalid buff parameters")
    if verb == "dot" and (row.get("dotDps", 0) <= 0 or
                          row.get("dotSeconds", 0) < 1):
        fail(f"skill_behaviours.json: {ident!r} has invalid dot parameters")
    if verb == "passive" and (row.get("passiveStat") not in passive_stats or
                              row.get("passiveAmount", 0) == 0):
        fail(f"skill_behaviours.json: {ident!r} has invalid passive parameters")

# Campaign layouts: one authored grammar per (region, stage), all 20 required.
layouts = docs.get("campaign_layouts", {}).get("layouts", [])
styles = {"warren", "halls", "ring", "gauntlet", "vault"}
areas = set()
for row in layouts:
    if not isinstance(row, dict):
        continue
    if row.get("style") not in styles:
        fail(f"campaign_layouts.json: {row.get('id')!r} has unknown style")
    area = (row.get("region"), row.get("stage"))
    if area in areas:
        fail(f"campaign_layouts.json: duplicate area {area}")
    areas.add(area)
    if not 5 <= row.get("rooms", 0) <= 30:
        fail(f"campaign_layouts.json: {row.get('id')!r} has invalid rooms")
    if not 3 <= row.get("minRoom", 0) <= row.get("maxRoom", 0) <= 24:
        fail(f"campaign_layouts.json: {row.get('id')!r} has invalid room sizes")
    if not 1 <= row.get("corridorWidth", 0) <= 3:
        fail(f"campaign_layouts.json: {row.get('id')!r} has invalid corridorWidth")
if len(layouts) != 20:
    fail(f"campaign_layouts.json: expected 20 authored areas, found {len(layouts)}")
for region in range(5):
    for stage in range(4):
        if (region, stage) not in areas:
            fail(f"campaign_layouts.json: missing area {region}/{stage}")
if len({row.get("style") for row in layouts if isinstance(row, dict)}) < 3:
    fail("campaign_layouts.json: fewer than three distinct styles")

# Opening slice: the new-player starting zone, tutorial and first town.
opening = docs.get("opening")
if not isinstance(opening, dict) or opening.get("$schema") != "dionite-opening-v1":
    fail("opening.json: missing pack or wrong $schema")
else:
    zone = opening.get("zone")
    if not isinstance(zone, dict):
        fail("opening.json: zone must be an object")
    else:
        for key in ("id", "name", "townId", "townName"):
            if not isinstance(zone.get(key), str) or not zone[key]:
                fail(f"opening.json: zone.{key} must be a non-empty string")
        for key in ("spawn", "townCentre", "gate"):
            point = zone.get(key)
            if not isinstance(point, dict) or not all(isinstance(point.get(a), (int, float)) for a in ("x", "z")):
                fail(f"opening.json: zone.{key} must carry numeric x and z")
    steps = opening.get("tutorial", [])
    step_ids = {row.get("id") for row in steps if isinstance(row, dict)}
    for required in ("move", "fight", "gather", "dig", "path", "town"):
        if required not in step_ids:
            fail(f"opening.json: tutorial is missing the {required!r} step")
    for row in steps:
        if not isinstance(row, dict) or not row.get("title") or not row.get("objective") or not row.get("hint"):
            fail(f"opening.json: tutorial step {row.get('id')!r} needs title, objective and hint")
    npcs = opening.get("npcs", [])
    for role in ("vendor", "questgiver", "crafter", "mechanic", "lore"):
        if sum(1 for n in npcs if isinstance(n, dict) and n.get("role") == role) < 1:
            fail(f"opening.json: no NPC fills the {role!r} role")
    npc_ids = {n.get("id") for n in npcs if isinstance(n, dict)}
    for n in npcs:
        if not isinstance(n, dict):
            fail("opening.json: NPC row is not an object")
            continue
        for key in ("id", "name", "title", "role", "model"):
            if not isinstance(n.get(key), str) or not n[key]:
                fail(f"opening.json: NPC {n.get('id')!r} needs a non-empty {key}")
        lines = n.get("lines")
        if not isinstance(lines, list) or not lines or not all(isinstance(s, str) and s for s in lines):
            fail(f"opening.json: NPC {n.get('id')!r} needs at least one dialogue line")
        if not all(isinstance(n.get(k), (int, float)) for k in ("x", "z")):
            fail(f"opening.json: NPC {n.get('id')!r} needs numeric x and z")
        role = n.get("role")
        if role == "vendor" and not n.get("potionPrice", 0) > 0:
            fail(f"opening.json: vendor {n.get('id')!r} needs a positive potionPrice")
        if role == "crafter":
            recipe = n.get("recipe")
            if not isinstance(recipe, dict):
                fail(f"opening.json: crafter {n.get('id')!r} needs a recipe")
            else:
                for key in ("woodId", "clayId", "itemName", "itemBase"):
                    if not isinstance(recipe.get(key), str) or not recipe[key]:
                        fail(f"opening.json: crafter recipe needs {key}")
                if not recipe.get("woodCount", 0) >= 1 or not recipe.get("clayCount", 0) >= 1:
                    fail(f"opening.json: crafter recipe needs positive woodCount and clayCount")
            recipes = n.get("recipes")
            if recipes is not None:
                items_pack = docs.get("items", {}) if isinstance(docs.get("items"), dict) else {}
                loot_pack = docs.get("loot", {}) if isinstance(docs.get("loot"), dict) else {}
                catalogue = docs.get("catalogues", {}) if isinstance(docs.get("catalogues"), dict) else {}
                socket_ids = {g.get("id") for g in items_pack.get("gems", []) if isinstance(g, dict)}
                socket_ids |= {r.get("id") for r in items_pack.get("runes", []) if isinstance(r, dict)}
                weapon_ids = {w.get("id") for w in loot_pack.get("weapons", []) if isinstance(w, dict)}
                tool_ids = {t.get("id") for t in catalogue.get("tools", []) if isinstance(t, dict)}
                seen_recipes = set()
                if not isinstance(recipes, list) or not recipes:
                    fail(f"opening.json: crafter {n.get('id')!r} recipes must be a non-empty array")
                    recipes = []
                for rec in recipes:
                    if not isinstance(rec, dict):
                        fail(f"opening.json: crafter recipe row is not an object")
                        continue
                    rid = rec.get("id")
                    if not isinstance(rid, str) or not rid:
                        fail(f"opening.json: crafter recipe needs a string id")
                        continue
                    if rid in seen_recipes:
                        fail(f"opening.json: duplicate crafter recipe id {rid!r}")
                    seen_recipes.add(rid)
                    for key in ("itemName", "itemBase", "kind"):
                        if not isinstance(rec.get(key), str) or not rec[key]:
                            fail(f"opening.json: recipe {rid!r} needs {key}")
                    kind = rec.get("kind")
                    base = rec.get("itemBase", "")
                    if kind not in ("weapon", "armor", "trinket", "gem", "rune", "tool"):
                        fail(f"opening.json: recipe {rid!r} has unknown kind {kind!r}")
                    if kind == "weapon" and base not in weapon_ids:
                        fail(f"opening.json: recipe {rid!r} weapon base {base!r} is not in loot_tables")
                    if kind == "weapon" and not rec.get("damage", 0) > 0:
                        fail(f"opening.json: recipe {rid!r} weapon needs positive damage")
                    if kind == "tool" and base not in tool_ids:
                        fail(f"opening.json: recipe {rid!r} tool base {base!r} is not in catalogues")
                    if kind in ("gem", "rune") and base not in socket_ids:
                        fail(f"opening.json: recipe {rid!r} socketable base {base!r} is not in items")
                    sockets = rec.get("sockets", 0)
                    if not isinstance(sockets, int) or sockets < 0 or sockets > 4:
                        fail(f"opening.json: recipe {rid!r} sockets must be 0..4")
                    cost = rec.get("cost")
                    if (not isinstance(cost, list) or not cost or
                            not all(isinstance(c, dict) and isinstance(c.get("resource"), str)
                                    and c["resource"] and c.get("count", 0) >= 1 for c in cost)):
                        fail(f"opening.json: recipe {rid!r} needs a positive cost array")
                    if rec.get("gold", 0) < 0:
                        fail(f"opening.json: recipe {rid!r} gold cannot be negative")
        if role == "mechanic":
            reinforce = n.get("reinforce")
            repair = n.get("repair")
            if not isinstance(reinforce, dict) or not isinstance(repair, dict):
                fail(f"opening.json: mechanic {n.get('id')!r} needs reinforce and repair services")
            elif not (isinstance(reinforce.get("woodId"), str) and reinforce.get("woodCount", 0) >= 1
                      and reinforce.get("gold", 0) > 0 and reinforce.get("tier", 1) >= 2
                      and repair.get("gold", 0) > 0):
                fail(f"opening.json: mechanic {n.get('id')!r} has invalid service parameters")
    quest = opening.get("quest")
    if not isinstance(quest, dict):
        fail("opening.json: quest must be an object")
    else:
        if quest.get("giver") not in npc_ids:
            fail(f"opening.json: quest giver {quest.get('giver')!r} is not an NPC")
        if not quest.get("title") or not quest.get("acceptText") or not quest.get("doneText"):
            fail("opening.json: quest needs title, acceptText and doneText")
        if not quest.get("kills", 0) >= 1 or not quest.get("digs", 0) >= 1:
            fail("opening.json: quest needs at least one kill and one dig target")
        if not quest.get("rewardGold", 0) > 0 or not quest.get("rewardXp", 0) > 0:
            fail("opening.json: quest needs positive gold and XP rewards")
    mobs = opening.get("mobs", [])
    mob_ids = {m.get("id") for m in mobs if isinstance(m, dict)}
    for m in mobs:
        if not isinstance(m, dict):
            fail("opening.json: mob row is not an object")
            continue
        for key in ("id", "name", "model", "family", "color"):
            if not isinstance(m.get(key), str) or not m[key]:
                fail(f"opening.json: mob {m.get('id')!r} needs a non-empty {key}")
        if not m.get("hp", 0) > 0 or not m.get("dmg", 0) > 0 or not m.get("speed", 0) > 0:
            fail(f"opening.json: mob {m.get('id')!r} needs positive hp, dmg and speed")
    for row in opening.get("spawnMobs", []):
        if not isinstance(row, dict) or row.get("mob") not in mob_ids:
            fail(f"opening.json: spawn {row.get('id') if isinstance(row, dict) else row!r} references an unknown mob")
        elif not all(isinstance(row.get(k), (int, float)) for k in ("x", "z")):
            fail(f"opening.json: spawn {row.get('id')!r} needs numeric x and z")
    for row in opening.get("buildings", []):
        if not isinstance(row, dict) or not row.get("id") or not row.get("name"):
            fail("opening.json: building row needs id and name")
    items_pack = docs.get("items", {}) if isinstance(docs.get("items"), dict) else {}
    socket_ids = {g.get("id") for g in items_pack.get("gems", []) if isinstance(g, dict)}
    socket_ids |= {r.get("id") for r in items_pack.get("runes", []) if isinstance(r, dict)}
    for row in opening.get("props", []):
        socketable = row.get("socketable") if isinstance(row, dict) else None
        if socketable is not None and socketable not in socket_ids:
            fail(f"opening.json: prop {row.get('id')!r} socketable {socketable!r} is not a gem or rune")
    for row in opening.get("digSites", []):
        if not isinstance(row, dict) or not row.get("yield") or row.get("amount", 0) < 1:
            fail("opening.json: dig site needs yield and amount >= 1")
    if len(opening.get("pathMarkers", [])) < 6:
        fail("opening.json: path needs at least six lantern markers")
    if len(opening.get("gatherNodes", [])) < 2:
        fail("opening.json: opening needs at least two gather nodes")
    if len(opening.get("buildings", [])) < 5:
        fail("opening.json: town needs at least five buildings")

summary_path = ROOT / "skills_summary.json"
if summary_path.exists():
    summary = load(summary_path) or {}
    per_class_rows = summary.get("perClass", {})
    if isinstance(per_class_rows, dict):
        unknown = sorted(set(per_class_rows) - class_ids)
        if unknown:
            fail(f"skills_summary.json: unknown class ids {unknown}")

if errors:
    for message in errors:
        print(f"::error::content: {message}")
    sys.exit(1)

print(f"CONTENT OK: {len(packs)} packs, {len(classes)} classes, {len(biomes)} biomes")
if isinstance(opening, dict):
    print(f"OPENING OK: {len(opening.get('tutorial', []))} tutorial steps, "
          f"{len(opening.get('npcs', []))} town NPCs, {len(opening.get('buildings', []))} buildings")
