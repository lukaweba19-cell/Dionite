#!/usr/bin/env sh
# ============================================================================
# Dionite — build a .ipa with no certificates or provisioning.
#
# Generates the Xcode project with XcodeGen (unless SKIP_GENERATE=1, used when
# CI has already generated and validated it), builds for device, checks the app
# bundle contents, ad-hoc signs the app (codesign --sign -) so the executable
# and resources carry a real signature, and packages it into dist/Dionite.ipa
# with a clean Payload/ folder.
# ============================================================================
set -eu
cd "$(dirname "$0")/.."

mkdir -p build dist
LOG=build/xcodebuild.log
XGEN_LOG=build/xcodegen.log

if [ "${SKIP_GENERATE:-0}" != "1" ]; then
    if ! xcodegen generate > "$XGEN_LOG" 2>&1; then
        echo "xcodegen failed; output:"
        cat "$XGEN_LOG"
        exit 1
    fi
fi

echo "Building Dionite (Release, iphoneos)..."
if ! xcodebuild \
        -project Dionite.xcodeproj \
        -scheme Dionite \
        -configuration Release \
        -sdk iphoneos \
        -destination 'generic/platform=iOS' \
        -derivedDataPath build \
        CODE_SIGNING_ALLOWED=NO \
        CODE_SIGNING_REQUIRED=NO \
        CODE_SIGN_IDENTITY="" \
        DEVELOPMENT_TEAM="" \
        > "$LOG" 2>&1; then
    echo "xcodebuild failed; last 120 log lines:"
    tail -n 120 "$LOG"
    exit 1
fi

APP="build/Build/Products/Release-iphoneos/Dionite.app"
if [ ! -d "$APP" ]; then
    echo "xcodebuild succeeded but $APP is missing; last log lines:"
    tail -n 80 "$LOG"
    exit 1
fi

# The runtime boots from <bundle>/assets/data; fail the build if the resource
# phase did not copy the validated packs as a directory into the app bundle.
if [ ! -f "$APP/assets/data/manifest.json" ]; then
    echo "error: $APP/assets/data/manifest.json is missing after the build"
    echo "bundle top level:"
    ls -la "$APP" || true
    exit 1
fi
if [ ! -f "$APP/Dionite" ] && [ ! -x "$APP/Dionite" ]; then
    echo "error: $APP/Dionite executable is missing after the build"
    exit 1
fi

# Every install must carry the compiled app icon and advertise it in Info.plist.
if [ ! -f "$APP/Assets.car" ]; then
    echo "error: $APP/Assets.car is missing after the build (app icon not compiled)"
    exit 1
fi
ICON_NAME=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIconName" "$APP/Info.plist" 2>/dev/null || true)
if [ "$ICON_NAME" != "AppIcon" ]; then
    echo "error: $APP/Info.plist CFBundleIconName is '$ICON_NAME' (expected AppIcon)"
    exit 1
fi

# Saves and logs live in Documents/; without both keys the Files app does not
# list the app's Documents folder under On My iPhone.
FILE_SHARING=$(/usr/libexec/PlistBuddy -c "Print :UIFileSharingEnabled" "$APP/Info.plist" 2>/dev/null || true)
OPEN_IN_PLACE=$(/usr/libexec/PlistBuddy -c "Print :LSSupportsOpeningDocumentsInPlace" "$APP/Info.plist" 2>/dev/null || true)
if [ "$FILE_SHARING" != "true" ] || [ "$OPEN_IN_PLACE" != "true" ]; then
    echo "error: Info.plist must set UIFileSharingEnabled and LSSupportsOpeningDocumentsInPlace to true"
    exit 1
fi

# Ad-hoc sign the bundle. This needs no certificate, team or provisioning
# profile and gives the executable an LC_CODE_SIGNATURE plus a sealed
# _CodeSignature/CodeResources, so installers do not reject it as unsigned.
echo "Ad-hoc signing Dionite.app..."
xattr -cr "$APP"
codesign --force --sign - --timestamp=none "$APP"
codesign --verify --strict --verbose=2 "$APP"

rm -rf dist/Payload dist/symbols
mkdir -p dist/Payload dist/symbols
cp -R "$APP" dist/Payload/
if [ -d "$APP.dSYM" ]; then
    cp -R "$APP.dSYM" dist/symbols/
fi

(
    cd dist
    rm -f Dionite.ipa
    # -X and COPYFILE_DISABLE keep macOS metadata out of the archive.
    COPYFILE_DISABLE=1 zip -qryX Dionite.ipa Payload
)

# A clean IPA has one top-level Payload/ folder and no AppleDouble metadata.
if unzip -Z1 dist/Dionite.ipa | grep -Eq '(^|/)(__MACOSX|\._)'; then
    echo "error: IPA contains macOS metadata entries"
    exit 1
fi
if unzip -Z1 dist/Dionite.ipa | grep -qv '^Payload/'; then
    echo "error: IPA has entries outside Payload/"
    exit 1
fi

echo "OK: $(du -h dist/Dionite.ipa | cut -f1) -> dist/Dionite.ipa"
