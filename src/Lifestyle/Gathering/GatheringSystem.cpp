#include "Lifestyle/Gathering/GatheringSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace dionite::gathering {
namespace {

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

float readFloat(const std::string& json, const char* key, float fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return (float)std::atof(json.c_str() + at + needle.size());
}

} // namespace

GatheringSystem::GatheringSystem() {
    reset();
}

void GatheringSystem::reset() {
    phase_ = Phase::Idle;
    outcome_ = Outcome::None;
    activeNode_ = -1;
    timer_ = 0.f;
    progress_ = 0.f;
    status_.clear();

    nodes_.clear();
    nodes_.reserve(nodes().size());
    for (const auto& node : nodes()) {
        NodeState state;
        state.id = node.id;
        state.charges = node.maxCharges;
        nodes_.push_back(std::move(state));
    }

    ownedTools_.clear();
    // Every character starts with the primitive tool of each family so the
    // loop is playable before the first purchase (and before any gold).
    for (int i = 0; i < (int)toolDefs().size(); ++i) {
        if (toolDefs()[(size_t)i].tier != 1) continue;
        ToolState starter;
        starter.def = i;
        starter.durability = toolDefs()[(size_t)i].durability;
        ownedTools_.push_back(starter);
    }
    equipped_ = ownedTools_.empty() ? -1 : 0;
    resources_.clear();
}

void GatheringSystem::dismiss() {
    phase_ = Phase::Idle;
    outcome_ = Outcome::None;
    activeNode_ = -1;
    timer_ = 0.f;
    progress_ = 0.f;
    status_.clear();
}

bool GatheringSystem::begin(int nodeIndex, const Context& context) {
    const auto& all = nodes();
    if (nodeIndex < 0 || nodeIndex >= (int)all.size()) return false;
    if (busy()) return false;

    const ResourceNode& node = all[(size_t)nodeIndex];
    if (!context.nearNode) {
        status_ = "Stand at a resource node to gather";
        return false;
    }
    if (context.playerLevel < node.levelReq) {
        status_ = "You are not experienced enough to harvest this";
        return false;
    }

    NodeState& state = nodeStateRef(nodeIndex);
    if (state.charges <= 0) {
        status_ = "This node is depleted — it is regrowing";
        return false;
    }

    const ToolDef* tool = equippedDef();
    if (!tool) {
        status_ = "Equip a gathering tool first";
        return false;
    }
    if (tool->family != node.toolFamily) {
        status_ = std::string("This node needs a ") + toolFamilyName(node.toolFamily);
        return false;
    }
    if (tool->tier < node.requiredTier) {
        status_ = "Your tool is too crude for this node";
        return false;
    }
    if (toolDurability(equipped_) <= 0) {
        status_ = "Your tool is broken — repair it first";
        return false;
    }

    const ToolBonus& bonus = toolBonus(equipped_);
    activeNode_ = nodeIndex;
    phase_ = Phase::Gathering;
    outcome_ = Outcome::None;
    timer_ = 0.f;
    progress_ = 0.f;
    duration_ = std::max(0.35f, node.gatherTime /
                        std::max(0.5f, tool->speed * (1.f + bonus.speedPct)));
    rng_ = 0x9E3779B9u ^ (uint32_t)(nodeIndex * 2654435761u) ^ (uint32_t)(state.gathered * 131u);
    status_ = std::string("Gathering ") + node.name + "…";
    return true;
}

void GatheringSystem::update(float dt, const Context& context) {
    nearNode_ = context.nearNode;
    if (dt <= 0.f) return;

    // Regrow depleted nodes even while idle.
    for (size_t i = 0; i < nodes_.size() && i < nodes().size(); ++i) {
        NodeState& state = nodes_[i];
        if (state.charges > 0) continue;
        state.regrow = std::max(0.f, state.regrow - dt);
        if (state.regrow <= 0.f) {
            state.charges = nodes()[i].maxCharges;
        }
    }

    if (phase_ != Phase::Gathering) return;

    timer_ += dt;
    progress_ = std::min(1.f, timer_ / std::max(0.1f, duration_));
    if (progress_ < 1.f) return;

    resolve(context);
}

Outcome GatheringSystem::resolve(const Context& context) {
    (void)context;
    const auto& all = nodes();
    if (activeNode_ < 0 || activeNode_ >= (int)all.size()) {
        finish(Outcome::Failed, "Nothing to gather");
        return Outcome::Failed;
    }
    const ResourceNode& node = all[(size_t)activeNode_];
    NodeState& state = nodeStateRef(activeNode_);

    ToolState* tool = nullptr;
    for (auto& owned : ownedTools_) {
        if (owned.def == equipped_) { tool = &owned; break; }
    }
    if (!tool) {
        finish(Outcome::Failed, "No tool equipped");
        return Outcome::Failed;
    }

    state.charges = std::max(0, state.charges - 1);
    ++state.gathered;
    if (state.charges == 0) {
        state.regrow = node.regrowSeconds;
        ++state.depleted;
    }

    tool->durability = std::max(0, tool->durability - 1);
    const bool broke = tool->durability == 0;
    if (broke) {
        finish(Outcome::Failed, "Your tool broke on the final swing");
        return Outcome::Failed;
    }

    const ToolDef* def = equippedDef();
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    const float roll = (float)(rng_ % 1000u) / 1000.f;

    const ToolBonus& toolBon = toolBonus(equipped_);
    int units = node.baseYield + (def ? def->yieldBonus : 0) + toolBon.yieldBonus;
    if (context.yieldMultiplier > 1.f || !context.favoredResourceId.empty()) {
        float mult = context.yieldMultiplier;
        if (!context.favoredResourceId.empty() && node.id == context.favoredResourceId) {
            mult *= 1.75f;
        }
        units = std::max(1, (int)std::lround((float)units * mult));
    }
    const float bonusChance = node.bonusChance + (def ? def->doubleChance : 0.f);
    const bool bonus = roll < bonusChance;
    if (bonus) units *= 2;
    addStack(node.id, units);

    bool rare = false;
    if (!node.rareId.empty() && def) {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        const float rareRoll = (float)(rng_ % 1000u) / 1000.f;
        if (rareRoll < def->rareChance + toolBon.rarePct) {
            addStack(node.rareId, 1);
            rare = true;
        }
    }

    if (bonus) {
        finish(Outcome::Bonus, rare ? "Bonus haul — and a rare find" : "Bonus haul");
        return Outcome::Bonus;
    }
    finish(Outcome::Success, rare ? "Harvested — with a rare find" : "Harvested");
    return Outcome::Success;
}

void GatheringSystem::finish(Outcome outcome, const char* message) {
    outcome_ = outcome;
    phase_ = outcome == Outcome::Failed ? Phase::Failed
           : outcome == Outcome::Bonus ? Phase::Bonus
           : Phase::Success;
    timer_ = 0.f;
    progress_ = 1.f;
    status_ = message ? message : "";
    activeNode_ = -1;
}

bool GatheringSystem::toolOwned(int toolDefIndex) const {
    for (const auto& owned : ownedTools_) {
        if (owned.def == toolDefIndex) return true;
    }
    return false;
}

bool GatheringSystem::toolBroken(int toolDefIndex) const {
    return toolDurability(toolDefIndex) <= 0;
}

int GatheringSystem::toolDurability(int toolDefIndex) const {
    for (const auto& owned : ownedTools_) {
        if (owned.def == toolDefIndex) return owned.durability;
    }
    return 0;
}

void GatheringSystem::setToolBonus(int toolDefIndex, const ToolBonus& bonus) {
    if (toolDefIndex < 0) return;
    toolBonuses_[toolDefIndex] = bonus;
}

const ToolBonus& GatheringSystem::toolBonus(int toolDefIndex) const {
    static const ToolBonus none;
    const auto it = toolBonuses_.find(toolDefIndex);
    return it == toolBonuses_.end() ? none : it->second;
}

const ToolDef* GatheringSystem::equippedDef() const {
    if (equipped_ < 0 || equipped_ >= (int)toolDefs().size()) return nullptr;
    return &toolDefs()[(size_t)equipped_];
}

bool GatheringSystem::buyTool(int toolDefIndex, int playerLevel, int* inoutGold) {
    const auto& all = toolDefs();
    if (toolDefIndex < 0 || toolDefIndex >= (int)all.size()) return false;
    if (toolOwned(toolDefIndex)) return false;
    const ToolDef& def = all[(size_t)toolDefIndex];
    if (playerLevel < def.levelReq) return false;
    if (inoutGold && *inoutGold < def.price) return false;

    if (inoutGold) *inoutGold -= def.price;
    ToolState state;
    state.def = toolDefIndex;
    state.durability = def.durability;
    ownedTools_.push_back(state);
    if (equipped_ < 0) equipped_ = toolDefIndex;
    return true;
}

bool GatheringSystem::grantTool(int toolDefIndex) {
    const auto& all = toolDefs();
    if (toolDefIndex < 0 || toolDefIndex >= (int)all.size()) return false;
    if (toolOwned(toolDefIndex)) return false;
    ToolState state;
    state.def = toolDefIndex;
    state.durability = all[(size_t)toolDefIndex].durability;
    ownedTools_.push_back(state);
    equipped_ = toolDefIndex;
    return true;
}

bool GatheringSystem::equipTool(int toolDefIndex) {
    if (toolDefIndex < 0) {
        equipped_ = -1;
        return true;
    }
    if (!toolOwned(toolDefIndex) || toolDefIndex >= (int)toolDefs().size()) return false;
    equipped_ = toolDefIndex;
    return true;
}

int GatheringSystem::repairTool(int toolDefIndex, int* inoutGold) {
    const auto& all = toolDefs();
    if (toolDefIndex < 0 || toolDefIndex >= (int)all.size()) return 0;
    ToolState* owned = nullptr;
    for (auto& tool : ownedTools_) {
        if (tool.def == toolDefIndex) { owned = &tool; break; }
    }
    if (!owned) return 0;
    const ToolDef& def = all[(size_t)toolDefIndex];
    const int missing = def.durability - owned->durability;
    if (missing <= 0) return 0;
    const int cost = missing * std::max(1, def.tier) * 2;
    if (inoutGold) {
        if (*inoutGold < cost) return 0;
        *inoutGold -= cost;
    }
    owned->durability = def.durability;
    return cost;
}

const NodeState* GatheringSystem::nodeState(int nodeIndex) const {
    if (nodeIndex < 0 || nodeIndex >= (int)nodes_.size()) return nullptr;
    return &nodes_[(size_t)nodeIndex];
}

NodeState& GatheringSystem::nodeStateRef(int nodeIndex) {
    if ((int)nodes_.size() <= nodeIndex) {
        nodes_.resize((size_t)nodeIndex + 1);
    }
    NodeState& state = nodes_[(size_t)nodeIndex];
    if (state.id.empty() && nodeIndex < (int)nodes().size()) {
        state.id = nodes()[(size_t)nodeIndex].id;
        state.charges = nodes()[(size_t)nodeIndex].maxCharges;
    }
    return state;
}

int GatheringSystem::resourceCount(const std::string& id) const {
    for (const auto& entry : resources_) {
        if (entry.first == id) return entry.second;
    }
    return 0;
}

int GatheringSystem::totalResourceUnits() const {
    int total = 0;
    for (const auto& entry : resources_) total += entry.second;
    return total;
}

void GatheringSystem::addStack(const std::string& id, int units) {
    if (units <= 0 || id.empty()) return;
    for (auto& entry : resources_) {
        if (entry.first == id) { entry.second += units; return; }
    }
    resources_.emplace_back(id, units);
}

int GatheringSystem::sellResources() {
    int gold = 0;
    for (const auto& entry : resources_) {
        int unitValue = 12; // secondary materials sell a little higher
        if (const ResourceNode* node = findNode(entry.first)) unitValue = node->value;
        gold += unitValue * entry.second;
    }
    resources_.clear();
    return gold;
}

std::string GatheringSystem::serialize() const {
    std::string out = "{\"v\":1,\"equipped\":";
    out += std::to_string(equipped_);
    out += ",\"nodes\":[";
    for (size_t i = 0; i < nodes_.size(); ++i) {
        const NodeState& state = nodes_[i];
        char buffer[160];
        std::snprintf(buffer, sizeof(buffer), "%s{\"i\":%d,\"c\":%d,\"r\":%.2f,\"g\":%d,\"d\":%d}",
                      i ? "," : "", (int)i, state.charges, (double)state.regrow,
                      state.gathered, state.depleted);
        out += buffer;
    }
    out += "],\"tools\":[";
    for (size_t i = 0; i < ownedTools_.size(); ++i) {
        char buffer[96];
        std::snprintf(buffer, sizeof(buffer), "%s{\"def\":%d,\"dur\":%d}",
                      i ? "," : "", ownedTools_[i].def, ownedTools_[i].durability);
        out += buffer;
    }
    out += "],\"resources\":[";
    for (size_t i = 0; i < resources_.size(); ++i) {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "%s{\"id\":\"%s\",\"n\":%d}",
                      i ? "," : "", resources_[i].first.c_str(), resources_[i].second);
        out += buffer;
    }
    out += "]}";
    return out;
}

bool GatheringSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();

    // Starters are a new-character convenience, not saved state.
    ownedTools_.clear();
    equipped_ = readInt(json, "equipped", -1);

    size_t at = json.find("\"nodes\":[");
    if (at != std::string::npos) {
        const size_t arrayEnd = json.find(']', at);
        size_t cursor = at;
        while ((cursor = json.find("{\"i\":", cursor)) != std::string::npos && cursor < arrayEnd) {
            const size_t objectEnd = json.find('}', cursor);
            if (objectEnd == std::string::npos) break;
            const std::string object = json.substr(cursor, objectEnd - cursor);
            const int index = readInt(object, "i", -1);
            if (index >= 0 && index < (int)nodes_.size()) {
                NodeState& state = nodes_[(size_t)index];
                state.charges = readInt(object, "c", state.charges);
                state.regrow = readFloat(object, "r", 0.f);
                state.gathered = readInt(object, "g", 0);
                state.depleted = readInt(object, "d", 0);
            }
            cursor = objectEnd + 1;
        }
    }

    at = json.find("\"tools\":[");
    if (at != std::string::npos) {
        const size_t arrayEnd = json.find(']', at);
        size_t cursor = at;
        while ((cursor = json.find("\"def\":", cursor)) != std::string::npos && cursor < arrayEnd) {
            const std::string object = json.substr(cursor, json.find('}', cursor) - cursor);
            const int def = readInt(object, "def", -1);
            const int dur = readInt(object, "dur", 0);
            if (def >= 0 && def < (int)toolDefs().size()) {
                ToolState state;
                state.def = def;
                state.durability = dur;
                ownedTools_.push_back(state);
            }
            cursor = json.find('}', cursor);
            if (cursor == std::string::npos) break;
            ++cursor;
        }
    }

    at = json.find("\"resources\":[");
    if (at != std::string::npos) {
        const size_t arrayEnd = json.find(']', at);
        size_t cursor = at;
        while ((cursor = json.find("{\"id\":\"", cursor)) != std::string::npos && cursor < arrayEnd) {
            const size_t idStart = cursor + 7;
            const size_t idEnd = json.find('"', idStart);
            if (idEnd == std::string::npos) break;
            const std::string id = json.substr(idStart, idEnd - idStart);
            const std::string object = json.substr(cursor, arrayEnd - cursor);
            addStack(id, readInt(object, "n", 0));
            cursor = json.find('}', cursor);
            if (cursor == std::string::npos) break;
            ++cursor;
        }
    }

    if (equipped_ >= (int)toolDefs().size() || !toolOwned(equipped_)) equipped_ = -1;
    return true;
}

} // namespace dionite::gathering
