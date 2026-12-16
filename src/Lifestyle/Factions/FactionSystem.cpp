#include "Lifestyle/Factions/FactionSystem.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::factions {
namespace {

Favor favorFrom(const std::string& value) {
    if (value == "Gathering") return Favor::Gathering;
    if (value == "Hunting") return Favor::Hunting;
    if (value == "Fishing") return Favor::Fishing;
    if (value == "Space") return Favor::Space;
    return Favor::Trade;
}

std::vector<FactionDef> build() {
    std::vector<FactionDef> out;
    for (const auto& row : core::catalogueArray("factions")) {
        FactionDef def;
        def.id = row.value("id", std::string());
        def.name = row.value("name", std::string());
        def.description = row.value("description", std::string());
        def.favors = favorFrom(row.value("favor", std::string()));
        def.perRank = row.value("perRank", 0.01f);
        out.push_back(std::move(def));
    }
    return out;
}

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

} // namespace

const std::vector<FactionDef>& factions() {
    return core::contentCached<std::vector<FactionDef>>("factions.defs",
                                                        [] { return build(); });
}

int indexOf(const std::string& id) {
    const auto& all = factions();
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].id == id) return (int)i;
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
    rep_.assign(factions().size(), 0);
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
    const auto& all = factions();
    for (size_t i = 0; i < rep_.size() && i < all.size(); ++i) {
        const float steps = (float)rankForRep(rep_[i]);
        if (steps <= 0.f) continue;
        const float amount = all[i].perRank * steps;
        switch (all[i].favors) {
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
