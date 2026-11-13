# Content pack validation report

Last updated: 2026-11-13

`assets/data/manifest.json` is the only entry point for content. Every pack it
declares is read and validated by `ContentDb` at boot; a missing pack, duplicate
stable ID, missing name or invalid array stops the boot with a named file and
array. No registry in this report falls back to a compiled table.

## Moved to validated JSON in this slice

| Registry | Pack / array | Rows | Notes |
| --- | --- | --- | --- |
| Fish species | `catalogues.json` / `fish` | 320 | Full deterministic catalogue; IDs, rarities, masks, weights, prices, colours and behaviour flags unchanged. |
| Fishing rods | `catalogues.json` / `rods` | 12 | Rod stats, unlock levels, specials and text. |
| Fishing baits | `catalogues.json` / `baits` | 8 | Family bias, rarity bonus, quantity and text. |
| Pets | `catalogues.json` / `pets` | 48 | Family, role, rarity, cost and passive package. |
| Hunting quarry | `catalogues.json` / `quarry` | 30 | Habitat, behaviour, region, trophies and rewards. |
| Gathering tools | `catalogues.json` / `tools` | 20 | Four families × five tiers; stats, durability and price. |
| Gathering nodes | `catalogues.json` / `nodes` | 30 | Six categories × five tiers; terrain, rare drop, region and regrowth. |
| Buildings | `catalogues.json` / `buildings` | 12 | Categories, costs, build times, perks and effects. |
| Vehicles | `catalogues.json` / `vehicles` | 12 | Mounts, carts, boats and airships with their bonuses. |
| Factions | `catalogues.json` / `factions` | 5 | IDs, descriptions, favoured loop and per-rank perk. |
| Bazaar stock | `catalogues.json` / `bazaar` | 14 | Lots, gates, restock rules and payloads. |
| Fate cards | `catalogues.json` / `fate` | 12 | Effects, values, costs and rarities. |
| Pantheon gods | `catalogues.json` / `gods` | 6 | Domains, offering currency and favour rate. |
| Compendium targets | `catalogues.json` / `compendiumTargets` | 6 | Targets are explicit content, including the historical pet target of 44 (the pet catalogue itself has 48 entries). |
| Compendium tier rewards | `catalogues.json` / `compendiumTiers` | 4 | Soul-fragment rewards at 25/50/75/100 percent. |
| Campaign biome presentation | `catalogues.json` / `campaignBiomes` | 5 | `BiomeRegistry` now loads fog/ambient colours, music, difficulty, enemy pool and loot boosts. |
| Item bases and affixes | `loot_tables.json` / `weapons`, `affixes` | 7 / 9 | `LootRoller` reads the same validated pack as the weapon registry instead of keeping a second hardcoded list. |
| Class starting weapon / player colour | `classes.json` / `classes[].startingWeapon`, `classes[].playerColor` | 5 | Boot validates every referenced weapon template; rendering and loadout read the class definition. |

The JSON is the source of truth for these tables. `src/Core/Content/CatalogData.h`
is a read-only view over the already validated documents, not a fallback: the
manifest and `ContentDb` still decide whether boot is allowed to continue.

## Deliberately code-bound (with reasons)

| Code-bound table | Location | Reason |
| --- | --- | --- |
| Campaign `RegionArt` (floor/wall/fog colours, mob names, boss titles) | `src/Game/GameRuntime.cpp` | The table is tied to the procedural campaign renderer (`DungeonMeshBuilder` palette, planet recolouring, boss flow). It is presentation plus boss-flow data rather than a standalone catalogue; moving it needs a renderer-facing schema and is separate from the gameplay registries above. |
| Enemy archetypes and skin mapping | `src/Game/GameRuntime.cpp` (`kArch`, `kArchSkin`) | Combat tuning consumed directly by spawn, AI and collision code; values are compiled behaviour (speed, size, range, HP/damage multipliers), not catalogue rows. |
| Region enemy roster / boss selection | `src/Game/GameRuntime.cpp` (`RegionArt::mob`, `boss`) | Roster names are bound to the campaign encounter flow and the same art row above. No quest, save or RNG decision reads them as an independent content ID. |
| Quest tracks | `src/Game/GameRuntime.cpp` (`setupQuests`) | Quests are generated from region progress (kill/boss/chest targets and reward formulas), not a fixed table. Moving them would introduce a quest-definition format that does not exist yet. |
| Socket / affix counts by rarity | `src/Loot/Items/ItemBase.h` (`socketsFor`, `affixesFor`) | Pure rule mapping used by the loot roller; the rarity rows themselves live in `loot_tables.json`. |
| Rarity display colours in the runtime | `src/Game/GameRuntime.cpp` (`kRarityColor`) | Renderer presentation constant; the canonical rarity definitions (weight, colour, sockets, affixes) live in `loot_tables.json`, but the runtime HUD uses packed colours. |

These entries stay in code intentionally and are listed here so there is no
unlisted hardcoding. They are candidates for a later content-schema slice; the
current slice does not change their values or the RNG paths that consume them.

## Determinism

The migration preserves catalogue order, stable IDs, numeric values, enum
indices and the RNG draw order. The verifier's 3,600-tick two-runtime comparison
still produces byte-identical `saveJson()` and `world().toJson()` output, and the
same seed still produces the same weather, world and gameplay result.
