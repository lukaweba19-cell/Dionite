# Benchmarks

Two suites measure real work, not synthetic loops:

- `tests/core_bench.cpp` (via `scripts/bench_core.sh`) — simulation ticks,
  save/load round-trips, parametric mesh generation, action-catalogue scans and
  procedural audio recipe lookups, all in-process.
- `server/bench/api_bench.js` — mixed leaderboard/record-submit/market requests
  over HTTP against embedded PostgreSQL, reporting p50/p95.

Run both with `sh ./scripts/ci/bench.sh`. Results are written to
`build/bench/core.json` and `build/bench/api.json`.

## Recorded baseline (2026-11-12)

Host: Linux x86_64 container, `g++ -O2`; server on Node 26 with PGlite (WASM
Postgres). Absolute numbers vary by host; the gate thresholds are the contract.

| Metric | Measured | Gate minimum |
|---|---|---|
| Simulation ticks | 4,815,611 /s | 500,000 /s |
| Save + load round-trips | 1,529.6 /s | 150 /s |
| Asset meshes generated | 349,361 /s | 40,000 /s |
| Action states resolved | 19,748,252 /s | 2,000,000 /s |
| Audio recipe lookups | 136,655,426 /s | 10,000,000 /s |

| API metric (120 requests) | Measured | Gate |
|---|---|---|
| p50 | 2.0 ms | ≤ 60 ms |
| p95 | 5.7 ms | ≤ 150 ms |

Thresholds sit roughly an order of magnitude below measured numbers, so a
shared slow runner does not flake while a missing index, an N+1 query or a
simulation hot-path regression still fails the stage.

## What would move these numbers

- Ticks: new per-frame systems (physics, AI, streaming) or allocation in the
  tick path.
- Saves: serialization size and JSON parsing; a regression here is usually a
  new per-save document rather than a parser change.
- Meshes: vertex counts and LOD policy in `src/Rendering/AssetFactory.cpp`.
- API: missing indexes on `records`/`market_listings`, or routes that stop
  using the pooled query path.
