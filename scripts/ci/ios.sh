#!/usr/bin/env sh
# ============================================================================
# CI stage: Apple artifact (unsigned .ipa).
#
# This gate is deliberately explicit: it builds the IPA only where the Apple
# toolchain exists, and otherwise fails with the exact blocker instead of
# pretending a non-Apple host produced it. Unblock by running on macOS with
# Xcode + XcodeGen (the `iOS IPA` workflow runs this on a `macos-15-intel` runner).
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

if [ "$(uname -s)" != "Darwin" ]; then
    echo "BLOCKED: unsigned IPA requires macOS (host is $(uname -s))."
    echo "BLOCKED: missing tool: xcodebuild/Xcode; project generation also needs xcodegen."
    echo "BLOCKED: unblock by running this stage on macOS (workflow 'iOS IPA', runs-on: macos-15-intel)."
    exit 3
fi

command -v xcodebuild >/dev/null 2>&1 || {
    echo "BLOCKED: xcodebuild not found; install Xcode and select it with xcode-select."
    exit 3
}
command -v xcodegen >/dev/null 2>&1 || {
    echo "BLOCKED: xcodegen not found (brew install xcodegen)."
    exit 3
}

sh ./scripts/package_ipa.sh
echo "IOS OK: dist/Dionite.ipa"
