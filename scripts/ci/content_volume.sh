#!/bin/sh
# WS12 content-volume gate. Every locked target is asserted by name against the
# validated content packs; a missing or short catalogue fails the stage.
set -eu
cd "$(dirname "$0")/../.."

python3 - <<'PY'
import glob, json, re, sys

loot = json.load(open('assets/data/loot_tables.json', encoding='utf-8'))
catalogues = json.load(open('assets/data/catalogues.json', encoding='utf-8'))
classes = json.load(open('assets/data/classes.json', encoding='utf-8'))
skills = len(catalogues['skills'])

checks = [
    ('classes', len(classes['classes']), 12),
    ('skills', skills, 300),
    ('fish', len(catalogues['fish']), 320),
    ('boss fish', sum(1 for f in catalogues['fish'] if f.get('boss')), 40),
    ('animals', len(catalogues['animals']), 60),
    ('tameable animals', sum(1 for a in catalogues['animals'] if a.get('tameable')), 24),
    ('pets', len(catalogues['pets']), 44),
    ('structures', len(catalogues['buildings']), 120),
    ('vehicles', len(catalogues['vehicles']), 18),
    ('planet archetypes', len(catalogues['planetArchetypes']), 40),
    ('weapons', len(loot['weapons']), 90),
    ('charms', len(loot['charms']), 40),
    ('special perks', len(loot['perks']), 60),
    ('quarry', len(catalogues['quarry']), 30),
    ('nodes', len(catalogues['nodes']), 30),
    ('tools', len(catalogues['tools']), 20),
]
failed = False
for name, actual, target in checks:
    state = 'OK' if actual >= target else 'SHORT'
    print(f'{name:20s} {actual:4d} / {target:4d}  {state}')
    if actual < target:
        failed = True
if failed:
    sys.exit(1)
print('CONTENT VOLUME OK')
PY
