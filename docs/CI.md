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
| `server` | `sh scripts/ci/server.sh` | ubuntu-latest | API suite runs all migrations and routes against embedded PostgreSQL |
| `benchmark` | `sh scripts/ci/bench.sh` | ubuntu-latest | Core throughput + API latency meet recorded thresholds |
| `smoke` | `sh scripts/ci/smoke.sh` | ubuntu-latest | Host package builds, manifest is valid, unpacked verifier passes |
| `ios` | `sh scripts/ci/ios.sh` | macos-14 | SwiftLint, XcodeGen project, unsigned device build + IPA |

Artifacts: `build/bench/core.json`, `build/bench/api.json` (benchmark), and
`dist/dionite-core-*.tar.gz` + `dist/manifest.json` (smoke). The `ios` job
uploads `dist/Dionite.ipa` and `dist/symbols/**`.

## Local execution status

All non-Apple stages are executed on this host as part of the phase:

```sh
sh scripts/ci/lint.sh      # LINT OK
sh scripts/ci/content.sh   # 13 ContentDb checks / 0 failures
sh scripts/ci/core.sh      # compile gate clean + 455 checks / 0 failures
sh scripts/ci/abi.sh       # 134 ABI checks / 0 failures
sh scripts/ci/sanitize.sh  # 455 + 134 checks under ASan/UBSan (slow, ~5 min locally)
sh scripts/ci/server.sh    # 9/9 API tests
sh scripts/ci/bench.sh     # 5/5 core benchmarks + API latency gates
sh scripts/ci/smoke.sh     # packaged verifier: 455 checks / 0 failures
sh scripts/ci/ios.sh       # BLOCKED (exit 3): requires macOS + Xcode
```

## Gates without a runnable host here

- **Unsigned IPA / Swift** — `scripts/ci/ios.sh` exits 3 with the exact blocker
  (`uname -s` is not Darwin; `xcodebuild`/`xcodegen` missing). Unblock: run the
  `ios` job on macOS with Xcode installed (`brew install xcodegen`).
- **Metal shader compile / offscreen render regression** — needs Xcode's Metal
  toolchain and a Metal device. The C++ side (uniforms, instance data, post-FX
  profiles) compiles; GPU execution is unverified here.
- **Deployed PostgreSQL** — the API suite uses the same Postgres engine compiled
  to WASM (PGlite), including the real migrations. `server/docker-compose.yml`
  is the deployment path; running it requires Docker, which this host lacks.

## Hardening found while wiring CI

1. `src/Networking/Client/NetworkClient.h` returned a fake `200 {}` for every
   request, which made a failed cloud-save pull look successful. It now uses an
   injected host transport and returns `503` with a named error when none is
   configured.
2. `scripts/test_core.sh` and the benchmark duplicated the core TU list; both now
   read `scripts/core_sources.txt`, so a new translation unit cannot silently
   miss one gate.
3. `initDb` applies the idempotent migration files in order instead of keeping a
   second, drifting copy of the schema inline (see WS10 log entry).
