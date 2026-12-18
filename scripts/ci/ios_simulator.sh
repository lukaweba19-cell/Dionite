#!/usr/bin/env sh
# ============================================================================
# Dionite — iOS Simulator end-to-end test (small + large iPhone).
#
# Creates two fresh simulator devices, runs the DioniteUITests flow on each
# (account gate -> PLAY OFFLINE -> class selection -> scroll to the last hero
# -> select class -> gameplay HUD -> background save), then copies the app
# container's Documents (logs + save), the UI test screenshots, the installed
# app's Info.plist keys and any simulator crash reports into
# build/ios-simulator/evidence for the workflow to publish.
# ============================================================================
set -eu
cd "$(dirname "$0")/../.."

OUT=build/ios-simulator
EVIDENCE=$OUT/evidence
DERIVED=$OUT/DerivedData
RESULT_FAIL=0

rm -rf "$OUT"
mkdir -p "$EVIDENCE" "$DERIVED"
touch "$OUT/start-marker"

echo "== simulator environment =="
xcodebuild -version > "$EVIDENCE/xcode-version.txt" 2>&1 || true
xcrun simctl list runtimes | tee "$EVIDENCE/simctl-runtimes.txt"
xcrun simctl list devicetypes > "$EVIDENCE/simctl-devicetypes.txt"
uname -a > "$EVIDENCE/host.txt" 2>&1 || true

xcodebuild -showsdks > "$OUT/sdks.txt" 2>&1 || true
SDK_VERSION=$(sed -n 's/.*iphonesimulator\([0-9][0-9.]*\).*/\1/p' "$OUT/sdks.txt" | head -1)
echo "simulator SDK: $SDK_VERSION" | tee "$EVIDENCE/sdk-version.txt"

RUNTIME=$(xcrun simctl list runtimes -j | SDK_VERSION="$SDK_VERSION" python3 -c '
import json, os, sys
data = json.load(sys.stdin).get("runtimes", [])
ios = [r for r in data if r.get("isAvailable") and r.get("platform") == "iOS"]
if not ios:
    sys.exit("no available iOS simulator runtime")
def version(r):
    parts = []
    for token in r.get("name", "").replace(".", " ").split():
        if token.isdigit():
            parts.append(int(token))
    return tuple(parts)
sdk = tuple(int(x) for x in os.environ.get("SDK_VERSION", "").split(".") if x.isdigit())
compatible = sorted((r for r in ios if sdk and version(r) <= sdk), key=version)
if compatible:
    print(compatible[-1]["identifier"])
else:
    # Xcode cannot run a newer runtime than its simulator SDK; fall back to the
    # oldest installed runtime rather than the newest.
    print(sorted(ios, key=version)[0]["identifier"])
')
echo "runtime: $RUNTIME" | tee "$EVIDENCE/runtime.txt"

xcrun simctl list devicetypes -j | RUNTIME_ID="$RUNTIME" python3 -c '
import json, os, sys, re
types = json.load(sys.stdin).get("devicetypes", [])
runtime = os.environ.get("RUNTIME_ID", "")
match = re.search(r"iOS-(\d+)", runtime)
runtime_major = int(match.group(1)) if match else 18
max_gen = 17 if runtime_major >= 26 else 16
small = None
for t in types:
    name = t.get("name", "")
    if "iPhone SE" in name:
        small = (t["identifier"], name)
        if "3rd" in name:
            break
large = None
best = -1
for t in types:
    name = t.get("name", "")
    if "iPhone" not in name:
        continue
    if "Pro Max" in name or "Plus" in name:
        nums = [int(x) for x in re.findall(r"\d+", name)]
        gen = nums[0] if nums else 0
        if gen > max_gen:
            continue
        score = gen * 10 + (1 if "Pro Max" in name else 0) + (1 if "Plus" in name else 0)
        if score > best:
            best = score
            large = (t["identifier"], name)
if small is None:
    sys.exit("no iPhone SE device type available")
if large is None:
    sys.exit("no large iPhone device type available")
print(small[0])
print(small[1])
print(large[0])
print(large[1])
' > "$OUT/devices.txt"

SMALL_TYPE=$(sed -n '1p' "$OUT/devices.txt")
SMALL_LABEL=$(sed -n '2p' "$OUT/devices.txt")
LARGE_TYPE=$(sed -n '3p' "$OUT/devices.txt")
LARGE_LABEL=$(sed -n '4p' "$OUT/devices.txt")

SMALL_UDID=$(xcrun simctl create "Dionite Small" "$SMALL_TYPE" "$RUNTIME")
LARGE_UDID=$(xcrun simctl create "Dionite Large" "$LARGE_TYPE" "$RUNTIME")
printf 'udid=%s\ntype=%s\nlabel=%s\n' "$SMALL_UDID" "$SMALL_TYPE" "$SMALL_LABEL" > "$EVIDENCE/small-device.txt"
printf 'udid=%s\ntype=%s\nlabel=%s\n' "$LARGE_UDID" "$LARGE_TYPE" "$LARGE_LABEL" > "$EVIDENCE/large-device.txt"
cat "$EVIDENCE/small-device.txt" "$EVIDENCE/large-device.txt"

publish_evidence() {
    if [ -z "${GITHUB_TOKEN:-}" ]; then
        return 0
    fi
    repo="$OUT/publish"
    rm -rf "$repo"
    mkdir -p "$repo"
    cp -R "$EVIDENCE/." "$repo/"
    (
        cd "$repo"
        git init -q
        git config user.name "github-actions[bot]"
        git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
        git add -A
        git commit -q -m "iOS simulator evidence checkpoint" || true
        git push -q --force "https://x-access-token:${GITHUB_TOKEN}@github.com/${GITHUB_REPOSITORY}.git" HEAD:refs/heads/ci-evidence
    ) || echo "evidence publish failed"
    rm -rf "$repo"
}

phase() {
    date -u +"%H:%M:%S %s" | tr '\n' ' ' >> "$EVIDENCE/phase.txt"
    echo "$*" >> "$EVIDENCE/phase.txt"
    echo "== $* =="
}

run_limited() {
    limit=$1
    shift
    "$@" &
    child=$!
    (
        sleep "$limit"
        kill -TERM "$child" 2>/dev/null || true
        sleep 10
        kill -KILL "$child" 2>/dev/null || true
    ) >/dev/null 2>&1 &
    watcher=$!
    wait "$child"
    status=$?
    kill "$watcher" 2>/dev/null || true
    wait "$watcher" 2>/dev/null || true
    return "$status"
}

phase "generating project"
publish_evidence
xcodegen generate > "$EVIDENCE/xcodegen.log" 2>&1 || {
    phase "xcodegen failed"
    publish_evidence
    exit 1
}
phase "xcodegen done"
publish_evidence

boot_device() {
    boot_profile=$1
    boot_udid=$2
    boot_dir="$EVIDENCE/$boot_profile"
    xcrun simctl shutdown "$boot_udid" >/dev/null 2>&1 || true
    xcrun simctl erase "$boot_udid" > "$boot_dir/erase.log" 2>&1 || true
    xcrun simctl boot "$boot_udid" > "$boot_dir/boot.log" 2>&1 || true
    phase "$boot_profile: waiting for boot"
    publish_evidence
    # Do not block on `simctl bootstatus`: on some macOS runners it never
    # reports ready for SpringBoard even though the device boots. Poll the
    # device state and let xcodebuild connect as soon as it says Booted.
    booted=0
    waited=0
    while [ "$waited" -lt 180 ]; do
        xcrun simctl list devices -j > "$boot_dir/bootpoll.log" 2>&1 || true
        if python3 -c '
import json, sys
d = json.load(open(sys.argv[1]))
for devs in d.get("devices", {}).values():
    for dev in devs:
        if dev.get("udid") == sys.argv[2] and dev.get("state") == "Booted":
            sys.exit(0)
sys.exit(1)
' "$boot_dir/bootpoll.log" "$boot_udid" 2>/dev/null; then
            booted=1
            break
        fi
        sleep 5
        waited=$((waited + 5))
        if [ $((waited % 30)) -eq 0 ]; then
            publish_evidence
        fi
    done
    echo "booted=$booted after ${waited}s" >> "$boot_dir/status.txt"
    phase "$boot_profile: boot poll finished (booted=$booted, ${waited}s)"
    publish_evidence
    # Warm the accessibility daemon with Settings so the first UI test
    # connection does not race the fresh simulator boot.
    if [ "$booted" -eq 1 ]; then
        sleep 5
        xcrun simctl launch "$boot_udid" com.apple.Preferences >/dev/null 2>&1 || true
        sleep 3
        xcrun simctl terminate "$boot_udid" com.apple.Preferences >/dev/null 2>&1 || true
        sleep 2
    fi
}

run_profile() {
    profile=$1
    udid=$2
    dir="$EVIDENCE/$profile"
    mkdir -p "$dir/screenshots" "$dir/crash-reports"
    echo "== $profile ($udid) =="

    boot_device "$profile" "$udid"

    attempt=1
    max_attempts=3
    status=0
    elapsed=0
    while [ "$attempt" -le "$max_attempts" ]; do
        set +e
        phase "$profile: xcodebuild test starting (attempt $attempt/$max_attempts)"
        publish_evidence
        rm -rf "$OUT/$profile.xcresult"
        xcodebuild test \
            -project Dionite.xcodeproj \
            -scheme Dionite \
            -configuration Debug \
            -destination "platform=iOS Simulator,id=$udid" \
            -derivedDataPath "$DERIVED" \
            -resultBundlePath "$OUT/$profile.xcresult" \
            -parallel-testing-enabled NO \
            -test-timeouts-enabled YES \
            -default-test-execution-time-allowance 180 \
            -maximum-test-execution-time-allowance 300 \
            ONLY_ACTIVE_ARCH=YES \
            GCC_OPTIMIZATION_LEVEL=0 \
            SWIFT_OPTIMIZATION_LEVEL=-Onone \
            SWIFT_COMPILATION_MODE=singlefile \
            CODE_SIGNING_ALLOWED=YES \
            CODE_SIGNING_REQUIRED=NO \
            CODE_SIGN_IDENTITY="-" \
            > "$dir/xcodebuild-test.log" 2>&1 &
        xcode_pid=$!
        elapsed=0
        while kill -0 "$xcode_pid" 2>/dev/null; do
            if [ "$elapsed" -ge 1500 ]; then
                echo "watchdog: xcodebuild test exceeded 1500s" >> "$dir/xcodebuild-test.log"
                kill -TERM "$xcode_pid" 2>/dev/null || true
                sleep 10
                kill -KILL "$xcode_pid" 2>/dev/null || true
                break
            fi
            sleep 30
            elapsed=$((elapsed + 30))
            publish_evidence
        done
        wait "$xcode_pid"
        status=$?
        set -e
        echo "xcodebuild attempt=$attempt exit=$status elapsed=${elapsed}s" >> "$dir/status.txt"
        phase "$profile: xcodebuild exit=$status after ${elapsed}s (attempt $attempt)"
        publish_evidence
        if [ "$status" -eq 0 ]; then
            break
        fi
        if [ "$attempt" -lt "$max_attempts" ] && \
           grep -qE 'Failed to initialize for UI testing|Failed to get launch progress|Timed out waiting for AX loaded notification|Failed to set device orientation|Timed out waiting for confirmation of orientation change' "$dir/xcodebuild-test.log"; then
            attempt=$((attempt + 1))
            phase "$profile: simulator infrastructure timeout; rebooting for attempt $attempt"
            boot_device "$profile" "$udid"
            continue
        fi
        break
    done
    if [ "$status" -ne 0 ]; then
        RESULT_FAIL=1
    fi

    app_data=$(xcrun simctl get_app_container "$udid" com.dionite.shatteredwilds data 2>/dev/null || true)
    echo "app_data=$app_data" >> "$dir/status.txt"
    if [ -n "$app_data" ] && [ -d "$app_data/Documents" ]; then
        ( cd "$app_data/Documents" && find . -maxdepth 3 -type f | sort ) > "$dir/documents-files.txt"
        for rel in Logs/dionite.log Logs/dionite.previous.log Logs/crash.log dionite_save_slot_0.json; do
            if [ -f "$app_data/Documents/$rel" ]; then
                cp "$app_data/Documents/$rel" "$dir/$(basename "$rel")"
            fi
        done
    fi

    app_bundle=$(xcrun simctl get_app_container "$udid" com.dionite.shatteredwilds app 2>/dev/null || true)
    if [ -n "$app_bundle" ] && [ -f "$app_bundle/Info.plist" ]; then
        {
            echo "UIFileSharingEnabled=$(/usr/libexec/PlistBuddy -c 'Print :UIFileSharingEnabled' "$app_bundle/Info.plist" 2>&1 || true)"
            echo "LSSupportsOpeningDocumentsInPlace=$(/usr/libexec/PlistBuddy -c 'Print :LSSupportsOpeningDocumentsInPlace' "$app_bundle/Info.plist" 2>&1 || true)"
            echo "CFBundleVersion=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$app_bundle/Info.plist" 2>&1 || true)"
        } > "$dir/app-Info-keys.txt"
    fi

    sim_data=$HOME/Library/Developer/CoreSimulator/Devices/$udid/data
    if [ -d "$sim_data/Containers/Data/Application" ]; then
        find "$sim_data/Containers/Data/Application" -type f \
            \( -name '01-auth.png' -o -name '02-class-top.png' \
               -o -name '02b-class-mid.png' -o -name '03-class-bottom.png' \
               -o -name '04-gameplay.png' \) \
            > "$OUT/$profile-pngs.txt" 2>/dev/null || true
        while IFS= read -r png; do
            if [ -n "$png" ]; then
                cp "$png" "$dir/screenshots/$(basename "$png")" 2>/dev/null || true
            fi
        done < "$OUT/$profile-pngs.txt"
    fi

    # Model previews (large phone only): relaunch the already built app with
    # DIONITE_PREVIEW set, wait for its log marker, then capture the running
    # game.  "hero" and "boar" are static close-ups; hero_walk / hero_attack /
    # hero_cast / boar_walk / boar_bite step the real simulation (movement,
    # fire, ability, enemy AI) and hold a mid-motion frame for inspection.
    if [ "$profile" = "large" ] && [ "$status" -eq 0 ]; then
        for pv in hero boar hero_walk hero_attack hero_cast boar_walk boar_bite; do
            case "$pv" in
                hero) shot="05-hero-closeup.png" ;;
                boar) shot="06-boar-closeup.png" ;;
                hero_walk) shot="07-hero-walk.png" ;;
                hero_attack) shot="08-hero-attack.png" ;;
                hero_cast) shot="09-hero-cast.png" ;;
                boar_walk) shot="10-boar-walk.png" ;;
                boar_bite) shot="11-boar-bite.png" ;;
            esac
            xcrun simctl terminate "$udid" com.dionite.shatteredwilds >/dev/null 2>&1 || true
            sleep 1
            : > "$dir/preview-$pv-launch.txt"
            env SIMCTL_CHILD_DIONITE_PREVIEW="$pv" xcrun simctl launch "$udid" com.dionite.shatteredwilds \
                >> "$dir/preview-$pv-launch.txt" 2>&1 || true
            waited=0
            while [ "$waited" -lt 150 ]; do
                if [ -n "$app_data" ] && grep -q "Model preview active: $pv mode=" "$app_data/Documents/Logs/dionite.log" 2>/dev/null; then
                    break
                fi
                sleep 2
                waited=$((waited + 2))
            done
            sleep 8
            xcrun simctl io "$udid" screenshot "$dir/screenshots/$shot" > "$dir/preview-$pv-shot.txt" 2>&1 || true
            if [ -n "$app_data" ] && [ -f "$app_data/Documents/Logs/dionite.log" ]; then
                cp "$app_data/Documents/Logs/dionite.log" "$dir/preview-$pv-dionite.log" 2>/dev/null || true
            fi
            if [ -f "$app_data/Documents/Logs/crash.log" ] && grep -q "CRASH" "$app_data/Documents/Logs/crash.log" 2>/dev/null; then
                cp "$app_data/Documents/Logs/crash.log" "$dir/preview-$pv-crash.log" 2>/dev/null || true
            fi
            phase "$profile: model preview $pv captured after ${waited}s"
            publish_evidence
            xcrun simctl terminate "$udid" com.dionite.shatteredwilds >/dev/null 2>&1 || true
            sleep 1
        done
    fi

    # Crash reports are written asynchronously by ReportCrash; give it a moment
    # and check both the user and system DiagnosticReports directories.
    sleep 5
    : > "$dir/crash-report-roots.txt"
    : > "$dir/crash-report-files.txt"
    for root in "/Library/Logs/DiagnosticReports" "$HOME/Library/Logs/DiagnosticReports" \
                "$sim_data/Library/Logs/CrashReporter" "$HOME/Library/Logs/CoreSimulator/$udid"; do
        if [ -d "$root" ]; then
            echo "$root exists" >> "$dir/crash-report-roots.txt"
            find "$root" -type f -newer "$OUT/start-marker" 2>/dev/null >> "$dir/crash-report-files.txt" || true
        else
            echo "$root missing" >> "$dir/crash-report-roots.txt"
        fi
    done
    while IFS= read -r report; do
        if [ -n "$report" ] && [ -f "$report" ]; then
            case "$(basename "$report")" in
                *.ips|*.crash|*.diag)
                    if grep -q -i 'dionite\|shatteredwilds' "$report" 2>/dev/null; then
                        cp "$report" "$dir/crash-reports/$(basename "$report")" 2>/dev/null || true
                    fi ;;
            esac
        fi
    done < "$dir/crash-report-files.txt"
    # Xcode also stores diagnostics alongside the xcresult bundle.
    if [ -d "$OUT/$profile.xcresult" ]; then
        find "$OUT/$profile.xcresult" -type f \( -iname '*.ips' -o -iname '*.crash' \) \
            -exec cp {} "$dir/crash-reports/" \; 2>/dev/null || true
        xcrun xcresulttool export diagnostics --path "$OUT/$profile.xcresult" \
            --output-path "$OUT/$profile-diagnostics" > "$dir/xcresult-diagnostics.log" 2>&1 || true
        if [ -d "$OUT/$profile-diagnostics" ]; then
            find "$OUT/$profile-diagnostics" -type f -size -4M \
                \( -iname '*crash*' -o -iname '*.ips' -o -iname '*Dionite*' -o -iname '*.txt' \) \
                -exec cp {} "$dir/crash-reports/" \; 2>/dev/null || true
        fi
    fi
    xcrun simctl spawn "$udid" log show --last 5m --style compact \
        --predicate 'process == "Dionite"' > "$dir/simulator-log.txt" 2>&1 || true
    xcrun simctl spawn "$udid" log show --last 5m --style compact \
        --predicate 'process == "ReportCrash" OR (process == "runningboardd" AND eventMessage CONTAINS[c] "dionite") OR (eventMessage CONTAINS[c] "shatteredwilds" AND (eventMessage CONTAINS[c] "terminat" OR eventMessage CONTAINS[c] "crash" OR eventMessage CONTAINS[c] "signal"))' \
        > "$dir/termination-log.txt" 2>&1 || true

    checks="$dir/checks.txt"
    : > "$checks"
    check_marker() {
        if [ -f "$dir/dionite.log" ] && grep -q "$1" "$dir/dionite.log"; then
            echo "OK log: $1" >> "$checks"
        else
            echo "FAIL log: $1" >> "$checks"
            RESULT_FAIL=1
        fi
    }
    check_marker "App launched"
    check_marker "Showing class select"
    check_marker "Class select layout"
    check_marker "Class selected: id=11"
    check_marker "dionite_boot OK"
    check_marker "Boot OK; starting simulation"
    check_marker "First tick OK"
    check_marker "First audio pump OK"
    check_marker "First frame snapshot OK"
    check_marker "First Metal encode OK"
    check_marker "HUD update OK"
    check_marker "First HUD refresh complete"
    check_marker "App entered background; saving"

    if [ -f "$dir/crash.log" ] && grep -q "CRASH" "$dir/crash.log"; then
        echo "FAIL crash.log contains a crash" >> "$checks"
        RESULT_FAIL=1
    else
        echo "OK crash.log has no crash marker" >> "$checks"
    fi

    if [ "$profile" = "small" ]; then
        if [ -f "$dir/dionite.log" ] && grep -q "Class select scroll y=" "$dir/dionite.log"; then
            echo "OK log: small phone class grid scrolled" >> "$checks"
        else
            echo "FAIL log: small phone class grid never scrolled" >> "$checks"
            RESULT_FAIL=1
        fi
    fi

    if [ -f "$dir/dionite_save_slot_0.json" ]; then
        if ! python3 -c '
import json, sys
d = json.load(open(sys.argv[1]))
ok = d.get("classId") == 11 and d.get("version", 0) >= 4
print(("OK" if ok else "FAIL") + " save JSON: version=%s classId=%s region=%s level=%s playSeconds=%s keys=%d" % (
    d.get("version"), d.get("classId"), d.get("region"), d.get("level"),
    round(float(d.get("playSeconds", 0)), 2), len(d)))
sys.exit(0 if ok else 1)
' "$dir/dionite_save_slot_0.json" >> "$checks" 2>&1; then
            RESULT_FAIL=1
        fi
    else
        echo "FAIL save file Documents/dionite_save_slot_0.json is missing" >> "$checks"
        RESULT_FAIL=1
    fi

    for shot in 01-auth.png 02-class-top.png 03-class-bottom.png 04-gameplay.png; do
        if [ -f "$dir/screenshots/$shot" ]; then
            echo "OK screenshot: $shot ($(wc -c < "$dir/screenshots/$shot" | tr -d ' ') bytes)" >> "$checks"
        else
            echo "FAIL screenshot: $shot missing" >> "$checks"
            RESULT_FAIL=1
        fi
    done

    if [ "$profile" = "large" ]; then
        for pv in hero boar hero_walk hero_attack hero_cast boar_walk boar_bite; do
            case "$pv" in
                hero) shot="05-hero-closeup.png" ;;
                boar) shot="06-boar-closeup.png" ;;
                hero_walk) shot="07-hero-walk.png" ;;
                hero_attack) shot="08-hero-attack.png" ;;
                hero_cast) shot="09-hero-cast.png" ;;
                boar_walk) shot="10-boar-walk.png" ;;
                boar_bite) shot="11-boar-bite.png" ;;
            esac
            if [ -f "$dir/screenshots/$shot" ] && [ "$(wc -c < "$dir/screenshots/$shot" | tr -d ' ')" -gt 20000 ]; then
                echo "OK screenshot: $shot ($(wc -c < "$dir/screenshots/$shot" | tr -d ' ') bytes)" >> "$checks"
            else
                echo "FAIL screenshot: $shot missing or too small" >> "$checks"
                RESULT_FAIL=1
            fi
            if grep -q "Model preview active: $pv mode=[1-7]" "$dir/preview-$pv-dionite.log" 2>/dev/null; then
                echo "OK log: model preview $pv active" >> "$checks"
            else
                echo "FAIL log: model preview $pv never became active" >> "$checks"
                RESULT_FAIL=1
            fi
            pose_re=""
            case "$pv" in
                hero_walk) pose_re='Model preview pose: hero_walk walkBlend=1\.00 stride=(-1\.00|-0\.[89][0-9])' ;;
                hero_attack) pose_re='Model preview pose: hero_attack .*attack=1\.00' ;;
                hero_cast) pose_re='Model preview pose: hero_cast .*cast=1\.00' ;;
                boar_walk) pose_re='Model preview pose: boar_walk walkBlend=(0\.9[5-9]|1\.00) stride=\+0\.[89][0-9].*hop=0\.0[3-9]' ;;
                boar_bite) pose_re='Model preview pose: boar_bite .*attack=1\.00 cast=0\.00 hop=0\.[12][0-9][0-9] lunge=0\.[3-5][0-9]' ;;
            esac
            if [ -n "$pose_re" ]; then
                if grep -Eq "$pose_re" "$dir/preview-$pv-dionite.log" 2>/dev/null; then
                    echo "OK log: model preview $pv mid-motion pose simulated" >> "$checks"
                    grep -E "Model preview pose: $pv " "$dir/preview-$pv-dionite.log" | tail -1 >> "$checks"
                else
                    echo "FAIL log: model preview $pv pose marker missing" >> "$checks"
                    RESULT_FAIL=1
                fi
            fi
            if [ -f "$dir/preview-$pv-crash.log" ] && grep -q "CRASH" "$dir/preview-$pv-crash.log"; then
                echo "FAIL crash during model preview $pv" >> "$checks"
                RESULT_FAIL=1
            fi
        done
    fi

    if [ -f "$dir/app-Info-keys.txt" ] && \
       grep -q "^UIFileSharingEnabled=true$" "$dir/app-Info-keys.txt" && \
       grep -q "^LSSupportsOpeningDocumentsInPlace=true$" "$dir/app-Info-keys.txt"; then
        echo "OK app Info.plist file-sharing keys" >> "$checks"
    else
        echo "FAIL app Info.plist file-sharing keys" >> "$checks"
        RESULT_FAIL=1
    fi

    cat "$checks"
    xcrun simctl shutdown "$udid" >/dev/null 2>&1 || true
    phase "$profile: done"
    publish_evidence
}

run_profile small "$SMALL_UDID" || RESULT_FAIL=1
if [ "$RESULT_FAIL" -eq 0 ]; then
    run_profile large "$LARGE_UDID" || RESULT_FAIL=1
else
    phase "skipping large profile because small profile failed"
    publish_evidence
fi

phase "all profiles finished (fail=$RESULT_FAIL)"
publish_evidence

if [ "$RESULT_FAIL" -ne 0 ]; then
    echo "IOS SIMULATOR FAILED"
    exit 1
fi
echo "IOS SIMULATOR OK"
