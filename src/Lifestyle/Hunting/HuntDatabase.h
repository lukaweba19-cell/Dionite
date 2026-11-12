// ============================================================================
// Dionite — Hunting: the quarry catalogue.
//
// Thirty quarries across six families and five regions. Each entry carries its
// habitat, the behaviour that decides whether tracking or ambushing works
// better, a level requirement, and the trophies/materials it yields. Generated
// deterministically at startup, so the save format has no data dependency.
// ============================================================================
#pragma once

#include <string>
#include <vector>

namespace dionite::hunting {

enum class Behaviour : int32_t {
    Skittish = 0,   // flees early: tracking beats a rushed ambush
    Aggressive,     // charges the stalker: ambush is safer
    Herd,           // travels in numbers: tracking keeps you hidden
    Nocturnal       // strongest at night, weak in daylight
};

const char* behaviourName(Behaviour behaviour);

struct Quarry {
    std::string id;
    std::string name;
    std::string family;
    std::string habitat;       // "Forest", "Marsh", "Tundra", ...
    std::string materialId;    // e.g. "hide_thick"
    std::string materialName;
    std::string trophyName;
    Behaviour behaviour = Behaviour::Skittish;
    int rarity = 1;            // 1..5
    int levelReq = 1;
    int region = 0;            // 0..4, matches the world biome index
    int trophyValue = 25;      // gold when sold
    int materialCount = 1;     // units harvested on a clean kill
    int xp = 20;
};

/// Called at boot to keep the catalogue stable across builds.
const std::vector<Quarry>& quarries();

const Quarry* find(const std::string& id);
int indexOf(const std::string& id);

} // namespace dionite::hunting
