#!/usr/bin/env sh
# ============================================================================
# CI stage: benchmarks (core simulation + API latency).
#
# Thresholds live in tests/core_bench.cpp and server/bench/api_bench.js; both
# scripts exit non-zero on regression. Results are written to build/bench/ for
# artifact upload and the numbers in docs/BENCHMARKS.md.
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

echo "== core benchmark =="
sh ./scripts/bench_core.sh

echo "== API benchmark =="
if ! command -v node >/dev/null 2>&1; then
    echo "SKIP: node not installed, API benchmark not run"
    exit 0
fi
if [ ! -d server/node_modules ]; then
    ( cd server && npm install --no-audit --no-fund --loglevel=error )
fi
( cd server && node bench/api_bench.js )

echo "OK: benchmark results in build/bench/"
