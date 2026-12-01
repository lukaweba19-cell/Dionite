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
