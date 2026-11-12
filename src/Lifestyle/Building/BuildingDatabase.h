// ============================================================================
// Dionite — Building: the structure catalogue.
//
// Twelve functional structures rather than raw walls: comfort, production,
// utility and defence. Every entry costs real gathered resources plus gold,
// takes time to raise, and feeds an existing system once complete (fishing
// luck, hunting luck, pet bonding, sell value, or passive resource income).
// ============================================================================
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace dionite::building {

enum class Category : int32_t { Comfort = 0, Production, Utility, Defence };

const char* categoryName(Category category);

struct StructureDef {
    std::string id;
    std::string name;
    std::string perk;                 // one-line description
    Category category = Category::Utility;
    int levelReq = 1;
    int region = -1;                  // -1 = buildable in any region
    int maxPerLevel = 1;
    int buildSeconds = 10;
    int goldCost = 0;
    std::vector<std::pair<std::string, int>> costs; // gathering resource id -> units

    // Effects while completed (all stack across placed structures).
    float petBondBonus = 0.f;         // +fraction to pet bond gain
    float fishingLuckBonus = 0.f;
    float huntLuckBonus = 0.f;
    float goldFindBonus = 0.f;        // +fraction to sale gold
    float incomePerMinute = 0.f;      // units of incomeResource per minute
    std::string incomeResourceId;
};

const std::vector<StructureDef>& structures();
const StructureDef* find(const std::string& id);
int indexOf(const std::string& id);

} // namespace dionite::building
