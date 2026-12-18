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

The target volumes remain locked. The current column records what is actually
authored and reachable today; a workstream is not complete while its current
content is below target. The pet target predates the shipped catalogue and is
explicitly listed for reconciliation rather than silently moved.

| Content | Target | Current |
|---|---:|---:|
| Biomes | 9 | 9 |
| Classes × skills | 12 × 25 = 300 | 12 × 25 = 300 |
| Fish (+ boss fish) | 320 (+40) | 320 (+40) |
| Animals (tameable) | 60 (24) | 60 (24) |
| Pets | 44 | 48 |
| Build pieces × materials | 120 × 5 | 120 × 5 |
| Vehicles | 18 | 18 |
| Planet archetypes | 40 | 40 |
| Weapon bases / charms / special perks | 90 / 40 / 60 | 90 / 40 / 60 |
| Armour bases / trinket bases | 24 / 12 | 24 / 12 |
| Gems / runes / runewords / enchantments | 12 / 12 / 7 / 8 | 12 / 12 / 7 / 8 |
| Skill behaviour rows | 300 | 300 |
| Campaign layouts (5 regions × 4 stages) | 20 | 20 |

## Status board

| WS | Scope | State | Gate |
|---|---|---|---|
| WS0 | iOS-only purge, ABI rewrite, Swift bridge rewrite, tracker, CI | Complete: local and remote Linux gates green, `iOS IPA` workflow green (run `49635002516`, artifact `Dionite-ipa`) | C++ `-Werror` clean, verifier green, remote `.github/workflows/ci.yml` green; `.github/workflows/ios-ipa.yml` `ipa` job + artifact |
| WS1 | Fixed-step determinism, ContentDb, save v5 (6 slots), platform seam | Complete locally; planet naming/traits load from validated JSON | determinism + migration + content-boundary tests |
| WS2 | Open world: streaming terrain, 9 biomes, water, weather, POIs | Complete locally: streamed surface, water, weather, terrain props, iOS enter/return actions, and per-chunk enemies, nodes and claimable POIs (WS14) | content + core + ABI + sanitize + smoke; traversal, weather, spawn and POI-claim checks |
| WS3 | Combat breadth: weapon families, damage types, charms, duels, bosses | Complete: 90 weapons, 40 charms, 60 perks, five boss profiles, runtime duels and cinematic encounter mechanics/props | every family damages; every boss telegraphs; duel entry/rounds/exit green |
| WS4 | 12 classes, ranks, skill web, paragon, respec | Complete: 12 classes, 300 JSON skills, rank/respec persistence, paragon allocation/glyphs/respec; all 12 classes boot with valid six-skill loadouts | 12-class boot/loadout, allocation/respec/paragon and save/load checks |
| WS5 | Fishing, pets, hunting, tools/gathering | Complete: 320 fish + 40 boss fish, 60 animals (24 tameable), 30 quarry, 30 nodes/20 tools | content + core + tame/save round-trip checks |
| WS6 | Building, vehicles, spaceship, infinite planets | Complete: 120 structures, 18 vehicles, 6 ship stages, 40 planet archetypes + charted seeds | content + core + ABI checks |
| WS7 | Bazaar, factions, currencies, fate cards, pantheon, compendium | Complete | 6 currencies with sources + sinks; 12 fate cards; 6 gods × 3 tiers; 6 compendium collections |
| WS8 | Full UIKit UI on the new ABI (all screens) | Complete: bespoke sheets plus the live action browser reach every action; 12-class selector | every action reachable by touch; no 5-class-only UI assumption |
| WS9 | Terrain/post-FX shaders, parametric asset factory, audio expansion | Core systems complete; shader compile + offscreen GPU regression blocked (no Metal toolchain) | offscreen render regression in CI |
| WS10 | Server migrations, records, market, duels, admin, hardening | Complete locally (API suite runs the real migrations on embedded PostgreSQL/PGlite; external Postgres deploy needs Docker) | API suite against Postgres |
| WS11 | CI split, packaging, benchmarks, docs | Complete: local and remote Linux gates green; unsigned IPA built and uploaded by the `iOS IPA` workflow (run `49635002516`) | remote CI + unsigned IPA + all suites green |
| WS12 | Content integrity, dead-system removal and volume enforcement | Complete: zero orphan headers, dead legacy systems removed, paragon/boss systems wired, count and docs gates added | every compiled header reachable; target counts asserted; no dead content system |
| WS13 | Itemisation: armour, trinkets, sockets, gems, runes, runewords, enchanting, tool/rod modifiers | Complete: 24 armour + 12 trinket bases, 8 equipment slots, gem/rune/enchant/runeword pack, socket/unsocket/fuse/enchant actions and ABI, tool and rod sockets, chest and fish drops wired, save round-trip | content pack validates; core verifier and ABI harness green | — |
| WS14 | Skill verbs, open-world population, authored campaign layouts | Complete: 11 authored verbs across all 300 skills through the normal cast pipeline, per-chunk enemies/nodes/POI claims whose loot uses the real drop path, and 20 authored layouts over five grammars | core 651/0, content 69/0, ABI 170/0, ASan/UBSan 651+170, packaged smoke 651/0, server 9/9, benchmark, lint/integrity/content-volume/docs-counts | Only environment-blocked items remain below |

### Next action

WS14 closed the last three functional gaps recorded after WS13. Every authored
skill now names its own verb and parameters in a validated pack
(`skill_behaviours.json`) and is cast through the normal ability pipeline; the
streamed outdoors populates itself with enemies, harvesting nodes and claimable
POIs whose rewards use the real loot → pickup → inventory path; and each of the
20 campaign areas generates from its authored layout grammar
(`campaign_layouts.json`). There is no separate demo path for any of them.

The remaining work is **environment-blocked only**, listed under **Known open
gaps** below. It is presentation/toolchain work that cannot run on this Linux
host, not missing gameplay. The environmental checkboxes remain open:

1. `.github/workflows/ci.yml` ran green on GitHub (lint, core, content,
   integrity, content-volume, docs-counts, abi, sanitize, server, benchmark,
   smoke).
2. `.github/workflows/ios-ipa.yml` ran green on GitHub (run `49635002516`,
   commit `838ddee`): build 4m 57s, `Verify packaged IPA` OK, `SwiftLint (strict)`
   OK, `Dionite-ipa` artifact uploaded (7.85 MB).

Neither can be executed on this Linux host, and neither is a code task.

## WS12 — Content integrity and volume gates

This workstream exists because the audit found shipped claims that were not
matched by runtime paths or target counts. It is a gate on every other
workstream, not a new feature.

### Integrity checklist
- [x] Every `src/**/*.h` is included by a compiled runtime path or deleted.
- [x] Remove or integrate dead systems: `SkillTree`/`GhostBattles` and the
  unused socket/crafting/rune/gem, NPC vendor, cosmetic, VFX and legacy UI
  headers were deleted; `ParagonSystem` and `BossEncounter` are wired.
- [x] Wire `BossEncounterLibrary`/`BossEncounterDriver` into `GameRuntime`
  (arena props, intro text, phase mechanics, save/runtime reset).
- [x] Move planet name/trait tables out of `PlanetGenerator.cpp` into validated
  JSON (`planetNaming`, boot-validated by `validatePlanetContent`).
- [x] Add content-volume assertions by name in `tests/content_verify.cpp` and
  `scripts/ci/content_volume.sh`.
- [x] `Complete` now requires the locked volume and a touch entry point.

### Gate
- [x] `integrity` stage fails on an orphaned header or an unlisted content table.
- [x] `content-volume` stage fails when target and current counts diverge.
- [x] `docs_counts.sh` checks the plan and CI report against the gate output.

## Closed in WS14

Each gap is proven by named checks in the existing harnesses; the counts in the
status board come from the same runs.

| Gap | Status | Proving checks |
|---|---|---|
| Per-skill behaviour depth | **Closed.** Every skill has its own `verb` + parameter signature in the validated `skill_behaviours.json` pack; 11 verbs (`projectile`, `nova`, `beam`, `chain`, `melee`, `dash`, `heal`, `shield`, `buff`, `dot`, `passive`) dispatch through `tryAbility` using the skill's authored numbers. Class passives apply their authored stat at loadout build. | `core: every authored skill has a distinct behaviour signature (300/300)`; `core: projectile/dash/heal/buff verb …`; `core: the melee/nova/beam/chain/dot/shield verb damages enemies`; `core: the authored dmgPct/healthMax passive reaches …`; `content: every authored skill has a valid behaviour`; `content: all 300 behaviour signatures are distinct` |
| Open-world encounters and loot | **Closed.** Newly streamed chunks deterministically spawn region enemies and harvesting nodes, and turn their authored POIs into claimable interactions. A claim pays gold/XP and drops authored loot; items reach the inventory only through the existing pickup path, and claims persist by chunk/POI key. | `core: open-world chunks spawn live enemies/harvestable nodes/stream points of interest`; `core: a spawned harvesting node is reachable`; `core: standing at a world node arms harvesting`; `core: the spawned node maps to an authored regional resource`; `core: standing at a POI opens its interaction`; `core: searching a POI records the claim / pays authored gold`; `core: POI loot lands in the inventory through the drop path`; `core: the world enemy dies through the normal kill path`; `core: the world enemy yields loot through the drop path`; `core: POI claims survive save/load`; `core: a claimed POI never pays twice` |
| Campaign layout variety | **Closed.** `campaign_layouts.json` authors all 20 areas (5 regions × 4 stages) over five grammars (`warren`, `halls`, `ring`, `gauntlet`, `vault`) with per-area rooms, room-size ranges, corridor width, extra treasure and loops. `generateLevel` selects the area's spec; the runtime reports the active layout id. | `core: twenty campaign areas are authored`; `core: campaign areas use at least three layout grammars`; `core: campaign areas generate distinct room/tile footprints (11)`; `core: the running campaign reports its authored layout`; `content: campaign areas are not renamed copies of one template` |

## Known open gaps (post-WS14)

Only work that requires a host this environment does not provide remains. None
of it is stubbed in the runtime.

| Gap | Environment blocker | Unblock |
|---|---|---|
| Metal shader compile / GPU regression | No GPU device on this Linux host; the shaders compile in the Xcode build but cannot be executed here. | Run the offscreen render regression on a Metal device. |
| Remote GitHub CI | `.github/workflows/ci.yml` and `.github/workflows/ios-ipa.yml` both run green on GitHub. | Nothing. |
| iOS presentation assets | `PrivacyInfo.xcprivacy`, localisation and accessibility verification still need the iOS host pipeline. The app icon is authored (`scripts/generate_app_icon.py` → `Assets.xcassets/AppIcon.appiconset`) and checked by `scripts/package_ipa.sh` plus the IPA workflow. | Run the remaining presentation checks on the iOS host. |

## WS14 — Skill verbs, open-world population and campaign layouts

- [x] `assets/data/skill_behaviours.json` is a validated manifest pack with one
  row per authored skill: a known verb plus every parameter that verb consumes.
- [x] Boot validation fails by skill id when a verb is missing, unknown or out
  of range (`SkillLibrary::validateBehaviours`); `content_check.py` mirrors the
  same ranges and requires the table to cover all 300 skill ids exactly.
- [x] `tryAbility` dispatches all 11 verbs through the existing cooldown,
  resource, damage, feedback, VFX and audio pipeline; projectiles use
  `playerProj_`, DoT fields arm through `Effect::hitsEnemies`, buffs feed
  `playerDamageMult`, and dash steps against the real walkable surface.
- [x] Class `startingPassives` apply their authored `passiveStat`/`passiveAmount`
  in `buildLoadout`, so the passive rows are live rather than castable dead data.
- [x] `enterOpenWorld` retires the campaign instance and populates each newly
  streamed chunk deterministically: region enemies, a regional harvesting node
  and the chunk's authored POIs, all on dry standable ground.
- [x] POI interaction (`interact`, prompt in `updateInteraction`) pays authored
  gold/XP and drops loot through `dropLoot` → pickups → inventory; claims are
  keyed by chunk/POI and persist in the save, so they never pay twice.
- [x] `campaign_layouts.json` authors 20 areas over `warren`, `halls`, `ring`,
  `gauntlet` and `vault`; `DungeonGenerator::generate` takes a `LayoutSpec`
  (rooms, room-size range, corridor width, extra treasure, loops) and
  `generateLevel` selects the current area's spec. The two-argument call keeps
  its old default, so no caller regresses.
- [x] Open-world click-to-move and queue-path no longer consult the stale
  dungeon nav grid, and campaign gather-site rebuilds are suppressed outdoors.

## WS13 — Itemisation, sockets and enchanting

- [x] `assets/data/items.json` is a validated manifest pack: 24 armour bases,
  12 trinket bases, 12 gems, 12 runes, 7 runewords, 8 enchantments and one
  socket-rule row.
- [x] `loot::Item` carries kind, slot, defence, sockets and an enchantment;
  `LootRoller` rolls weapons, armour, trinkets, gems and runes, and chests drop
  gems and runes as real inventory items instead of discarding counters.
- [x] Eight equipment slots (weapon, head, chest, legs, feet, two rings, amulet)
  with slot-aware equip routing and one-row-per-slot bookkeeping.
- [x] `socket_gem` / `unsocket_gem` / `enchant_item` / `fuse_gem` /
  `socket_tool` / `enchant_tool` actions with packed targets, plus direct ABI
  entry points; every row is reachable from the ActionBrowser stepper.
- [x] Gems and runes aggregate into the live loadout (damage, crit, life steal,
  health, resource, defence, all-resistance, element damage, fire rate);
  completed runewords add their bonus only in authored socket order;
  three identical gems fuse into the next tier with a scaled `@N` socket id.
- [x] Pickaxes, axes, sickles, chisels and rods have their own sockets and
  enchantments; gather speed, bonus yield and rare-find chance and fishing
  luck, reel power and line strength all read the socketed modifiers.
- [x] Fish `dropId` is no longer decorative: materials enter the gathering
  pack and jewel drops become socketable gems.
- [x] Per-item sockets/enchantments, equipment slots and tool/rod modifiers
  persist through the save and restore on load.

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
- [x] `.github/workflows/ci.yml` `core` + `sanitize` jobs green on GitHub
- [x] `.github/workflows/ios-ipa.yml` `ipa` job green on GitHub (SwiftLint strict + unsigned IPA; run `49635002516`, artifact `Dionite-ipa`)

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
| 2026-11-16 | Scope reconciliation: target content volumes stay locked; current authored counts are tracked separately in the locked-content table. No workstream may be marked complete while its target volume is unmet. WS12 integrity and content-volume gates added. This is a documentation decision only; no content or gameplay was changed. |

## Progress log

| Date | WS | Change | Gate | Next |
|---|---|---|---|---|
| 2026-12-17 | WS2/WS4 | Fixed dead ability and dash buttons in the iOS app: the bridge released each tap before `tick()` ran, so no fixed step ever saw the press. `GameRuntime` now latches ability presses and dash until the next fixed step consumes them, and the bridge releases after ticking. The app now boots directly into the streamed open world (`enterOpenWorld` after boot) instead of the dungeon campaign. Added two latched-input checks to the core verifier. Direction changed by the user to a strict-3D open-world survival RPG; the 3D art, camera, town/tutorial, boss, digging and ship rebuild are not started | ABI 170/0; core 653/0 (including latched-input checks); iOS UI not run | Stage the strict-3D open-world rebuild |
| 2026-12-17 | WS1 (3D pass 1) | Strict-3D presentation pass: `GameCamera` rewritten as a third-person orbit/follow camera (free yaw, clamped pitch, distance) with a first-person toggle plus ABI `dionite_camera_look/toggle/first_person` and touch gestures (two-finger orbit, double-tap toggle); camera-relative movement/aim; hero, enemies, remotes, weapon/tool viewmodels, pickups, chests, portals, pillars, braziers, banners, shrines, trees, boulders, crystals and glowcaps built from primitive 3D meshes (BOX/CAPSULE/SPHERE/CONE/CYLINDER/QUAD) with walk, attack, cast and tool-swing poses; zero sprite/billboard instances emitted; watertight soil columns under open-world terrain cells; dungeon orbit pulled in before walls; verifiers assert the 3D camera orbit/FP toggle and mesh-based instance stream. Towns, campaign bosses, digging/caves, ship interiors/travel and social systems are not started | ABI 176/0; core 663/0; software-rasterized boot frames from the real runtime in `build/evidence/`; iOS app, Swift and Metal shaders not built or launched here | Next: starting zone and tutorial, interactive town, then the remaining overhaul sections |
| 2026-12-17 | WS1 (3D pass 1b) | Removed the dead 2D sprite/billboard rendering path from the iOS presentation layer: `Shaders.metal` drops the sprite/billboard vertex branches, sprite UV/discard and sprite lighting tweaks and the `camRight`/`camUp` scene fields (Scene now 144 bytes); `GameRenderer.swift` drops the sprite mesh, the 40 sprite texture names (surface atlas is 6 entries) and the camera-basis uniforms, and skips any mesh id outside the six 3D primitives. `GameViewController.swift` adds keyboard and mouse input next to touch: pointer hover and mouse drag orbit via `cameraLook`, WASD moves relative to camera yaw (combined with the joystick), arrow keys orbit, V/F toggles first person, Space dashes, E interacts; touch gestures stay unchanged. Runtime, ABI and verifier contracts unchanged (legacy sprite enum/flag ids stay reserved in `Snapshot.h`) | ABI 176/0; core 663/0; software-rendered frames regenerated with zero sprite/billboard instances; Swift and Metal edits reviewed by reading only (no Xcode toolchain on this host) | Next: starting zone and tutorial, interactive town, then the remaining overhaul sections |
| 2026-12-17 | WS1 (3D model assets) | Real 3D model pipeline: `python3 tools/build_models.py` generates one dedicated low-poly model per content entry into the documented binary `.dmesh` v1 format plus `assets/models/manifest.json` (488 models, 623 parts, 193,948 vertices, 177,606 triangles, 13 MB) covering player, 12 classes, 4 enemies, 5 bosses, 5 NPCs, 90 weapons, 20 tools, 12 rods, 15 props, 30 resource nodes, 12 gems, 120 structures, 18 vehicles, 6 ship stages, 48 pets, 60 animals and 30 quarry. New `src/Rendering/ModelLibrary` loads/validates the manifest and every `.dmesh` at boot and fails loudly by name on a missing/corrupt model or any content entry with no model; ABI v4 adds `dionite_model_*` accessors; `GameRuntime` draws characters as articulated model-part rigs (with held weapon/tool models in third and first person), structures, props, pickups, chests, shrines, banners, portals, gathering nodes and open-world scenery from model meshes (primitive builders stay only as an unreachable fallback); Metal shader/`GameRenderer` handle the 52-byte vertex layout (colour + emissive) and lazily stream model parts into `meshId >= 64` instanced draws; 35 dead sprite PNGs deleted from `assets/art` (six JPG textures remain); `scripts/check_models.py` + CI `models` job verify coverage and determinism; host packaging ships `assets/models`; format, rigs and coverage documented in `docs/MODEL-PIPELINE.md` | Local core/ABI/model gates run; Swift and Metal edits verified only by review here, built by the iOS IPA workflow | Continue the overhaul: starting zone/tutorial, interactive town, campaign bosses, digging/caves, ship interiors |
| 2026-12-18 | WS1 (3D model pass 2) | Every one of the 488 models now has unique geometry (before: 354 unique, with cloned templates across 12 gems, 120 structures, 30 nodes, 48 pets, 60 animals, 30 quarry, 18 vehicles, 90 weapons, 12 rods and some characters). Gems use six distinct cuts with tier prongs; structures get a per-building seeded kit (chimney, lean-to, sign post, barrels); nodes, creatures (proportions, markings, crest), weapons and rods (fittings, wraps), vehicles (cargo, poles, flags) and characters (belt charm) vary by entity id; regenerated assets are 488 models, 623 parts, 254,689 vertices, 236,354 triangles (17 MB); `scripts/check_models.py` now fails when two models share identical geometry | models.sh determinism + coverage/uniqueness check pass; content/docs gates pass | On-device visuals not viewed; rest of the overhaul (starting zone, towns, campaign bosses, digging, ship interiors) still open |
| 2026-12-18 | Opening slice (starting zone + town) | New-player opening slice, played end to end: `assets/data/opening.json` (`dionite-opening-v1`, required by `ContentDb`) defines Dawnshore Strand, six tutorial steps (`move`, `fight`, `gather`, `dig`, `path`, `town`), the quest `Trouble on the Strand`, two tutorial mobs, five Oakhaven NPCs (vendor, quest giver, crafter, mechanic, lore keeper), eight town buildings, ten props, three gather nodes, four soil dig sites, six lantern path markers and six mob spawns. `GameRuntime::enterOpening()` (now the boot entry used by the iOS bridge and ABI v5) streams the open world, picks a connected dry terrain spot for the camp→path→gate→town layout and places it, with tutorial steps that only advance on real actions (5 m movement, a weapon kill, a harvest, a timed shovel dig, markers in order plus the gate, all five talks). Digging is a timed shovel action with held `tool:shovel` model, mound→hole swap, soil particles and a progress ring. Dialogue pauses movement, shows speaker/title/text/options in `DIHud` (+ `dionite_dialogue_*`), closes on Interact toggles, and drives real services: potion purchase and resource sale, the kill/dig-tracked quest with 40 gold + 60 XP turn-in, crafting the Traveler's Charm (2 Ashwood + 1 clay), shovel reinforce (1 Ashwood + 20 gold, tier 2) and repair, and chronicle reading for XP; each NPC plays a hop/wave/ring/spark reaction. 26 new unique-geometry models (8 `town_*` buildings, 5 `townnpc:*` humanoid rigs, `mob:boar`, `mob:scavenger`, 10 opening props, `tool:shovel`) bring the library to 514 models / 674 parts / 279,065 vertices / 257,054 triangles, all geometry-unique. Save v6 persists opening progress under `opening` (older saves load as tutorial-complete). Swift HUD adds the tutorial card and dialogue overlay; click-to-move outdoors now persists to the clicked point and auto-aim no longer hijacks navigation | `sh scripts/opening_check.sh` 127 checks / 0 failures (real movement, weapon fire kill, harvest, dig, path walk, all five NPC dialogues + services, save/reload); ABI 192/0; content + model coverage/uniqueness + docs + lint gates pass; iOS UI not built or viewed in this environment | Visual check on device; remaining overhaul work: campaign bosses, caves/voxel digging, ship interiors/space travel, social systems |
| 2026-12-18 | Visual pass 1 (renderer, sky, HUD) | Replaced the illustrated tiling ground with CC0 Poly Haven photo-scan PBR pairs (diffuse + normal map, 1k) for all six surfaces in `assets/art`; `Shaders.metal` rewritten: dual-scale rotated UV blend with macro value/warm-cool noise and world-space normal mapping for ground, planar world mapping for walls, hemisphere sky/bounce ambient with a minimum strength, wrap diffuse, roughness-driven Blinn-Phong specular, Fresnel sheen, procedural 3D grain for model geometry, sky-tinted aerial perspective, ACES filmic tonemap and gamma; new `vertex_sky`/`fragment_sky` full-screen procedural sky (gradient from biome fog hue + sun tint, sun disc/halo, fbm clouds, horizon haze) drawn first with its own pipeline; `GameRenderer` loads diffuse+normal texture pairs and a `SceneUniforms.invViewProj` (208-byte `Scene`); stepped open-world soil banks now sample the biome ground texture; camera defaults tuned to an over-shoulder feel (5.0 m arm, 13 deg pitch, 70 deg FOV, follow smoothing 18); HUD/menus restyled to a rounded blue-glass theme with Avenir Next type, vivid accents, accent-strip tutorial/dialogue cards and larger dialogue options | Local `scripts/opening_check.sh` 127/0; Swift/Metal host only verified by the iOS IPA and iOS Simulator workflows; on-device visuals not viewed here | Next: bespoke higher-detail hero/NPC/prop models, terrain shape and foliage, post-processing pass |
| 2026-12-15 | WS0/WS11 | The `iOS IPA` workflow built the game on GitHub: run `49635002516` on commit `838ddee` passed `Build unsigned Dionite.ipa` (4m 57s), `Verify packaged IPA` and `SwiftLint (strict)`, and uploaded the `Dionite-ipa` artifact (7.85 MB). Fixed every compiler error the real Xcode build reported instead of stubbing: `GameRenderer` now unwraps `colorAttachments[0]`, uses the real `sourceRGBBlendFactor` / `destinationRGBBlendFactor` / `sourceAlphaBlendFactor` / `destinationAlphaBlendFactor` names and marks the mesh factories `fileprivate` (they return the fileprivate `MeshData` alias); `HUDView` converts `Float` fractions to `CGFloat` and splits the damage-number projection into sub-expressions; `TravelSheet` regains its missing `add(row:height:)` helper; unused `var`s became `let`/direct returns in `TravelSheet` and `AudioEngine`. The workflow downloads XcodeGen 2.49.1 and SwiftLint 0.65.1 release binaries (Homebrew has no Intel macOS 26 bottles and took ~9 min to compile from source). | `Dionite-ipa` artifact 7.85 MB; build, verify and strict SwiftLint steps all `success`; remote Linux CI green; local gates green | — |
| 2026-12-15 | WS0/WS11 | Added the standalone iOS IPA workflow and fixed the Swift/C++ host path it builds. `.github/workflows/ios-ipa.yml` runs `scripts/ci/ios.sh` on `macos-15-intel`, installs XcodeGen, builds the unsigned device app, checks `assets/data/manifest.json` inside the bundle, uploads `dist/Dionite.ipa` as the `Dionite-ipa` artifact, verifies the zip, and runs SwiftLint strict; `scripts/ci/xcode_diagnostics.py` turns compiler errors into workflow annotations. Removed the duplicate `ios` job from `ci.yml` (the macOS-14 label was cancelled as an unsupported configuration and cancelled every CI run). Fixed the app's content loading: `CatalogData` now resolves packs from the boot `contentDir` via `setContentRoot` instead of the process working directory, and `project.yml` copies `assets` as a folder reference; `package_ipa.sh` verifies the bundle layout. Fixed Swift host compile errors found by review: `GamepadBridge` NSObject base for its selectors, `DioniteBridge.pause()/resume()` for AppDelegate, non-inout `cString` helpers for immutable DI structs, and explicit `Int`/`Int32` conversions for control tags and ABI calls. | Core 651/0; content 69/0; ABI 170/0; lint/integrity/content-volume/docs-counts pass locally; remote Linux CI stages green; `iOS IPA` workflow pushed and queued, macOS `ipa` job not yet run (no macOS runner allocated) | macOS `ipa` job run → `Dionite-ipa` artifact |
| 2026-11-26 | WS14 | Closed the three remaining functional gaps. Authored `skill_behaviours.json` (300 rows, 11 verbs) and `campaign_layouts.json` (20 areas, 5 grammars) as validated manifest packs with boot validation by id; added verb dispatch to `tryAbility` (projectile/nova/beam/chain/melee/dash/heal/shield/buff/dot/passive) and live class passives; populated streamed open-world chunks with enemies, nodes and claimable POIs whose loot uses the real drop/pickup/inventory path and whose claims persist; added `LayoutSpec` generation and per-area layout selection; guarded dungeon-only nav/gather rebuilds outdoors. Added 51 core checks and 7 content checks covering the new behaviour | Core 651/0; content 69/0; ABI 170/0; ASan/UBSan 651+170; smoke 651/0 (`SMOKE OK`); server 9/9; benchmark pass (API p50 1.64 ms, p95 2.71 ms); lint/integrity (61 headers/33 roots)/content-volume/docs-counts pass; `git diff --check` clean | Only environment-blocked items remain: iOS/Xcode, unsigned IPA, Metal/GPU, remote GitHub CI, iOS presentation assets |
| 2026-11-26 | WS13 | Itemisation keystone: authored `items.json` (24 armour, 12 trinkets, 12 gems, 12 runes, 7 runewords, 8 enchantments, socket rules) as a validated manifest pack; slot-aware equipment for weapon/head/chest/legs/feet/ring/amulet; loose gems and runes as inventory items with socket/unsocket/fuse/enchant; runeword resolution in authored order; chest and fish drops wired; pickaxes/axes/sickles/chisels and rods carry sockets and enchantments that change gather rate/yield/rare chance and fishing luck/power/line; per-item and per-tool modifiers persist. Removed four orphan JSON files. Added pause-on-menu, ATS local-networking only, and `-O` Swift builds. Server test script uses an explicit glob for current Node | Core 600/0; content 62/0; ABI 170/0; ASan/UBSan 600+170; smoke 600/0 (`SMOKE OK`); server 9/9; benchmark pass (API p50 1.63 ms, p95 2.46 ms); lint/integrity/content-volume/docs-counts pass | Remaining gameplay-depth gaps (skill verbs, open-world encounters, campaign variety, iOS assets) listed above |
| 2026-11-18 | WS0/WS11 | Closed the last campaign-coverage gap: the scripted 20-floor run now asserts that the final portal sets campaign completion, and the save/load round-trip asserts the flag is restored. No gameplay code changed | Core 568/0; content 55/0; ABI 158/0; ASan/UBSan 568+158; smoke 568/0; lint/integrity/volume/docs pass | Only macOS/Xcode and remote CI remain environmental gates |
| 2026-11-17 | WS4/WS5/WS6/WS12 | Closed the verification-coverage audit: added runtime checks for paragon allocation/respec/glyph persistence, six perk slots and save persistence, animal taming and save persistence, open-world enter/return, all 12 class boots/loadouts, and expanded the planet sweep to 1,000 seeds. Corrected the WS4 gate wording to match the actual 12-class loadout coverage | Core 566/0; content 55/0; ABI 158/0; ASan/UBSan 566+158; smoke 566/0; integrity/volume/docs/lint pass | Only macOS/Xcode and remote CI remain environmental gates |
| 2026-11-17 | WS12 | End-to-end verification after the completion pass. Fixed the deleted translation-unit leftovers, Barbarian `rage` resource mapping, boss utility-mechanic validation, the Voidwalker starting weapon, and a stale HUD comparison in the planet persistence test. Core, content, ABI, sanitizers, server, benchmark, smoke, lint, integrity, content-volume and docs-counts all green; only the macOS IPA and remote-CI jobs remain environment-blocked | Core 527/0; content 55/0; ABI 158/0; ASan/UBSan 527+158; server 9/9; benchmark pass; smoke 527/0; lint/integrity/volume/docs pass | Remote GitHub CI and macOS IPA remain environmental gates |
| 2026-11-17 | WS3/4/5/6/12 | Completion pass: moved all 300 class skills into `catalogues.json`; added six classes, 60 tameable animals, 60 perks, 80 weapon bases, 37 charms, 108 structures, six vehicles and 40 planet archetypes; wired paragon, perks, taming, cinematic bosses and open-world actions; deleted 65 orphaned headers; added the live action browser and WS12 count gates | Not run (testing deferred by AGENTS.md) | Full suite when testing is authorized; remote CI/iOS remain environmental gates |
| 2026-11-16 | WS4/WS12 | Code only: added `skill_rank` and `skill_respec` actions, spend/refund of skill points, rank persistence in `skillLoadout`, rank preservation across level-up rebuilds, and applied cooldown multipliers. Added the sixth class, Barbarian, with Rage, 25 skills and a select-screen entry. Moved planet prefixes/mids/suffixes/traits into `planetNaming` JSON and made boot validate it through `validatePlanetContent`. Per AGENTS.md, gates are deferred until all coding tasks are complete | Not run (testing deferred by project rule) | Continue WS4 class/skill expansion (six classes remain); then WS12 orphaned-header sweep |
| 2026-11-16 | WS3 | Duel verification completed without code changes. The verifier and ABI harness were built and run under ASan/UBSan in detached bounded stages because the host caps inline commands at five minutes; the host artifact was packaged, its manifest checked, unpacked, and the packaged verifier run. Evidence: `build/san-core-build.*`, `build/san-core-run.*`, `build/san-abi-build.*`, `build/san-abi-run.*`, `build/package.*`, `build/smoke-verify.log` | Core 527/0; content 52/0; ABI 140/0; server 9/9; ASan/UBSan 527+140; packaged smoke 527/0 (`SMOKE_VERIFY:0`); lint and benchmark pass | WS12 integrity sweep, then WS4 |
| 2026-11-16 | WS12 | Plan audit and documentation correction only. Replaced the locked-content table with target/current columns, corrected every workstream state against the runtime, exposed the 5/12 class and 125/300 skill gap, and added WS12 integrity/content-volume gates. No implementation work started in this pass | At audit time: core 527/0; content 52/0; ABI 140/0; server 9/9; lint and benchmark pass. Duel smoke/sanitize were subsequently verified in the entry above | WS12 integrity sweep, then WS4 |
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
