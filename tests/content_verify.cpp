// ============================================================================
// Dionite — ContentDb behaviour test.
//
// Proves the runtime content loader actually reads the manifest, validates the
// packs and fails by name on bad content instead of falling back to C++ tables.
// ============================================================================
#include "Core/Content/ContentDb.h"
#include "Combat/AI/BossEncounter.h"
#include "Combat/DamageType.h"
#include "Combat/Weapons/WeaponBase.h"
#include "Loot/Items/ItemMods.h"
#include "Progression/Skills/SkillLibrary.h"
#include "World/DungeonGenerator/CampaignLayouts.h"

#include <set>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const char* what) {
    ++g_checks;
    if (ok) {
        std::printf("  ok   %s\n", what);
    } else {
        ++g_failures;
        std::printf("  FAIL %s\n", what);
    }
}

} // namespace

int main() {
    using dionite::core::ContentDb;

    ContentDb db;
    std::string error;
    check(db.loadFromDirectory("assets/data", error), "content manifest and packs load");
    if (!error.empty()) std::printf("    error: %s\n", error.c_str());
    check(db.loaded(), "database reports loaded");
    check(db.classCount() == 12, "twelve classes load from JSON");
    check(db.biomeCount() == 5, "five campaign biomes load from JSON");
    check(db.worldLoaded(), "the streamed world pack loads");
    check(db.world()["biomes"].size() == 9, "nine open-world biomes load from JSON");
    check(db.world()["waters"].size() == 9, "the water catalogue loads from JSON");
    check(db.world()["pois"].size() == 9, "the POI catalogue loads from JSON");
    check(db.world()["weather"].size() == 6, "the weather catalogue loads from JSON");
    check(db.weaponCount() == 90, "ninety weapon templates load from JSON");
    check(db.classById("crusader") != nullptr, "class lookup by stable id works");
    check(db.classById("crusader")->value("baseHealth", 0.f) == 130.f,
          "class stats come from JSON");
    check(db.weaponById("rifle")->value("projectileSpeed", 0.f) == 800.f,
          "weapon stats come from JSON");
    check(db.classById("not_a_class") == nullptr, "unknown class id returns null");
    check(db.weaponById("pistol") != nullptr, "weapon lookup by stable id works");
    check(db.biomeById("ashen_wastes") != nullptr, "biome lookup by stable id works");
    check(db.catalogues().is_object(), "the lifestyle catalogue pack is retained");
    check(db.catalogues()["fish"].size() == 320 &&
          db.catalogues()["pets"].size() == 48 &&
          db.catalogues()["quarry"].size() == 30,
          "fish, pet and quarry catalogues load from JSON");
    check(db.catalogues()["tools"].size() == 20 &&
          db.catalogues()["nodes"].size() == 30 &&
          db.catalogues()["buildings"].size() == 120,
          "gathering and building catalogues load from JSON");
    check(db.catalogues()["vehicles"].size() == 18 &&
          db.catalogues()["factions"].size() == 5 &&
          db.catalogues()["bazaar"].size() == 14,
          "vehicle, faction and bazaar catalogues load from JSON");
    check(db.classById("crusader")->value("startingWeapon", std::string()) == "rifle" &&
          db.classById("crusader")->value("playerColor", std::string()) == "#CEA656",
          "class weapon and player colour come from JSON");
    check(db.catalogues()["campaignRegions"].size() == 5 &&
          db.catalogues()["enemyArchetypes"].size() == 4 &&
          db.catalogues()["campaignQuests"].size() == 15,
          "campaign regions, archetypes and quests load from JSON");
    check(db.catalogues()["campaignRegions"][0].value("boss", std::string()) == "Mossheart" &&
          db.catalogues()["campaignRegions"][0].value("ambientAudio", std::string()) == "forest" &&
          db.catalogues()["campaignQuests"][0].value("target", 0) == 14,
          "campaign region and quest values come from JSON");
    check(db.catalogues()["bossPatterns"].size() == 5 &&
          db.catalogues()["bossPatterns"][0]["phase1"].size() == 3 &&
          db.catalogues()["bossPatterns"][0]["phase2"].size() == 4,
          "five boss phase profiles load from JSON");
    bool oneProfilePerRegion = true;
    for (int region = 0; region < 5; ++region) {
        oneProfilePerRegion = oneProfilePerRegion &&
            db.catalogues()["bossPatterns"][region].value("region", -1) == region;
    }
    check(oneProfilePerRegion &&
          db.catalogues()["bossPatterns"][3]["attackSequence"][0] == "volley" &&
          db.catalogues()["bossPatterns"][4]["attackSequence"][0] == "slam",
          "every campaign region has a distinct boss attack sequence");
    check(db.catalogues()["duelRules"].size() == 1 &&
          db.catalogues()["duelRules"][0].value("roundsToWin", 0) == 2 &&
          db.catalogues()["duelOpponents"].size() == 3,
          "duel rules and three authored duelists load from JSON");
    check(db.catalogues()["duelOpponents"][0].value("id", std::string()) == "duelist_ember" &&
          db.catalogues()["duelOpponents"][1].value("ranged", true) == false &&
          db.catalogues()["duelOpponents"][2].value("rewardGold", 0) == 220,
          "duelist stats, ranges and rewards come from JSON");
    check(db.lootRules().size() == 1 &&
          db.lootRules()[0].value("affixRetryCap", 0) == 10 &&
          db.lootRules()[0]["rollOrder"].size() == 5 &&
          db.lootRules()[0].value("affixLevelScale", 0.f) == 0.04f,
          "loot roll order, scaling and retry cap load from JSON");
    check(db.catalogues()["bossPatterns"][0]["attacks"].size() == 3 &&
          db.catalogues()["bossPatterns"][0]["attackSequence"][1] == "volley" &&
          db.catalogues()["bossPatterns"][0]["attacks"][0].value("cooldownPhase1", 0.f) == 4.6f &&
          db.catalogues()["bossPatterns"][1]["attacks"][1].value("rayMax", 0) == 3,
          "boss attack parameters and sequencing load from JSON");
    check(db.weaponById("staff")->value("damageType", std::string()) == "fire" &&
          db.weaponById("rifle")->value("damageType", std::string()) == "shock",
          "weapon damage types load from JSON");
    check(db.catalogues()["enemyArchetypes"][0]["resistances"]["fire"] == -0.15 &&
          db.catalogues()["enemyArchetypes"][1]["resistances"]["physical"] == 0.15,
          "enemy damage resistances load from JSON");
    dionite::combat::DamageType parsed;
    check(dionite::combat::parseDamageType("cold", parsed) &&
          parsed == dionite::combat::DamageType::Cold &&
          dionite::combat::damageAfterResistance(100.f, 0.25f) == 75.f &&
          dionite::combat::damageAfterResistance(100.f, -0.15f) == 115.f,
          "damage types resolve and resistances scale damage");
    std::string weaponError;
    check(dionite::combat::WeaponSystem::loadFrom(db.weapons(), weaponError),
          "ten weapon families validate through WeaponSystem");
    std::string charmError;
    auto weaponExists = [](const std::string& id) {
        return dionite::combat::WeaponSystem::hasTemplate(id);
    };
    check(db.charms().size() == 40 &&
          dionite::combat::CharmLibrary::instance().loadFrom(
              db.charms(), weaponExists, charmError),
          "charm pack loads through the validated loot manifest");
    const auto longbow = dionite::combat::WeaponSystem::fromTemplate("longbow");
    const auto crossbow = dionite::combat::WeaponSystem::fromTemplate("crossbow");
    const auto cannon = dionite::combat::WeaponSystem::fromTemplate("cannon");
    check(longbow.firePattern == dionite::combat::WeaponFirePattern::Piercing &&
          longbow.pierce == 2 && crossbow.firePattern == dionite::combat::WeaponFirePattern::Spread &&
          crossbow.pellets == 3 && cannon.firePattern == dionite::combat::WeaponFirePattern::Explosive &&
          cannon.explodeDmg == 36.f && cannon.explodeRadius == 3.6f,
          "weapon family patterns and projectile data load from JSON");

    dionite::math::Random fireRng(1234);
    dionite::combat::WeaponSystem weaponSystem;
    std::vector<dionite::combat::ProjectileSpec> specs;
    auto fire = [&](dionite::combat::WeaponBase weapon) {
        specs.clear();
        weapon.currentMagazine = weapon.magazineSize;
        weapon.currentFireCd = 0.f;
        weaponSystem.fire(weapon, { 0.f, 0.f, 0.f }, { 0.f, 0.f, 1.f }, fireRng,
                          [&specs](const dionite::combat::ProjectileSpec& spec) {
                              specs.push_back(spec);
                          });
    };
    fire(longbow);
    const bool onePiercing = specs.size() == 1 && specs[0].pierce == 3 &&
                             specs[0].damageType == dionite::combat::DamageType::Physical &&
                             specs[0].charmId == "longbow_piercer";
    fire(crossbow);
    const bool threeSpread = specs.size() == 3;
    fire(cannon);
    const bool oneExplosive = specs.size() == 1 && specs[0].damageType == dionite::combat::DamageType::Fire &&
                              specs[0].explodeDmg == 36.f && specs[0].explodeRadius == 3.6f &&
                              specs[0].charmId == "cannon_ember";
    check(onePiercing && threeSpread && oneExplosive,
          "weapon fire patterns produce the authored projectile specs");

    auto malformed = db.weapons();
    malformed[0]["firePattern"] = "laser";
    std::string malformedError;
    const bool rejectedPattern = !dionite::combat::WeaponSystem::loadFrom(malformed, malformedError) &&
                                 malformedError.find("firePattern") != std::string::npos;
    malformed = db.weapons();
    for (auto& row : malformed) if (row.value("id", std::string()) == "crossbow") row["pellets"] = 1;
    const bool rejectedSpread = !dionite::combat::WeaponSystem::loadFrom(malformed, malformedError) &&
                                malformedError.find("spread") != std::string::npos;
    malformed = db.weapons();
    for (auto& row : malformed) if (row.value("id", std::string()) == "cannon") row["explodeDmg"] = 0;
    const bool rejectedBlast = !dionite::combat::WeaponSystem::loadFrom(malformed, malformedError) &&
                               malformedError.find("explosive") != std::string::npos;
    check(rejectedPattern && rejectedSpread && rejectedBlast,
          "malformed weapon family data is rejected by name");

    check(cannon.damageType == dionite::combat::DamageType::Fire &&
          std::abs(dionite::combat::damageAfterResistance(cannon.explodeDmg, 0.15f) - 30.6f) < 0.001f,
          "cannon blast uses the existing fire resistance path");

    const auto* cannonCharm = dionite::combat::CharmLibrary::instance().find("cannon_ember");
    const auto* crossbowCharm = dionite::combat::CharmLibrary::instance().find("crossbow_marksman");
    const auto cannonMods = dionite::combat::CharmLibrary::instance().modifiersFor(
        *cannonCharm, dionite::combat::DamageType::Fire);
    const float charmed = dionite::combat::CharmLibrary::instance().applyToHit(
        100.f, dionite::combat::DamageType::Fire, 0.25f, cannonCharm);
    const float uncharmed = dionite::combat::CharmLibrary::instance().applyToHit(
        100.f, dionite::combat::DamageType::Fire, 0.25f, nullptr);
    const float crossbowCharmed = dionite::combat::CharmLibrary::instance().applyToHit(
        100.f, dionite::combat::DamageType::Physical, 0.15f, crossbowCharm);
    check(cannonCharm && std::abs(cannonMods.damagePercent - 0.2f) < 0.001f &&
          std::abs(cannonMods.penetration - 0.25f) < 0.001f &&
          std::abs(uncharmed - 75.f) < 0.001f &&
          std::abs(charmed - 120.f) < 0.001f &&
          crossbowCharm && std::abs(crossbowCharmed - 109.25f) < 0.001f,
          "charm damage and penetration change the resisted hit outcome");

    const auto& charmRows = db.charms();
    auto badCharm = charmRows;
    badCharm[0]["effects"][0]["kind"] = "laser";
    check(!dionite::combat::CharmLibrary::instance().loadFrom(
              badCharm, weaponExists, charmError) &&
          charmError.find("effect kind") != std::string::npos,
          "unknown charm effect kind is rejected by name");
    badCharm = charmRows;
    badCharm[2]["effects"][0]["damageType"] = "plasma";
    check(!dionite::combat::CharmLibrary::instance().loadFrom(
              badCharm, weaponExists, charmError) &&
          charmError.find("damageType") != std::string::npos,
          "unknown charm damageType is rejected by name");
    badCharm = charmRows;
    badCharm[1]["id"] = badCharm[0]["id"].get<std::string>();
    check(!dionite::combat::CharmLibrary::instance().loadFrom(
              badCharm, weaponExists, charmError) &&
          charmError.find("duplicate id") != std::string::npos,
          "duplicate charm ids are rejected by name");
    badCharm = charmRows;
    badCharm[2]["effects"][0]["amount"] = 3.0;
    check(!dionite::combat::CharmLibrary::instance().loadFrom(
              badCharm, weaponExists, charmError) &&
          charmError.find("out of range") != std::string::npos,
          "out-of-range charm magnitudes are rejected by name");
    badCharm = charmRows;
    badCharm[0]["weapon"] = "missing_weapon";
    check(!dionite::combat::CharmLibrary::instance().loadFrom(
              badCharm, weaponExists, charmError) &&
          charmError.find("unknown weapon") != std::string::npos,
          "unknown charm weapon references are rejected by name");
    badCharm = charmRows;
    badCharm[0]["effects"] = nlohmann::json::array();
    check(!dionite::combat::CharmLibrary::instance().loadFrom(
              badCharm, weaponExists, charmError) &&
          charmError.find("no effects") != std::string::npos,
          "charms without effects are rejected by name");

    auto badWeapons = db.weapons();
    for (auto& row : badWeapons) {
        if (row.value("id", std::string()) == "longbow") row["charm"] = "missing_charm";
    }
    std::string charmRefError;
    check(dionite::combat::WeaponSystem::loadFrom(badWeapons, charmRefError) &&
          !dionite::combat::WeaponSystem::validateCharmReferences(
              dionite::combat::CharmLibrary::instance(), charmRefError) &&
          charmRefError.find("unknown charm") != std::string::npos,
          "unknown weapon charm ids are rejected by name");
    check(dionite::combat::WeaponSystem::loadFrom(db.weapons(), weaponError),
          "weapon templates restore after malformed charm reference test");

    check(db.catalogues()["skills"].size() == 300 &&
          db.catalogues()["animals"].size() == 60 &&
          db.catalogues()["planetArchetypes"].size() == 40,
          "skills, animals and planet archetypes meet their locked volumes");
    check(db.catalogues()["paragonBoards"].size() == 1 &&
          db.catalogues()["paragonGlyphs"].size() == 7,
          "paragon board and glyphs load from JSON");
    check(db.catalogues()["fish"].size() == 320 &&
          std::count_if(db.catalogues()["fish"].begin(), db.catalogues()["fish"].end(),
                        [](const auto& row) { return row.value("boss", false); }) == 40,
          "forty boss fish are authored");

    // -- Items: gems, runes, runewords and enchantments ----------------------
    std::string itemError;
    check(dionite::loot::validateItemContent(itemError),
          "the item pack validates at boot");
    if (!itemError.empty()) std::printf("    item error: %s\n", itemError.c_str());
    check(dionite::loot::gemDefs().size() == 12 &&
          dionite::loot::runeDefs().size() == 12 &&
          dionite::loot::runeWordDefs().size() == 7 &&
          dionite::loot::enchantDefs().size() == 8,
          "authored gems, runes, runewords and enchantments load");

    dionite::loot::StatMap wordStats;
    std::string word;
    dionite::loot::socketStats({ "rune_sol", "rune_amn", "rune_ral" }, wordStats, &word);
    check(word == "rw_doom" &&
          std::abs(dionite::loot::statOf(wordStats, "dmgPct") - 0.90f) < 0.0001f &&
          std::abs(dionite::loot::statOf(wordStats, "lifesteal") - 0.16f) < 0.0001f &&
          std::abs(dionite::loot::statOf(wordStats, "firePct") - 0.45f) < 0.0001f,
          "a completed runeword adds its bonus on top of the runes");

    dionite::loot::StatMap partial;
    word.clear();
    dionite::loot::socketStats({ "rune_amn", "rune_sol", "rune_ral" }, partial, &word);
    check(word.empty() && std::abs(dionite::loot::statOf(partial, "dmgPct") - 0.20f) < 0.0001f,
          "runes in the wrong order do not complete a runeword");

    dionite::loot::StatMap fused;
    dionite::loot::socketStats({ "gem_ruby@3" }, fused);
    check(std::abs(dionite::loot::statOf(fused, "dmgFlat") - 19.36f) < 0.01f,
          "a fused gem keeps its scaled value when socketed");

    check(dionite::loot::socketAccepts("tool", "gem_garnet") &&
          dionite::loot::socketAccepts("rod", "rune_laguz") &&
          !dionite::loot::socketAccepts("tool", "gem_does_not_exist") &&
          dionite::loot::socketsForKind("tool") == 2 &&
          dionite::loot::socketsForKind("rod") == 2,
          "socket rules accept authored gems on tools and rods");

    dionite::loot::StatMap enchStats;
    dionite::loot::enchantStats("ench_sharp", 3, enchStats);
    check(std::abs(dionite::loot::statOf(enchStats, "dmgPct") - 0.14f) < 0.0001f,
          "enchant tiers resolve to their authored amounts");

    const auto& bosses = dionite::combat::BossEncounterLibrary::instance().all();
    check(bosses.size() == 3 && bosses[0].phase1.size() == 3 &&
          bosses[0].phase2.size() == 3 && bosses[0].props.size() == 12,
          "cinematic boss encounters load from JSON");

    // Authored skill behaviours (gap 1): every skill must name a known verb
    // with the parameters that verb consumes, validated by stable id.
    {
        std::string behaviourError;
        check(dionite::progression::SkillLibrary::validateBehaviours(behaviourError),
              "every authored skill has a valid behaviour");
        const auto& lib = dionite::progression::SkillLibrary::instance();
        check(lib.totalCount() == 300, "the skill library loads all 300 authored skills");

        std::set<std::string> signatures;
        std::set<std::string> verbs;
        for (const auto* def : lib.all()) {
            const auto& b = def->behaviour;
            verbs.insert(dionite::progression::skillVerbName(b.verb));
            char sig[256];
            std::snprintf(sig, sizeof(sig),
                          "%s|%d|%.1f|%d|%.2f|%.2f|%.2f|%.2f|%d|%.2f|%.2f|%.2f|%.2f|%.2f|%d|%s|%.2f",
                          dionite::progression::skillVerbName(b.verb), b.projectiles, b.speed,
                          b.pierce, b.spread, b.blastRadius, b.healPct, b.shieldSeconds,
                          b.chains, b.dashDistance, b.dotDps, b.dotSeconds,
                          b.buffDamagePct, b.buffSeconds, b.knockback,
                          b.passiveStat.c_str(), b.passiveAmount);
            signatures.insert(sig);
        }
        check(signatures.size() == 300, "all 300 behaviour signatures are distinct");
        check(verbs.size() >= 10, "the behaviour table covers every cast verb");
    }

    // Authored campaign layouts (gap 3): 20 areas over five grammars.
    {
        std::string layoutError;
        check(dionite::world::validateCampaignLayouts(layoutError),
              "the authored campaign layout table validates");
        check(dionite::world::campaignLayouts().size() == 20,
              "twenty campaign areas are authored");
        check(dionite::world::distinctLayoutSignatures() >= 10,
              "campaign areas are not renamed copies of one template");
    }

    // A missing manifest must fail by name, not silently use defaults.
    const std::string empty = "build/content_empty";
    std::filesystem::remove_all(empty);
    std::filesystem::create_directories(empty);
    ContentDb missing;
    std::string missingError;
    check(!missing.loadFromDirectory(empty, missingError), "missing manifest is rejected");
    check(missingError.find("manifest.json") != std::string::npos,
          "missing manifest error names the file");

    // A pack with a duplicate id must fail validation.
    const std::string bad = "build/content_bad";
    std::filesystem::remove_all(bad);
    std::filesystem::create_directories(bad);
    {
        std::ofstream(bad + "/manifest.json")
            << R"({"$schema":"dionite-content-manifest-v1","version":1,"packs":[)"
               R"({"id":"classes","file":"classes.json","root":"classes"},)"
               R"({"id":"biomes","file":"biomes.json","root":"biomes"},)"
               R"({"id":"loot","file":"loot_tables.json","arrays":["weapons"]}]})";
        std::ofstream(bad + "/classes.json") << R"({"classes":[{"id":"a"},{"id":"a"}]})";
        std::ofstream(bad + "/biomes.json") << R"({"biomes":[{"id":"b","name":"B"}]})";
        std::ofstream(bad + "/loot_tables.json") << R"({"weapons":[{"id":"w","name":"W"}]})";
    }
    ContentDb duplicate;
    std::string duplicateError;
    check(!duplicate.loadFromDirectory(bad, duplicateError), "duplicate content id is rejected");
    check(duplicateError.find("duplicate id") != std::string::npos,
          "duplicate id error names the problem");

    std::filesystem::remove_all(empty);
    std::filesystem::remove_all(bad);

    std::printf("CONTENT %d checks / %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
