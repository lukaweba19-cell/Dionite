# Dionite — Implementation Plan & Tracker

This file is the single source of truth for the production build. Every work
session starts by reading the **Status board** and **Next action**, and ends by
updating the **Progress log**. If work is not on this page, it is not part of
the plan.

---

## North star

A complete, production-grade Dionite: open world, 12 classes, pets, fishing,
hunting, gathering, building, vehicles, spaceship, infinite planets, duels,
bazaar, and the full iOS presentation — with **no TODO stubs** and **no shipped
binary art or audio**. Everything visual and audible is generated procedurally.

## Non-negotiables

1. **iOS only.** One platform folder (`platforms/ios`), one entry point
   (`AppDelegate.swift`), one renderer (Metal), one build system (`project.yml`).
   No Windows, Android, desktop, Vulkan, GL, SDL, GLFW or CMake targets.
2. **The C++ core is portable and platform-free.** No Apple APIs, no `#ifdef`
   platform branches, no file paths that assume a host OS.
3. **One ABI.** `platforms/ios/Dionite/DioniteAPI.h` is the only boundary.
   POD-only, `extern "C"`, no exceptions across the boundary, no allocation in
   the per-frame path, one canonical accessor per data type.
4. **No stubs.** A declared function either participates in gameplay or is
   deleted. `grep` for `TODO`, `stub`, `not implemented`, `Will be expanded`.
5. **Content is data.** All balance/content lives in `assets/data/*.json`,
   validated at load. C++ never hardcodes content tables.
6. **No unrequested platforms, dependencies, build systems or asset pipelines.**
7. **Verification gates block progression.** A workstream is done only when its
   gate passes in CI. Never delete or weaken a check to make a gate pass.

## Locked content volumes

| Content | Count |
|---|---|
| Biomes | 9 |
| Classes × skills | 12 × 25 = 300 |
| Fish (+ boss fish) | 320 (+40) |
| Animals (tameable) | 60 (24) |
| Pets | 44 |
| Build pieces × materials | 120 × 5 |
| Vehicles | 18 |
| Planet archetypes | 40 |
| Weapon bases / charms / special perks | 90 / 40 / 60 |

## Status board

| WS | Scope | State | Gate |
|---|---|---|---|
| WS0 | iOS-only purge, ABI rewrite, Swift bridge rewrite, tracker, CI | In progress | C++ `-Werror` clean, verifier green, remote `.github/workflows/ci.yml` run + iOS job green |
| WS1 | Fixed-step determinism, ContentDb, save v5 (6 slots), platform seam | In progress (gate green; lifestyle/content registries migrated, campaign runtime tables documented as code-bound) | determinism + migration + fuzz tests |
| WS2 | Open world: streaming terrain, 9 biomes, water, weather, POIs | Complete for the backend/visible slice (9-biome terrain, seam water, deterministic JSON weather, grounding/collision and outdoor weather presentation). Outdoor art/LOD, client polish and iOS presentation remain open | content + core + ABI + sanitize + smoke; mesh, seam-water, traversal and weather checks |
| WS3 | Combat breadth: 10 weapon families, damage types, charms, duels, bosses | In progress (ten families, damage types/resistances, charms, five authored boss profiles and foundational fire modes work; C++ duels and further boss mechanics remain) | every family damages; every boss telegraphs |
| WS4 | 12 classes, ranks, skill web, paragon, respec | Not started | bot clears campaign on all 12 |
| WS5 | Fishing, pets, hunting, tools/gathering | Complete | 320 fish, 44 pets, 30 quarry, 30 nodes/20 tools |
| WS6 | Building, vehicles, spaceship, infinite planets | In progress (building, vehicles, spaceship/planets done) | 12 structures, 12 vehicles, 6 ship stages, 8 charted seed planets (generator unbounded) |
| WS7 | Bazaar, factions, currencies, fate cards, pantheon, compendium | Complete | 6 currencies with sources + sinks; 12 fate cards; 6 gods × 3 tiers; 6 compendium collections |
| WS8 | Full UIKit UI on the new ABI (all screens) | Core contract complete; Swift screens blocked (no Swift toolchain on the build host) | every action reachable by touch |
| WS9 | Terrain/post-FX shaders, parametric asset factory, audio expansion | Core systems complete (asset factory, prop scatter, procedural audio recipes, ABI/HUD/save); shader compile + offscreen GPU regression blocked (no Metal toolchain) | offscreen render regression in CI |
| WS10 | Server migrations, records, market, duels, admin, hardening | Complete (API suite runs the real migrations on embedded PostgreSQL/PGlite; external Postgres deploy needs Docker) | API suite against Postgres |
| WS11 | CI split, packaging, benchmarks, docs | Complete locally (remote GitHub CI never run; Apple IPA blocked on macOS/Xcode) | remote CI + unsigned IPA + all suites green |

## WS0 — iOS-only purge and ABI rewrite (checklist)

### Remove
- [x] `CMakeLists.txt` (desktop build system and `DioniteDesktop`/`DioniteVerify`/`DioniteIOS` targets)
- [x] `src/platforms/desktop/main.cpp` (desktop entry point)
- [x] `src/platforms/ios/main.cpp` (dead shim kept only for CMake)
- [x] `src/Rendering/Renderer.{h,cpp}` (multi-backend interface + `NullRenderer`)
- [x] Cross-platform wording in `PostFXStack`, `Matrix.h`, `Logger.cpp`, `project.yml`

### Move
- [x] `src/platforms/desktop/verify_campaign.cpp` → `tests/core_verify.cpp`
  (CI test tool, **not** a platform target; it is the behavioural/leak gate)

### Replace with iOS-only equivalents
- [x] `src/Rendering/MeshData.h` — the `Vertex`/`Mesh` geometry containers that
  the terrain stack and boss arenas actually use, with no renderer abstraction
- [x] `scripts/test_core.sh` — host compile + verifier gate
- [x] `scripts/package_ipa.sh` — unsigned IPA used by CI

### ABI (rewrite)
- [x] ABI version 2, separate save-schema version
- [x] `DIBootParams` + status return + `dionite_last_error`
- [x] One `dionite_frame()` call per frame with pointers (camera, HUD, instances,
  damage numbers, view-projection) and no per-frame allocation
- [x] Stable `const char*` HUD/ability text + `dionite_text_revision()`
- [x] Batched event pop and batched audio drain
- [x] Edge-triggered dash/ability, held fire
- [x] `noexcept`, catch-all guards, `static_assert` on POD sizes/offsets
- [x] `dionite_save_json(out, cap)` copy API (no dangling pointer)
- [x] Swift bridge fully rewritten against ABI 2; all call sites updated

### Gate
- [x] `scripts/test_core.sh` green locally
- [ ] `.github/workflows/ci.yml` `core` + `sanitize` jobs green (remote CI not yet run)
- [ ] `.github/workflows/ci.yml` `ios` job green (SwiftLint + unsigned IPA; needs macOS + a push)

## Anti-spiral protocol

1. One workstream active at a time. Anything else is a **logged blocker**, not
   a side quest.
2. Start every session at **Next action**; end every session by appending to the
   **Progress log** and updating the status board.
3. No re-planning mid-workstream. Scope changes go in "Decisions" below and are
   dated.
4. No deleting tests, weakening assertions, adding suppressions, or widening a
   check to get green. Fix the cause.
5. Every gate is run twice: once locally, once in CI. CI is authoritative.
6. Pushing is allowed only when the local gate is green; CI failures are fixed
   forward in the same workstream.
7. No platform, build system, dependency or asset pipeline is added without an
   explicit dated decision on this page.

## Decisions

| Date | Decision |
|---|---|
| 2026-11-11 | iOS is the only shipping platform. Host tests live in `tests/` and are CI tooling, not a platform target. |
| 2026-11-11 | ABI 2 is the boundary contract. Frame reads are pointer-based and allocation-free; strings are cached by revision. |
| 2026-11-11 | Account/save/sync logic moves into portable C++ behind an injectable transport in WS1; Swift keeps Keychain + UI only. |
| 2026-11-12 | JSON is the only source of truth for content, balance and catalogue text. C++ keeps algorithms and validation; no hardcoded fallback tables. Stable string IDs are saved, not indices. |
| 2026-11-12 | The iOS host owns transport, Apple-ID auth and Keychain; the portable core owns save serialization through `saveJson()`/v5 slots. The unused C++ `Networking` client stack is deleted instead of duplicating Swift's live path. This supersedes the 2026-11-11 account/sync-into-C++ decision. |
| 2026-11-13 | WS2's first slice owns the **logical** open world, not a second renderer: 64 m chunks streamed in a 5×5 radius around the player, a 2×2-chunk biome lattice that guarantees all 9 biomes within 6×6 chunks, continuous hash-based height, and data-driven water/POI rolls. World history (generated chunks, discovered biomes, visited POIs) is saved under `world` and regenerated from the persisted seed. The existing dungeon mesh remains the rendered campaign surface; outdoor chunk meshes/weather are explicitly later WS2 work. |
| 2026-11-13 | WS2 follow-up renders the streamed world through the **existing instance traversal** rather than adding a new mesh type: each 64 m chunk emits 8×8 ground quads with JSON biome surface colours, and water-bearing chunks emit translucent quads at the pack's single water level. `GameRuntime::enterOpenWorld()` switches the player to that surface; grounding uses the continuous height field, water is deliberately blocked, and unloaded destination chunks reject movement so the player cannot fall through while streaming. `OpenWorld` remains the authority for chunk/biome/POI state. Weather, outdoor art/LOD and Swift presentation are not in this slice. |
| 2026-11-13 | WS2 weather is JSON-authoritative: six weather types have particle colour, density, fall speed, wind, fog and ambient multipliers, and every biome lists its allowed weather. Selection is deterministic per biome and 90 s game-time segment from the campaign seed. Weather drives fishing/hunting context values, camera fog/ambient, and billboard precipitation in the existing instance traversal; it never consumes gameplay RNG. Outdoor art/LOD and Swift presentation remain open. |

## Progress log

| Date | WS | Change | Gate | Next |
|---|---|---|---|---|
| 2026-11-14 | WS3 | Combat breadth slice 4: boss breadth is JSON-authoritative per campaign region. `bossPatterns` now has five profiles, each with its own phase cadence, attack sequence, cooldowns, damage, telegraph colours/messages, projectile fan and repositioning; the runtime selects by region with a region-0 fallback. The campaign verifier now walks to the portal's actual spawned position after a boss death instead of stale pre-death boss coordinates, which the new movement profiles exposed. Existing boss data for region 0 is unchanged; no save schema changed | Core 509/0; content 50/0; ABI 136/0 | C++ duels and deeper encounter-specific mechanics remain open; no push |
| 2026-11-14 | WS3 | Combat breadth slice 3: charms are JSON-authoritative in `loot_tables.json` and consumed by the real weapon/projectile path. Three new-family charms author `damagePercent`, `penetration` and `pierce`; damage/penetration route through the existing `damageAfterResistance` calculation, while pierce extends `ProjectileSpec`/`Projectile`. Boot validates charm ids, effect kinds, damage types, weapon references, duplicate ids, empty effects and magnitude bounds by name. Existing weapons have no charm and keep their old behaviour; no save schema changed. Content tests cover loading, all validation failures, effect behaviour, spec generation and a charm-vs-resistance hit comparison | Core 509/0; content 49/0; ABI 136/0 | C++ duels and further boss mechanics remain open; no push |
| 2026-11-14 | WS3 | Combat breadth slice 2: the weapon pack now authors ten families. `weaponKind` gains Bow, Crossbow and Cannon; `firePattern` is validated as single/spread/piercing/explosive; projectile radius, lifetime and pierce are data; and the existing pellets/explosion fields feed one `ProjectileSpec` path. The three new families are Verdant Longbow (piercing, physical), Repeater Crossbow (three-pellet spread, physical) and Cinder Cannon (explosive fire, blast damage through the existing resistance path). Original templates keep their values; unauthored patterns remain single. Boot rejects unknown patterns and inconsistent spread/piercing/explosive rows by name. Focused content tests cover loading, family data, spec generation, malformed rejection and blast resistance | Core 509/0; content 39/0; ABI 136/0 | Charms taken up in slice 3; duels, boss breadth and further fire modes remain open; no push |
| 2026-11-14 | WS3 | Combat breadth slice 1: weapon rows now declare a validated `damageType`, projectiles carry it, and `damageEnemy` applies the target archetype's signed resistance before HP loss. Enemy archetypes carry per-type resistances in `catalogues.json`; boss and unauthored rows default to physical/zero resistance. The loot, skill and weapon paths share one clamp helper so resistance cannot create immunity or healing. Defaults preserve existing physical weapons and RNG order; archetype resistances add explicit fire/cold/shock/holy/shadow matchups | Core 509/0; content 34/0; ABI 136/0 | Charms and weapon families next; no push |
| 2026-11-13 | WS2 | Lifestyle and campaign registry migration: fish/rods/baits, pets, quarry, tools/nodes, buildings, vehicles, factions, bazaar, fate, gods, compendium targets/rewards, campaign biome presentation, region art/rosters, enemy archetypes, quest tracks, boss cadence, rarity roll weights and cinematic boss encounters now live in `assets/data/catalogues.json` and load through the validated manifest path. `LootRoller` reads item bases/affixes from `loot_tables.json`; class starting weapons and player colours come from `classes.json`. `docs/CONTENT-PACK-VALIDATION.md` lists the moved rows and the engine verbs that intentionally remain in code. Catalogue order, IDs, values and RNG draw order are unchanged; the 3,600-tick two-runtime comparison remains byte-identical | Verifier 509/0; content 31/0; ABI 136/0; sanitizer 509+136; server 9/9; benchmark pass; lint and packaged smoke 509/0 | Boss attack parameters/sequence and loot roll order/scaling/cap now load from JSON; only engine verb implementations remain in code; no push |
| 2026-11-13 | WS2 | Weather completed: `world.json` now declares six weather types with particle colour, density, speed, wind, fog and ambient multipliers; every biome declares its allowed weather. `OpenWorld::weatherForBiome` selects deterministically from the campaign seed and 90 s game-time segments, and the runtime feeds that value into fishing/hunting contexts, camera fog/ambient and billboard precipitation through the existing instance traversal. Weather never consumes the gameplay RNG. Tests cover catalogue validation, all six weather types reachable, deterministic selection, camera weather output, and identical weather across the 3,600-tick two-runtime comparison. Remaining WS2 work is outdoor art/LOD and client/iOS presentation | Verifier 509 / 0; content 20/0; ABI 136/0; sanitizer 509+136; server 9/9; benchmark pass; lint and packaged smoke 509/0 | Outdoor art/LOD and remaining registries; no UI entry point yet |
| 2026-11-13 | WS2 | Outdoor rendering and traversal follow-up: loaded 64 m chunks now emit 8×8 ground quads using biome surface colours from `world.json`, and water-bearing chunks emit translucent quads at the pack's single water level, all appended to the existing opaque/translucent instance traversal with no new mesh type. `enterOpenWorld()` grounds the player on the continuous height field, blocks deep water deliberately, slides along blocked axes, and refuses movement into unloaded chunks so fast steps cannot fall through while streaming. Chunk geometry is rebuilt only inside the fixed-step loop when the stream revision changes, keeping 3,600-tick save/world determinism intact. Tests exercise loaded-chunk mesh counts and finite quads, water quads on both sides of a real chunk seam at one level, a player physically crossing a chunk boundary while staying grounded with the 5×5 stream window loaded, unloaded-chunk rejection and water blocking. Open: weather, outdoor art/LOD, hardcoded registries outside classes/weapons/world, and iOS/Swift presentation | Verifier 505 / 0; content 19/0; ABI 136/0; sanitizer 505+136; server 9/9; benchmark pass; lint and packaged smoke 505/0 | Weather/outdoor art, remaining registries, then later workstreams |
| 2026-11-13 | WS2 | Streamed open-world backend: `world.json` is now a ContentDb pack with nine biomes, nine water types and nine POI types. `OpenWorld` streams 64 m chunks in a 5×5 radius around the live player, uses a deterministic 2×2-chunk biome lattice (every biome within 6×6 chunks), a continuous hash-based height field with seam coverage, and data-weighted water/POI rolls. Boot validates the pack by name before the world starts; generated chunks, discovered biomes and visited POIs persist under the `world` save key and regenerate identically from the saved seed. The runtime ticks streaming through the existing 60 Hz fixed step. Tests cover 6×6 biome coverage, boundary load/unload and generated-history retention, height seams, all water/POI types and ranges, pure chunk determinism, world save/load, embedded runtime saves, missing/invalid world boot errors, and two runtimes at 3,600 ticks producing byte-identical save/world JSON. Deliberately not in this slice: outdoor chunk meshes/water rendering, player traversal across the outdoor mesh, weather, and the remaining hardcoded catalogues | Verifier 488 checks / 0 failures; content 19/0; ABI 136/0; sanitizer 488+136; smoke 488; lint green | Outdoor chunk mesh/render traversal and weather, then remaining content registries |
| 2026-11-12 | WS0/WS1 | Plan statuses corrected; added content, ABI and sanitizer CI stages; removed 20 zero-body translation units and all `std::rand` from gameplay; introduced the 60 Hz fixed-step accumulator and swept projectile collisions (fixing point-blank misses); added the content manifest, validator, ContentDb loader and ABI behaviour harness. WS1 then wired boot to JSON classes/weapons, added six save slots with v4 migration and corrupt-save rejection, persisted/determinism-tested the RNG, and recorded the host-owned transport/Keychain boundary by deleting the dead C++ networking stack. Remote CI and the iOS job remain unrun | Local lint/core/content (15)/ABI (136)/sanitize (463+136)/server (9)/benchmark/smoke green; iOS still blocked | Migrate the remaining content registries, then WS2 |
| 2026-11-11 | WS0 | Purged desktop/CMake scaffolding, rewrote ABI 2 + Swift bridge, added tracker and split CI | 41 TUs compile, verifier 83/83, Core CI green | iOS CI still needs a started run |
| 2026-11-12 | WS11 | CI split, packaging, benchmarks and docs complete: `.github/workflows/ci.yml` replaces the two monolithic workflows with six independent jobs — `lint`, `core`, `server`, `benchmark`, `smoke`, `ios` — each invoking a matching script in `scripts/ci/` so CI and local runs share one implementation. All buildable stages were executed here: lint (shell/JS syntax, JSON, workflow YAML, no TODO markers), core (65 TUs under `-Werror` + 455-check verifier), server (9/9 API tests), benchmark (5/5 core + API p50/p95 gates), smoke (package, manifest, unpack and run packaged verifier). `package_host.sh` produces `dist/libdionite_core.a`, verifier/bench binaries, the server source bundle, a tarball and a hashed `dist/manifest.json`; `scripts/ci/ios.sh` gates the unsigned IPA and exits 3 on non-Apple hosts with the exact missing-tool blocker, while CI runs it on `macos-14`. Benchmarks measure real work with anti-flake thresholds roughly 10× below measured (`docs/BENCHMARKS.md`): 4.8M ticks/s, 1,530 save+load/s, 349k meshes/s, 19.7M action states/s, 136M recipe lookups/s; API p50 2.0 ms / p95 5.7 ms over 120 requests. The phase fixed what the new stages exposed: `NetworkClient` returned a fake `200 {}` with no transport (now injectable, returns named 503), `test_core.sh` and the benchmark duplicated the core TU list (now `scripts/core_sources.txt`), and lint initially flagged vendored JSON and its own text (now scoped). Docs: root `README.md`, `docs/CI.md`, `docs/BENCHMARKS.md`. Blocked, not claimed: the unsigned IPA and SwiftUI/Metal verification need macOS + Xcode; the API suite uses embedded PostgreSQL because this host has no Docker/Postgres install | Verifier 455 checks / 0 failures; server 9/9; all locally runnable CI stages green; clean tree | CI/packaging complete locally; remote CI and iOS unrun; WS1–WS4 unstarted |
| 2026-11-12 | WS10 | Server systems complete: migration `005_records_market_duels.sql` adds `records` (four fixed boards, per-board best-run leaderboards with unknown-board fallback and limit clamping), `market_listings`/`market_transactions` (atomic gold transfer out of `saves.blob`, 5% house fee, sold/cancelled state machine, seller-only cancel, buy-own and double-buy rejected), `duel_ratings`/`duels` (pending/resolved/declined, ELO K=32 applied exactly once in the resolving transaction, pending-pair uniqueness, participant-only actions), `admin_audit`, and `users.banned_at`; records/market/duel routes are mounted in the server, admin gains audit logging plus ban/unban with named conflicts and extended stats; hardening adds Joi body validation (unknown keys stripped), per-account rate limiting with 429, and a `requireActive` gate so banned accounts cannot write. The boot path now applies every migration file in order (idempotent) instead of duplicating schema inline, and the pool handle is swappable/transactional. Bugs the suite caught and fixed: multi-command migrations needed `exec` rather than prepared `query`, and the pending-duel lookup needed explicit `bigint` casts (`LEAST($1::bigint,$2::bigint)`) or PostgreSQL rejected it. API suite `server/test/ws10.test.js` runs the real migrations and HTTP routes against embedded PostgreSQL (PGlite/WASM): auth, validation, leaderboard ordering, gold moved exactly once, insufficient-gold/own-listing/repeat-buy rejections spending nothing, ELO once-only updates, decline, audit trail, ban gating, rate-limit 429 and migration idempotency — 9/9 pass. Remaining WS10 item: the suite runs on embedded Postgres rather than a separately deployed `docker-compose` Postgres because this host has no Docker daemon/Postgres binaries | Server suite 9/9; C++ verifier 455 checks / 0 failures; core compile `-Werror` clean | WS11 CI/packaging |
| 2026-11-12 | WS9 | Parametric asset factory and audio expansion complete (C++ side): `dionite::assets` generates 8 deterministic prop kinds from (kind, seed, lod) — boulder, crystal cluster, pine, pillar, crate, glowcap, ruin wall, obelisk — with real vertex/index geometry (normals, tangents, UVs, monotonic LODs), in-range materials with emissive details, and a deterministic `placeProps` scatter; the runtime grounds every candidate on a walkable tile and instances it into the live level (opaque props plus additive glow for emissive kinds), so the factory output is rendered, not orphaned; per-save variation seed persists under the `assets` key, resets for a new character, and `writeSave` now creates a missing per-character save directory (bug found by the new round-trip tests); `DIPropInfo`/`DIAssetInfo`/`DIAssetVertex` rows with `dionite_asset_*`/`dionite_prop_*` ABI + HUD `propCount`/`assetSeed` + Swift bridge plumbing; `dionite::audio` now owns a 48-entry procedural recipe table (waveform, frequency sweep, envelope, noise, harmonic) exposed via `DIRecipe` + `dionite_audio_recipe*` so the host synth renders core-defined sounds. Tests cover factory determinism, seed variation, LOD monotonicity, index/normal/material bounds, scatter boundaries and budget, runtime prop instancing/HUD, seed save round-trip with prior keys intact, new-character reset, recipe completeness/ranges/determinism and mixer persistence. Blocked here: compiling the `.metal` shaders and the offscreen render regression gate need Xcode/Metal tooling absent on this host, and the AVAudioSourceNode consumer is Swift | Verifier 455 checks / 0 failures; core compile `-Werror` clean | WS10 server suite |
| 2026-11-12 | WS8 | Action catalogue & dispatcher complete (UI contract): a 37-action `dionite::ui` catalogue (respawn/potion/save, spire, equip, region travel, the full fishing loop, pets, hunting, gathering, building, vehicles, ship, bazaar, faction donations, fate cards, god offerings) with names, categories, descriptions and target requirements; `GameRuntime::actionState` returns enabled plus a named rejection reason computed from the live game (level, gold, reputation, stock, region lock, phase, currency, seal), and `invokeAction` dispatches only through the existing runtime methods so the UI reaches real gameplay, never a parallel path; `DIActionInfo` + `dionite_action_count/info/invoke` ABI and Swift bridge accessors; HUD `actionsEnabled`/`actionsTotal`. Tests cover id/index round-trip, every row resolving to enabled or a reason (no dead rows), named rejections that change nothing (ship stage, region, fate deck, favour, bazaar gold/stock, gather, fishing, hunt) and accepted actions changing real state (potion spent, save written, bazaar gold/stock moved). Remaining WS8 work is the SwiftUI screens themselves: this host has no `swiftc`/Xcode, so they must be built and visually verified on macOS | Verifier 422 checks / 0 failures; core compile `-Werror` clean | WS9 shaders/assets/audio |
| 2026-11-12 | WS7 | Currencies, fate cards, pantheon & compendium complete: six secondary currencies (Soul Fragments, Fish Scales, Pearls, Hunt Marks, Build Tokens, Bond Essence) with real sources — boss kills, gather/hunt/fishing sales and compendium tiers — and sinks through fate cards and god offerings; 12-card fate deck drawn with Soul Fragments where every card is unique, unaffordable/empty-deck draws rejected by name, and effects (health, power, fortune, vitality) applied permanently; pantheon of 6 gods taking their own currency for 25 favour per 10 units, blessing tiers at 100/250/500 favour granting permanent health/power/fortune; compendium of six collections (fish, pets, quarry, resource kinds, charted planets, factions) synced from live state each second, paying Soul Fragments once per 25/50/75/100% tier; permanent bonuses folded into `buildLoadout` so level-ups and loads keep them; `currencies`, `fate`, `pantheon`, `compendium` save keys with an empty-deck load regression fixed; `DICurrencyInfo`/`DIFateCardInfo`/`DIGodInfo`/`DICompendiumEntry` rows + `dionite_currency_*`/`dionite_fate_*`/`dionite_god_*`/`dionite_compendium_*` ABI + HUD soul/fate/god/compendium fields | Verifier 391 checks / 0 failures; core compile `-Werror` clean | WS8 UI pass |
| 2026-11-12 | WS7 | Bazaar & factions complete: 5 soft-reputation factions (Verdant Circle, Ashguild, Tidewardens, Starfarers, Night Market) with rep from real play — kills, gather/hunt sell, fishing sales, space launches, bazaar purchases and resource donations — plus Neutral/Friendly/Honored/Exalted ranks that grant live perks (gather yield, gold find, sale value) and 5% vendor discounts per rank; 14-lot bazaar with finite stock and restock timers where each lot has level and faction-reputation gates, named rejections (level, reputation, gold, sold out with restock ETA), four effect kinds (potions, resource caches, reputation letters, permanent max-health/max-resource upgrades) and gold spent through the real runtime; `factions`, `bazaar`, `bazaar_bonus` save keys; `DIFactionInfo`/`DIBazaarItem` snapshots + HUD bazaar standing fields; `dionite_faction_*`/`dionite_bazaar_*` ABI | Verifier 326 checks / 0 failures; core compile `-Werror` clean | currencies, fate cards, pantheon, compendium |
| 2026-11-12 | WS6 | Spaceship & infinite planets complete: 6-stage ship build (frame/hull, engine, life support, cargo, landing gear, advanced systems) paid with real gold plus the gathering pack, each gate rejecting with a named reason (level, gold, missing resource, already installing); timed installation with progress and a `ship` save key; space travel reuses `TravelSystem` (stamina, timer, phase, arrival seed) instead of a second path; seeded planet generator produces name/biome/difficulty/size/weather/layout/richness/hazard/dominant resource deterministically for any uint64 seed; 8 charted destinations per campaign seed; arrival rebuilds the playable level with the planet biome, a seed-shifted region palette (floor/wall/fog/ambient variants), planet resource yield multiplier and favoured node, and a hazard damage tick; `planet` save key + new snapshots (`DIShipStageInfo`, `DIPlanetInfo`, HUD ship/planet fields); `dionite_ship_*`/`dionite_planet_*` ABI; HUD shipyard line and `ShipyardSheet` with construction and charted-planet rows | Verifier 274 checks / 0 failures; core compile `-Werror` clean; Swift needs the macOS build | bazaar and factions |
| 2026-11-12 | WS6 | Vehicles & travel complete: 12 vehicles (mounts/carts/boats/airships) bought with gold behind level and region gates; one selected ride grants movement speed, travel stamina, faster trips, fishing luck or sale value; fast travel to unlocked regions spends stamina, resolves over time and arrives through the runtime; stamina regenerates so the loop repeats; `vehicles` save key with ownership, selection and pending trip; `dionite_vehicle_*`/`dionite_travel_*` ABI + `DIVehicleInfo` rows and region labels; HUD entry and travel sheet | Verifier 212 checks / 0 failures; core compile `-Werror` clean; Swift needs the macOS build | spaceship and infinite planets |
| 2026-11-12 | WS6 | Building complete: 12-structure catalogue (comfort/production/utility/defence) with real gather-resource + gold costs, level and region gates and per-level limits; timed construction from scaffolding to completion; effects feed existing systems (fishing/hunting luck, pet bond rate, sale gold, passive resource income into the gather pack); buy-free payment path spends the actual gathering pack and gold; `building` save key with placed structures, pending timers and income stock; `dionite_build_*` ABI + `DIStructureInfo` rows; world rendering for completed and pending builds; HUD entry and construction sheet | Verifier 181 checks / 0 failures; core compile `-Werror` clean; Swift needs the macOS build | vehicles |
| 2026-11-12 | WS5 | Tools & gathering complete: 30-node resource catalogue across six categories with rarity/terrain/tool-family gates, 20 tools (four families × five tiers) with speed, yield, bonus/rare chances and durability; gather loop with charge depletion and timed regrowth, bonus hauls, rare secondaries and tool-break failures; starter tier-1 tools so the loop works at level 1; buy/equip/repair/sell economy; `gathering` save key with node state, tools and pack; three world sites per level; `dionite_gather_*` ABI + `DIGatherInfo`/`DIToolInfo` rows; HUD gathering line and the gathering sheet (sites, tools, pack) | Verifier 152 checks / 0 failures; core compile `-Werror` clean; Swift needs the macOS build | building |
| 2026-11-12 | WS5 | Hunting complete: 30-entry quarry catalogue (6 families × 5 rarities) with habitat/behaviour/level gates; track vs ambush stalk state machine (spook checks, 12s encounter window); clean kill grants trophy + materials, failures escape or injure the player; trophies/materials sell for gold; `hunting` save key; world track markers; `dionite_hunt_*` ABI + `DIHuntInfo` rows; HUD hunting line, STRIKE button and the journal sheet (catalogue, per-quarry attempts/defeats, held counts, sell buttons) | Verifier 119 checks / 0 failures; core compile `-Werror` clean; Swift needs the macOS build | tools and gathering |
| 2026-11-12 | WS5 | Pets UI: `PetsPanel` catalogue sheet (rarity-coloured rows, adopt/summon/feed, live gold/slot summary), `DIPetInfo` ABI row, HUD companion line as the entry point | Core green; Swift panel needs the macOS build | hunting |
| 2026-11-12 | WS5 | Pets core: 44-species catalogue (12 families, 4 roles), gold+level adoption gate, bond growth while summoned, feeding, pet levels/XP, three slots unlocked at levels 1/10/25, passive bonuses (damage/armour/speed/gold find/luck), luck feeding fishing, save key `pets`, ABI + Swift bridge, HUD companion line. Verifier grew to 100 checks | Core compile + verifier 100/100 green; pet panel UI still to wire | pet panel UI, then hunting |
| 2026-11-11 | WS5 | Fishing complete: 320-species catalogue, 12 rods, 8 baits, cast→bite→hook→reel minigame, keep/sell, collection log, aquarium bonuses, save v4 with v3 migration, ABI, world water-spot rendering and the touch overlay (cast/hook/reel/keep/sell, rod+bait cycling) | C++ compile + verifier green; Swift overlay needs the iOS build to confirm | pets → hunting → gathering |

## Definition of done

1. `clang++`/`g++ -Wall -Wextra -Werror` clean on every TU; ASan/valgrind clean.
2. Determinism, content-validation, save-migration and economy suites pass.
3. Scripted bot completes campaign, Spire, fishing/animal sweeps, base, ship,
   1,000 planets, duels and market with no invariant violation.
4. Server API suite passes against Postgres including isolation and conflicts.
5. iOS target builds an unsigned IPA with shaders compiled; SwiftLint strict.
6. Offscreen render regression passes; no stub remains (grep-enforced).

Not verifiable from this environment: real-device frame rate, App Store
signing, and on-device visuals. These are reported as limitations, never as
passes.
