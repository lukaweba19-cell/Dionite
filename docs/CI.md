# CI stages, gates and packaging

CI is `.github/workflows/ci.yml`. Every job runs one script in `scripts/ci/`,
so the same commands are reproducible locally. A failing job names its stage.
The unsigned iOS IPA builds in its own workflow, `.github/workflows/ios-ipa.yml`,
on a macOS runner.


| Stage | Command | Runner | What it proves |
|---|---|---|---|
| `lint` | `sh scripts/ci/lint.sh` | ubuntu-latest | Shell and JS syntax, JSON validity, workflow YAML parses, no `TODO`/`FIXME` markers |
| `core` | `sh scripts/ci/core.sh` | ubuntu-latest | Every `src/**/*.cpp` + bridge compiles under `-Wall -Wextra -Werror`; campaign verifier and the opening-slice verifier (`scripts/opening_check.sh`, real spawn→tutorial→Oakhaven path) pass |
| `content` | `sh scripts/ci/content.sh` | ubuntu-latest | Content manifest, pack files, unique stable IDs and cross-references validate |
| `abi` | `sh scripts/ci/abi.sh` | ubuntu-latest | Real C ABI boots, ticks, saves/reloads, and serves actions, assets and audio recipes |
| `sanitize` | `sh scripts/ci/sanitize.sh` | ubuntu-latest | Verifier + ABI harness are ASan/UBSan clean |
| `integrity` | `sh scripts/ci/integrity.sh` | ubuntu-latest | Every `src/**/*.h` is reachable from the compiled core source list; no orphaned header remains |
| `content-volume` | `sh scripts/ci/content_volume.sh` | ubuntu-latest | Every locked target count is met by name from the validated packs |
| `docs-counts` | `sh scripts/ci/docs_counts.sh` | ubuntu-latest | The plan, content report and this file state the same locked counts and gate names |
| `server` | `sh scripts/ci/server.sh` | ubuntu-latest | API suite runs all migrations and routes against embedded PostgreSQL |
| `benchmark` | `sh scripts/ci/bench.sh` | ubuntu-latest | Core throughput + API latency meet recorded thresholds |
| `smoke` | `sh scripts/ci/smoke.sh` | ubuntu-latest | Host package builds, manifest is valid, unpacked verifier passes |

The `integrity`, `content-volume` and `docs-counts` stages are the WS12 gates,
wired into `ci.yml` and runnable individually.

Artifacts: `build/bench/core.json`, `build/bench/api.json` (benchmark), and
`dist/dionite-core-*.tar.gz` + `dist/manifest.json` (smoke).

The `iOS IPA` workflow (`.github/workflows/ios-ipa.yml`) runs `sh scripts/ci/ios.sh`
on a `macos-15-intel` runner: it downloads the official XcodeGen 2.49.1 and
SwiftLint 0.65.1 release archives, generates `Dionite.xcodeproj`, builds the
Release device app with Xcode signing disabled (`CODE_SIGNING_ALLOWED=NO`),
checks that the app bundle contains `assets/data/manifest.json`, the executable,
the compiled `Assets.car`, `CFBundleIconName=AppIcon`, `UIFileSharingEnabled` and
`LSSupportsOpeningDocumentsInPlace` in `Info.plist`, then ad-hoc signs the app
with `codesign --force --sign -` so the executable and `CodeResources` carry a
real signature without any certificate or team. It packages `dist/Dionite.ipa`
with no macOS metadata, verifies the archive, the ad-hoc signature
(`Signature=adhoc`) and the arm64 executable, uploads it as the `Dionite-ipa`
artifact, publishes it on the `latest-ipa` GitHub release for direct download
(https://github.com/lukaweba19-cell/Dionite/releases/download/latest-ipa/Dionite.ipa),
and runs `swiftlint lint --strict`. `CFBundleVersion` is 4 and
`CFBundleShortVersionString` is 1.0.1. The `Dionite-symbols` artifact holds the
dSYM separately. The two file-sharing keys make the
app's `Documents` folder appear under Files → On My iPhone → Dionite, which is
where the offline save (`dionite_save_slot_0.json`) and the on-device logs
(`Logs/dionite.log`, `Logs/dionite.previous.log`, `Logs/crash.log`) live. Compiler diagnostics are posted as
workflow annotations by `scripts/ci/xcode_diagnostics.py` when a build fails.
Run `49635002516` on commit `838ddee` passed every step: the build took 4m 57s,
`Verify packaged IPA` OK, `SwiftLint (strict)` OK, and the uploaded
`Dionite-ipa` artifact is 7.85 MB (sha256 `0b6ea752…`).

The `iOS Simulator` workflow (`.github/workflows/ios-simulator.yml`) runs
`sh scripts/ci/ios_simulator.sh` on `macos-15-intel` (Xcode 16.4). It boots a
small iPhone SE and the largest available iPhone, runs `ClassSelectUITests`
(offline gate, class grid scroll, class pick, gameplay HUD, background save)
and publishes screenshots, `dionite.log`, `crash.log`, the save JSON, crash
reports and the packaged IPA's Info.plist keys to the `ci-evidence` branch and
as an artifact. Run `49736745189` passed both profiles: the small phone logged
`Class select layout 667x375 cols=3 rows=4 content=461` and scrolled to the last
card, the large phone logged `cols=4 rows=3 content=380` with all twelve cards
visible, and both saved `version=5 classId=11` with an empty `crash.log`.

After the UI test, the large-phone profile also captures model previews from
the running app: it terminates the game and relaunches it once per mode with
`SIMCTL_CHILD_DIONITE_PREVIEW=<name>` (the app skips auth and class select,
boots the crusader in the opening camp and runs the runtime's
`startModelPreview` / `dionite_model_preview` path). All modes log
`Model preview active: <name> mode=<N>` and `Model preview pose: <name> ...`
key=value pose data; the profile waits up to 150 s for the active marker,
lets the renderer settle for 8 s and saves one screenshot per mode via
`simctl io screenshot`:

| Preview name | Mode | Capture | What it shows |
|---|---|---|---|
| `hero` | 1 | `05-hero-closeup.png` | Static reference close-up of the sculpted Crusader holding the Oathblade |
| `boar` | 2 | `06-boar-closeup.png` | Static reference close-up of the sculpted boar |
| `hero_walk` | 3 | `07-hero-walk.png` | Real movement input stepped until a mid-stride walk pose (legs split, foot lifted, arms swung, torso bob) |
| `hero_attack` | 4 | `08-hero-attack.png` | Real weapon-fire stepped until the attack peak (right arm/sword raised forward, head lean, muzzle flash + projectile) |
| `hero_cast` | 5 | `09-hero-cast.png` | Real basic ability (`tryAbility(0)`) stepped into the cast pose (both arms lifted, cast orb, smite VFX) |
| `boar_walk` | 6 | `10-boar-walk.png` | Boar AI chasing the hero stepped to a mid-trot hop (diagonal legs lifted/swung, head nod) |
| `boar_bite` | 7 | `11-boar-bite.png` | Boar AI attacking the hero stepped to the lunge peak (body lunge, head thrust/dip, front legs reaching) |

The animation modes step the actual simulation (`stepFixed` + `rebuildInstances`
with real move/aim/fire/ability inputs and enemy AI) and hold the peak frame
while paused; they do not use a hand-posed mannequin. `checks.txt` asserts every
screenshot exists and is larger than 20 KB, that each active marker appeared,
that the animation modes logged their expected pose values (`walkBlend=1.00`
and negative stride for `hero_walk`, `attack=1.00` for `hero_attack`,
`cast=1.00` for `hero_cast`, `walkBlend~1` + `hop=0.04x` for `boar_walk`,
`attack=1.00` + `lunge=0.4x` for `boar_bite`), and that no preview crash log
was written. The evidence branch and artifact carry all screenshots and the
per-preview logs.

## Verification status

The WS14 pass (skill verbs, open-world population, authored campaign layouts)
was verified on this host on 2026-11-26:

| Stage | Result |
|---|---|
| `lint` | `LINT OK` |
| `integrity` | 61 headers reachable from 33 roots, `INTEGRITY OK` |
| `content` | 69 checks / 0 failures (`CONTENT OK`) |
| `content-volume` | all locked volumes met, `CONTENT VOLUME OK` |
| `docs-counts` | `DOCS COUNTS OK` |
| `core` | 34 TUs compile clean, 651 checks / 0 failures |
| `abi` | 170 checks / 0 failures |
| `sanitize` | ASan/UBSan verifier 651/0 and ABI 170/0, `SANITIZE OK` |
| `server` | 9/9 tests |
| `benchmark` | core thresholds pass; API p50 1.64 ms / p95 2.71 ms |
| `smoke` | packaged host verifier 651/0, `SMOKE OK` |
| iOS IPA workflow | Green on GitHub (`49635002516`, commit `838ddee`): build 4m 57s, `Verify packaged IPA` OK, `SwiftLint (strict)` OK; `Dionite-ipa` artifact 7.85 MB |

### WS14 closure: gap → proving checks

The three functional gaps that were recorded after WS13 are closed and proven
by named checks in the existing harnesses:

| Gap | Proving checks |
|---|---|
| Per-skill behaviour verbs | `core: every authored skill has a distinct behaviour signature (300/300)`; `core: the <melee/nova/beam/chain/dot/shield> verb damages enemies`; `core: the projectile/dash/heal/buff verb …`; `core: the authored dmgPct/healthMax passive reaches …`; `content: every authored skill has a valid behaviour`; `content: all 300 behaviour signatures are distinct` |
| Open-world enemies, nodes, POIs and loot | `core: open-world chunks spawn live enemies / harvestable nodes / stream points of interest`; `core: a spawned harvesting node is reachable`; `core: standing at a world node arms harvesting`; `core: the spawned node maps to an authored regional resource`; `core: searching a POI records the claim`; `core: POI loot lands in the inventory through the drop path`; `core: the world enemy dies through the normal kill path`; `core: the world enemy yields loot through the drop path`; `core: POI claims survive save/load`; `core: a claimed POI never pays twice` |
| Campaign layout variety | `core: twenty campaign areas are authored`; `core: campaign areas use at least three layout grammars`; `core: campaign areas generate distinct room/tile footprints (11)`; `core: the running campaign reports its authored layout`; `content: campaign areas are not renamed copies of one template` |

```sh
sh scripts/ci/lint.sh
sh scripts/ci/integrity.sh
sh scripts/ci/content.sh
sh scripts/ci/content_volume.sh
sh scripts/ci/docs_counts.sh
sh scripts/ci/core.sh
sh scripts/ci/abi.sh
sh scripts/ci/sanitize.sh
sh scripts/ci/server.sh
sh scripts/ci/bench.sh
sh scripts/ci/smoke.sh
sh scripts/ci/ios.sh   # exit 3 on Linux; runs in the iOS IPA workflow on macOS
```

## Long-running gates on this host

The host caps a single command at five minutes, so the sanitizer stage is run
detached with its output and exit status written to a status file. The current
run (`scripts/ci/sanitize.sh`, 2026-11-26) rebuilt and ran both harnesses under
ASan/UBSan: verifier 651/0, ABI 170/0, exit 0, `SANITIZE OK`. The packaged smoke
stage also runs its own unpacked verifier (651/0) and ends in `SMOKE OK`.

`sanitize.sh` rebuilds both binaries from `scripts/core_sources.txt`, so the
sanitizer can never silently test a different translation-unit set than `core`
and `abi`.

## WS12 integrity, content-volume and docs-counts gates

The three gates are implemented and wired into `ci.yml`:

| Stage | Command | What it proves |
|---|---|---|
| `integrity` | `sh scripts/ci/integrity.sh` | Every `src/**/*.h` is included by a compiled runtime path or deleted; no orphaned dead system remains. |
| `content-volume` | `sh scripts/ci/content_volume.sh` | Target and current counts match for every locked volume, with named failures instead of warnings. |
| `docs-counts` | `sh scripts/ci/docs_counts.sh` | `IMPLEMENTATION-PLAN.md`, `CONTENT-PACK-VALIDATION.md` and this file agree with the locked volumes and gate names. |

`integrity` parses `scripts/core_sources.txt` (the same TU set used by
`core.sh`). `content-volume` reads the validated packs directly, including the
300 rows in `catalogues.json` / `skills`. `docs-counts` checks the three
documents for the same rows.

## Gates without a runnable host here (environment-blocked only)

These are the only outstanding items; none of them has a stubbed runtime path.

- **iOS / Xcode build and SwiftLint** — resolved on GitHub. `scripts/ci/ios.sh`
  still exits 3 on Linux (`uname -s` is not Darwin; `xcodebuild`/`xcodegen`
  missing), but the `iOS IPA` workflow (`.github/workflows/ios-ipa.yml`) runs it
  on a `macos-15-intel` runner; run `49635002516` on commit `838ddee` built the
  app and passed `SwiftLint (strict)`.
- **Unsigned IPA** — resolved on GitHub. `scripts/package_ipa.sh` built and
  verified `dist/Dionite.ipa` with its bundled `assets/data/manifest.json`; run
  `49635002516` uploaded it as the `Dionite-ipa` artifact (7.85 MB).
- **Metal shader compile / offscreen GPU regression** — the Xcode build compiles
  the shaders and the iOS Simulator workflow proves the first Metal frame
  encodes and the HUD renders on screen, but a physical-device GPU is not
  available here.
- **Remote GitHub CI** — `.github/workflows/ci.yml` runs on GitHub from every
  push; the Linux stages (lint, core, content, integrity, content-volume,
  docs-counts, abi, sanitize, server, smoke) run on the latest pushed commit;
  `benchmark` is the separate `Benchmarks (core + API)` job. The iOS IPA and iOS
  Simulator workflows are separate and green on GitHub (see above).
- **iOS presentation assets** — the app icon is authored: `scripts/generate_app_icon.py`
  renders the opaque 1024×1024 RGB PNG in
  `platforms/ios/Dionite/Assets.xcassets/AppIcon.appiconset`, `project.yml` sets
  `ASSETCATALOG_COMPILER_APPICON_NAME: AppIcon`, and the IPA workflow checks that
  `Assets.car` and the `CFBundleIconName` key ship in the bundle. `PrivacyInfo.xcprivacy`,
  localisation and accessibility verification still need the iOS host pipeline and
  remain listed as blocked, not authored as placeholders.

## Hardening found while wiring CI

1. The unused C++ `Networking` client stack was removed. Transport, Apple-ID auth
   and Keychain stay in the iOS host; the portable core owns save serialization
   through `saveJson()` and the v5 slot files.
2. `scripts/test_core.sh` and the benchmark duplicated the core TU list; both now
   read `scripts/core_sources.txt`, so a new translation unit cannot silently
   miss one gate.
3. `initDb` applies the idempotent migration files in order instead of keeping a
   second, drifting copy of the schema inline (see WS10 log entry).
