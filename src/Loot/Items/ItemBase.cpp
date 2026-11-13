#include "ItemBase.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <ctime>

namespace dionite::loot {

Item LootRoller::rollWeapon(int level, float luck) {
    const auto& baseIds = core::lootArray("weapons");
    const auto& affixRows = core::lootArray("affixes");
    std::vector<Affix> affixPool;
    affixPool.reserve(affixRows.size());
    for (const auto& row : affixRows) {
        affixPool.push_back({ row.value("id", std::string()),
                              row.value("name", std::string()),
                              row.value("stat", std::string()),
                              row.value("amt", 0.f) });
    }

    Item it;
    it.baseId = baseIds[(size_t)rng_.range(0, (int)baseIds.size() - 1)].value("id", std::string());
    it.kind = "weapon";
    it.rarity = rollRarity(luck);
    it.ilvl = level;
    it.damage = (10.f + level * 1.2f) * (1.f + (int)it.rarity * 0.18f);
    it.socketCount = socketsFor(it.rarity);
    it.sockets.assign(it.socketCount, "");
    int affixCount = affixesFor(it.rarity);
    std::vector<int> used;
    for (int i = 0; i < affixCount; ++i) {
        int idx;
        int tries = 0;
        do { idx = rng_.range(0, (int)affixPool.size() - 1); tries++; }
        while (std::find(used.begin(), used.end(), idx) != used.end() && tries < 10);
        used.push_back(idx);
        Affix a = affixPool[idx];
        a.amount *= (1.f + level * 0.04f);
        it.affixes.push_back(a);
    }
    it.name = std::string(rarityName(it.rarity)) + " " + it.baseId;
    it.uid = "it_" + std::to_string((uint64_t)std::time(nullptr)) + "_" + std::to_string(rng_.range(0, 99999));
    return it;
}

} // namespace dionite::loot
