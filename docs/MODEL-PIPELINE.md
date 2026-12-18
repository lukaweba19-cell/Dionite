# Dionite 3D Model Pipeline

Every in-game object resolves to a real 3D model asset committed under
`assets/models/`. The assets are produced by a re-runnable, deterministic
Python pipeline (standard library only, no Blender needed) that reads the
content packs in `assets/data/*.json` and writes one binary `.dmesh` file per
model plus `assets/models/manifest.json`.

## Regenerate the models

Single documented command, from the repository root:

```sh
python3 tools/build_models.py
```

The run takes about two seconds. It is deterministic (byte-identical output for
the same content packs) and deletes stale `.dmesh` files that are no longer
part of the catalogue. CI re-runs it and fails if the committed files differ
from a fresh run.

Pipeline files:

| File | Role |
|---|---|
| `tools/model_kit.py` | Geometry kit: boxes, cylinders, cones, spheres, gems, merging, transforms, RGB shading helpers |
| `tools/model_builders.py` | Character rigs (`build_humanoid`, `build_beast`), weapons, tools, fishing rods |
| `tools/model_world.py` | Props, resource nodes, gems, buildings, vehicles, ship stages and creatures (pets/animals/quarry) |
| `tools/build_models.py` | Reads the content packs, builds every model and writes `.dmesh` + `manifest.json` |
| `scripts/check_models.py` | Coverage check: enumerates every content entry and asserts its model exists, loads and carries the right parts |
| `scripts/ci/models.sh` | CI stage: determinism check + coverage check (job `models` in `ci.yml`) |

## Model library and runtime loading

`src/Rendering/ModelLibrary.h/.cpp` loads the manifest and every referenced
`.dmesh` at boot (cached per models directory). `GameRuntime::boot()` resolves
the models directory as `<contentDir>/../models` (so `assets/data` →
`assets/models`, and inside the iOS app bundle `assets/data` →
`assets/models`), then validates coverage: every content entry must have a
model and character models must carry the rig parts the runtime places.
Boot fails with a named `models: ...` error when the manifest is missing, a
model file is missing/corrupt, or any content entry has no model. There is no
silent fallback to primitives for content entries at boot.

Model part meshes are exposed to the host renderer through the C ABI
(`DIONITE_ABI_VERSION` 4):

- `dionite_model_count`, `dionite_model_info`, `dionite_model_find`
- `dionite_model_part_count`, `dionite_model_part_info`, `dionite_model_part_mesh`

Mesh ids `0..5` remain the six primitive meshes (terrain quads, decals and
effects); ids `6..63` are reserved; model part meshes use
`DI_MODEL_MESH_BASE (64) + global part index`, assigned in manifest order.
The iOS `GameRenderer` pulls model parts lazily through the ABI, uploads them
with the 52-byte vertex layout, and draws them with the existing instanced
pipeline. Vertex colour multiplies the instance tint; the per-vertex emissive
channel adds to the instance emissive.

## Binary format: `.dmesh` v1

All values are little-endian. One file holds every part of one model.

### Header (48 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `DMSH` |
| 4 | `uint32` | version (`1`) |
| 8 | `uint32` | part count |
| 12 | `uint32` | total vertices (all parts) |
| 16 | `uint32` | total indices (all parts) |
| 20 | `float[3]` | model bounds min x, y, z |
| 32 | `float[3]` | model bounds max x, y, z |
| 44 | `uint32` | reserved (`0`) |

### Part header (72 bytes each, `partCount` entries)

| Offset | Type | Field |
|---|---|---|
| 0 | `char[24]` | part name (NUL-padded) |
| 24 | `char[16]` | part role (NUL-padded: `main`, `torso`, `head`, `arm_l`, `arm_r`, `leg_l`, `leg_r`, `leg_bl`, `leg_br`) |
| 40 | `uint32` | vertex count |
| 44 | `uint32` | index count (multiple of 3) |
| 48 | `float[3]` | part bounds min x, y, z |
| 60 | `float[3]` | part bounds max x, y, z |

### Vertex (52 bytes each, `totalVertices` entries, all parts in order)

`float px, py, pz, nx, ny, nz, u, v, r, g, b, a, emissive` (13 floats).
Colours are `0..1`; `emissive` adds glow in the fragment shader.

### Index (`uint32` each, `totalIndices` entries, all parts in order)

Part-local vertex indices (`0 .. part.vertexCount-1`). Parts have at most
65,535 vertices so the host can widen to 16-bit index buffers.

## Rig conventions

- Humanoid models (player, 12 classes, enemies `grunt`/`brute`/`ranged`,
  5 bosses, 5 faction NPCs): 6 parts `torso`, `head`, `arm_l`, `arm_r`,
  `leg_l`, `leg_r`. Pivots: torso at the waist, head at the neck, arms at the
  shoulders (geometry hangs to about -0.62), legs at the hips (hang to -0.80).
  The runtime places each part with walk stride, bob, attack thrust, cast arm
  raise and tool swing offsets.
- Beast model (`enemy:stalker`): 6 parts `torso`, `head`, `leg_l`, `leg_r`
  (front hips), `leg_bl`, `leg_br` (rear hips), legs hang to -0.50.
- All other models are a single part named `main` with role `main`, base at
  y = 0 (ground) and real-world scale (about 1 unit = 1 metre).

## Content coverage

The manifest holds **514 models / 674 parts / 279,065 vertices / 257,054
triangles** (18 MB, 514 `.dmesh` files + `manifest.json`), one dedicated model
per content entry. Every model has its own geometry: builders vary structure
and detail per entity id (gem cut, creature markings/crest/proportions,
weapon and rod fittings, building kit, vehicle cargo, node cluster, character
belt charm), so no two `.dmesh` files share the same vertex geometry.

| Category | Key | Count | Dedicated models |
|---|---|---|---|
| Player | `player` | 1 | 1 |
| Classes | `class:<id>` | 12 | 12 |
| Enemies | `enemy:<id>` | 4 | 4 (stalker is the beast rig) |
| Bosses | `boss:<bossPatterns id>` | 5 | 5 |
| NPCs | `npc:<faction id>` | 5 | 5 |
| Weapons | `weapon:<id>` | 90 | 90 |
| Tools | `tool:<id>` | 21 | 21 (20 + the opening `tool:shovel`) |
| Fishing rods | `rod:<id>` | 12 | 12 |
| Props | `prop:<id>` | 25 | 25 (15 + 10 opening camp/town props) |
| Town NPCs | `townnpc:<id>` | 5 | 5 (humanoid rig: mara, aldric, brann, vex, elowen) |
| Opening mobs | `mob:<id>` | 2 | 2 (`mob:boar`, `mob:scavenger`) |
| Resource nodes | `node:<id>` | 30 | 30 |
| Gems | `gem:<id>` | 12 | 12 |
| Buildings | `building:<id>` | 128 | 128 (120 + 8 Oakhaven town buildings) |
| Vehicles | `vehicle:<id>` | 18 | 18 |
| Ship stages | `ship:<id>` | 6 | 6 |
| Pets | `pet:<id>` | 48 | 48 |
| Animals | `animal:<id>` | 60 | 60 |
| Quarry | `quarry:<id>` | 30 | 30 |

Props cover the 8 procedural prop ids (`boulder`, `crystal_cluster`, `pine`,
`pillar`, `crate`, `glowcap`, `ruin_wall`, `obelisk`), the 7 runtime props
(`shrine`, `banner`, `chest`, `brazier`, `portal`, `gold_coin`, `loot_bundle`)
and the 10 opening props (`camp_tent`, `camp_crate`, `signpost`,
`training_dummy`, `path_marker`, `dig_mound`, `dig_hole`, `town_gate`,
`town_well`, `town_lantern`).

## Opening slice models (Oakhaven)

The new-player opening slice (`assets/data/opening.json`) adds 26 bespoke
models, all built by dedicated code in `tools/model_town.py`,
`tools/model_world.py`, `tools/model_builders.py` and `tools/build_models.py`:

- **8 town buildings** (`building:town_*`, built by `build_town_building`): the
  columned `town_hall` with clock tower, the twin-awning `town_market`, the
  stone `town_forge` with glowing furnace and anvil, the timber
  `town_workshop` with roller door, hoist and fuel tank, the domed
  `town_archive` with telescope, two distinct cottages (`town_house_a` timber
  and plaster with dormer, `town_house_b` low stone with thatch hip roof and
  porch) and the three-bay `town_stable` with hay loft and weather vane.
- **5 town NPCs** (`townnpc:<id>`): full humanoid rigs with distinct spec
  colours, headgear, shoulders and packs for Mara the vendor, Aldric the
  warden, Brann the crafter, Vex the mechanic and Elowen the lore keeper.
- **2 tutorial mobs** (`mob:boar`, `mob:scavenger`): single-part creature
  models built by `build_creature` with their own family, colour and seed.
- **10 props** (`prop:camp_tent` … `prop:town_lantern`) plus the
  **`tool:shovel`** the player holds while digging soil mounds.

`scripts/check_models.py` requires every one of these ids and the existing
geometry-uniqueness rule covers them: no two of the 514 models share the same
vertex geometry.

### Dedicated models vs fallback

- **Dedicated models:** every entity listed above, i.e. all current content:
  player, all 12 classes, all enemies, all bosses, faction NPCs, all 90
  weapons, 20 tools, 12 rods, 15 props, 30 resource nodes, 12 gems, 120
  structures, 18 vehicles, 6 ship stages, 48 pets, 60 animals and 30 quarry.
  Runtime instances for these use model part meshes (`mesh >= 64`), including
  the third-person and first-person held weapon/tool, articulated characters,
  placed structures, pickups, chests, shrines, banners, portals, gathering
  nodes and open-world scenery.
- **Code-built primitive fallback:** the old primitive figure/prop builders
  remain in `GameRuntime.cpp` only as a documented safety net for a missing
  model or rig part. Boot-time coverage validation makes them unreachable for
  content entries. Primitive meshes are still used for terrain cells, decals,
  shadows, projectiles and other visual effects that are not content entities.
- **Not modeled (no content key):** spots/tracks (fishing spots, hunting
  tracks) and combat/ability effects stay procedural primitives.

## Dead 2D sprites removed

The 35 unused sprite PNGs (`hero_*`, `enemy_*`, `boss_*`, `prop_*`) were
deleted from `assets/art/`. The six surface slots the Metal renderer samples are
now seamless CC0 Poly Haven photo-scan PBR pairs: `ground_verdant.jpg`,
`ground_ashen.jpg`, `ground_crypt.jpg`, `ground_frozen.jpg`, `ground_sky.jpg`
and `wall_stone.jpg`, each with a matching `*_nor.jpg` tangent-space normal map
(leafy_grass, burned_ground_01, mossy_rock, snow_02, sandstone_cracks,
castle_wall_slates). `GameRenderer` binds the diffuse at texture 0 and the
normal map at texture 1 for each slot. No code references the removed sprites.

## Verification

- `python3 scripts/check_models.py` — enumerates all content entries, checks
  the manifest, parses every `.dmesh`, validates counts, bounds, finite
  vertices, colours, indices and rig roles; fails on any gap, orphan file or
two models with identical geometry.
- `sh scripts/ci/models.sh` — runs the pipeline and asserts determinism, then
  runs the coverage check. Wired as the `models` job in CI.
- `tests/core_verify.cpp` and `tests/abi_verify.cpp` assert the booted model
  registry (514 models, category counts, valid parts/indices), that runtime
  frames contain model-part instances, and that boot fails loudly when a
  content entry has no model or a model file is missing.
- `GameRuntime` boot fails by name on any missing or invalid model library.
