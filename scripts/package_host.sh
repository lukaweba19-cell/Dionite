#!/usr/bin/env sh
# ============================================================================
# Dionite — package the artifacts this host can actually build.
#
# Produces dist/libdionite_core.a, the headless verifier/benchmark binaries, a
# tarball and a manifest with hashes. The Apple artifact (unsigned .ipa) needs
# macOS + Xcode and is gated by scripts/ci/ios.sh, never faked here.
# ============================================================================
set -eu
cd "$(dirname "$0")/.."

CXX=${CXX:-g++}
OS=$(uname -s | tr '[:upper:]' '[:lower:]')
ARCH=$(uname -m)
REV=$(git rev-parse --short HEAD 2>/dev/null || echo unknown)
DIRTY=$(git diff --quiet 2>/dev/null && echo clean || echo dirty)

rm -rf build/obj dist/host
mkdir -p build/obj dist/host/lib dist/host/bin

count=0
for src in $(grep -v '^#' scripts/core_sources.txt | tr '\n' ' '); do
    obj="build/obj/$(echo "$src" | tr '/' '_' | sed 's/\.cpp$/.o/')"
    $CXX -std=c++17 -O2 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
        -Isrc -Isrc/external -c "$src" -o "$obj"
    count=$((count + 1))
done

ar rcs dist/host/lib/libdionite_core.a build/obj/*.o

$CXX -std=c++17 -O2 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -Isrc -Isrc/external tests/core_verify.cpp \
    dist/host/lib/libdionite_core.a -o dist/host/bin/dionite_verify

$CXX -std=c++17 -O2 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -Isrc -Isrc/external tests/core_bench.cpp \
    dist/host/lib/libdionite_core.a -o dist/host/bin/dionite_bench

# The server bundle only needs its sources; node_modules stays out of the
# artifact (CI installs from package.json on the target).
mkdir -p dist/host/server dist/host/assets
cp -R server/src server/migrations server/bench server/test server/package.json dist/host/server/
cp -R assets/data dist/host/assets/
cp -R assets/models dist/host/assets/

TARBALL="dist/dionite-core-$OS-$ARCH.tar.gz"
tar -czf "$TARBALL" -C dist host

python3 - "$TARBALL" "$OS" "$ARCH" "$REV" "$DIRTY" "$count" <<'PY'
import hashlib, json, os, sys
tarball, os_name, arch, rev, dirty, count = sys.argv[1:7]
h = hashlib.sha256()
with open(tarball, 'rb') as f:
    for chunk in iter(lambda: f.read(1 << 20), b''):
        h.update(chunk)
manifest = {
    'name': 'dionite-core',
    'os': os_name,
    'arch': arch,
    'git_rev': rev,
    'tree': dirty,
    'translation_units': int(count),
    'artifacts': {
        'libdionite_core.a': 'dist/host/lib/libdionite_core.a',
        'dionite_verify': 'dist/host/bin/dionite_verify',
        'dionite_bench': 'dist/host/bin/dionite_bench',
        'server_sources': 'dist/host/server',
        'content': 'dist/host/assets/data',
        'models': 'dist/host/assets/models',
        'tarball': tarball,
    },
    'tarball_sha256': h.hexdigest(),
    'tarball_bytes': os.path.getsize(tarball),
    'apple_ipa': 'BLOCKED: requires macOS + Xcode (scripts/ci/ios.sh)',
}
with open('dist/manifest.json', 'w') as f:
    json.dump(manifest, f, indent=2)
    f.write('\n')
print('OK: %s (%d bytes) + dist/manifest.json' % (tarball, os.path.getsize(tarball)))
PY
