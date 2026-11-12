// ============================================================================
// Dionite — Factions: soft reputation with the powers of the world.
//
// Every faction tracks reputation from 0 upward. Ranks are Neutral, Friendly,
// Honored and Exalted; each rank raises that faction's perk (better gather
// yields, gold find, sale value) and its bazaar discount. Reputation comes from
// playing the related loop — gathering, hunting, fishing, flying, trading — and
// from donating surplus resources.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::factions {

enum class Rank : int32_t { Neutral = 0, Friendly, Honored, Exalted };
constexpr int kRankCount = 4;

// Reputation needed to hold each rank.
constexpr int kRankThresholds[kRankCount] = { 0, 200, 600, 1500 };

const char* rankName(Rank rank);
int rankForRep(int rep);
int nextRankRep(int rank);   // -1 at the top rank

enum class Favor : int32_t { Gathering = 0, Hunting, Fishing, Space, Trade };
const char* favorName(Favor favor);

struct FactionDef {
    std::string id;
    std::string name;
    std::string description;
    Favor favors = Favor::Trade;
    /// Perk magnitude per rank step (see FactionSystem::bonus).
    float perRank = 0.01f;
};

const std::vector<FactionDef>& factions();
int indexOf(const std::string& id);

struct Bonus {
    float gatherYield = 0.f;   // multiplier added to gather yields
    float goldFind = 0.f;      // multiplier added to gold rewards
    float saleBonus = 0.f;     // multiplier added to sell prices
};

class FactionSystem {
public:
    FactionSystem();

    void reset();
    int rep(int index) const;
    Rank rank(int index) const;
    int rankValue(int index) const { return (int)rank(index); }
    /// Adds reputation, clamping to a sane ceiling. Returns the amount applied.
    int addRep(int index, int amount);
    const Bonus& bonus() const { return bonus_; }
    /// Bazaar price multiplier for a vendor faction: 1.0 → 0.85 at Exalted.
    float priceMultiplier(int index) const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    void recompute();
    std::vector<int> rep_;
    Bonus bonus_;
};

} // namespace dionite::factions
