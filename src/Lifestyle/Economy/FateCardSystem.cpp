#include "Lifestyle/Economy/FateCardSystem.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cstdlib>

namespace dionite::economy {
namespace {

FateEffect effectFrom(const std::string& value) {
    if (value == "Power") return FateEffect::Power;
    if (value == "Fortune") return FateEffect::Fortune;
    if (value == "Vitality") return FateEffect::Vitality;
    return FateEffect::Health;
}

std::vector<FateCard> build() {
    std::vector<FateCard> out;
    for (const auto& row : core::catalogueArray("fate")) {
        FateCard card;
        card.id = row.value("id", std::string());
        card.name = row.value("name", std::string());
        card.lore = row.value("lore", std::string());
        card.effect = effectFrom(row.value("effect", std::string()));
        card.value = row.value("value", 0.f);
        card.cost = row.value("cost", 10);
        card.rarity = row.value("rarity", 1);
        out.push_back(std::move(card));
    }
    return out;
}

uint64_t mix(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}


int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

} // namespace

const std::vector<FateCard>& fateCards() {
    return core::contentCached<std::vector<FateCard>>("fate.cards",
                                                      [] { return build(); });
}

int fateIndexOf(const std::string& id) {
    const auto& all = fateCards();
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].id == id) return (int)i;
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
    owned_.assign(fateCards().size(), 0);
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
    const FateCard& card = fateCards()[(size_t)pick];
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
