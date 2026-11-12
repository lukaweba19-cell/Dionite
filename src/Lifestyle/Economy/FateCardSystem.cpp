#include "Lifestyle/Economy/FateCardSystem.h"

#include <algorithm>
#include <cstdlib>

namespace dionite::economy {
namespace {

uint64_t mix(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

const std::vector<FateCard> kCards = {
    { "fate_ember", "The Ember That Stayed", "A fire that never asked to be fed.",
      FateEffect::Health, 8.f, 10, 1 },
    { "fate_hollow", "Hollow Vow", "Spoken in a room with no witness.",
      FateEffect::Power, 0.03f, 10, 1 },
    { "fate_coin", "Coin With Two Faces", "Spend it and it comes back lighter.",
      FateEffect::Fortune, 0.03f, 10, 1 },
    { "fate_root", "Root of the First Tree", "It still remembers rain.",
      FateEffect::Vitality, 8.f, 14, 2 },
    { "fate_knife", "Knife Without a Handle", "The cut arrives before the hand.",
      FateEffect::Power, 0.04f, 18, 2 },
    { "fate_tide", "Tide Ledger", "Every wave owes something to the last.",
      FateEffect::Fortune, 0.04f, 18, 2 },
    { "fate_lantern", "Lantern of Small Hours", "Burns best when nothing is left.",
      FateEffect::Health, 14.f, 22, 3 },
    { "fate_wheel", "The Wheel, Unbroken", "It does not turn for you twice.",
      FateEffect::Fortune, 0.05f, 26, 3 },
    { "fate_crown", "Crown of Salt", "Worn by a king the sea kept.",
      FateEffect::Vitality, 14.f, 26, 3 },
    { "fate_void", "The Quiet Between Stars", "Something there is listening back.",
      FateEffect::Power, 0.06f, 34, 4 },
    { "fate_heart", "Second Heart", "It beats a half-beat late.",
      FateEffect::Health, 22.f, 40, 4 },
    { "fate_name", "Your Name, Unwritten", "The deck deals it last.",
      FateEffect::Power, 0.08f, 55, 5 },
};

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

} // namespace

const std::vector<FateCard>& fateCards() { return kCards; }

int fateIndexOf(const std::string& id) {
    for (size_t i = 0; i < kCards.size(); ++i) {
        if (kCards[i].id == id) return (int)i;
    }
    return -1;
}

const char* fateEffectName(FateEffect effect) {
    switch (effect) {
    case FateEffect::Power: return "Power";
    case FateEffect::Fortune: return "Fortune";
    case FateEffect::Vitality: return "Vitality";
    case FateEffect::Health:
    default: return "Health";
    }
}

FateCardSystem::FateCardSystem() { reset(); }

void FateCardSystem::reset() {
    owned_.assign(kCards.size(), 0);
    rng_ = 0x9E3779B97F4A7C15ULL;
    draws_ = 0;
}

int FateCardSystem::drawnCount() const {
    int n = 0;
    for (char owned : owned_) n += owned ? 1 : 0;
    return n;
}

bool FateCardSystem::owns(int index) const {
    return index >= 0 && index < (int)owned_.size() && owned_[(size_t)index] != 0;
}

int FateCardSystem::draw(CurrencySystem& wallet, std::string* reason) {
    std::vector<int> available;
    for (size_t i = 0; i < owned_.size(); ++i) {
        if (!owned_[i]) available.push_back((int)i);
    }
    if (available.empty()) {
        if (reason) *reason = "Every fate card has already been drawn";
        return -1;
    }

    rng_ = mix(rng_ + 0x9E3779B97F4A7C15ULL);
    const int pick = available[(size_t)(rng_ % available.size())];
    const FateCard& card = kCards[(size_t)pick];
    if (!wallet.spend(Currency::SoulFragment, card.cost, reason)) return -1;

    owned_[(size_t)pick] = 1;
    ++draws_;
    return pick;
}

std::string FateCardSystem::serialize() const {
    std::string out = "{\"v\":1,\"draws\":" + std::to_string(draws_) +
                      ",\"rng\":" + std::to_string((unsigned long long)rng_) + ",\"own\":[";
    bool first = true;
    for (size_t i = 0; i < owned_.size(); ++i) {
        if (!owned_[i]) continue;
        if (!first) out += ",";
        first = false;
        out += std::to_string(i);
    }
    out += "]}";
    return out;
}

bool FateCardSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    draws_ = std::max(0, readInt(json, "draws", 0));
    const size_t rngAt = json.find("\"rng\":");
    if (rngAt != std::string::npos) {
        rng_ = (uint64_t)std::strtoull(json.c_str() + rngAt + 6, nullptr, 10);
        if (rng_ == 0) rng_ = 0x9E3779B97F4A7C15ULL;
    }
    const size_t at = json.find("\"own\":[");
    if (at != std::string::npos) {
        const char* cursor = json.c_str() + at + 7;  // skip `"own":[`
        while (*cursor && *cursor != ']') {
            while (*cursor == ' ' || *cursor == ',') ++cursor;
            if (*cursor == ']' || !*cursor) break;
            const int index = std::atoi(cursor);
            if (index >= 0 && index < (int)owned_.size()) owned_[(size_t)index] = 1;
            while (*cursor && *cursor != ',' && *cursor != ']') ++cursor;
        }
    }
    return true;
}

} // namespace dionite::economy
