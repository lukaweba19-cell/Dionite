#include "Lifestyle/Building/BuildingDatabase.h"

namespace dionite::building {
namespace {

std::vector<StructureDef> build() {
    std::vector<StructureDef> out;

    auto add = [&out](const char* id, const char* name, Category category, int levelReq,
                      int region, int maxPerLevel, int buildSeconds, int goldCost,
                      std::vector<std::pair<std::string, int>> costs, const char* perk) {
        StructureDef def;
        def.id = id;
        def.name = name;
        def.category = category;
        def.levelReq = levelReq;
        def.region = region;
        def.maxPerLevel = maxPerLevel;
        def.buildSeconds = buildSeconds;
        def.goldCost = goldCost;
        def.costs = std::move(costs);
        def.perk = perk;
        out.push_back(std::move(def));
    };

    // Raw resource ids come from the gathering catalogue: 0 = Wood family,
    // 1 = Stone, 2 = Ore, 3 = Crystal, 4 = Organic, 5 = Exotic; each family has
    // five tiers (res_<family>_0..4).
    add("struct_campfire", "Campfire", Category::Comfort, 1, -1, 2, 8, 40,
        { { "res_0_0", 5 } }, "A warm fire: +4% fishing luck.");
    add("struct_chest", "Storage Chest", Category::Utility, 3, -1, 1, 12, 120,
        { { "res_0_0", 8 }, { "res_1_0", 4 } }, "Keeps the camp stocked: +3% sale gold.");
    add("struct_workbench", "Workbench", Category::Production, 5, -1, 1, 25, 250,
        { { "res_0_1", 10 }, { "res_1_1", 8 }, { "res_2_0", 4 } },
        "Sharpens the hunt: +3% hunting luck.");
    add("struct_petbed", "Pet Bed", Category::Comfort, 6, -1, 1, 15, 180,
        { { "res_0_0", 6 }, { "res_4_0", 3 } }, "Companions bond 50% faster.");
    add("struct_dock", "Fishing Dock", Category::Utility, 8, -1, 1, 40, 400,
        { { "res_0_1", 14 }, { "res_2_1", 6 } }, "Cast from solid boards: +10% fishing luck.");
    add("struct_blind", "Hunting Blind", Category::Utility, 10, -1, 1, 35, 350,
        { { "res_0_1", 10 }, { "res_4_2", 6 } }, "Concealment: +8% hunting luck.");
    add("struct_lumberyard", "Lumber Yard", Category::Production, 12, -1, 1, 60, 600,
        { { "res_0_2", 12 }, { "res_1_0", 6 } }, "Produces 6 Ashwood per minute.");
    add("struct_quarry", "Quarry", Category::Production, 14, -1, 1, 70, 750,
        { { "res_1_2", 16 }, { "res_2_1", 8 } }, "Produces 5 Granite per minute.");
    add("struct_mine", "Mine", Category::Production, 18, -1, 1, 90, 1100,
        { { "res_1_3", 18 }, { "res_2_2", 12 }, { "res_2_0", 4 } },
        "Produces 4 Copper per minute.");
    add("struct_crystalarray", "Crystal Array", Category::Production, 22, 2, 1, 120, 1600,
        { { "res_3_0", 12 }, { "res_3_2", 6 }, { "res_2_2", 4 } },
        "Produces 3 Quartz per minute (Crystal Fields only).");
    add("struct_watchtower", "Watchtower", Category::Defence, 26, -1, 1, 100, 1800,
        { { "res_1_3", 20 }, { "res_2_2", 12 }, { "res_1_2", 8 } },
        "Eyes on the horizon: +5% sale gold.");
    add("struct_trophyhall", "Trophy Hall", Category::Defence, 30, -1, 1, 150, 2500,
        { { "res_1_3", 16 }, { "res_3_2", 10 }, { "res_4_3", 6 } },
        "A monument to the hunt: +10% sale gold.");

    // Effects (kept next to the entries so the perk text and the numbers stay
    // in one place). Order matches the adds above.
    out[0].fishingLuckBonus = 0.04f;                     // campfire
    out[1].goldFindBonus = 0.03f;                        // storage chest
    out[2].huntLuckBonus = 0.03f;                        // workbench
    out[3].petBondBonus = 0.50f;                         // pet bed
    out[4].fishingLuckBonus = 0.10f;                     // fishing dock
    out[5].huntLuckBonus = 0.08f;                        // hunting blind
    out[6].incomePerMinute = 6.f;  out[6].incomeResourceId = "res_0_0"; // lumber yard
    out[7].incomePerMinute = 5.f;  out[7].incomeResourceId = "res_1_0"; // quarry
    out[8].incomePerMinute = 4.f;  out[8].incomeResourceId = "res_2_0"; // mine
    out[9].incomePerMinute = 3.f;  out[9].incomeResourceId = "res_3_0"; // crystal array
    out[10].goldFindBonus = 0.05f;                       // watchtower
    out[11].goldFindBonus = 0.10f;                       // trophy hall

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
    static const std::vector<StructureDef> all = build();
    return all;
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
