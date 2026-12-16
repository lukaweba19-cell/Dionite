#include "Lifestyle/Vehicles/VehicleDatabase.h"

#include "Core/Content/CatalogData.h"

namespace dionite::vehicles {
namespace {

Category categoryFrom(const std::string& value) {
    if (value == "Cart") return Category::Cart;
    if (value == "Boat") return Category::Boat;
    if (value == "Air") return Category::Air;
    return Category::Mount;
}

std::vector<VehicleDef> build() {
    std::vector<VehicleDef> out;
    for (const auto& row : core::catalogueArray("vehicles")) {
        VehicleDef def;
        def.id = row.value("id", std::string());
        def.name = row.value("name", std::string());
        def.description = row.value("description", std::string());
        def.category = categoryFrom(row.value("category", std::string()));
        def.levelReq = row.value("levelReq", 1);
        def.region = row.value("region", -1);
        def.goldCost = row.value("goldCost", 0);
        def.speedBonus = row.value("speedBonus", 0.f);
        def.staminaBonus = row.value("staminaBonus", 0.f);
        def.travelSpeed = row.value("travelSpeed", 0.f);
        def.fishingLuck = row.value("fishingLuck", 0.f);
        def.sellBonus = row.value("sellBonus", 0.f);
        out.push_back(std::move(def));
    }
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
    return core::contentCached<std::vector<VehicleDef>>("vehicle.defs",
                                                        [] { return build(); });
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
