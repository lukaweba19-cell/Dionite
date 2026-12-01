# Content pack validation report

Last updated: 2026-11-26

`assets/data/manifest.json` is the only entry point for content. Every pack it
declares is read and validated by `ContentDb` at boot; a missing pack, duplicate
stable ID, missing name or invalid array stops the boot with a named file and
array. No registry in this report falls back to a compiled table.

## Moved to validated JSON (cumulative)

| Registry | Pack / array | Rows | Notes |
| --- | --- | --- | --- |
| Armour bases | `items.json` / `armorBases` | 24 | Four slots × six tiers; slot, defence, level/region gate and primary stat. |
| Trinket bases | `items.json` / `trinketBases` | 12 | Rings and amulets at six tiers with their primary stat. |
| Gems | `items.json` / `gems` | 12 | Combat, defence, gathering and fishing stats; fuse tiers scale through `@N` socket ids. |
| Runes / runewords | `items.json` / `runes`, `runewords` | 12 / 7 | Runes socket individually; a word completes only in its authored first-N order. |
| Enchantments | `items.json` / `enchantments` | 8 | Five tiers each with an authored gold cost, applied to gear, tools and rods. |
| Socket rules | `items.json` / `socketRules` | 1 | Which gear kinds accept gems/runes and how many sockets tools and rods carry. |
| Fish species | `catalogues.json` / `fish` | 320 | Full deterministic catalogue; IDs, rarities, masks, weights, prices, colours and behaviour flags. |
| Boss fish | `catalogues.json` / `fish` | 40 | Forty legendary rows carry `boss: true`, boss difficulty and trophy metadata. |
| Fishing rods | `catalogues.json` / `rods` | 12 | Rod stats, unlock levels, specials and text. |
| Fishing baits | `catalogues.json` / `baits` | 8 | Family bias, rarity bonus, quantity and text. |
| Pets | `catalogues.json` / `pets` | 48 | Family, role, rarity, cost and passive package. |
| Hunting quarry | `catalogues.json` / `quarry` | 30 | Habitat, behaviour, region, trophies and rewards. |
| Gathering tools | `catalogues.json` / `tools` | 20 | Four families × five tiers; stats, durability and price. |
| Gathering nodes | `catalogues.json` / `nodes` | 30 | Six categories × five tiers; terrain, rare drop, region and regrowth. |
| Buildings | `catalogues.json` / `buildings` | 120 | Categories, costs, build times, perks and effects. |
| Vehicles | `catalogues.json` / `vehicles` | 18 | Mounts, carts, boats and airships with their bonuses. |
| Factions | `catalogues.json` / `factions` | 5 | IDs, descriptions, favoured loop and per-rank perk. |
| Bazaar stock | `catalogues.json` / `bazaar` | 14 | Lots, gates, restock rules and payloads. |
| Fate cards | `catalogues.json` / `fate` | 12 | Effects, values, costs and rarities. |
| Pantheon gods | `catalogues.json` / `gods` | 6 | Domains, offering currency and favour rate. |
| Compendium targets | `catalogues.json` / `compendiumTargets` | 6 | Targets are explicit content, including the historical pet target of 44 (the pet catalogue itself has 48 entries). |
| Compendium tier rewards | `catalogues.json` / `compendiumTiers` | 4 | Soul-fragment rewards at 25/50/75/100 percent. |
| Campaign biome presentation | `catalogues.json` / `campaignBiomes` | 5 | `BiomeRegistry` now loads fog/ambient colours, music, difficulty, enemy pool and loot boosts. |
| Item bases and affixes | `loot_tables.json` / `weapons`, `affixes` | 90 / 9 | `LootRoller` reads the same validated pack as the weapon registry instead of keeping a second hardcoded list. Weapon rows carry damage type, family, fire pattern and projectile shape. |
| Class starting weapon / player colour | `classes.json` / `classes[].startingWeapon`, `classes[].playerColor` | 12 | Boot validates every referenced weapon template; rendering and loadout read the class definition. |
| Campaign region art and rosters | `catalogues.json` / `campaignRegions` | 5 | Palette colours, fog/ambient/sun values, enemy colour slots, mob roster, boss names and ambient-audio IDs now load into `RegionArt`. |
| Enemy archetypes | `catalogues.json` / `enemyArchetypes` | 4 | Ranged flag, HP/damage/speed/size/range multipliers, colour-slot mapping and per-damage-type resistances. |
| Campaign quest tracks | `catalogues.json` / `campaignQuests` | 15 | Three explicit quests per region with stable IDs, objectives, targets and rewards. |
| Boss phase cadence and profiles | `catalogues.json` / `bossPatterns` | 5 sets | One profile per campaign region. Each row authors phase 1/2 pattern IDs and durations, attack sequence, cooldowns, damage, effects, projectile fans and repositioning. The runtime selects by region and falls back to region 0 if a row is absent. |
| Boss attack execution | `catalogues.json` / `bossPatterns[0].attacks`, `attackSequence` | 3 attacks | `slam`, `volley` and `advance` carry cooldowns per phase, damage multipliers, effect sizes/colours, trigger/radius, projectile spread/speed/radius/lifetime, reposition distances, shake and toast text. The sequence selects which attack a given RNG draw executes; the default `[slam, volley, advance]` preserves the old kind mapping exactly. |
| Boss contact and opening delays | `catalogues.json` / `bossPatterns[0]` | 1 set | Contact range/damage/cooldown, initial attack delay and phase-2 delay load from JSON. |
| Weapon roll rules | `loot_tables.json` / `lootRules` | 1 | Roll step order, base damage, damage per level, rarity damage bonus, affix level scale and no-repeat retry cap. The default order is `base, rarity, damage, sockets, affixes`, preserving the previous RNG sequence. |
| Weapon families and fire patterns | `loot_tables.json` / `weapons` | 90 | `weaponKind` names the ten families; `firePattern` selects `single`, `spread`, `piercing` or `explosive`; `pierce`, `projectileRadius`, `projectileLifetime`, `explodeDmg` and `explodeRadius` shape the projectile. Boot rejects unknown patterns, spread without pellets, piercing without pierce and explosive without blast stats. Longbow, Repeater Crossbow and Cinder Cannon add the three new families; the original seven templates keep their values and unauthored patterns default to single. |
| Charms / special perks | `loot_tables.json` / `charms` | 40 | Weapon-attached perks with validated effect kinds (`damagePercent`, `penetration`, `pierce`); unknown ids, kinds, damage types, weapon references, duplicate ids, empty effects and out-of-range magnitudes fail boot by name. |
| Planet naming and traits | `catalogues.json` / `planetNaming` | 1 | Prefix, mid, suffix and trait arrays are validated at boot by `space::validatePlanetContent`; `PlanetGenerator` no longer compiles these text tables. |
| Special perks | `loot_tables.json` / `perks` | 60 | Six-slot milestone perks with stat effects and save persistence. |
| Skills | `catalogues.json` / `skills` | 300 | Twelve classes × 25 rows. Each row carries class, category, damage type, description, base damage, resource cost/generation, cooldown, cast time, radius, range and duration. `SkillLibrary` loads this array; the per-class C++ tables are deleted. |
| Skill behaviours | `skill_behaviours.json` / `behaviours` | 300 | One row per skill id with its cast verb (`projectile`, `nova`, `beam`, `chain`, `melee`, `dash`, `heal`, `shield`, `buff`, `dot`, `passive`) and every parameter that verb consumes. Boot validation (`SkillLibrary::validateBehaviours`) fails by skill id when a verb is unknown or a parameter is out of range. |
| Campaign layouts | `campaign_layouts.json` / `layouts` | 20 | One row per campaign area (5 regions × 4 stages): grammar (`warren`, `halls`, `ring`, `gauntlet`, `vault`), room target, room-size range, corridor width, extra treasure rooms and loops. `DungeonGenerator` consumes the row's `LayoutSpec`; boot validation requires all 20 areas. |
| Animals (tameable) | `catalogues.json` / `animals` | 60 (24) | Habitat, behaviour, combat stats, companion bonuses and tameable flags. `AnimalDatabase` validates every row by name. |
| Planet archetypes | `catalogues.json` / `planetArchetypes` | 40 | Authored biome, hazard, resource and encounter profiles; `PlanetGenerator` selects an authored row instead of generating only seeds. |
| Paragon boards / glyphs | `catalogues.json` / `paragonBoards`, `paragonGlyphs` | 1 / 7 | Board nodes, gates, stat effects and glyph sockets; runtime allocation, respec and socket actions load and save this data. |
| Boss encounters | `catalogues.json` / `bossEncounters` | 3 | Arena props, intro/phase text, telegraph/VFX/SFX ids and phase mechanics drive `BossEncounterDriver`. |
| Rarity socket/affix counts | `loot_tables.json` / `rarities` | 6 | `socketsFor`/`affixesFor` read the validated rarity rows; no parallel rule array. |
| Runtime rarity colours | `loot_tables.json` / `rarities` | 6 | HUD colours parse the same validated rarity rows. |
| Rarity roll weights | `loot_tables.json` / `rarities` | 6 | Base weights and luck coefficients come from JSON; draw order and fallback are unchanged. |

The JSON is the source of truth for these tables. `src/Core/Content/CatalogData.h`
is a read-only view over the already validated documents, not a fallback: the
manifest and `ContentDb` still decide whether boot is allowed to continue.

## Engine verbs (not content tables)

The remaining code is the implementation of a verb, not a hardcoded content
row. The data chooses which verb runs, when it runs and every numeric parameter:

| Engine code | Why it stays in code | Data form it already accepts |
| --- | --- | --- |
| `GameRuntime::updateBoss` attack branches | `slam`, `volley` and `advance` have different side effects (area effect, fan of projectiles, teleport-and-hit). A generic data VM for arbitrary effects would be a larger engine feature. | `kind` selects an existing verb; `attacks` supplies all parameters, and `attackSequence` supplies selection order. Adding a fourth verb needs a new branch, then its data row. |
| `LootRoller::rollWeapon` step interpreter | The five roll steps have different dependencies (rarity before damage/sockets/affix counts, affix pool construction before affix draws). A generic RNG command list would replace typed item assembly. | `rollOrder` selects and orders the existing steps; `lootRules` supplies every coefficient and the retry cap. Adding a step needs a new branch, then its data row. |

No gameplay table from the previous code-bound list remains in C++. The status
list above is the complete moved set; the only retained code is the verb
implementation described here.

## Determinism

The migration preserves catalogue order, stable IDs, numeric values, enum
indices and the RNG draw order. The verifier's 3,600-tick two-runtime comparison
still produces byte-identical `saveJson()` and `world().toJson()` output, and the
same seed still produces the same weather, world and gameplay result.
