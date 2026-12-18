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
| `tools/model_builders.py` | Beast rig (`build_beast`), weapons, tools, fishing rods |
| `tools/model_hero.py` | Detailed humanoid builder (`build_humanoid`: face, layered clothing/armour, shaped limbs, gear) and bespoke opening mobs (`build_opening_mob`) |
| `tools/model_world.py` | Props (incl. foliage, rocks, fences, barrels, crates, lantern posts), resource nodes, gems, buildings, vehicles, ship stages and creatures (pets/animals/quarry) |
| `tools/model_town.py` | Eight bespoke Oakhaven town buildings |
| `tools/model_smooth.py` | Smooth-mesh toolkit: `lathe`, `loft`, `sweep`, `torus`, `ellipsoid`, Catmull-Rom spines, `subdivide` (Catmull-Clark), `warp`/`xform_geo`/`mirror_x`/`merge_geo`, and `bake()` (smooth or crease-split normals, metre UVs, vertex shading, material id) |
| `tools/model_import.py` | External model importer: OBJ (+MTL) and glTF/GLB (`load_obj_parts`, `load_gltf_parts`, `load_parts`) plus `find_override()` for per-model source overrides |
| `tools/model_sculpt.py`, `tools/model_sculpt_hero.py`, `tools/model_sculpt_boar.py`, `tools/model_sculpt_weapon.py` | Hand-sculpted reference models: the heroic knight (`player`, `class:crusader`), the rigged opening `mob:boar` and the held `weapon:oathblade` |
| `assets/models_src/` | Optional authored-model overrides: `<slug>.obj`/`.glb`/`.gltf` + optional `<slug>.json` sidecar (directory is created on demand) |
| `tools/build_models.py` | Reads the content packs, applies any authored override, builds every model and writes `.dmesh` + `manifest.json` |
| `scripts/check_models.py` | Coverage check: enumerates every content entry and asserts its model exists, loads and carries the right parts |
| `scripts/ci/model_pipeline.py` | Self-test: smooth toolkit winding/smoothness, OBJ/GLB round trip and override lookup, hero + boar + Oathblade reference-model thresholds |
| `scripts/ci/models.sh` | CI stage: determinism check + coverage check + pipeline self-test (job `models` in `ci.yml`) |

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
with the 56-byte vertex layout, and draws them with the existing instanced
pipeline. Vertex colour multiplies the instance tint; the per-vertex emissive
channel adds to the instance emissive; the per-vertex material id selects the
photo albedo + normal map pair sampled in the fragment shader (see
"Model materials" below).

## Binary format: `.dmesh` v2

All values are little-endian. One file holds every part of one model.

### Header (48 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `DMSH` |
| 4 | `uint32` | version (`2`) |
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

### Vertex (56 bytes each, `totalVertices` entries, all parts in order)

`float px, py, pz, nx, ny, nz, u, v, r, g, b, a, emissive, material` (14 floats).
Colours are `0..1`; `emissive` adds glow in the fragment shader; UVs are in
metres (each texture scales its UVs per material). `material` is an integer id
stored as a float:

| Id | Material | Texture pair | Textures/m | Roughness | Notes |
|---|---|---|---|---|---|
| 0 | none | — | — | 0.46–0.68 | emissive/unlit parts and primitives (procedural grain) |
| 1 | stone | `wall_stone.jpg` / `_nor` | 0.55 | 0.80 | masonry, plinths, rock-built walls |
| 2 | plaster | `mat_plaster_diff.jpg` / `mat_plaster_nor.jpg` | 0.45 | 0.86 | rendered walls, pale surfaces |
| 3 | wood | `mat_wood_diff.jpg` / `mat_wood_nor.jpg` | 0.65 | 0.72 | planks, beams, crates, barrels, fences, tool handles |
| 4 | roof | `mat_roof_diff.jpg` / `mat_roof_nor.jpg` | 0.55 | 0.74 | slate roof tiles, shingles, awnings |
| 5 | metal | `mat_metal_diff.jpg` / `mat_metal_nor.jpg` | 0.85 | 0.36 | armour, blades, fittings, lamp frames |
| 6 | fabric | `mat_fabric_diff.jpg` / `mat_fabric_nor.jpg` | 1.20 | 0.90 | clothing, cloaks, tents, banners, awnings |
| 7 | leather | `mat_leather_diff.jpg` / `mat_leather_nor.jpg` | 1.25 | 0.62 | skin, boots, belts, packs, hide |
| 8 | bark | `mat_bark_diff.jpg` / `mat_bark_nor.jpg` | 0.85 | 0.80 | trunks, branches, roots |
| 9 | leaves | `mat_leaves_diff.jpg` / `mat_leaves_nor.jpg` | 0.55 | 0.78 | foliage, grass blades; wind sway + backlit translucency |
| 10 | rock | `mat_rock_diff.jpg` / `mat_rock_nor.jpg` | 0.40 | 0.85 | boulders, stone outcrops |
| 11 | dirt | `mat_dirt_diff.jpg` / `mat_dirt_nor.jpg` | 0.45 | 0.92 | soil banks (`DI_FLAG_TEXTURED` ground path) |

Builders set `mat=` on primitives; when omitted, `model_kit.classify_material`
derives an id from the vertex colour.

### Index (`uint32` each, `totalIndices` entries, all parts in order)

Part-local vertex indices (`0 .. part.vertexCount-1`). Parts have at most
65,535 vertices so the host can widen to 16-bit index buffers.

## Smooth sculpt route, importer and reference models

Alongside the primitive kit (`tools/model_kit.py`), models can be authored as
raw smooth geometry with `tools/model_smooth.py`:

- **Curved surfaces:** `lathe` (revolved profiles with Catmull-Rom
  `smooth_profile`), `loft` (superellipse or custom `section_fn(t)` swept along
a Catmull-Rom spine), `sweep` (variable-radius tubes along splines), `torus`,
`ellipsoid` and Catmull-Clark `subdivide`. Geometry is warped with `warp`
(folds, pleats, muscle/belly volumes, hand-sculpted faces) and placed with
`xform_geo`/`mirror_x`/`merge_geo`.
- **Baking:** `bake()` turns raw geometry into the 56-byte vertex stream with
  position-keyed smooth normals by default, optional `crease_deg` split
  normals, metre-scale UVs and a `color_fn(x, y, z)` vertex gradient so
  creases and highlights live in the mesh shading. It accepts quad/n-gon cages
  (for example straight from `subdivide`) and fan-triangulates them.
- **Reference sculpts:** `tools/model_sculpt_hero.py` hand-builds the hero as
  six rig parts: warped lathe breastplate with keel, emblem and gorget;
lofted pauldrons; a swept pleated cloak and mantle cowl; belt, buckle and
pouches; pleated tunic skirt, tassets and tabards; a sculpted face (nose,
  brow, eyes, ears, moustache, beard) inside an open-face helmet with cheek
  and nasal guards and a crest fin; lofted sleeves, couter, ridged vambraces
  and gloved hands with fingers; cuisses, knee cops, greaves and turned boots
  with straps. `tools/model_sculpt_boar.py` builds the boar's humped lofted
  body with belly sag, haunches, shoulder masses, a lofted head with nose disc,
  nostrils, lips, jaw, curved tusks, eyes with lids and brows, ears, a layered
  bristle mane (three flanking rows per side starting behind the ears) and
  tail tuft, four jointed legs bent at the knee / hock with calloused joints,
  fetlock tufts and cloven two-toe hooves with dewclaws, plus a studded
  leather collar and brass medallion. The boar is split into the six quadruped
  rig parts (`torso`, `head`, `leg_l`, `leg_r`, `leg_bl`, `leg_br`) around the
  `BOAR_RIG` pivots so the runtime can pose its limbs, head and torso; a neck
  stump buried in the chest keeps the head joined through the lunge. A dark
  woodland hide palette keeps the tan leather albedo from washing the boar out
  in full sun. `tools/model_sculpt_weapon.py` builds the Oathblade the Crusader
  hero holds: a diamond-section, fullered steel blade with a convex taper, a
  curved gold crossguard with leaf-tipped quillons and sapphire cabochons, a
  spiral-wrapped crimson grip with gold ferrules and a faceted pommel with
  gems; its origin is the grip centre, the blade runs along +Y leaning 14°
  outward (+X) so it clears the pauldron, the flat faces +Z, and the blade
  uses vertex-colour steel shading so it does not pick up the gold plate
  metal texture. The runtime's held-item placement shows it upright in hand.
  `build_models.py` uses these builders for `player`, `class:crusader`,
  `mob:boar` and `weapon:oathblade`; the other 523 models keep the existing
  builders and rigs.
- **Primitive shapes still come from the kit** for the other 523 models; the
  reference models keep the same rig roles (`torso`, `head`, `arm_l`, `arm_r`,
  `leg_l`, `leg_r` for the hero; the six quadruped parts for the boar; one
  `main` part for the held weapon), so the runtime's walk/attack/cast/hop/
  lunge/bite and held-item hooks drive them by rig role and pivot. The hero's
  arm/cast/attack offsets are kept small enough that the translation-only rig
  never opens a shoulder seam, and the held blade moves with the right hand.

### Loading models authored outside the kit

`tools/model_import.py` imports OBJ and glTF/GLB files directly into the same
`(verts, indices)` 14-float vertex stream:

- **OBJ:** `v`, `vt`, `vn`, triangle/quad/n-gon `f` (positive or negative
  indices), `o`/`g` groups, `usemtl` and basic `mtllib` colours.
- **glTF 2.0 / GLB:** node hierarchy with matrix or TRS transforms into model
  space, indexed/non-indexed triangle, strip and fan primitives, POSITION /
  NORMAL / TEXCOORD_0, all index component types, per-material
  `baseColorFactor` and material names; external, data-URI and embedded GLB
  buffers.
- **Rig roles:** group/node/mesh names matching a rig role (`torso`, `head`,
  `arm_l`, `arm_r`, `leg_l`, `leg_r`, `leg_bl`, `leg_br`, `main`) become parts
  with that role, so imported humanoids and beasts animate through the
  existing runtime rig. Other names fall into `main`.

To replace a model in the build, drop `assets/models_src/<slug>.(obj|glb|gltf)`
where `<slug>` is the model id with non-alphanumerics replaced by `_`
(`class:crusader` → `class_crusader`, `mob:boar` → `mob_boar`). An optional
`<slug>.json` sidecar can set `color`, `material`, `scale`, `unitsToMetres`,
`offset` and `rotate` (radians). `tools/build_models.py` checks for an
override for every model id before running the built-in builders and prints
an `IMPORTED OVERRIDES` summary.

## Rig conventions

- Humanoid models (player, 12 classes, enemies `grunt`/`brute`/`ranged`,
  5 bosses, 5 faction NPCs): 6 parts `torso`, `head`, `arm_l`, `arm_r`,
  `leg_l`, `leg_r`. Pivots: torso at the waist, head at the neck, arms at the
  shoulders (geometry hangs to about -0.62), legs at the hips (hang to -0.80).
  The runtime places each part with walk stride, bob, attack thrust, cast arm
  raise and tool swing offsets. `player` and `class:crusader` use the smooth
  reference sculpt; the other humanoids use `build_humanoid`.
- Beast model (`enemy:stalker`): 6 parts `torso`, `head`, `leg_l`, `leg_r`
  (front hips), `leg_bl`, `leg_br` (rear hips), legs hang to -0.50.
- All other models are a single part named `main` with role `main`, base at
  y = 0 (ground) and real-world scale (about 1 unit = 1 metre).
- `mob:boar` is the sculpted reference beast on the six-part quadruped rig
  (torso, head, four legs; 25k verts); the runtime hop stride poses the legs,
  head and torso and the bite lunge adds a forward/down head thrust.
- `weapon:oathblade` is the sculpted held reference weapon (one `main` part,
  22k verts, grip at the origin); the Crusader hero draws it in hand in
  third-person, first-person and preview renders, and it follows the right
  hand through walk, attack and cast poses.

## Content coverage

The manifest holds **525 models / 690 parts / 584,186 vertices / 657,098
triangles** (40 MB, 525 `.dmesh` files + `manifest.json`), one dedicated model
per content entry plus the Crusader's sculpted held `weapon:oathblade`. Every model has its own geometry: builders vary structure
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
| Weapons | `weapon:<id>` | 91 | 91 (90 loot templates + the held `weapon:oathblade`) |
| Tools | `tool:<id>` | 21 | 21 (20 + the opening `tool:shovel`) |
| Fishing rods | `rod:<id>` | 12 | 12 |
| Props | `prop:<id>` | 35 | 35 (15 + 10 opening camp/town props + 10 world-dressing props) |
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
(`shrine`, `banner`, `chest`, `brazier`, `portal`, `gold_coin`, `loot_bundle`),
the 10 opening props (`camp_tent`, `camp_crate`, `signpost`,
`training_dummy`, `path_marker`, `dig_mound`, `dig_hole`, `town_gate`,
`town_well`, `town_lantern`) and the 10 world-dressing props (`grass_tuft`,
`flowers`, `bush`, `tree_oak`, `tree_birch`, `rock_small`, `fence`, `barrel`,
`crate_stack`, `lantern_post`).

## Opening slice models (Oakhaven)

The new-player opening slice (`assets/data/opening.json`) adds 26 bespoke
models, all built by dedicated code in `tools/model_town.py`,
`tools/model_world.py`, `tools/model_hero.py` and `tools/build_models.py`:

- **8 town buildings** (`building:town_*`, built by `build_town_building`): the
  columned `town_hall` with clock tower, the twin-awning `town_market`, the
  stone `town_forge` with glowing furnace and anvil, the timber
  `town_workshop` with roller door, hoist and fuel tank, the domed
  `town_archive` with telescope, two distinct cottages (`town_house_a` timber
  and plaster with dormer, `town_house_b` low stone with thatch hip roof and
  porch) and the three-bay `town_stable` with hay loft and weather vane.
- **5 town NPCs** (`townnpc:<id>`): full detailed humanoid rigs
  (`build_humanoid`) with distinct spec colours, headgear, shoulder styles,
  packs, belt gear and faces for Mara the vendor, Aldric the warden, Brann the
  crafter, Vex the mechanic and Elowen the lore keeper.
- **2 tutorial mobs** (`mob:boar`, `mob:scavenger`): the boar is the
  hand-sculpted reference model from `tools/model_sculpt_boar.py` on the
  six-part quadruped rig (humped body, bristle mane, tusks, cloven hooves,
  studded collar; torso, head and four leg parts); the plumed scavenger is
  built by `build_opening_mob` (layered wings, curved neck, two-part beak and
  talons).
- **10 props** (`prop:camp_tent` … `prop:town_lantern`) plus the
  **`tool:shovel`** the player holds while digging soil mounds.

`scripts/check_models.py` requires every one of these ids and the existing
geometry-uniqueness rule covers them: no two of the 525 models share the same
vertex geometry.

### Dedicated models vs fallback

- **Dedicated models:** every entity listed above, i.e. all current content:
  player, all 12 classes, all enemies, all bosses, faction NPCs, all 90 loot
  weapons plus the sculpted `weapon:oathblade`, 21 tools, 12 rods, 35 props,
  30 resource nodes, 12 gems, 128
  structures, 18 vehicles, 6 ship stages, 48 pets, 60 animals, 30 quarry.
  All humanoids share the detailed 6-part humanoid rig (`player` and
  `class:crusader` use the smooth reference sculpt; the rest use
  `build_humanoid`: layered clothing, pauldrons, helmet/hood/hat/crown/horns/
  etc. headgear,
  face with eyes/brows/nose/mouth/ears, articulated arms with bracers and
  gauntlets, armoured legs with boots, backpack/tool belt/weapon) with specs
  that distinguish every archetype's silhouette and colour language.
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

## Model materials in the shader

`GameRenderer` binds the art pairs once per frame: ground slots at fragment
textures 0 (albedo) and 1 (normal), the 11 material pairs as arrays at
textures 2..12 (albedo) and 13..23 (normal), in the material-id order of the
table above. `Shaders.metal` `VertexIn` carries `material [[attribute(5)]]`
(offset 52 of the 56-byte vertex); `fragment_instanced` selects the pair by
material id for vertices with `material > 0.5`, samples with metre UVs times
the per-material scale, multiplies the vertex palette by the texture's chroma
and luminance detail, applies the normal map and per-material roughness and
specular strength, then feeds the same hemisphere ambient, sun light, warm
hero light, fog, ACES tonemap and gamma as the ground. Foliage (material 9)
also sways in `vertex_instanced` with a two-frequency gust driven by scene
time, instance phase and local height, and receives backlit translucency so
its brightness follows the sun colour.

## World dressing and shaped terrain

`GameRuntime::rebuildWorldGeometry` splits every 8 m chunk cell into 2x2 4 m
sub-tiles. Each sub-tile is a bilinear patch fitted to the height field
corners (`DI_FLAG_GROUND_SLOPE` with slope terms in `pad1..pad3`), displaced
in `vertex_instanced`, so the ground follows slopes, mounds and cliff edges.
Soil columns sit under each cell. Dressing is scattered per 8 m cell by a
deterministic hash with biome-density tables (verdant/forest high grass,
flowers, bushes and trees; frozen sparse grass and more rock; ashen heavy
rock; crypt sparse scrub; sky mixed), skipped in water and around Oakhaven;
the opening layout also places fence runs, lantern posts, barrels and crates.

## Surface art

The 35 unused sprite PNGs were deleted from `assets/art/`. The art directory
now holds seamless CC0 Poly Haven photo-scan PBR pairs: six ground/wall slots
(`ground_verdant`, `ground_ashen`, `ground_crypt`, `ground_frozen`,
`ground_sky`, `wall_stone`) and ten model materials (`mat_wood`, `mat_roof`,
`mat_plaster`, `mat_metal`, `mat_fabric`, `mat_leather`, `mat_bark`,
`mat_leaves`, `mat_rock`, `mat_dirt`), each with `_nor` tangent-space normal
maps. Poly Haven assets are CC0; the files are committed in `assets/art/`.

## Verification

- `python3 scripts/check_models.py` — enumerates all content entries, checks
  the manifest, parses every `.dmesh`, validates counts, bounds, finite
  vertices, colours, indices and rig roles; fails on any gap, orphan file or
two models with identical geometry.
- `sh scripts/ci/models.sh` — runs the pipeline and asserts determinism, then
  runs the coverage check. Wired as the `models` job in CI.
- `tests/core_verify.cpp` and `tests/abi_verify.cpp` assert the booted model
  registry (525 models, category counts, valid parts/indices/materials), that
  the hero has six detailed rig parts, the boar keeps its six-part quadruped
  rig, the Oathblade loads with dense curved geometry, the opening mobs are
  distinct models, that the animation previews hold simulated walk/attack/
  cast/trot/bite poses,
  the terrain emits 4 m slope-flagged sub-tiles with dressing instances, that
  runtime frames contain model-part instances, and that boot fails loudly when
  a content entry has no model or a model file is missing.
- `GameRuntime` boot fails by name on any missing or invalid model library.
