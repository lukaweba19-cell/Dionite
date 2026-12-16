#include "Lifestyle/Gathering/GatherDatabase.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>

namespace dionite::gathering {
namespace {

std::vector<ToolDef> loadTools() {
    std::vector<ToolDef> out;
    for (const auto& row : core::catalogueArray("tools")) {
        ToolDef tool;
        tool.id = row.value("id", std::string());
        tool.name = row.value("name", std::string());
        const int family = row.value("family", 0);
        tool.family = (ToolFamily)std::max(0, std::min((int)ToolFamily::Chisel, family));
        tool.tier = row.value("tier", 1);
        tool.speed = row.value("speed", 1.f);
        tool.yieldBonus = row.value("yieldBonus", 0);
        tool.doubleChance = row.value("doubleChance", 0.f);
        tool.rareChance = row.value("rareChance", 0.f);
        tool.durability = row.value("durability", 40);
        tool.price = row.value("price", 80);
        tool.levelReq = row.value("levelReq", 1);
        out.push_back(std::move(tool));
    }
    return out;
}

std::vector<ResourceNode> loadNodes() {
    std::vector<ResourceNode> out;
    for (const auto& row : core::catalogueArray("nodes")) {
        ResourceNode node;
        node.id = row.value("id", std::string());
        node.name = row.value("name", std::string());
        node.terrain = row.value("terrain", std::string());
        node.rareId = row.value("rareId", std::string());
        const int category = row.value("category", 0);
        node.category = (Category)std::max(0, std::min((int)Category::Exotic, category));
        const int family = row.value("toolFamily", 0);
        node.toolFamily = (ToolFamily)std::max(0, std::min((int)ToolFamily::Chisel, family));
        node.rarity = row.value("rarity", 1);
        node.levelReq = row.value("levelReq", 1);
        node.region = row.value("region", 0);
        node.requiredTier = row.value("requiredTier", 1);
        node.maxCharges = row.value("maxCharges", 3);
        node.baseYield = row.value("baseYield", 1);
        node.value = row.value("value", 10);
        node.gatherTime = row.value("gatherTime", 1.6f);
        node.regrowSeconds = row.value("regrowSeconds", 60.f);
        node.bonusChance = row.value("bonusChance", 0.10f);
        out.push_back(std::move(node));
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
    return core::contentCached<std::vector<ToolDef>>("gather.tools",
                                                     [] { return loadTools(); });
}

const std::vector<ResourceNode>& nodes() {
    return core::contentCached<std::vector<ResourceNode>>("gather.nodes",
                                                          [] { return loadNodes(); });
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
