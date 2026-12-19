// ============================================================================
// Dionite — Gathering: node depletion, regrowth, tools and yields.
//
// Pick a node you are standing at, gather with an equipped tool: a node costs
// charges, a tool costs durability, and the outcome is a normal haul, a bonus
// haul (double + a chance at the node's rare secondary) or a failure when the
// tool breaks on the final swing. Depleted nodes regrow on a timer, so the loop
// never dead-ends. Everything serialises under the "gathering" save key.
// ============================================================================
#pragma once

#include "Lifestyle/Gathering/GatherDatabase.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace dionite::gathering {

enum class Phase : int32_t { Idle = 0, Gathering, Success, Bonus, Failed };
enum class Outcome : int32_t { None = 0, Success, Bonus, Failed };

struct Context {
    int region = 0;
    int playerLevel = 1;
    bool nearNode = false;
    /// Planet modifiers: global yield scale plus a favoured node id.
    float yieldMultiplier = 1.f;
    std::string favoredResourceId;
};

struct NodeState {
    std::string id;
    int charges = 0;
    float regrow = 0.f;
    int gathered = 0;
    int depleted = 0;
};

struct ToolState {
    int def = -1;
    int durability = 0;
};

/// Bonuses granted by gems, runes and enchantments socketed into a tool. The
/// runtime refreshes these from the equipped tool's modifiers.
struct ToolBonus {
    float speedPct = 0.f;
    int   yieldBonus = 0;
    float rarePct = 0.f;
};

class GatheringSystem {
public:
    GatheringSystem();

    void reset();
    void dismiss();

    /// Begin gathering a node. Fails without a nearby node, without the right
    /// tool family/tier, when the node is depleted or the tool is broken.
    bool begin(int nodeIndex, const Context& context);
    void update(float dt, const Context& context);

    /// Buy a tool definition with gold. Fails when owned, under-levelled or
    /// when there is not enough gold.
    bool buyTool(int toolDefIndex, int playerLevel, int* inoutGold);
    /// Grant a tool directly (crafted or quest reward), without gold or level
    /// checks. The new tool is equipped. Fails when already owned or invalid.
    bool grantTool(int toolDefIndex);
    /// Equip an owned tool (pass -1 to unequip).
    bool equipTool(int toolDefIndex);
    /// Repair an owned tool. Returns the gold spent, 0 when nothing to repair.
    int repairTool(int toolDefIndex, int* inoutGold);

    Phase phase() const { return phase_; }
    Outcome outcome() const { return outcome_; }
    bool busy() const { return phase_ == Phase::Gathering; }
    bool nearNode() const { return nearNode_; }
    int activeNode() const { return activeNode_; }
    float progress() const { return progress_; }
    std::string status() const { return status_; }

    bool toolOwned(int toolDefIndex) const;
    bool toolBroken(int toolDefIndex) const;
    int  toolDurability(int toolDefIndex) const;
    int  equippedTool() const { return equipped_; }
    const ToolDef* equippedDef() const;
    /// Applied to the tool's gather speed, yield and rare-find chance.
    void setToolBonus(int toolDefIndex, const ToolBonus& bonus);
    const ToolBonus& toolBonus(int toolDefIndex) const;
    int  ownedToolCount() const { return (int)ownedTools_.size(); }

    const NodeState* nodeState(int nodeIndex) const;
    NodeState& nodeStateRef(int nodeIndex);
    int  resourceCount(const std::string& id) const;
    int  totalResourceUnits() const;
    const std::vector<std::pair<std::string, int>>& resources() const { return resources_; }
    std::vector<std::pair<std::string, int>>& resourcesRef() { return resources_; }
    const std::vector<std::pair<std::string, int>>& resourcesRef() const { return resources_; }
    /// Grant units directly (structure income, rewards).
    void grantResource(const std::string& id, int units) { addStack(id, units); }

    /// Sell every gathered unit. Returns the gold granted.
    int sellResources();

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    Outcome resolve(const Context& context);
    void addStack(const std::string& id, int units);
    void finish(Outcome outcome, const char* message);

    Phase phase_ = Phase::Idle;
    Outcome outcome_ = Outcome::None;
    bool nearNode_ = false;
    int activeNode_ = -1;
    float timer_ = 0.f;
    float duration_ = 1.6f;
    float progress_ = 0.f;
    std::string status_;
    uint32_t rng_ = 0xC0FFEEu;

    std::vector<NodeState> nodes_;
    std::vector<ToolState> ownedTools_;
    std::unordered_map<int, ToolBonus> toolBonuses_;
    int equipped_ = -1;
    std::vector<std::pair<std::string, int>> resources_;
};

} // namespace dionite::gathering
