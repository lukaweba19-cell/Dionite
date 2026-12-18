#!/usr/bin/env sh
# ============================================================================
# Dionite — host-side opening slice end-to-end check.
#
# Compiles the opening verification harness against the portable game core and
# plays the whole new-player path with real inputs: movement, weapon fire,
# gathering, shovel digging, path walk, town entry, every NPC service and a
# save/reload round-trip.
# ============================================================================
set -eu
cd "$(dirname "$0")/.."

CXX=${CXX:-g++}
OUT=build/dionite_opening
mkdir -p build

$CXX -std=c++17 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -Isrc -Isrc/external \
    tests/opening_verify.cpp \
    $(cat scripts/core_sources.txt | grep -v '^#' | tr '\n' ' ') \
    -o "$OUT"

"$OUT"
