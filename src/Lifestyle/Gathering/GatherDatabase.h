// ============================================================================
// Dionite — Gathering: tool and resource catalogue.
//
// Five tool tiers (Primitive, Common Metal, Refined, Crystal, Void) across four
// families, and six resource categories spread over the five regions. Every
// node declares the tool family and tier it needs, how long it takes, how many
// charges it holds before depleting and how long it takes to regrow.
// ============================================================================
#pragma once

#include <string>
#include <vector>

namespace dionite::gathering {

enum class ToolFamily : int32_t { Axe = 0, Pickaxe, Sickle, Chisel };
enum class Category : int32_t { Wood = 0, Stone, Ore, Crystal, Organic, Exotic };

const char* toolFamilyName(ToolFamily family);
const char* categoryName(Category category);

struct ToolDef {
    std::string id;
    std::string name;
    ToolFamily family = ToolFamily::Axe;
    int tier = 1;              // 1..5
    float speed = 1.f;         // gather-rate multiplier
    int yieldBonus = 0;        // extra units per successful gather
    float doubleChance = 0.f;  // chance of a bonus haul
    float rareChance = 0.f;    // chance of the node's secondary resource
    int durability = 40;       // gathers before repair
    int price = 80;
    int levelReq = 1;
};

struct ResourceNode {
    std::string id;
    std::string name;
    std::string terrain;
    std::string rareId;        // secondary resource id, empty for none
    Category category = Category::Wood;
    ToolFamily toolFamily = ToolFamily::Axe;
    int rarity = 1;            // 1..5
    int levelReq = 1;
    int region = 0;            // 0..4, world biome index
    int requiredTier = 1;      // minimum tool tier
    int maxCharges = 3;        // gathers before depletion
    int baseYield = 1;
    int value = 10;            // gold per unit when sold
    float gatherTime = 1.6f;   // seconds at tool speed 1.0
    float regrowSeconds = 60.f;
    float bonusChance = 0.10f; // chance of a double haul before tool bonuses
};

const std::vector<ToolDef>& toolDefs();
const std::vector<ResourceNode>& nodes();

const ToolDef* findTool(const std::string& id);
const ResourceNode* findNode(const std::string& id);
int toolIndexOf(const std::string& id);
int nodeIndexOf(const std::string& id);

} // namespace dionite::gathering
