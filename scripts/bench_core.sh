#!/usr/bin/env sh
# ============================================================================
# Dionite — build and run the headless core benchmark.
#
# Uses the same translation units as the verifier so it measures the real
# simulation, not a synthetic loop. Writes build/bench/core.json when run with
# `--json`, which CI uploads as the benchmark record.
# ============================================================================
set -eu
cd "$(dirname "$0")/.."

CXX=${CXX:-g++}
OUT=build/dionite_bench
mkdir -p build/bench

$CXX -std=c++17 -O2 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -Isrc -Isrc/external \
    tests/core_bench.cpp \
    $(grep -v '^#' scripts/core_sources.txt | tr '\n' ' ') \
    -o "$OUT"

"$OUT" --json=build/bench/core.json
