#include "ItemBase.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace dionite::loot {
namespace {

uint64_t nextItemSerial() {
    static uint64_t serial = 0;
    return ++serial;
}

std::string makeUid(math::Random& rng) {
    return "it_" + std::to_string((uint64_t)std::time(nullptr)) + "_" +
           std::to_string(nextItemSerial()) + "_" + std::to_string(rng.range(0, 99999));
}

} // namespace

StatMap itemStats(const Item& item, std::string* outWord) {
    StatMap stats;
    for (const auto& affix : item.affixes) addStat(stats, affix.stat, affix.amount);
    socketStats(item.sockets, stats, outWord);
    enchantStats(item.enchantId, item.enchantTier, stats);
    return stats;
}

void LootRoller::rollAffixes(Item& item, int level, const char* poolKey) {
    const auto& affixRows = core::lootArray(poolKey);
    const auto& ruleRows = core::lootArray("lootRules");
    static const nlohmann::json emptyRules = nlohmann::json::object();
    const nlohmann::json& rules = ruleRows.empty() ? emptyRules : ruleRows[0];

    int affixCount = affixesFor(item.rarity);
    const int retryCap = rules.value("affixRetryCap", 10);
    const float levelScale = rules.value("affixLevelScale", 0.04f);
    std::vector<int> used;
    for (int i = 0; i < affixCount && !affixRows.empty(); ++i) {
        int idx = 0;
        int tries = 0;
        do { idx = rng_.range(0, (int)affixRows.size() - 1); tries++; }
        while (std::find(used.begin(), used.end(), idx) != used.end() && tries < retryCap);
        used.push_back(idx);
        const auto& row = affixRows[(size_t)idx];
        Affix affix;
        affix.id = row.value("id", std::string());
        affix.name = row.value("name", std::string());
        affix.stat = row.value("stat", std::string());
        affix.amount = row.value("amt", 0.f) * (1.f + level * levelScale);
        item.affixes.push_back(std::move(affix));
    }
}

void LootRoller::finishName(Item& item) {
    std::string base = item.baseId;
    for (const auto& row : core::itemArray("armorBases")) {
        if (row.value("id", std::string()) == item.baseId) { base = row.value("name", base); break; }
    }
    for (const auto& row : core::itemArray("trinketBases")) {
        if (row.value("id", std::string()) == item.baseId) { base = row.value("name", base); break; }
    }
    item.name = std::string(rarityName(item.rarity)) + " " + base;
}

Item LootRoller::rollWeapon(int level, float luck) {
    const auto& baseIds = core::lootArray("weapons");
    const auto& ruleRows = core::lootArray("lootRules");
    static const nlohmann::json emptyRules = nlohmann::json::object();
    const nlohmann::json& rules = ruleRows.empty() ? emptyRules : ruleRows[0];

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
            it.sockets.assign((size_t)it.socketCount, "");
        } else if (step == "affixes") {
            rollAffixes(it, level, "affixes");
        }
    }
    it.kind = "weapon";
    it.slot = "weapon";
    it.ilvl = level;
    it.name = std::string(rarityName(it.rarity)) + " " + it.baseId;
    it.uid = makeUid(rng_);
    return it;
}

Item LootRoller::rollArmor(int level, float luck) {
    const auto& rows = core::itemArray("armorBases");
    if (rows.empty()) return rollWeapon(level, luck);

    std::vector<const nlohmann::json*> pool;
    for (const auto& row : rows) {
        if (row.value("levelReq", 1) <= level + 4) pool.push_back(&row);
    }
    if (pool.empty()) pool.push_back(&rows[0]);
    const nlohmann::json& base = *pool[(size_t)rng_.range(0, (int)pool.size() - 1)];

    Item it;
    it.baseId = base.value("id", std::string());
    it.kind = "armor";
    it.slot = base.value("slot", std::string("chest"));
    it.ilvl = level;
    it.rarity = rollRarity(luck);
    it.defense = base.value("defense", 0.f) *
                 (1.f + (int)it.rarity * 0.16f) * (1.f + level * 0.03f);

    const std::string primaryStat = base.value("stat", std::string());
    const float primaryAmount = base.value("amt", 0.f) * (1.f + level * 0.04f);
    if (!primaryStat.empty() && primaryAmount != 0.f) {
        it.affixes.push_back({ it.baseId + "_primary", primaryStat, primaryStat, primaryAmount });
    }
    rollAffixes(it, level, "affixes");

    it.socketCount = socketsFor(it.rarity);
    it.sockets.assign((size_t)it.socketCount, "");
    it.uid = makeUid(rng_);
    finishName(it);
    return it;
}

Item LootRoller::rollTrinket(int level, float luck) {
    const auto& rows = core::itemArray("trinketBases");
    if (rows.empty()) return rollWeapon(level, luck);

    std::vector<const nlohmann::json*> pool;
    for (const auto& row : rows) {
        if (row.value("levelReq", 1) <= level + 4) pool.push_back(&row);
    }
    if (pool.empty()) pool.push_back(&rows[0]);
    const nlohmann::json& base = *pool[(size_t)rng_.range(0, (int)pool.size() - 1)];

    Item it;
    it.baseId = base.value("id", std::string());
    it.kind = "trinket";
    it.slot = base.value("slot", std::string("ring"));
    it.ilvl = level;
    it.rarity = rollRarity(luck);

    const std::string primaryStat = base.value("stat", std::string());
    const float primaryAmount = base.value("amt", 0.f) * (1.f + level * 0.04f);
    if (!primaryStat.empty() && primaryAmount != 0.f) {
        it.affixes.push_back({ it.baseId + "_primary", primaryStat, primaryStat, primaryAmount });
    }
    rollAffixes(it, level, "affixes");

    it.socketCount = socketsFor(it.rarity);
    it.sockets.assign((size_t)it.socketCount, "");
    it.uid = makeUid(rng_);
    finishName(it);
    return it;
}

Item LootRoller::rollGem(int level, float luck) {
    const auto& defs = gemDefs();
    Item it;
    it.kind = "gem";
    it.slot = "socket";
    it.ilvl = level;
    it.rarity = rollRarity(luck * 0.5f);
    if (defs.empty()) {
        it.baseId = "gem_ruby";
        it.name = "Ruby";
        it.uid = makeUid(rng_);
        return it;
    }
    const GemDef& gem = defs[(size_t)rng_.range(0, (int)defs.size() - 1)];
    it.baseId = gem.id;
    it.name = gem.name;
    it.uid = makeUid(rng_);
    return it;
}

Item LootRoller::rollRune(int level, float luck) {
    const auto& defs = runeDefs();
    Item it;
    it.kind = "rune";
    it.slot = "socket";
    it.ilvl = level;
    it.rarity = rollRarity(luck * 0.5f);
    if (defs.empty()) {
        it.baseId = "rune_el";
        it.name = "El";
        it.uid = makeUid(rng_);
        return it;
    }
    const RuneDef& rune = defs[(size_t)rng_.range(0, (int)defs.size() - 1)];
    it.baseId = rune.id;
    it.name = rune.name;
    it.uid = makeUid(rng_);
    return it;
}

Item LootRoller::rollGear(int level, float luck) {
    const float roll = rng_.rangeF(0.f, 1.f);
    if (roll < 0.55f) return rollWeapon(level, luck);
    if (roll < 0.85f) return rollArmor(level, luck);
    return rollTrinket(level, luck);
}

} // namespace dionite::loot
