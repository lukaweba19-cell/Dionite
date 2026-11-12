#!/usr/bin/env sh
# ============================================================================
# CI stage: AddressSanitizer + UndefinedBehaviorSanitizer.
#
# Rebuilds the verifier and the ABI harness with sanitizers and runs both. The
# plan's Definition of Done requires ASan/valgrind clean; this is the ASan half
# on Linux (valgrind remains a separate optional tool).
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

CXX=${CXX:-g++}
mkdir -p build
FLAGS="-std=c++17 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
       -fsanitize=address,undefined -fno-omit-frame-pointer"
SOURCES=$(cat scripts/core_sources.txt | grep -v '^#' | tr '\n' ' ')

echo "== verifier under ASan/UBSan =="
$CXX $FLAGS -Isrc -Isrc/external tests/core_verify.cpp $SOURCES -o build/dionite_verify_san
ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
    build/dionite_verify_san

echo "== ABI harness under ASan/UBSan =="
$CXX $FLAGS -Isrc -Isrc/external -Iplatforms/ios/Dionite \
    tests/abi_verify.cpp platforms/ios/Dionite/DioniteBridgeImpl.cpp $SOURCES \
    -o build/dionite_abi_san
ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
    build/dionite_abi_san

echo "SANITIZE OK"
