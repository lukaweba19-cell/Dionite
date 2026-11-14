// ============================================================================
// Dionite — ContentDb behaviour test.
//
// Proves the runtime content loader actually reads the manifest, validates the
// packs and fails by name on bad content instead of falling back to C++ tables.
// ============================================================================
#include "Core/Content/ContentDb.h"
#include "Combat/AI/BossEncounter.h"
#include "Combat/DamageType.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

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
    check(db.weaponCount() == 7, "seven weapon templates load from JSON");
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
    check(db.catalogues()["bossPatterns"].size() == 1 &&
          db.catalogues()["bossPatterns"][0]["phase1"].size() == 3 &&
          db.catalogues()["bossPatterns"][0]["phase2"].size() == 4,
          "boss phase patterns load from JSON");
    check(db.lootRules().size() == 1 &&
          db.lootRules()[0].value("affixRetryCap", 0) == 10 &&
          db.lootRules()[0]["rollOrder"].size() == 5 &&
          db.lootRules()[0].value("affixLevelScale", 0.f) == 0.04f,
          "loot roll order, scaling and retry cap load from JSON");
    check(db.catalogues()["bossPatterns"][0]["attacks"].size() == 3 &&
          db.catalogues()["bossPatterns"][0]["attackSequence"][1] == "volley" &&
          db.catalogues()["bossPatterns"][0]["attacks"][0].value("cooldownPhase1", 0.f) == 4.6f,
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
