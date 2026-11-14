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
    check(db.classCount() == 5, "five classes load from JSON");
    check(db.biomeCount() == 5, "five campaign biomes load from JSON");
    check(db.worldLoaded(), "the streamed world pack loads");
    check(db.world()["biomes"].size() == 9, "nine open-world biomes load from JSON");
    check(db.world()["waters"].size() == 9, "the water catalogue loads from JSON");
    check(db.world()["pois"].size() == 9, "the POI catalogue loads from JSON");
    check(db.world()["weather"].size() == 6, "the weather catalogue loads from JSON");
    check(db.weaponCount() == 10, "ten weapon templates load from JSON");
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
          db.catalogues()["buildings"].size() == 12,
          "gathering and building catalogues load from JSON");
    check(db.catalogues()["vehicles"].size() == 12 &&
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
    check(db.charms().size() == 3 &&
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

    const auto& bosses = dionite::combat::BossEncounterLibrary::instance().all();
    check(bosses.size() == 3 && bosses[0].phase1.size() == 3 &&
          bosses[0].phase2.size() == 3 && bosses[0].props.size() == 12,
          "cinematic boss encounters load from JSON");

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
