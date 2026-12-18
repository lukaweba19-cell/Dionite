#!/usr/bin/env sh
# ============================================================================
# CI stage: 3D model asset coverage.
#
# Regenerates the committed models into a scratch directory and asserts the
# pipeline is deterministic (the committed files match a fresh run), then runs
# the coverage check that enumerates every content entry and verifies its
# model exists, loads and carries the expected rig parts.
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

echo "== model pipeline determinism =="
python3 - <<'PY'
import pathlib, subprocess, sys, tempfile
root = pathlib.Path('.').resolve()
before = {p.name: p.read_bytes() for p in (root / 'assets/models').glob('*') if p.is_file()}
subprocess.run([sys.executable, 'tools/build_models.py'], check=True,
               stdout=subprocess.DEVNULL)
after = {p.name: p.read_bytes() for p in (root / 'assets/models').glob('*') if p.is_file()}
if set(before) != set(after):
    added = sorted(set(after) - set(before))
    removed = sorted(set(before) - set(after))
    print(f"::error::model pipeline file set is not deterministic: +{added[:5]} -{removed[:5]}")
    sys.exit(1)
changed = [name for name in before if before[name] != after[name]]
if changed:
    print(f"::error::committed models differ from a fresh pipeline run: {sorted(changed)[:8]}")
    sys.exit(1)
print(f"OK: {len(after)} committed model files match a fresh pipeline run")
PY

echo "== model coverage check =="
python3 scripts/check_models.py

echo "== model pipeline self-test (smooth mesh, importer, reference sculpts) =="
python3 scripts/ci/model_pipeline.py

echo "MODELS OK"
