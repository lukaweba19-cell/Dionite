// ============================================================================
// Dionite — Currencies: the secondary wallet.
//
// Gold stays the primary coin and lives in the runtime. This wallet holds the
// soft currencies the lifestyle loops produce — Soul Fragments from bosses and
// compendium tiers, Fish Scales, Pearls, Hunt Marks, Build Tokens and Bond
// Essence. Fate cards and pantheon offerings spend them, so every currency has
// both a source and a sink.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::economy {

enum class Currency : int32_t {
    SoulFragment = 0,
    FishScale,
    Pearl,
    HuntMark,
    BuildToken,
    BondEssence,
    Count
};
constexpr int kCurrencyCount = (int)Currency::Count;

const char* currencyName(Currency currency);

class CurrencySystem {
public:
    CurrencySystem();

    void reset();
    int count(Currency currency) const;
    /// Adds currency and returns the amount actually applied (clamped).
    int add(Currency currency, int amount);
    /// Spends currency. On failure nothing is deducted and `reason` names the
    /// shortfall.
    bool spend(Currency currency, int amount, std::string* reason);
    int total() const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    std::vector<int> wallet_;
};

} // namespace dionite::economy
