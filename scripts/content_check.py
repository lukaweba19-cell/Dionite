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
