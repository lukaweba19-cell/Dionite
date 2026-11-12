// ============================================================================
// Dionite — Collector's Compendium.
//
// Six collections are tracked from live runtime state: fish logged, pets
// adopted, quarry discovered, resource kinds gathered, planets charted and
// factions befriended. Each collection awards Soul Fragments the first time it
// crosses 25%, 50%, 75% and 100% of its target, so collecting pays for itself.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::economy {

enum class CompendiumCategory : int32_t {
    Fish = 0,
    Pets,
    Quarry,
    Resources,
    Planets,
    Factions,
    Count
};
constexpr int kCompendiumCategoryCount = (int)CompendiumCategory::Count;

const char* compendiumName(CompendiumCategory category);
int compendiumTarget(CompendiumCategory category);

class CompendiumSystem {
public:
    CompendiumSystem();

    void reset();
    /// Records an observed count for a category, never lowering the high-water
    /// mark. Returns the Soul Fragments awarded by any newly crossed tiers.
    int observe(CompendiumCategory category, int count);
    int observed(CompendiumCategory category) const;
    int target(CompendiumCategory category) const;
    int tiersAwarded(CompendiumCategory category) const;
    /// Overall collection progress, 0..100.
    int percent() const;
    int completedCategories() const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    struct Entry {
        int observed = 0;
        int target = 1;
        int tiers = 0;
    };
    std::vector<Entry> entries_;
};

} // namespace dionite::economy
