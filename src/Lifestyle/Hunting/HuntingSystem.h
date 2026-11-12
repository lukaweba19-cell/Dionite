// ============================================================================
// Dionite — Hunting: the track / ambush loop.
//
// Idle -> TracksFound -> Stalking -> Encounter -> Success | Escaped | Injured.
// The player picks a quarry and an approach at the tracks; tracking is safer
// against skittish quarry, ambushing is safer against aggressive quarry, and
// night helps nocturnal species. A clean kill yields trophies and materials,
// both of which can be sold back into gold from the journal.
// ============================================================================
#pragma once

#include "Lifestyle/Hunting/HuntDatabase.h"

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::hunting {

enum class Phase : int32_t {
    Idle = 0, TracksFound, Stalking, Encounter, Success, Escaped, Injured
};

enum class Approach : int32_t { Track = 0, Ambush = 1 };

enum class Outcome : int32_t { None = 0, Success, Escaped, Injured };

struct Context {
    int region = 0;
    int timeOfDay = 0;      // 0 dawn, 1 day, 2 dusk, 3 night
    int weather = 0;
    bool nearTracks = false;
    float luckBonus = 0.f;
    int playerLevel = 1;
};

struct QuarryProgress {
    std::string id;
    int discovered = 0;
    int defeats = 0;
    int attempts = 0;
};

class HuntingSystem {
public:
    HuntingSystem() = default;

    void reset();
    /// Leave the current hunt without touching the journal.
    void dismiss();

    /// Start at the tracks. Fails when no tracks are nearby, the quarry is
    /// under-levelled or a hunt is already running.
    bool begin(int quarryIndex, Approach approach, const Context& context);

    /// Resolve the encounter (only valid in Phase::Encounter).
    Outcome strike(const Context& context, int* outTrophyUnits, int* outMaterialUnits);

    void update(float dt, const Context& context);

    Phase phase() const { return phase_; }
    Outcome outcome() const { return outcome_; }
    bool busy() const { return phase_ == Phase::Stalking || phase_ == Phase::Encounter; }
    bool nearTracks() const { return nearTracks_; }
    int quarryIndex() const { return quarryIndex_; }
    Approach approach() const { return approach_; }
    float stalkProgress() const { return stalkProgress_; }
    std::string status() const { return status_; }

    const QuarryProgress* progressFor(int quarryIndex) const;
    int discoveredCount() const;
    int totalDefeats() const;

    int trophyUnits(const std::string& id) const;
    int materialUnits(const std::string& id) const;
    int totalTrophyUnits() const;
    int totalMaterialUnits() const;
    const std::vector<std::pair<std::string, int>>& trophies() const { return trophies_; }
    const std::vector<std::pair<std::string, int>>& materials() const { return materials_; }

    /// Sell everything held. Returns the gold granted and clears the stack.
    int sellTrophies();
    int sellMaterials();

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    QuarryProgress& progressRef(int quarryIndex);
    void addStack(std::vector<std::pair<std::string, int>>& stack, const std::string& id, int units);
    void finish(Outcome outcome, const char* message);

    Phase phase_ = Phase::Idle;
    Outcome outcome_ = Outcome::None;
    bool nearTracks_ = false;
    int quarryIndex_ = -1;
    Approach approach_ = Approach::Track;
    float stalkTimer_ = 0.f;
    float stalkDuration_ = 3.f;
    float stalkProgress_ = 0.f;
    int stalkTicks_ = 0;
    std::string status_;
    uint32_t rng_ = 0x9e3779b9u;

    std::vector<QuarryProgress> progress_;
    std::vector<std::pair<std::string, int>> trophies_;
    std::vector<std::pair<std::string, int>> materials_;
};

} // namespace dionite::hunting
