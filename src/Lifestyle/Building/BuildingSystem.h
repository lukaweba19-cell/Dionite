// ============================================================================
// Dionite — Building: placement, construction time and structure effects.
//
// A structure is paid for out of the gathered resource pack plus gold, placed
// next to the player, and raises over its build time. While incomplete it is
// scaffolding; when the timer finishes it becomes active and its bonuses feed
// fishing, hunting, pets, sale value or passive income. Each structure may
// exist at most `maxPerLevel` times per level, and regions can gate entries.
// ============================================================================
#pragma once

#include "Lifestyle/Building/BuildingDatabase.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace dionite::building {

enum class Phase : int32_t { Idle = 0, Building, Completed, Rejected };

struct Placed {
    int def = -1;
    int levelKey = 0;
    bool complete = false;
    float remaining = 0.f;
    float x = 0.f;
    float z = 0.f;
};

struct Bonuses {
    float petBond = 0.f;
    float fishingLuck = 0.f;
    float huntLuck = 0.f;
    float goldFind = 0.f;
};

class BuildingSystem {
public:
    BuildingSystem() = default;

    void reset();
    void update(float dt);

    /// Reason a placement would be refused; empty when allowed.
    std::string checkPlacement(int defIndex, int playerLevel, int levelKey) const;

    /// Pay and place. `pack` is the gathered resource list; units are consumed
    /// from `inoutPack`, gold from `inoutGold`. Fails with a reason.
    bool place(int defIndex, int playerLevel, int levelKey, float x, float z,
               std::vector<std::pair<std::string, int>>* inoutPack,
               int* inoutGold, std::string* reason);

    int countFor(int defIndex, int levelKey) const;
    int placedCount() const { return (int)placed_.size(); }
    const std::vector<Placed>& placed() const { return placed_; }
    Phase phase() const { return phase_; }
    std::string status() const { return status_; }
    int lastPlaced() const { return lastPlaced_; }
    float lastProgress() const { return lastProgress_; }

    Bonuses bonuses() const;
    const std::string& incomeResource() const { return incomeResource_; }

    /// Drain income accrued by completed production structures.
    int takeIncome();
    const std::vector<std::pair<std::string, int>>& incomeStacks() const { return incomeStacks_; }
    void clearIncome() { incomeStacks_.clear(); }

    /// Costs for the UI as "12 Ashwood · 4 Granite".
    std::string costText(int defIndex) const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    std::vector<Placed> placed_;
    Phase phase_ = Phase::Idle;
    std::string status_;
    int lastPlaced_ = -1;
    float lastProgress_ = 0.f;
    float incomeAccum_ = 0.f;
    std::string incomeResource_;
    std::vector<std::pair<std::string, int>> incomeStacks_;
};

} // namespace dionite::building
