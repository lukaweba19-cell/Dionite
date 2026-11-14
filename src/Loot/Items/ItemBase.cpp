#include "ItemBase.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <ctime>

namespace dionite::loot {

Item LootRoller::rollWeapon(int level, float luck) {
    const auto& baseIds = core::lootArray("weapons");
    const auto& affixRows = core::lootArray("affixes");
    const auto& ruleRows = core::lootArray("lootRules");
    static const nlohmann::json emptyRules = nlohmann::json::object();
    const nlohmann::json& rules = ruleRows.empty() ? emptyRules : ruleRows[0];

    std::vector<Affix> affixPool;
    affixPool.reserve(affixRows.size());
    for (const auto& row : affixRows) {
        affixPool.push_back({ row.value("id", std::string()),
                              row.value("name", std::string()),
                              row.value("stat", std::string()),
                              row.value("amt", 0.f) });
    }

    std::vector<std::string> order;
    if (const auto it = rules.find("rollOrder"); it != rules.end() && it->is_array()) {
        order = it->get<std::vector<std::string>>();
    }
    if (order.empty()) order = { "base", "rarity", "damage", "sockets", "affixes" };

    Item it;
    for (const auto& step : order) {
        if (step == "base") {
            it.baseId = baseIds[(size_t)rng_.range(0, (int)baseIds.size() - 1)]
                            .value("id", std::string());
        } else if (step == "rarity") {
            it.rarity = rollRarity(luck);
        } else if (step == "damage") {
            it.damage = (rules.value("baseDamage", 10.f) +
                         level * rules.value("damagePerLevel", 1.2f)) *
                        (1.f + (int)it.rarity * rules.value("rarityDamageBonus", 0.18f));
        } else if (step == "sockets") {
            it.socketCount = socketsFor(it.rarity);
            it.sockets.assign(it.socketCount, "");
        } else if (step == "affixes") {
            int affixCount = affixesFor(it.rarity);
            const int retryCap = rules.value("affixRetryCap", 10);
            const float levelScale = rules.value("affixLevelScale", 0.04f);
            std::vector<int> used;
            for (int i = 0; i < affixCount; ++i) {
                int idx;
                int tries = 0;
                do { idx = rng_.range(0, (int)affixPool.size() - 1); tries++; }
                while (std::find(used.begin(), used.end(), idx) != used.end() && tries < retryCap);
                used.push_back(idx);
                Affix a = affixPool[idx];
                a.amount *= (1.f + level * levelScale);
                it.affixes.push_back(a);
            }
        }
    }
    it.kind = "weapon";
    it.ilvl = level;
    it.name = std::string(rarityName(it.rarity)) + " " + it.baseId;
    it.uid = "it_" + std::to_string((uint64_t)std::time(nullptr)) + "_" + std::to_string(rng_.range(0, 99999));
    return it;
}

} // namespace dionite::loot
