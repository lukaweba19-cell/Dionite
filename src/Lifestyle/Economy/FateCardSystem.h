// ============================================================================
// Dionite — Fate Cards: a soul-fragment sink that deals permanent power.
//
// Twelve cards form the deck. Drawing one spends Soul Fragments, rolls a card
// that is not yet in hand and installs its permanent effect (health, power,
// fortune or vitality). The deck never repeats a card, so the draw is a real
// collection: once every card is drawn the deck is empty and drawing is
// rejected. The roll is deterministic from the system's own rng state.
// ============================================================================
#pragma once

#include "Lifestyle/Economy/CurrencySystem.h"

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::economy {

enum class FateEffect : int32_t { Health = 0, Power, Fortune, Vitality };

struct FateCard {
    std::string id;
    std::string name;
    std::string lore;
    FateEffect effect = FateEffect::Health;
    float value = 0.f;    // health/resource points, or a fraction for power/fortune
    int cost = 10;        // soul fragments
    int rarity = 1;       // 1..5
};

const std::vector<FateCard>& fateCards();
int fateIndexOf(const std::string& id);
const char* fateEffectName(FateEffect effect);

class FateCardSystem {
public:
    FateCardSystem();

    void reset();
    int drawnCount() const;
    bool owns(int index) const;

    /// Draw the next card, paying from `wallet`. Returns the drawn index or -1
    /// with a named reason. A rejected draw spends nothing.
    int draw(CurrencySystem& wallet, std::string* reason);

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    std::vector<char> owned_;
    uint64_t rng_ = 0x9E3779B97F4A7C15ULL;
    int draws_ = 0;
};

} // namespace dionite::economy
