// ============================================================================
// Dionite — Fishing: the species catalogue.
//
// Every fish in the game is generated from the family tables below. The result
// is 320 species (16 families x 20) with stable ids, names, rarity, preferred
// water / biome / time / weather, size range, price, crafting drop and the
// parameters the reel minigame uses. Generation is deterministic: the same
// build always produces the same catalogue.
//
// Progression gear is part of the same catalogue: twelve rods and eight baits,
// each with real stats consumed by FishingSystem.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::fishing {

enum class Water : int32_t {
    Pond = 0, Lake, River, Waterfall, UndergroundPool, Coastal, Ocean, SkyLake, Fountain, Count
};

const char* waterName(Water water);
const char* rarityName(int rarity);

struct FishSpecies {
    std::string id;
    std::string name;
    std::string family;
    int rarity = 0;              // 0 Common .. 5 Mythic/Cosmic
    int biomeMask = 0;           // bit 0..4 = campaign regions
    Water water = Water::River;
    int timeMask = 0;            // bit 0 dawn, 1 day, 2 dusk, 3 night
    int weatherMask = 0;         // bit 0 clear, 1 rain, 2 storm, 3 fog, 4 snow, 5 heat
    float minWeight = 0.2f;      // kg
    float maxWeight = 2.f;
    int basePrice = 6;           // gold at average weight
    std::string dropId;          // crafting material, "" when none
    int dropCount = 1;
    float power = 1.f;           // pull strength in the reel minigame
    float stamina = 1.f;         // how long it fights
    float speed = 1.f;           // how fast tension spikes
    uint32_t colorA = 0xffffffffu;
    uint32_t colorB = 0xff000000u;
    int shape = 0;               // 0 slender, 1 round, 2 flat, 3 eel
    bool boss = false;
    bool relic = false;
    bool parasite = false;
    bool migratory = false;
};

struct RodDef {
    std::string id;
    std::string name;
    int tier = 1;
    int unlockLevel = 1;
    float power = 1.f;           // reel progress rate
    float luck = 0.f;            // rarity weight bonus
    float line = 1.f;            // tension resistance
    float cast = 1.f;            // bite speed + reaction window
    int special = 0;             // 0 none, 1 auto-reel, 2 double catch, 3 rare boost, 4 family lure
    std::string description;
};

struct BaitDef {
    std::string id;
    std::string name;
    int unlockLevel = 1;
    float rarityBonus = 0.f;
    int familyBias = -1;         // index into the family list, -1 = any
    int quantity = 10;
    std::string description;
};

class FishDatabase {
public:
    static const FishDatabase& instance();

    const std::vector<FishSpecies>& all() const { return fish_; }
    const FishSpecies* find(const std::string& id) const;
    const std::vector<RodDef>& rods() const { return rods_; }
    const std::vector<BaitDef>& baits() const { return baits_; }
    const std::vector<std::string>& families() const { return familyNames_; }
    int familyIndex(const std::string& name) const;

    /// Species that can be caught in the given context. `weight` receives the
    /// relative draw weight (rarity, time, weather and family bias applied).
    void candidates(int regionMaskBit, int timeOfDay, int weather,
                    std::vector<const FishSpecies*>& out) const;

private:
    FishDatabase();
    std::vector<FishSpecies> fish_;
    std::vector<RodDef> rods_;
    std::vector<BaitDef> baits_;
    std::vector<std::string> familyNames_;
};

} // namespace dionite::fishing
