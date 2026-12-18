#!/usr/bin/env sh
# ============================================================================
# CI stage: C++ compile gate + headless campaign verifier.
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

CXX=${CXX:-g++}
files="$(find src -name '*.cpp' | sort) platforms/ios/Dionite/DioniteBridgeImpl.cpp"

echo "== compile gate (warnings are errors) =="
$CXX -std=c++17 -Wall -Wextra -Wno-missing-field-initializers -Werror \
    -Isrc -Isrc/external -Iplatforms/ios/Dionite -fsyntax-only $files
echo "OK: $(echo "$files" | wc -w) translation units compile clean"

echo "== campaign verifier =="
sh ./scripts/test_core.sh

echo "== opening slice verifier =="
sh ./scripts/opening_check.sh
