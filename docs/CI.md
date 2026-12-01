# CI stages, gates and packaging

CI is `.github/workflows/ci.yml`. Every job runs one script in `scripts/ci/`,
so the same commands are reproducible locally. A failing job names its stage.

| Stage | Command | Runner | What it proves |
|---|---|---|---|
| `lint` | `sh scripts/ci/lint.sh` | ubuntu-latest | Shell and JS syntax, JSON validity, workflow YAML parses, no `TODO`/`FIXME` markers |
| `core` | `sh scripts/ci/core.sh` | ubuntu-latest | Every `src/**/*.cpp` + bridge compiles under `-Wall -Wextra -Werror`; verifier passes |
| `content` | `sh scripts/ci/content.sh` | ubuntu-latest | Content manifest, pack files, unique stable IDs and cross-references validate |
| `abi` | `sh scripts/ci/abi.sh` | ubuntu-latest | Real C ABI boots, ticks, saves/reloads, and serves actions, assets and audio recipes |
| `sanitize` | `sh scripts/ci/sanitize.sh` | ubuntu-latest | Verifier + ABI harness are ASan/UBSan clean |
| `integrity` | `sh scripts/ci/integrity.sh` | ubuntu-latest | Every `src/**/*.h` is reachable from the compiled core source list; no orphaned header remains |
| `content-volume` | `sh scripts/ci/content_volume.sh` | ubuntu-latest | Every locked target count is met by name from the validated packs |
| `docs-counts` | `sh scripts/ci/docs_counts.sh` | ubuntu-latest | The plan, content report and this file state the same locked counts and gate names |
| `server` | `sh scripts/ci/server.sh` | ubuntu-latest | API suite runs all migrations and routes against embedded PostgreSQL |
| `benchmark` | `sh scripts/ci/bench.sh` | ubuntu-latest | Core throughput + API latency meet recorded thresholds |
| `smoke` | `sh scripts/ci/smoke.sh` | ubuntu-latest | Host package builds, manifest is valid, unpacked verifier passes |
| `ios` | `sh scripts/ci/ios.sh` | macos-14 | SwiftLint, XcodeGen project, unsigned device build + IPA |

The `integrity`, `content-volume` and `docs-counts` stages are the WS12 gates,
wired into `ci.yml` and runnable individually.

Artifacts: `build/bench/core.json`, `build/bench/api.json` (benchmark), and
`dist/dionite-core-*.tar.gz` + `dist/manifest.json` (smoke). The `ios` job
uploads `dist/Dionite.ipa` and `dist/symbols/**`.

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
| `ios` | Blocked by environment: needs macOS, Xcode and a push |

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
sh scripts/ci/ios.sh   # exit 3: requires macOS + Xcode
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

- **iOS / Xcode build and SwiftLint** — `scripts/ci/ios.sh` exits 3 with the
  exact blocker (`uname -s` is not Darwin; `xcodebuild`/`xcodegen` missing).
  Unblock: run the `ios` job on macOS with Xcode installed.
- **Unsigned IPA** — `scripts/package_ipa.sh` needs `xcodebuild` and the Xcode
  SDK to archive and export. Unblock: produce `dist/Dionite.ipa` in the macOS
  job.
- **Metal shader compile / offscreen GPU regression** — needs Xcode's Metal
  toolchain and a Metal device. The C++ side (uniforms, instance data, post-FX
  profiles) compiles; GPU execution is unverified here.
- **Remote GitHub CI** — `.github/workflows/ci.yml` has never run on GitHub;
  only its local equivalents run on this host. Unblock: push and run the
  workflow.
- **iOS presentation assets** — app icon, `PrivacyInfo.xcprivacy`, localisation
  and accessibility verification need the iOS asset/xcodebuild pipeline. They
  are deliberately listed as blocked, not authored as placeholders.

## Hardening found while wiring CI

1. The unused C++ `Networking` client stack was removed. Transport, Apple-ID auth
   and Keychain stay in the iOS host; the portable core owns save serialization
   through `saveJson()` and the v5 slot files.
2. `scripts/test_core.sh` and the benchmark duplicated the core TU list; both now
   read `scripts/core_sources.txt`, so a new translation unit cannot silently
   miss one gate.
3. `initDb` applies the idempotent migration files in order instead of keeping a
   second, drifting copy of the schema inline (see WS10 log entry).
