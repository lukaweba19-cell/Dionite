#include "Lifestyle/Economy/PantheonSystem.h"

#include <algorithm>
#include <cstdlib>

namespace dionite::economy {
namespace {

const std::vector<GodDef> kGods = {
    { "god_ash", "Vahl, the Ash-Father", "War", "Counts every blow struck in his name.",
      GodDomain::War, Currency::SoulFragment, 10, 25 },
    { "god_tide", "Neru of the Long Tide", "Tide", "Keeps what the sea forgets.",
      GodDomain::Tide, Currency::FishScale, 10, 25 },
    { "god_hunt", "Sable, Who Runs Ahead", "Hunt", "The first hunter, still hungry.",
      GodDomain::Hunt, Currency::HuntMark, 10, 25 },
    { "god_forge", "Orun of the Cold Forge", "Craft", "Builds with what the world discards.",
      GodDomain::Craft, Currency::BuildToken, 10, 25 },
    { "god_beast", "Ith, the Many-Mouthed", "Beasts", "Speaks for everything that cannot.",
      GodDomain::Beasts, Currency::BondEssence, 10, 25 },
    { "god_coin", "Marr, the Quiet Ledger", "Wealth", "Nothing is given, only owed.",
      GodDomain::Wealth, Currency::Pearl, 10, 25 },
};

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

} // namespace

const std::vector<GodDef>& gods() { return kGods; }

int godIndexOf(const std::string& id) {
    for (size_t i = 0; i < kGods.size(); ++i) {
        if (kGods[i].id == id) return (int)i;
    }
    return -1;
}

const char* godDomainName(GodDomain domain) {
    switch (domain) {
    case GodDomain::Tide: return "Tide";
    case GodDomain::Hunt: return "Hunt";
    case GodDomain::Craft: return "Craft";
    case GodDomain::Beasts: return "Beasts";
    case GodDomain::Wealth: return "Wealth";
    case GodDomain::War:
    default: return "War";
    }
}

PantheonSystem::PantheonSystem() { reset(); }

void PantheonSystem::reset() { state_.assign(kGods.size(), GodState{}); }

int PantheonSystem::favor(int god) const {
    if (god < 0 || god >= (int)state_.size()) return 0;
    return state_[(size_t)god].favor;
}

int PantheonSystem::tier(int god) const {
    const int value = favor(god);
    int tier = 0;
    for (int i = 0; i < kGodTierCount; ++i) {
        if (value >= kGodTierFavor[i]) tier = i + 1;
    }
    return tier;
}

int PantheonSystem::offerings(int god) const {
    if (god < 0 || god >= (int)state_.size()) return 0;
    return state_[(size_t)god].offerings;
}

bool PantheonSystem::offer(int god, CurrencySystem& wallet, std::string* reason) {
    if (god < 0 || god >= (int)kGods.size() || god >= (int)state_.size()) {
        if (reason) *reason = "Unknown god";
        return false;
    }
    const GodDef& def = kGods[(size_t)god];
    if (!wallet.spend(def.offering, def.offeringUnits, reason)) return false;

    GodState& state = state_[(size_t)god];
    state.favor = std::min(100000, state.favor + def.favorPerOffering);
    ++state.offerings;
    return true;
}

Blessing PantheonSystem::blessing() const {
    Blessing out;
    for (int i = 0; i < (int)kGods.size(); ++i) {
        const int rank = tier(i);
        if (rank <= 0) continue;
        switch (kGods[(size_t)i].godDomain) {
        case GodDomain::War: out.power += 0.02f * (float)rank; break;
        case GodDomain::Tide: out.fortune += 0.015f * (float)rank; break;
        case GodDomain::Hunt: out.power += 0.015f * (float)rank; break;
        case GodDomain::Craft: out.health += 6.f * (float)rank; break;
        case GodDomain::Beasts: out.health += 5.f * (float)rank; break;
        case GodDomain::Wealth:
        default: out.fortune += 0.02f * (float)rank; break;
        }
    }
    return out;
}

std::string PantheonSystem::serialize() const {
    std::string out = "{\"v\":1,\"gods\":[";
    for (size_t i = 0; i < state_.size(); ++i) {
        if (i) out += ",";
        out += "{\"f\":" + std::to_string(state_[i].favor) +
               ",\"o\":" + std::to_string(state_[i].offerings) + "}";
    }
    out += "]}";
    return out;
}

bool PantheonSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    const size_t at = json.find("\"gods\":[");
    if (at == std::string::npos) return false;
    size_t cursor = at + 8;
    for (size_t i = 0; i < state_.size(); ++i) {
        const size_t next = json.find('}', cursor);
        if (next == std::string::npos) break;
        const std::string chunk = json.substr(cursor, next - cursor);
        state_[i].favor = std::max(0, std::min(100000, readInt(chunk, "f", 0)));
        state_[i].offerings = std::max(0, readInt(chunk, "o", 0));
        cursor = next + 1;
    }
    return true;
}

} // namespace dionite::economy
