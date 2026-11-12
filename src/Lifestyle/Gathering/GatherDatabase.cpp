#include "Lifestyle/Gathering/GatherDatabase.h"

namespace dionite::gathering {
namespace {

struct NodeTemplate {
    const char* category;
    const char* terrain;
    const char* names[5];
    const char* rareId;
    Category cat;
    ToolFamily family;
    int region;
};

constexpr NodeTemplate kNodes[] = {
    { "Wood", "Forest", { "Ashwood", "Ironbark", "Silver Birch", "Elderwood", "Worldroot" },
      "resin_amber", Category::Wood, ToolFamily::Axe, 0 },
    { "Stone", "Cliffs", { "Granite", "Basalt", "Marble", "Obsidian", "Runestone" },
      "crystal_dust", Category::Stone, ToolFamily::Pickaxe, 0 },
    { "Ore", "Caverns", { "Copper Vein", "Iron Vein", "Silver Vein", "Gold Vein", "Starmetal Vein" },
      "ore_slag", Category::Ore, ToolFamily::Pickaxe, 1 },
    { "Crystal", "Crystal Fields", { "Quartz", "Amethyst", "Sunstone", "Void Crystal", "Aether Crystal" },
      "crystal_shard", Category::Crystal, ToolFamily::Chisel, 2 },
    { "Organic", "Marsh", { "Reed Fiber", "Amber Resin", "Bloodmoss", "Glowcap", "Wyrd Bloom" },
      "spore_sac", Category::Organic, ToolFamily::Sickle, 1 },
    { "Exotic", "Crater", { "Meteor Shard", "Void Salt", "Star Coral", "Aetherium", "Planet Core" },
      "void_mote", Category::Exotic, ToolFamily::Chisel, 4 },
};

constexpr int kPerFamily = 5;

std::vector<ToolDef> buildTools() {
    std::vector<ToolDef> out;
    struct FamilyTemplate { ToolFamily family; const char* names[5]; };
    const FamilyTemplate families[] = {
        { ToolFamily::Axe,     { "Stone Axe", "Iron Axe", "Steel Axe", "Crystal Axe", "Void Axe" } },
        { ToolFamily::Pickaxe, { "Stone Pick", "Iron Pick", "Steel Pick", "Crystal Pick", "Void Pick" } },
        { ToolFamily::Sickle,  { "Bone Sickle", "Iron Sickle", "Steel Sickle", "Crystal Sickle", "Void Sickle" } },
        { ToolFamily::Chisel,  { "Flint Chisel", "Iron Chisel", "Steel Chisel", "Crystal Chisel", "Void Chisel" } },
    };
    for (const auto& family : families) {
        for (int i = 0; i < 5; ++i) {
            ToolDef tool;
            tool.family = family.family;
            tool.tier = i + 1;
            tool.name = family.names[i];
            tool.speed = 1.f + 0.18f * (float)tool.tier;
            tool.yieldBonus = i;
            tool.doubleChance = 0.04f * (float)tool.tier;
            tool.rareChance = 0.03f * (float)tool.tier;
            tool.durability = 20 + 25 * tool.tier;
            tool.price = 80 * tool.tier * tool.tier;
            tool.levelReq = 1 + i * 8;
            tool.id = std::string("tool_") + std::to_string((int)family.family) + "_" +
                      std::to_string(tool.tier);
            out.push_back(std::move(tool));
        }
    }
    return out;
}

std::vector<ResourceNode> buildNodes() {
    std::vector<ResourceNode> out;
    for (const auto& family : kNodes) {
        for (int i = 0; i < kPerFamily; ++i) {
            ResourceNode node;
            node.category = family.cat;
            node.toolFamily = family.family;
            node.terrain = family.terrain;
            node.name = family.names[i];
            node.rareId = family.rareId;
            node.region = family.region;
            node.rarity = i + 1;
            node.requiredTier = i + 1;
            node.levelReq = 1 + i * 7;
            node.maxCharges = 3 + i;
            node.baseYield = 1 + i / 2;
            node.value = 8 + i * 7;
            node.gatherTime = 1.2f + 0.45f * (float)i;
            node.regrowSeconds = 40.f + 25.f * (float)i;
            node.bonusChance = 0.08f + 0.02f * (float)i;
            node.id = std::string("res_") + std::to_string((int)family.cat) + "_" +
                      std::to_string(i);
            out.push_back(std::move(node));
        }
    }
    return out;
}

} // namespace

const char* toolFamilyName(ToolFamily family) {
    switch (family) {
        case ToolFamily::Axe: return "Axe";
        case ToolFamily::Pickaxe: return "Pickaxe";
        case ToolFamily::Sickle: return "Sickle";
        case ToolFamily::Chisel: return "Chisel";
    }
    return "Tool";
}

const char* categoryName(Category category) {
    switch (category) {
        case Category::Wood: return "Wood";
        case Category::Stone: return "Stone";
        case Category::Ore: return "Ore";
        case Category::Crystal: return "Crystal";
        case Category::Organic: return "Organic";
        case Category::Exotic: return "Exotic";
    }
    return "Resource";
}

const std::vector<ToolDef>& toolDefs() {
    static const std::vector<ToolDef> all = buildTools();
    return all;
}

const std::vector<ResourceNode>& nodes() {
    static const std::vector<ResourceNode> all = buildNodes();
    return all;
}

int toolIndexOf(const std::string& id) {
    const auto& all = toolDefs();
    for (int i = 0; i < (int)all.size(); ++i) {
        if (all[(size_t)i].id == id) return i;
    }
    return -1;
}

const ToolDef* findTool(const std::string& id) {
    const int index = toolIndexOf(id);
    return index < 0 ? nullptr : &toolDefs()[(size_t)index];
}

int nodeIndexOf(const std::string& id) {
    const auto& all = nodes();
    for (int i = 0; i < (int)all.size(); ++i) {
        if (all[(size_t)i].id == id) return i;
    }
    return -1;
}

const ResourceNode* findNode(const std::string& id) {
    const int index = nodeIndexOf(id);
    return index < 0 ? nullptr : &nodes()[(size_t)index];
}

} // namespace dionite::gathering
