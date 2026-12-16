#include "Lifestyle/Fishing/FishDatabase.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <array>
#include <cstdio>

namespace dionite::fishing {


const char* waterName(Water water) {
    switch (water) {
        case Water::Pond: return "Pond";
        case Water::Lake: return "Lake";
        case Water::River: return "River";
        case Water::Waterfall: return "Waterfall";
        case Water::UndergroundPool: return "Underground Pool";
        case Water::Coastal: return "Coastal Shallows";
        case Water::Ocean: return "Deep Ocean";
        case Water::SkyLake: return "Sky Lake";
        case Water::Fountain: return "Magical Fountain";
        default: return "Water";
    }
}

const char* rarityName(int rarity) {
    static const char* names[6] = { "Common", "Uncommon", "Rare", "Epic", "Legendary", "Mythic" };
    return names[std::max(0, std::min(5, rarity))];
}

FishDatabase::FishDatabase() {
    for (const auto& row : core::catalogueArray("fish")) {
        FishSpecies fish;
        fish.id = row.value("id", std::string());
        fish.name = row.value("name", std::string());
        fish.family = row.value("family", std::string());
        fish.rarity = row.value("rarity", 0);
        fish.biomeMask = row.value("biomeMask", 0);
        const int water = row.value("water", 2);
        fish.water = (Water)std::max(0, std::min((int)Water::Count - 1, water));
        fish.timeMask = row.value("timeMask", 0);
        fish.weatherMask = row.value("weatherMask", 0);
        fish.minWeight = row.value("minWeight", 0.2f);
        fish.maxWeight = row.value("maxWeight", 2.f);
        fish.basePrice = row.value("basePrice", 6);
        fish.dropId = row.value("dropId", std::string());
        fish.dropCount = row.value("dropCount", 1);
        fish.power = row.value("power", 1.f);
        fish.stamina = row.value("stamina", 1.f);
        fish.speed = row.value("speed", 1.f);
        fish.colorA = row.value("colorA", 0xffffffffu);
        fish.colorB = row.value("colorB", 0xff000000u);
        fish.shape = row.value("shape", 0);
        fish.boss = row.value("boss", false);
        fish.relic = row.value("relic", false);
        fish.parasite = row.value("parasite", false);
        fish.migratory = row.value("migratory", false);
        if (familyNames_.empty() || familyNames_.back() != fish.family) {
            if (std::find(familyNames_.begin(), familyNames_.end(), fish.family) == familyNames_.end()) {
                familyNames_.push_back(fish.family);
            }
        }
        fish_.push_back(std::move(fish));
    }

    for (const auto& row : core::catalogueArray("rods")) {
        RodDef rod;
        rod.id = row.value("id", std::string());
        rod.name = row.value("name", std::string());
        rod.tier = row.value("tier", 1);
        rod.unlockLevel = row.value("unlockLevel", 1);
        rod.power = row.value("power", 1.f);
        rod.luck = row.value("luck", 0.f);
        rod.line = row.value("line", 1.f);
        rod.cast = row.value("cast", 1.f);
        rod.special = row.value("special", 0);
        rod.description = row.value("description", std::string());
        rods_.push_back(std::move(rod));
    }

    for (const auto& row : core::catalogueArray("baits")) {
        BaitDef bait;
        bait.id = row.value("id", std::string());
        bait.name = row.value("name", std::string());
        bait.unlockLevel = row.value("unlockLevel", 1);
        bait.rarityBonus = row.value("rarityBonus", 0.f);
        bait.familyBias = row.value("familyBias", -1);
        bait.quantity = row.value("quantity", 10);
        bait.description = row.value("description", std::string());
        baits_.push_back(std::move(bait));
    }
}

const FishDatabase& FishDatabase::instance() {
    return core::contentCached<FishDatabase>("fishing.database",
                                            [] { return FishDatabase(); });
}

const FishSpecies* FishDatabase::find(const std::string& id) const {
    for (const auto& fish : fish_) {
        if (fish.id == id) return &fish;
    }
    return nullptr;
}

int FishDatabase::familyIndex(const std::string& name) const {
    for (size_t i = 0; i < familyNames_.size(); ++i) {
        if (familyNames_[i] == name) return (int)i;
    }
    return -1;
}

void FishDatabase::candidates(int regionBit, int timeOfDay, int weather,
                              std::vector<const FishSpecies*>& out) const {
    out.clear();
    const int regionMask = 1 << std::max(0, std::min(4, regionBit));
    const int timeMask = 1 << std::max(0, std::min(3, timeOfDay));
    const int weatherMask = 1 << std::max(0, std::min(5, weather));
    for (const auto& fish : fish_) {
        if ((fish.biomeMask & regionMask) == 0) continue;
        if ((fish.timeMask & timeMask) == 0) continue;
        if ((fish.weatherMask & weatherMask) == 0) continue;
        out.push_back(&fish);
    }
    // A region must always be fishable, even in a bad weather window.
    if (out.empty()) {
        for (const auto& fish : fish_) {
            if (fish.biomeMask & regionMask) out.push_back(&fish);
        }
    }
}

} // namespace dionite::fishing
