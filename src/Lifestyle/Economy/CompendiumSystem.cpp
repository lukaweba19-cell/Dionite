#include "Lifestyle/Economy/CompendiumSystem.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace dionite::economy {
namespace {

// Soul Fragments awarded when crossing 25 / 50 / 75 / 100 percent.
const std::vector<int>& tierRewards() {
    return core::contentCached<std::vector<int>>("compendium.tierRewards", [] {
        std::vector<int> out;
        for (const auto& row : core::catalogueArray("compendiumTiers")) {
            out.push_back(row.value("reward", 0));
        }
        return out;
    });
}

int defaultTarget(CompendiumCategory category) {
    const auto& rows = core::catalogueArray("compendiumTargets");
    const int index = (int)category;
    if (index >= 0 && index < (int)rows.size()) {
        return rows[(size_t)index].value("target", 1);
    }
    return 1;
}

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

} // namespace

const char* compendiumName(CompendiumCategory category) {
    switch (category) {
    case CompendiumCategory::Fish: return "Fish";
    case CompendiumCategory::Pets: return "Pets";
    case CompendiumCategory::Quarry: return "Quarry";
    case CompendiumCategory::Resources: return "Resources";
    case CompendiumCategory::Planets: return "Planets";
    case CompendiumCategory::Factions: return "Factions";
    case CompendiumCategory::Count:
    default: return "Collection";
    }
}

int compendiumTarget(CompendiumCategory category) { return defaultTarget(category); }

CompendiumSystem::CompendiumSystem() { reset(); }

void CompendiumSystem::reset() {
    entries_.clear();
    for (int i = 0; i < kCompendiumCategoryCount; ++i) {
        Entry entry;
        entry.target = defaultTarget((CompendiumCategory)i);
        entries_.push_back(entry);
    }
}

int CompendiumSystem::observe(CompendiumCategory category, int count) {
    const int index = (int)category;
    if (index < 0 || index >= (int)entries_.size() || count <= 0) return 0;
    Entry& entry = entries_[(size_t)index];
    if (count <= entry.observed) return 0;
    entry.observed = count;

    int awarded = 0;
    for (int tier = entry.tiers; tier < 4; ++tier) {
        const int threshold = (entry.target * (tier + 1) + 3) / 4;
        if (entry.observed < threshold) break;
        const auto& rewards = tierRewards();
        awarded += tier < (int)rewards.size() ? rewards[(size_t)tier] : 0;
        entry.tiers = tier + 1;
    }
    return awarded;
}

int CompendiumSystem::observed(CompendiumCategory category) const {
    const int index = (int)category;
    if (index < 0 || index >= (int)entries_.size()) return 0;
    return entries_[(size_t)index].observed;
}

int CompendiumSystem::target(CompendiumCategory category) const {
    const int index = (int)category;
    if (index < 0 || index >= (int)entries_.size()) return 0;
    return entries_[(size_t)index].target;
}

int CompendiumSystem::tiersAwarded(CompendiumCategory category) const {
    const int index = (int)category;
    if (index < 0 || index >= (int)entries_.size()) return 0;
    return entries_[(size_t)index].tiers;
}

int CompendiumSystem::percent() const {
    int sum = 0;
    for (const Entry& entry : entries_) {
        if (entry.target <= 0) continue;
        sum += (int)(100.0 * (double)std::min(entry.observed, entry.target) /
                     (double)entry.target);
    }
    return entries_.empty() ? 0 : sum / (int)entries_.size();
}

int CompendiumSystem::completedCategories() const {
    int done = 0;
    for (const Entry& entry : entries_) {
        if (entry.observed >= entry.target) ++done;
    }
    return done;
}

std::string CompendiumSystem::serialize() const {
    std::string out = "{\"v\":1,\"e\":[";
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (i) out += ",";
        out += "{\"o\":" + std::to_string(entries_[i].observed) +
               ",\"t\":" + std::to_string(entries_[i].tiers) + "}";
    }
    out += "]}";
    return out;
}

bool CompendiumSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    const size_t at = json.find("\"e\":[");
    if (at == std::string::npos) return false;
    size_t cursor = at + 5;
    for (size_t i = 0; i < entries_.size(); ++i) {
        const size_t next = json.find('}', cursor);
        if (next == std::string::npos) break;
        const std::string chunk = json.substr(cursor, next - cursor);
        entries_[i].observed =
            std::max(0, std::min(entries_[i].target, readInt(chunk, "o", 0)));
        entries_[i].tiers = std::max(0, std::min(4, readInt(chunk, "t", 0)));
        cursor = next + 1;
    }
    return true;
}

} // namespace dionite::economy
