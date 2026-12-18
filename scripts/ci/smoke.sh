#!/usr/bin/env sh
# ============================================================================
# CI stage: packaging smoke test.
#
# Builds the host artifact, checks the manifest, unpacks the tarball and runs
# the packaged verifier — so packaging cannot rot independently of the gate.
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

echo "== package host artifact =="
sh ./scripts/package_host.sh

echo "== manifest =="
python3 - <<'PY'
import json, os, sys
m = json.load(open('dist/manifest.json'))
assert m['name'] == 'dionite-core', m
assert m['translation_units'] > 20, m
assert m['tarball_bytes'] > 0, m
assert len(m['tarball_sha256']) == 64, m
assert 'BLOCKED' in m['apple_ipa'], m
print('OK: manifest for', m['os'], m['arch'], 'rev', m['git_rev'])
PY

echo "== unpack and run the packaged verifier =="
rm -rf build/smoke
mkdir -p build/smoke
tar -xzf dist/dionite-core-*.tar.gz -C build/smoke
[ -x build/smoke/host/bin/dionite_verify ] || { echo "::error::packaged verifier missing"; exit 1; }
[ -f build/smoke/host/lib/libdionite_core.a ] || { echo "::error::packaged core library missing"; exit 1; }
[ -f build/smoke/host/assets/data/manifest.json ] || { echo "::error::packaged content manifest missing"; exit 1; }
[ -f build/smoke/host/assets/models/manifest.json ] || { echo "::error::packaged models manifest missing"; exit 1; }
build/smoke/host/bin/dionite_verify | tail -2

echo "SMOKE OK"
