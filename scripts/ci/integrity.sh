#!/bin/sh
# WS12 integrity gate: every compiled runtime root must reach every header, and
# no TODO/FIXME/stub marker is allowed in shipped source.
set -eu
cd "$(dirname "$0")/../.."

python3 - <<'PY'
import os, re, sys
roots = [line.strip() for line in open('scripts/core_sources.txt', encoding='utf-8')
         if line.strip() and not line.startswith('#')]
seen = set()
stack = list(roots)
while stack:
    path = stack.pop()
    if not os.path.exists(path):
        print('integrity: missing translation unit ' + path)
        sys.exit(1)
    text = open(path, encoding='utf-8', errors='ignore').read()
    for match in re.finditer(r'#include\s+"([^"]+)"', text):
        inc = match.group(1)
        candidate = os.path.normpath(os.path.join(os.path.dirname(path), inc))
        if not os.path.exists(candidate):
            candidate = os.path.normpath(os.path.join('src', inc))
        if os.path.exists(candidate) and candidate not in seen:
            seen.add(candidate)
            stack.append(candidate)
headers = set()
for root, _, files in os.walk('src'):
    for name in files:
        if name.endswith('.h'):
            headers.add(os.path.join(root, name))
orphans = sorted(headers - seen)
if orphans:
    print('integrity: orphaned headers:')
    for path in orphans:
        print('  ' + path)
    sys.exit(1)
print('integrity: %d headers reachable from %d roots' % (len(headers), len(roots)))
PY

if grep -rn --exclude-dir=external -E 'TODO|FIXME|not implemented|Will be expanded' \
    src platforms tests 2>/dev/null; then
    echo "integrity: shipped source contains a stub marker" >&2
    exit 1
fi
echo "INTEGRITY OK"
