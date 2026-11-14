// ============================================================================
// Dionite — Loot: base item definitions and rarity rolling
// ============================================================================
#pragma once
#include "Core/Math/Random.h"
#include "Core/Content/CatalogData.h"
#include <string>
#include <vector>

namespace dionite::loot {

enum class Rarity { Common, Magic, Rare, Epic, Legendary, Mythic };

inline const char* rarityName(Rarity r) {
    switch (r) {
        case Rarity::Common: return "Common";
        case Rarity::Magic: return "Magic";
        case Rarity::Rare: return "Rare";
        case Rarity::Epic: return "Epic";
        case Rarity::Legendary: return "Legendary";
        case Rarity::Mythic: return "Mythic";
    }
    return "?";
}

inline int rarityRule(Rarity r, const char* key) {
    const auto& rows = core::lootArray("rarities");
    const int index = (int)r;
    if (index >= 0 && index < (int)rows.size()) return rows[(size_t)index].value(key, 0);
    return 0;
}

inline int socketsFor(Rarity r) {
    return rarityRule(r, "sockets");
}

inline int affixesFor(Rarity r) {
    return rarityRule(r, "affixes");
}

struct Affix {
    std::string id;
    std::string name;
    std::string stat;
    float amount;
};

struct Item {
    std::string uid;
    std::string baseId;
    std::string name;
    std::string kind; // "weapon", "armor", "trinket"
    Rarity rarity;
    float damage = 0.f;
    int ilvl = 1;
    std::vector<Affix> affixes;
    std::vector<std::string> sockets; // ids of socketed gems/runes, in order; empty string for empty
    int socketCount = 0;
};

struct RarityRollRule {
    float weight = 0.f;
    float luckWeight = 0.f;
};

inline const std::vector<RarityRollRule>& rarityRollRules() {
    static const std::vector<RarityRollRule> rules = [] {
        std::vector<RarityRollRule> out;
        for (const auto& row : core::lootArray("rarities")) {
            out.push_back({ row.value("weight", 0.f), row.value("luckWeight", 0.f) });
        }
        return out;
    }();
    return rules;
}

class LootRoller {
public:
    LootRoller(uint64_t seed) : rng_(seed) {}

    Rarity rollRarity(float luck = 0.f) {
        const auto& rules = rarityRollRules();
        float weights[6] = {};
        for (int i = 0; i < 6 && i < (int)rules.size(); ++i) {
            weights[i] = rules[(size_t)i].weight + luck * rules[(size_t)i].luckWeight;
        }
        float sum = 0; for (float w : weights) sum += w;
        float r = rng_.rangeF(0, sum);
        for (int i = 0; i < 6; ++i) { if ((r -= weights[i]) <= 0) return (Rarity)i; }
        return Rarity::Common;
    }

    Item rollWeapon(int level, float luck = 0.f);

private:
    math::Random rng_;
};

} // namespace dionite::loot
