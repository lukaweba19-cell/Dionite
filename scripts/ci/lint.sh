#!/usr/bin/env sh
# ============================================================================
# CI stage: static lint that does not need a compiler.
#
#  - shell syntax for every script
#  - JavaScript syntax for the server, tests and benchmarks
#  - JSON validity for content and configuration
#  - workflow YAML parses
#  - the plan's "no TODO/stub markers" rule
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

fail=0

echo "== shell syntax =="
for f in scripts/*.sh scripts/ci/*.sh; do
    [ -f "$f" ] || continue
    sh -n "$f" || { echo "::error::$f has a shell syntax error"; fail=1; }
done

echo "== javascript syntax =="
if command -v node >/dev/null 2>&1; then
    for f in $(find server/src server/test server/bench -name '*.js' | sort); do
        node --check "$f" || { echo "::error::$f has a JS syntax error"; fail=1; }
    done
else
    echo "SKIP: node not installed"
fi

echo "== json validity =="
python3 - <<'PY'
import json, pathlib, sys
bad = 0
paths = list(pathlib.Path('assets').rglob('*.json'))
paths += [pathlib.Path('server/package.json'), pathlib.Path('server/web/package.json')]
for p in paths:
    if not p.exists():
        continue
    try:
        json.loads(p.read_text())
    except Exception as e:
        print(f"::error::{p}: {e}")
        bad += 1
sys.exit(1 if bad else 0)
PY
[ $? -eq 0 ] || fail=1

echo "== workflow yaml =="
python3 - <<'PY'
import pathlib, sys, yaml
bad = 0
for p in sorted(pathlib.Path('.github/workflows').glob('*.yml')):
    try:
        doc = yaml.safe_load(p.read_text())
    except Exception as e:
        print(f"::error::{p}: {e}")
        bad += 1
        continue
    if not isinstance(doc, dict) or 'jobs' not in doc:
        print(f"::error::{p}: workflow has no jobs")
        bad += 1
        continue
    print(f"OK: {p.name} jobs: {', '.join(doc['jobs'])}")
sys.exit(1 if bad else 0)
PY
[ $? -eq 0 ] || fail=1

echo "== no TODO/stub markers =="
hits=$(grep -rn --exclude-dir=external "TODO\|FIXME" src platforms tests 2>/dev/null || true)
if [ -n "$hits" ]; then
    echo "::error::planner rule 4 violated (no TODO/FIXME markers)"
    echo "$hits"
    fail=1
fi

if [ "$fail" -ne 0 ]; then
    echo "LINT FAILED"
    exit 1
fi
echo "LINT OK"
