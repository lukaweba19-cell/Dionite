#include "Lifestyle/Economy/PantheonSystem.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cstdlib>

namespace dionite::economy {
namespace {

GodDomain domainFrom(const std::string& value) {
    if (value == "Tide") return GodDomain::Tide;
    if (value == "Hunt") return GodDomain::Hunt;
    if (value == "Craft") return GodDomain::Craft;
    if (value == "Beasts") return GodDomain::Beasts;
    if (value == "Wealth") return GodDomain::Wealth;
    return GodDomain::War;
}

Currency currencyFrom(const std::string& value) {
    if (value == "FishScale") return Currency::FishScale;
    if (value == "Pearl") return Currency::Pearl;
    if (value == "HuntMark") return Currency::HuntMark;
    if (value == "BuildToken") return Currency::BuildToken;
    if (value == "BondEssence") return Currency::BondEssence;
    return Currency::SoulFragment;
}

std::vector<GodDef> build() {
    std::vector<GodDef> out;
    for (const auto& row : core::catalogueArray("gods")) {
        GodDef def;
        def.id = row.value("id", std::string());
        def.name = row.value("name", std::string());
        def.domain = row.value("domain", std::string());
        def.description = row.value("description", std::string());
        def.godDomain = domainFrom(row.value("godDomain", std::string()));
        def.offering = currencyFrom(row.value("offering", std::string()));
        def.offeringUnits = row.value("offeringUnits", 10);
        def.favorPerOffering = row.value("favorPerOffering", 25);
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

const std::vector<GodDef>& gods() {
    return core::contentCached<std::vector<GodDef>>("pantheon.gods",
                                                    [] { return build(); });
}

int godIndexOf(const std::string& id) {
    const auto& all = gods();
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].id == id) return (int)i;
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

void PantheonSystem::reset() { state_.assign(gods().size(), GodState{}); }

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
    if (god < 0 || god >= (int)gods().size() || god >= (int)state_.size()) {
        if (reason) *reason = "Unknown god";
        return false;
    }
    const GodDef& def = gods()[(size_t)god];
    if (!wallet.spend(def.offering, def.offeringUnits, reason)) return false;

    GodState& state = state_[(size_t)god];
    state.favor = std::min(100000, state.favor + def.favorPerOffering);
    ++state.offerings;
    return true;
}

Blessing PantheonSystem::blessing() const {
    Blessing out;
    for (int i = 0; i < (int)gods().size(); ++i) {
        const int rank = tier(i);
        if (rank <= 0) continue;
        switch (gods()[(size_t)i].godDomain) {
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
