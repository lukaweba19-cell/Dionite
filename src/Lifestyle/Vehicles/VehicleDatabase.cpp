#include "Lifestyle/Vehicles/VehicleDatabase.h"

namespace dionite::vehicles {
namespace {

std::vector<VehicleDef> build() {
    std::vector<VehicleDef> out;
    auto add = [&out](const char* id, const char* name, Category category, int levelReq,
                      int region, int goldCost, const char* description) {
        VehicleDef def;
        def.id = id;
        def.name = name;
        def.category = category;
        def.levelReq = levelReq;
        def.region = region;
        def.goldCost = goldCost;
        def.description = description;
        out.push_back(std::move(def));
    };

    add("veh_pony", "Steppe Pony", Category::Mount, 1, -1, 300,
        "A sure-footed pony: +15% movement speed.");
    add("veh_wolf", "Frost Wolf", Category::Mount, 10, -1, 900,
        "Hunted and tamed: +25% movement speed, +20 stamina.");
    add("veh_drake", "Sky Drake", Category::Mount, 25, -1, 3000,
        "A bonded drake: +40% movement speed, +40 stamina.");

    add("veh_handcart", "Handcart", Category::Cart, 3, -1, 250,
        "Hauls the haul: +6% sale gold.");
    add("veh_wagon", "Wagon", Category::Cart, 12, -1, 800,
        "A proper wagon: +12% sale gold, +10 stamina.");
    add("veh_caravan", "Caravan", Category::Cart, 24, -1, 2400,
        "A merchant's train: +20% sale gold, +20 stamina.");

    add("veh_raft", "Raft", Category::Boat, 5, 1, 400,
        "Barely floats: +5% fishing luck.");
    add("veh_rowboat", "Rowboat", Category::Boat, 9, 1, 700,
        "Oars and a bench: +8% fishing luck, +10 stamina.");
    add("veh_sailboat", "Sailboat", Category::Boat, 16, 1, 1600,
        "Wind in the sail: +12% fishing luck, +15% travel speed.");
    add("veh_steamship", "Steamship", Category::Boat, 26, 4, 3200,
        "Coal and steel: +18% fishing luck, +30% travel speed.");

    add("veh_glider", "Glider", Category::Air, 20, -1, 2000,
        "Ride the thermals: +50% travel speed, +15 stamina.");
    add("veh_airship", "Airship", Category::Air, 30, -1, 4000,
        "The long way is now short: +80% travel speed, +50% movement speed.");

    // Effects, kept beside the entries so the text and numbers agree.
    out[0].speedBonus = 0.15f;
    out[1].speedBonus = 0.25f;  out[1].staminaBonus = 20.f;
    out[2].speedBonus = 0.40f;  out[2].staminaBonus = 40.f;

    out[3].sellBonus = 0.06f;
    out[4].sellBonus = 0.12f;   out[4].staminaBonus = 10.f;
    out[5].sellBonus = 0.20f;   out[5].staminaBonus = 20.f;

    out[6].fishingLuck = 0.05f;
    out[7].fishingLuck = 0.08f; out[7].staminaBonus = 10.f;
    out[8].fishingLuck = 0.12f; out[8].travelSpeed = 0.15f;
    out[9].fishingLuck = 0.18f; out[9].travelSpeed = 0.30f;

    out[10].travelSpeed = 0.50f; out[10].staminaBonus = 15.f;
    out[11].travelSpeed = 0.80f; out[11].speedBonus = 0.50f;

    return out;
}

} // namespace

const char* categoryName(Category category) {
    switch (category) {
        case Category::Mount: return "Mount";
        case Category::Cart: return "Cart";
        case Category::Boat: return "Boat";
        case Category::Air: return "Air";
    }
    return "Vehicle";
}

const std::vector<VehicleDef>& vehicles() {
    static const std::vector<VehicleDef> all = build();
    return all;
}

int indexOf(const std::string& id) {
    const auto& all = vehicles();
    for (int i = 0; i < (int)all.size(); ++i) {
        if (all[(size_t)i].id == id) return i;
    }
    return -1;
}

const VehicleDef* find(const std::string& id) {
    const int index = indexOf(id);
    return index < 0 ? nullptr : &vehicles()[(size_t)index];
}

} // namespace dionite::vehicles
