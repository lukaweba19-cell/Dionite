// ============================================================================
// Dionite — Pantheon of Forgotten Gods.
//
// Six gods accept offerings in the currency their domain produces: soul
// fragments, fish scales, hunt marks, build tokens, bond essence or pearls.
// Each offering spends ten units for twenty-five favour. Favour climbs through
// three blessing tiers (100 / 250 / 500), each granting permanent power, health
// or fortune that the runtime applies to the hero.
// ============================================================================
#pragma once

#include "Lifestyle/Economy/CurrencySystem.h"

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::economy {

enum class GodDomain : int32_t { War = 0, Tide, Hunt, Craft, Beasts, Wealth };

struct GodDef {
    std::string id;
    std::string name;
    std::string domain;
    std::string description;
    GodDomain godDomain = GodDomain::War;
    Currency offering = Currency::SoulFragment;
    int offeringUnits = 10;
    int favorPerOffering = 25;
};

const std::vector<GodDef>& gods();
int godIndexOf(const std::string& id);
const char* godDomainName(GodDomain domain);

// Favour needed to hold each blessing tier.
constexpr int kGodTierCount = 3;
constexpr int kGodTierFavor[kGodTierCount] = { 100, 250, 500 };

struct Blessing {
    float health = 0.f;
    float power = 0.f;    // fractional damage bonus
    float fortune = 0.f;  // fractional sale/loot bonus
};

class PantheonSystem {
public:
    PantheonSystem();

    void reset();
    int favor(int god) const;
    int tier(int god) const;      // 0..3
    int offerings(int god) const;
    /// Offer to a god, paying from `wallet`. Returns false with a named reason
    /// without spending when the offering cannot be made.
    bool offer(int god, CurrencySystem& wallet, std::string* reason);
    Blessing blessing() const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    struct GodState {
        int favor = 0;
        int offerings = 0;
    };
    std::vector<GodState> state_;
};

} // namespace dionite::economy
