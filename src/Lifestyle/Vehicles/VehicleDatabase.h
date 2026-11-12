// ============================================================================
// Dionite — Vehicles: mounts, carts, boats and airships.
//
// Twelve rideable vehicles across four categories. Each is bought with gold,
// gated by level (and sometimes region), and — while selected — grants movement
// speed, travel stamina, faster travel, fishing luck or better sale value.
// ============================================================================
#pragma once

#include <string>
#include <vector>

namespace dionite::vehicles {

enum class Category : int32_t { Mount = 0, Cart, Boat, Air };

const char* categoryName(Category category);

struct VehicleDef {
    std::string id;
    std::string name;
    std::string description;
    Category category = Category::Mount;
    int levelReq = 1;
    int region = -1;        // -1 = purchasable anywhere
    int goldCost = 0;

    float speedBonus = 0.f;     // +fraction to player movement speed
    float staminaBonus = 0.f;   // extra travel energy
    float travelSpeed = 0.f;    // +fraction to travel speed (shorter trips)
    float fishingLuck = 0.f;    // boats
    float sellBonus = 0.f;      // carts
};

const std::vector<VehicleDef>& vehicles();
const VehicleDef* find(const std::string& id);
int indexOf(const std::string& id);

} // namespace dionite::vehicles
