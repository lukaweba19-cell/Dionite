#!/bin/sh
# WS12 docs-counts gate. The implementation plan and CI report must state the
# same locked volumes that the runtime content gate validates.
set -eu
cd "$(dirname "$0")/../.."

python3 - <<'PY'
import sys

plan = open('docs/IMPLEMENTATION-PLAN.md', encoding='utf-8').read()
ci = open('docs/CI.md', encoding='utf-8').read()
content = open('docs/CONTENT-PACK-VALIDATION.md', encoding='utf-8').read()

plan_rows = [
    '| Biomes | 9 | 9 |',
    '| Classes × skills | 12 × 25 = 300 | 12 × 25 = 300 |',
    '| Fish (+ boss fish) | 320 (+40) | 320 (+40) |',
    '| Animals (tameable) | 60 (24) | 60 (24) |',
    '| Build pieces × materials | 120 × 5 | 120 × 5 |',
    '| Vehicles | 18 | 18 |',
    '| Planet archetypes | 40 | 40 |',
    '| Weapon bases / charms / special perks | 90 / 40 / 60 | 90 / 40 / 60 |',
]
content_rows = [
    '| Skills | `catalogues.json` / `skills` | 300 |',
    '| Animals (tameable) | `catalogues.json` / `animals` | 60 (24) |',
    '| Planet archetypes | `catalogues.json` / `planetArchetypes` | 40 |',
    '| Paragon boards / glyphs | `catalogues.json` / `paragonBoards`, `paragonGlyphs` | 1 / 7 |',
]
ci_rows = [
    '| `integrity` |',
    '| `content-volume` |',
    '| `docs-counts` |',
]

failed = False
for name, text, rows in [
    ('IMPLEMENTATION-PLAN.md', plan, plan_rows),
    ('CONTENT-PACK-VALIDATION.md', content, content_rows),
    ('CI.md', ci, ci_rows),
]:
    for row in rows:
        if row not in text:
            print(f'  FAIL {name} is missing: {row}')
            failed = True
        else:
            print(f'  ok   {name}: {row}')

if failed:
    sys.exit(1)
print('DOCS COUNTS OK')
PY
