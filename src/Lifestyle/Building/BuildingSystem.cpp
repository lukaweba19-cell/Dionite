#include "Lifestyle/Building/BuildingSystem.h"

#include "Lifestyle/Gathering/GatherDatabase.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::building {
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

std::string resourceName(const std::string& id) {
    if (const auto* node = gathering::findNode(id)) return node->name;
    return id;
}

int regionOfLevelKey(int levelKey) {
    return (levelKey % 64) / 16;
}

} // namespace

void BuildingSystem::reset() {
    placed_.clear();
    phase_ = Phase::Idle;
    status_.clear();
    lastPlaced_ = -1;
    lastProgress_ = 0.f;
    incomeAccum_ = 0.f;
    incomeResource_.clear();
    incomeStacks_.clear();
}

std::string BuildingSystem::checkPlacement(int defIndex, int playerLevel, int levelKey) const {
    const auto& all = structures();
    if (defIndex < 0 || defIndex >= (int)all.size()) return "Unknown structure";
    const StructureDef& def = all[(size_t)defIndex];
    if (playerLevel < def.levelReq) {
        return "Requires level " + std::to_string(def.levelReq);
    }
    if (def.region >= 0 && def.region != regionOfLevelKey(levelKey)) {
        return "Can only be built in another region";
    }
    if (countFor(defIndex, levelKey) >= def.maxPerLevel) {
        return "Already built on this level";
    }
    return std::string();
}

int BuildingSystem::countFor(int defIndex, int levelKey) const {
    int count = 0;
    for (const auto& placed : placed_) {
        if (placed.def == defIndex && placed.levelKey == levelKey) ++count;
    }
    return count;
}

bool BuildingSystem::place(int defIndex, int playerLevel, int levelKey, float x, float z,
                           std::vector<std::pair<std::string, int>>* inoutPack,
                           int* inoutGold, std::string* reason) {
    const std::string blocked = checkPlacement(defIndex, playerLevel, levelKey);
    if (!blocked.empty()) {
        phase_ = Phase::Rejected;
        status_ = blocked;
        if (reason) *reason = blocked;
        return false;
    }
    const StructureDef& def = structures()[(size_t)defIndex];

    if (inoutGold && *inoutGold < def.goldCost) {
        const std::string message = "Need " + std::to_string(def.goldCost) + " gold";
        phase_ = Phase::Rejected;
        status_ = message;
        if (reason) *reason = message;
        return false;
    }

    // Check every cost before spending anything.
    for (const auto& cost : def.costs) {
        int held = 0;
        if (inoutPack) {
            for (const auto& entry : *inoutPack) {
                if (entry.first == cost.first) { held = entry.second; break; }
            }
        }
        if (held < cost.second) {
            const std::string message = "Need " + std::to_string(cost.second - held) + " more " +
                                        resourceName(cost.first);
            phase_ = Phase::Rejected;
            status_ = message;
            if (reason) *reason = message;
            return false;
        }
    }

    if (inoutGold) *inoutGold -= def.goldCost;
    if (inoutPack) {
        for (auto& entry : *inoutPack) {
            for (const auto& cost : def.costs) {
                if (cost.first != entry.first) continue;
                entry.second -= cost.second;
                if (entry.second < 0) entry.second = 0;
            }
        }
    }

    Placed placed;
    placed.def = defIndex;
    placed.levelKey = levelKey;
    placed.complete = def.buildSeconds <= 0;
    placed.remaining = (float)std::max(0, def.buildSeconds);
    placed.x = x;
    placed.z = z;
    placed_.push_back(placed);

    phase_ = placed.complete ? Phase::Completed : Phase::Building;
    lastPlaced_ = defIndex;
    lastProgress_ = placed.complete ? 1.f : 0.f;
    status_ = placed.complete ? def.name + " completed" : "Raising " + def.name + "…";
    return true;
}

void BuildingSystem::update(float dt) {
    if (dt <= 0.f) return;
    bool building = false;
    for (auto& placed : placed_) {
        if (placed.complete) continue;
        placed.remaining -= dt;
        if (placed.remaining <= 0.f) {
            placed.remaining = 0.f;
            placed.complete = true;
            const auto& def = structures()[(size_t)placed.def];
            phase_ = Phase::Completed;
            lastPlaced_ = placed.def;
            lastProgress_ = 1.f;
            status_ = def.name + " completed";
        } else {
            building = true;
            const auto& def = structures()[(size_t)placed.def];
            const float span = (float)std::max(1, def.buildSeconds);
            phase_ = Phase::Building;
            lastPlaced_ = placed.def;
            lastProgress_ = std::min(0.99f, 1.f - placed.remaining / span);
            lastProgress_ = std::max(lastProgress_, 0.01f);
        }
    }

    // Production income from completed structures.
    for (const auto& placed : placed_) {
        if (!placed.complete) continue;
        const auto& def = structures()[(size_t)placed.def];
        if (def.incomePerMinute <= 0.f || def.incomeResourceId.empty()) continue;
        incomeAccum_ += def.incomePerMinute * dt / 60.f;
        if (incomeAccum_ >= 1.f) {
            const int whole = (int)incomeAccum_;
            incomeAccum_ -= (float)whole;
            bool found = false;
            for (auto& entry : incomeStacks_) {
                if (entry.first == def.incomeResourceId) { entry.second += whole; found = true; break; }
            }
            if (!found) incomeStacks_.emplace_back(def.incomeResourceId, whole);
            incomeResource_ = def.incomeResourceId;
        }
    }

    if (!building && phase_ == Phase::Building) phase_ = Phase::Idle;
}

Bonuses BuildingSystem::bonuses() const {
    Bonuses total;
    for (const auto& placed : placed_) {
        if (!placed.complete) continue;
        const auto& def = structures()[(size_t)placed.def];
        total.petBond += def.petBondBonus;
        total.fishingLuck += def.fishingLuckBonus;
        total.huntLuck += def.huntLuckBonus;
        total.goldFind += def.goldFindBonus;
    }
    return total;
}

int BuildingSystem::takeIncome() {
    int total = 0;
    for (const auto& entry : incomeStacks_) total += entry.second;
    return total;
}

std::string BuildingSystem::costText(int defIndex) const {
    const auto& all = structures();
    if (defIndex < 0 || defIndex >= (int)all.size()) return std::string();
    std::string text;
    for (const auto& cost : all[(size_t)defIndex].costs) {
        if (!text.empty()) text += " · ";
        text += std::to_string(cost.second) + " " + resourceName(cost.first);
    }
    if (!text.empty() && all[(size_t)defIndex].goldCost > 0) text += " · ";
    if (all[(size_t)defIndex].goldCost > 0) {
        text += std::to_string(all[(size_t)defIndex].goldCost) + "g";
    }
    return text;
}

std::string BuildingSystem::serialize() const {
    std::string out = "{\"v\":1,\"income\":";
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.3f", (double)incomeAccum_);
    out += buffer;
    out += ",\"placed\":[";
    for (size_t i = 0; i < placed_.size(); ++i) {
        const Placed& placed = placed_[i];
        std::snprintf(buffer, sizeof(buffer),
                      "%s{\"d\":%d,\"lk\":%d,\"c\":%d,\"r\":%.2f,\"x\":%.2f,\"z\":%.2f}",
                      i ? "," : "", placed.def, placed.levelKey, placed.complete ? 1 : 0,
                      (double)placed.remaining, (double)placed.x, (double)placed.z);
        out += buffer;
    }
    out += "],\"stock\":[";
    for (size_t i = 0; i < incomeStacks_.size(); ++i) {
        std::snprintf(buffer, sizeof(buffer), "%s{\"id\":\"%s\",\"n\":%d}",
                      i ? "," : "", incomeStacks_[i].first.c_str(), incomeStacks_[i].second);
        out += buffer;
    }
    out += "]}";
    return out;
}

bool BuildingSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    incomeAccum_ = readFloat(json, "income", 0.f);

    size_t at = json.find("\"placed\":[");
    if (at != std::string::npos) {
        const size_t arrayEnd = json.find(']', at);
        size_t cursor = at;
        while ((cursor = json.find("{\"d\":", cursor)) != std::string::npos && cursor < arrayEnd) {
            const size_t objectEnd = json.find('}', cursor);
            if (objectEnd == std::string::npos) break;
            const std::string object = json.substr(cursor, objectEnd - cursor);
            Placed placed;
            placed.def = readInt(object, "d", -1);
            placed.levelKey = readInt(object, "lk", 0);
            placed.complete = readInt(object, "c", 0) != 0;
            placed.remaining = readFloat(object, "r", 0.f);
            placed.x = readFloat(object, "x", 0.f);
            placed.z = readFloat(object, "z", 0.f);
            if (placed.def >= 0 && placed.def < (int)structures().size()) {
                placed_.push_back(placed);
            }
            cursor = objectEnd + 1;
        }
    }

    at = json.find("\"stock\":[");
    if (at != std::string::npos) {
        const size_t arrayEnd = json.find(']', at);
        size_t cursor = at;
        while ((cursor = json.find("{\"id\":\"", cursor)) != std::string::npos && cursor < arrayEnd) {
            const size_t idStart = cursor + 7;
            const size_t idEnd = json.find('"', idStart);
            if (idEnd == std::string::npos) break;
            const std::string id = json.substr(idStart, idEnd - idStart);
            const size_t objectEnd = json.find('}', cursor);
            if (objectEnd == std::string::npos) break;
            const std::string object = json.substr(cursor, objectEnd - cursor);
            const int units = readInt(object, "n", 0);
            if (units > 0) incomeStacks_.emplace_back(id, units);
            cursor = objectEnd + 1;
        }
    }

    phase_ = placed_.empty() ? Phase::Idle : Phase::Completed;
    return true;
}

} // namespace dionite::building
