#include "Lifestyle/Building/BuildingDatabase.h"

#include "Core/Content/CatalogData.h"

namespace dionite::building {
namespace {

Category categoryFrom(const std::string& value) {
    if (value == "Comfort") return Category::Comfort;
    if (value == "Production") return Category::Production;
    if (value == "Defence") return Category::Defence;
    return Category::Utility;
}

std::vector<StructureDef> build() {
    std::vector<StructureDef> out;
    for (const auto& row : core::catalogueArray("buildings")) {
        StructureDef def;
        def.id = row.value("id", std::string());
        def.name = row.value("name", std::string());
        def.perk = row.value("perk", std::string());
        def.category = categoryFrom(row.value("category", std::string()));
        def.levelReq = row.value("levelReq", 1);
        def.region = row.value("region", -1);
        def.maxPerLevel = row.value("maxPerLevel", 1);
        def.buildSeconds = row.value("buildSeconds", 10);
        def.goldCost = row.value("goldCost", 0);
        if (const auto it = row.find("costs"); it != row.end() && it->is_object()) {
            for (auto cost = it->begin(); cost != it->end(); ++cost) {
                if (cost.value().is_number_integer()) {
                    def.costs.emplace_back(cost.key(), cost.value().get<int>());
                }
            }
        }
        def.petBondBonus = row.value("petBondBonus", 0.f);
        def.fishingLuckBonus = row.value("fishingLuckBonus", 0.f);
        def.huntLuckBonus = row.value("huntLuckBonus", 0.f);
        def.goldFindBonus = row.value("goldFindBonus", 0.f);
        def.incomePerMinute = row.value("incomePerMinute", 0.f);
        def.incomeResourceId = row.value("incomeResourceId", std::string());
        out.push_back(std::move(def));
    }
    return out;
}

} // namespace

const char* categoryName(Category category) {
    switch (category) {
        case Category::Comfort: return "Comfort";
        case Category::Production: return "Production";
        case Category::Utility: return "Utility";
        case Category::Defence: return "Defence";
    }
    return "Structure";
}

const std::vector<StructureDef>& structures() {
    return core::contentCached<std::vector<StructureDef>>("building.structures",
                                                          [] { return build(); });
}

int indexOf(const std::string& id) {
    const auto& all = structures();
    for (int i = 0; i < (int)all.size(); ++i) {
        if (all[(size_t)i].id == id) return i;
    }
    return -1;
}

const StructureDef* find(const std::string& id) {
    const int index = indexOf(id);
    return index < 0 ? nullptr : &structures()[(size_t)index];
}

} // namespace dionite::building
