// ============================================================================
// Dionite — Travel: ownership, selection and fast travel.
//
// Buy a vehicle with gold at its level (and region) gate, select one at a time,
// and ride it to an unlocked region. Travel spends stamina, takes time scaled by
// the vehicle's travel speed, and resolves into an arrival the runtime applies.
// Stamina regenerates, so the loop never dead-ends.
// ============================================================================
#pragma once

#include "Lifestyle/Vehicles/VehicleDatabase.h"

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::vehicles {

enum class Phase : int32_t { Idle = 0, Travelling, Arrived, Rejected };

class TravelSystem {
public:
    static constexpr float kBaseStamina = 100.f;
    static constexpr float kTravelCost = 25.f;
    static constexpr float kBaseTravelSeconds = 10.f;

    TravelSystem() = default;

    void reset();
    void update(float dt);

    bool acquire(int index, int playerLevel, int region, int* inoutGold, std::string* reason);
    bool select(int index);
    /// Start a trip. `region` is the destination, `currentRegion` the one the
    /// player stands in, `unlockedRegions` the count already opened.
    bool travelBegin(int region, int currentRegion, int unlockedRegions, std::string* reason);
    /// Space trip on the same stamina/time machinery. `seed` identifies the
    /// destination planet; the arrival is reported separately.
    bool travelBeginSpace(uint64_t seed, std::string* reason);
    uint64_t takeSpaceArrival();

    bool owned(int index) const;
    int  ownedCount() const { return (int)owned_.size(); }
    int  selected() const { return selected_; }
    const VehicleDef* selectedDef() const;

    Phase phase() const { return phase_; }
    bool travelling() const { return phase_ == Phase::Travelling; }
    float progress() const { return progress_; }
    int destination() const { return destination_; }
    /// Returns and clears a finished arrival, or -1.
    int takeArrival();
    std::string status() const { return status_; }

    float stamina() const { return stamina_; }
    float staminaMax() const;
    float speedBonus() const;
    float fishingLuck() const;
    float sellBonus() const;
    float travelSpeed() const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    void reject(const std::string& message);

    std::vector<int> owned_;
    int selected_ = -1;
    Phase phase_ = Phase::Idle;
    float stamina_ = kBaseStamina;
    float progress_ = 0.f;
    float travelTimer_ = 0.f;
    float travelDuration_ = kBaseTravelSeconds;
    int destination_ = -1;
    int arrival_ = -1;
    uint64_t spaceSeed_ = 0;
    uint64_t spaceArrival_ = 0;
    std::string status_;
};

} // namespace dionite::vehicles
