#include "Lifestyle/Factions/FactionSystem.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::factions {
namespace {

const std::vector<FactionDef> kFactions = {
    { "verdant_circle", "Verdant Circle",
      "Druids and foragers who keep the wilds alive.", Favor::Gathering, 0.012f },
    { "ashguild", "Ashguild",
      "Smiths and miners of the ashen deeps.", Favor::Hunting, 0.010f },
    { "tidewardens", "Tidewardens",
      "Coastal wardens who chart every shoal.", Favor::Fishing, 0.010f },
    { "starfarers", "Starfarers",
      "Pilots and cartographers of the seeded dark.", Favor::Space, 0.012f },
    { "night_market", "Night Market",
      "Brokers who never ask where a thing came from.", Favor::Trade, 0.010f },
};

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

} // namespace

const std::vector<FactionDef>& factions() { return kFactions; }

int indexOf(const std::string& id) {
    for (size_t i = 0; i < kFactions.size(); ++i) {
        if (kFactions[i].id == id) return (int)i;
    }
    return -1;
}

const char* rankName(Rank rank) {
    switch (rank) {
    case Rank::Friendly: return "Friendly";
    case Rank::Honored: return "Honored";
    case Rank::Exalted: return "Exalted";
    case Rank::Neutral:
    default: return "Neutral";
    }
}

int rankForRep(int rep) {
    int rank = 0;
    for (int i = 1; i < kRankCount; ++i) {
        if (rep >= kRankThresholds[i]) rank = i;
    }
    return rank;
}

int nextRankRep(int rank) {
    if (rank < 0) return 0;
    if (rank + 1 >= kRankCount) return -1;
    return kRankThresholds[rank + 1];
}

const char* favorName(Favor favor) {
    switch (favor) {
    case Favor::Gathering: return "Gathering";
    case Favor::Hunting: return "Hunting";
    case Favor::Fishing: return "Fishing";
    case Favor::Space: return "Space";
    case Favor::Trade:
    default: return "Trade";
    }
}

FactionSystem::FactionSystem() { reset(); }

void FactionSystem::reset() {
    rep_.assign(kFactions.size(), 0);
    bonus_ = Bonus{};
}

int FactionSystem::rep(int index) const {
    if (index < 0 || index >= (int)rep_.size()) return 0;
    return rep_[(size_t)index];
}

Rank FactionSystem::rank(int index) const { return (Rank)rankForRep(rep(index)); }

int FactionSystem::addRep(int index, int amount) {
    if (index < 0 || index >= (int)rep_.size() || amount <= 0) return 0;
    const int before = rep_[(size_t)index];
    rep_[(size_t)index] = std::min(100000, before + amount);
    recompute();
    return rep_[(size_t)index] - before;
}

float FactionSystem::priceMultiplier(int index) const {
    return 1.f - 0.05f * (float)rankValue(index);
}

void FactionSystem::recompute() {
    bonus_ = Bonus{};
    for (size_t i = 0; i < rep_.size() && i < kFactions.size(); ++i) {
        const float steps = (float)rankForRep(rep_[i]);
        if (steps <= 0.f) continue;
        const float amount = kFactions[i].perRank * steps;
        switch (kFactions[i].favors) {
        case Favor::Gathering: bonus_.gatherYield += amount; break;
        case Favor::Hunting: bonus_.goldFind += amount; break;
        case Favor::Fishing: bonus_.saleBonus += amount; break;
        case Favor::Space: bonus_.saleBonus += amount * 0.5f; break;
        case Favor::Trade:
        default: bonus_.goldFind += amount * 0.5f; break;
        }
    }
}

std::string FactionSystem::serialize() const {
    std::string out = "{\"v\":1,\"rep\":[";
    for (size_t i = 0; i < rep_.size(); ++i) {
        if (i) out += ",";
        out += std::to_string(rep_[i]);
    }
    out += "]}";
    return out;
}

bool FactionSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    const size_t at = json.find("\"rep\":[");
    if (at == std::string::npos) return false;
    const char* cursor = json.c_str() + at + 7;
    for (size_t i = 0; i < rep_.size(); ++i) {
        while (*cursor == ' ' || *cursor == ',') ++cursor;
        if (*cursor == ']' || *cursor == '\0') break;
        rep_[i] = std::max(0, std::min(100000, std::atoi(cursor)));
        while (*cursor && *cursor != ',' && *cursor != ']') ++cursor;
    }
    recompute();
    (void)readInt;
    return true;
}

} // namespace dionite::factions
