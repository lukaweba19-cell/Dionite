#!/usr/bin/env sh
# ============================================================================
# CI stage: content manifest and pack validation.
#
# Run before the core stage so malformed content fails with a content error
# instead of a runtime boot failure.
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

python3 - <<'PY'
import json, pathlib, sys
manifest = pathlib.Path('assets/data/manifest.json')
if not manifest.exists():
    print('::error::assets/data/manifest.json is missing')
    sys.exit(1)
doc = json.loads(manifest.read_text())
print(f"OK: content manifest v{doc.get('version')} with {len(doc.get('packs', []))} packs")
PY

python3 scripts/content_check.py

echo "== ContentDb behaviour =="
CXX=${CXX:-g++}
mkdir -p build
$CXX -std=c++17 -O1 -g -Wall -Wextra -Werror \
    -Isrc -Isrc/external tests/content_verify.cpp src/Core/Content/ContentDb.cpp \
    src/Combat/Weapons/WeaponBase.cpp \
    src/Combat/Charms/CharmLibrary.cpp \
    src/Loot/Items/ItemMods.cpp \
    -o build/dionite_content_verify
build/dionite_content_verify

echo "CONTENT OK"
