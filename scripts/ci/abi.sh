#!/usr/bin/env sh
# ============================================================================
# CI stage: C ABI behaviour test.
#
# Compiles the real bridge implementation against the core, then boots, ticks,
# saves, reloads and queries the action/asset/audio/inventory accessors. This
# catches ABI regressions that a compile-only gate cannot see.
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

CXX=${CXX:-g++}
OUT=build/dionite_abi
mkdir -p build

$CXX -std=c++17 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -Isrc -Isrc/external -Iplatforms/ios/Dionite \
    tests/abi_verify.cpp platforms/ios/Dionite/DioniteBridgeImpl.cpp \
    $(cat scripts/core_sources.txt | grep -v '^#' | tr '\n' ' ') \
    -o "$OUT"

"$OUT"
