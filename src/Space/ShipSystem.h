// ============================================================================
// Dionite — Spaceship construction.
//
// Six stages, in order: Hull, Engine, Life Support, Cargo Hold, Landing Gear,
// Advanced Systems. Each stage is paid for with gold and gathered resources,
// gated by level, and takes time to install. When the last stage completes the
// ship is space-worthy and can launch.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace dionite::space {

struct ShipStageDef {
    std::string id;
    std::string name;
    std::string description;
    int levelReq = 1;
    int goldCost = 0;
    int buildSeconds = 10;
    std::vector<std::pair<std::string, int>> costs;
};

const std::vector<ShipStageDef>& shipStages();

class ShipSystem {
public:
    ShipSystem();

    void reset();
    void update(float dt);

    /// Start installing the next stage. Every gate is checked before spending.
    bool buildNext(int playerLevel, int* inoutGold,
                   std::vector<std::pair<std::string, int>>* inoutPack,
                   std::string* reason);

    /// Gate check only — nothing is spent.
    bool canBuildNext(int playerLevel, int gold,
                      const std::vector<std::pair<std::string, int>>& pack,
                      std::string* reason = nullptr) const;

    bool ready() const { return stage_ >= (int)shipStages().size(); }
    bool building() const { return building_; }
    float progress() const { return progress_; }
    int stage() const { return stage_; }
    int stageCount() const { return (int)shipStages().size(); }
    bool complete(int index) const { return index < stage_; }
    std::string status() const { return status_; }
    std::string costText(int index) const;

    /// Mark the ship as launched (first space trip). Fails when incomplete.
    bool launch();

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    int stage_ = 0;
    bool building_ = false;
    float timer_ = 0.f;
    float duration_ = 1.f;
    float progress_ = 0.f;
    bool launched_ = false;
    std::string status_;
};

} // namespace dionite::space
