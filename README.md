# Dionite — Shattered Wilds

A procedural action-RPG: C++17 simulation core behind one C ABI, a Swift/Metal
iOS host, and a Node/PostgreSQL game server. **No binary art or audio ships** —
terrain, props and sound are generated from deterministic recipes.

## Layout

| Path | What |
|---|---|
| `src/` | Portable C++17 game core (simulation, combat, world, economy, save, ABI data) |
| `platforms/ios/Dionite/` | C ABI surface, Objective-C++ bridge, Swift host, Metal shaders |
| `tests/core_verify.cpp` | Headless behavioural verifier (campaign, saves, every system) |
| `tests/core_bench.cpp` | Headless benchmark for simulation, saves, assets, actions |
| `server/` | Express + PostgreSQL backend (auth, saves, records, market, duels, admin) |
| `server/migrations/` | Idempotent SQL schema applied in order at boot |
| `scripts/ci/` | One script per CI stage; CI runs exactly these |
| `docs/` | Plan, design docs, CI and benchmark records |

## Build and verify

Everything below runs on Linux/macOS with `g++`, Node 20+ and no system
PostgreSQL (the server suite uses embedded PostgreSQL via PGlite).

```sh
# C++ compile gate (-Wall -Wextra -Werror) + headless verifier
sh ./scripts/ci/core.sh

# Server API suite (installs server deps, runs migrations in embedded Postgres)
sh ./scripts/ci/server.sh

# Benchmarks (core simulation + API latency), writes build/bench/*.json
sh ./scripts/ci/bench.sh

# Static lint (shell/JS syntax, JSON, workflow YAML, no TODO markers)
sh ./scripts/ci/lint.sh

# Package the host artifacts (static core lib, verifier, bench, server sources)
sh ./scripts/ci/smoke.sh
```

## CI stages

`.github/workflows/ci.yml` has six independent jobs — a failure names the stage:
`lint`, `core`, `server`, `benchmark`, `smoke`, `ios`. Each job calls the
matching script in `scripts/ci/`, so CI and local runs cannot drift. See
[`docs/CI.md`](docs/CI.md) for what each stage proves.

## Packaging

`scripts/package_host.sh` produces `dist/manifest.json`,
`dist/dionite-core-<os>-<arch>.tar.gz` and the host binaries/libraries.
The unsigned iOS `.ipa` is produced by `scripts/package_ipa.sh` and is gated by
`scripts/ci/ios.sh`:

- On macOS with Xcode + XcodeGen it builds `dist/Dionite.ipa`.
- Anywhere else it prints the exact blocker and exits **3**; it never fakes an
  Apple artifact.

## Known toolchain limits (recorded, not hidden)

- **Unsigned IPA / SwiftUI screens / Metal shader compilation**: require macOS +
  Xcode. CI's `ios` job runs on `macos-14`; local Linux runs report the gate as
  blocked.
- **Offscreen GPU render regression**: requires a Metal device; not runnable in
  this environment.
- **Server against a deployed PostgreSQL**: the suite runs on the same engine
  embedded (PGlite); a `docker-compose` Postgres deployment is not exercised here.
