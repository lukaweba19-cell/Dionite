#include "Space/ShipSystem.h"

#include "Lifestyle/Gathering/GatherDatabase.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::space {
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

std::vector<ShipStageDef> buildStages() {
    std::vector<ShipStageDef> out;
    auto add = [&out](const char* id, const char* name, int levelReq, int goldCost,
                      int buildSeconds, std::vector<std::pair<std::string, int>> costs,
                      const char* description) {
        ShipStageDef stage;
        stage.id = id;
        stage.name = name;
        stage.levelReq = levelReq;
        stage.goldCost = goldCost;
        stage.buildSeconds = buildSeconds;
        stage.costs = std::move(costs);
        stage.description = description;
        out.push_back(std::move(stage));
    };

    add("ship_hull", "Frame & Hull", 10, 1200, 20,
        { { "res_0_2", 12 }, { "res_1_2", 10 } },
        "Lay the keel and seal the hull.");
    add("ship_engine", "Engine", 12, 1800, 30,
        { { "res_2_2", 8 }, { "res_2_1", 10 } },
        "Thrust enough to break atmo.");
    add("ship_life", "Life Support", 14, 1600, 30,
        { { "res_4_2", 8 }, { "res_3_0", 6 } },
        "Air, heat and water for the long dark.");
    add("ship_cargo", "Cargo Hold", 16, 2000, 40,
        { { "res_0_3", 10 }, { "res_1_3", 6 } },
        "Room for everything you strip from a world.");
    add("ship_gear", "Landing Gear", 18, 2200, 45,
        { { "res_2_3", 8 }, { "res_3_1", 6 } },
        "Set down on rock, ice or worse.");
    add("ship_systems", "Advanced Systems", 24, 3500, 60,
        { { "res_3_3", 8 }, { "res_5_0", 4 } },
        "Scanners and a jump drive that trusts the seed.");
    return out;
}

} // namespace

const std::vector<ShipStageDef>& shipStages() {
    static const std::vector<ShipStageDef> stages = buildStages();
    return stages;
}

ShipSystem::ShipSystem() { reset(); }

void ShipSystem::reset() {
    stage_ = 0;
    building_ = false;
    timer_ = 0.f;
    duration_ = 1.f;
    progress_ = 0.f;
    launched_ = false;
    status_.clear();
}

bool ShipSystem::canBuildNext(int playerLevel, int gold,
                              const std::vector<std::pair<std::string, int>>& pack,
                              std::string* reason) const {
    const auto& stages = shipStages();
    auto fail = [reason](const std::string& text) {
        if (reason) *reason = text;
        return false;
    };
    if (ready()) return fail("All stages are installed");
    if (building_) return fail("Already installing " + stages[(size_t)stage_].name);
    const ShipStageDef& stage = stages[(size_t)stage_];
    if (playerLevel < stage.levelReq) {
        return fail("Requires level " + std::to_string(stage.levelReq));
    }
    if (gold < stage.goldCost) {
        return fail("Need " + std::to_string(stage.goldCost) + " gold");
    }
    for (const auto& cost : stage.costs) {
        int held = 0;
        for (const auto& entry : pack) {
            if (entry.first == cost.first) { held = entry.second; break; }
        }
        if (held < cost.second) {
            return fail("Need " + std::to_string(cost.second - held) + " more " +
                        resourceName(cost.first));
        }
    }
    return true;
}

bool ShipSystem::buildNext(int playerLevel, int* inoutGold,
                           std::vector<std::pair<std::string, int>>* inoutPack,
                           std::string* reason) {
    std::vector<std::pair<std::string, int>> emptyPack;
    const auto& pack = inoutPack ? *inoutPack : emptyPack;
    if (!canBuildNext(playerLevel, inoutGold ? *inoutGold : 0, pack, reason)) {
        status_ = reason ? *reason : status_;
        return false;
    }
    if (ready() || building_) return false;

    const ShipStageDef& stage = shipStages()[(size_t)stage_];
    if (inoutGold) *inoutGold -= stage.goldCost;
    if (inoutPack) {
        for (auto& entry : *inoutPack) {
            for (const auto& cost : stage.costs) {
                if (cost.first != entry.first) continue;
                entry.second = std::max(0, entry.second - cost.second);
            }
        }
    }

    building_ = true;
    timer_ = 0.f;
    duration_ = (float)std::max(1, stage.buildSeconds);
    progress_ = 0.f;
    status_ = "Installing " + stage.name + "…";
    return true;
}

void ShipSystem::update(float dt) {
    if (dt <= 0.f || !building_) return;
    timer_ += dt;
    progress_ = std::min(1.f, timer_ / duration_);
    if (progress_ < 1.f) return;

    const std::string installed = shipStages()[(size_t)stage_].name;
    ++stage_;
    building_ = false;
    timer_ = 0.f;
    progress_ = ready() ? 1.f : 0.f;
    status_ = ready() ? installed + " installed — the ship is space-worthy"
                      : installed + " installed";
}

bool ShipSystem::launch() {
    if (!ready()) {
        status_ = "The ship is not finished";
        return false;
    }
    launched_ = true;
    status_ = "Launching";
    return true;
}

std::string ShipSystem::costText(int index) const {
    const auto& stages = shipStages();
    if (index < 0 || index >= (int)stages.size()) return std::string();
    std::string text;
    for (const auto& cost : stages[(size_t)index].costs) {
        if (!text.empty()) text += " · ";
        text += std::to_string(cost.second) + " " + resourceName(cost.first);
    }
    if (!text.empty() && stages[(size_t)index].goldCost > 0) text += " · ";
    text += std::to_string(stages[(size_t)index].goldCost) + "g";
    return text;
}

std::string ShipSystem::serialize() const {
    char buffer[128];
    std::snprintf(buffer, sizeof(buffer),
                  "{\"v\":1,\"stage\":%d,\"building\":%d,\"timer\":%.2f,\"dur\":%.2f,"
                  "\"launched\":%d}",
                  stage_, building_ ? 1 : 0, (double)timer_, (double)duration_,
                  launched_ ? 1 : 0);
    return std::string(buffer);
}

bool ShipSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    stage_ = std::max(0, std::min((int)shipStages().size(), readInt(json, "stage", 0)));
    building_ = readInt(json, "building", 0) != 0 && stage_ < (int)shipStages().size();
    timer_ = readFloat(json, "timer", 0.f);
    duration_ = std::max(1.f, readFloat(json, "dur", 1.f));
    progress_ = building_ ? std::min(1.f, timer_ / duration_) : 0.f;
    launched_ = readInt(json, "launched", 0) != 0;
    return true;
}

} // namespace dionite::space
