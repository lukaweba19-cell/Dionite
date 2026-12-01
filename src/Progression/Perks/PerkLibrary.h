// ============================================================================
// Dionite — Special perks.
//
// Sixty account-wide character perks authored in loot_tables.json. The player
// chooses one whenever a perk slot unlocks (every ten levels, up to six).
// Perks are permanent for the character and fold into the existing stats in
// buildLoadout; they are not a second damage pipeline.
// ============================================================================
#pragma once
#include "Core/Content/CatalogData.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace dionite::progression {

struct PerkDefinition {
    std::string id;
    std::string name;
    std::string description;
    std::string stat;
    float amount = 0.f;
};

class PerkLibrary {
public:
    static PerkLibrary& instance() { static PerkLibrary p; return p; }

    bool loadFrom(const nlohmann::json& rows, std::string& error) {
        error.clear();
        if (!rows.is_array() || rows.empty()) { error = "perks: expected a non-empty array"; return false; }
        std::vector<PerkDefinition> next;
        std::set<std::string> ids;
        for (const auto& row : rows) {
            PerkDefinition p;
            p.id = row.value("id", std::string());
            p.name = row.value("name", std::string());
            p.description = row.value("description", std::string());
            p.stat = row.value("stat", std::string());
            p.amount = row.value("amount", 0.f);
            if (p.id.empty() || p.name.empty() || p.stat.empty()) {
                error = "perks: a row has no id, name or stat";
                return false;
            }
            if (!ids.insert(p.id).second) { error = "perks: duplicate id '" + p.id + "'"; return false; }
            if (!std::isfinite(p.amount) || p.amount < 0.f) {
                error = "perks: '" + p.id + "' has an invalid amount";
                return false;
            }
            next.push_back(std::move(p));
        }
        defs_ = std::move(next);
        return true;
    }

    const std::vector<PerkDefinition>& all() const { return defs_; }
    const PerkDefinition* find(const std::string& id) const {
        for (const auto& p : defs_) if (p.id == id) return &p;
        return nullptr;
    }

    std::unordered_map<std::string, float> aggregate(const std::vector<std::string>& chosen) const {
        std::unordered_map<std::string, float> out;
        for (const auto& id : chosen) if (const auto* p = find(id)) out[p->stat] += p->amount;
        return out;
    }

private:
    std::vector<PerkDefinition> defs_;
};

} // namespace dionite::progression
