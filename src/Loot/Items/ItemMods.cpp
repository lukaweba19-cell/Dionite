#include "ItemMods.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

namespace dionite::loot {
namespace {

const std::set<std::string>& knownStats() {
    static const std::set<std::string> stats = {
        "dmgFlat", "dmgPct", "critChance", "critMult", "lifesteal", "healthMax",
        "manaMax", "manaOnKill", "fireRatePct", "defenseFlat", "defensePct",
        "allRes", "enemyDefPct", "knockback", "firePct", "shockPct", "coldPct",
        "holyPct", "shadowPct", "gatherSpeedPct", "gatherYield", "gatherRarePct",
        "fishLuck", "fishPower", "fishLine"
    };
    return stats;
}

bool knownStat(const std::string& stat) {
    return knownStats().count(stat) != 0;
}

/// Socket ids may carry a fusion tier: `gem_ruby@3`. The base id names the
/// authored gem and the suffix multiplies its amount, so three fused rubies
/// still resolve through the same validated table.
void splitSocketId(const std::string& id, std::string& base, int& tier) {
    base = id;
    tier = 1;
    const size_t at = id.rfind('@');
    if (at == std::string::npos || at + 1 >= id.size()) return;
    const std::string suffix = id.substr(at + 1);
    if (suffix.empty()) return;
    for (char c : suffix) if (c < '0' || c > '9') return;
    base = id.substr(0, at);
    tier = std::max(2, std::min(5, std::atoi(suffix.c_str())));
}

const nlohmann::json& socketRule() {
    return core::contentCached<nlohmann::json>("items.socketRule", [] {
        const auto& rows = core::itemArray("socketRules");
        return rows.empty() ? nlohmann::json::object() : rows[0];
    });
}

} // namespace

const std::vector<GemDef>& gemDefs() {
    return core::contentCached<std::vector<GemDef>>("items.gems", [] {
        std::vector<GemDef> out;
        for (const auto& row : core::itemArray("gems")) {
            GemDef gem;
            gem.id = row.value("id", std::string());
            gem.name = row.value("name", std::string());
            gem.color = row.value("color", std::string("#ffffff"));
            gem.stat = row.value("stat", std::string());
            gem.amt = row.value("amt", 0.f);
            gem.tier = row.value("tier", 1);
            out.push_back(std::move(gem));
        }
        return out;
    });
}

const std::vector<RuneDef>& runeDefs() {
    return core::contentCached<std::vector<RuneDef>>("items.runes", [] {
        std::vector<RuneDef> out;
        for (const auto& row : core::itemArray("runes")) {
            RuneDef rune;
            rune.id = row.value("id", std::string());
            rune.name = row.value("name", std::string());
            rune.symbol = row.value("symbol", std::string());
            rune.color = row.value("color", std::string("#ffffff"));
            rune.stat = row.value("stat", std::string());
            rune.amt = row.value("amt", 0.f);
            out.push_back(std::move(rune));
        }
        return out;
    });
}

const std::vector<RuneWordDef>& runeWordDefs() {
    return core::contentCached<std::vector<RuneWordDef>>("items.runewords", [] {
        std::vector<RuneWordDef> out;
        for (const auto& row : core::itemArray("runewords")) {
            RuneWordDef word;
            word.id = row.value("id", std::string());
            word.name = row.value("name", std::string());
            word.desc = row.value("desc", std::string());
            if (const auto it = row.find("runes"); it != row.end() && it->is_array()) {
                word.runes = it->get<std::vector<std::string>>();
            }
            if (const auto it = row.find("bonus"); it != row.end() && it->is_object()) {
                for (auto b = it->begin(); b != it->end(); ++b) {
                    if (b.value().is_number()) word.bonus[b.key()] = b.value().get<float>();
                }
            }
            out.push_back(std::move(word));
        }
        return out;
    });
}

const std::vector<EnchantDef>& enchantDefs() {
    return core::contentCached<std::vector<EnchantDef>>("items.enchantments", [] {
        std::vector<EnchantDef> out;
        for (const auto& row : core::itemArray("enchantments")) {
            EnchantDef ench;
            ench.id = row.value("id", std::string());
            ench.name = row.value("name", std::string());
            ench.stat = row.value("stat", std::string());
            ench.cost = row.value("cost", 0);
            ench.desc = row.value("desc", std::string());
            if (const auto it = row.find("amounts"); it != row.end() && it->is_array()) {
                for (const auto& amount : *it) {
                    if (amount.is_number()) ench.amounts.push_back(amount.get<float>());
                }
            }
            out.push_back(std::move(ench));
        }
        return out;
    });
}

const GemDef* findGem(const std::string& id) {
    for (const auto& gem : gemDefs()) if (gem.id == id) return &gem;
    return nullptr;
}

const RuneDef* findRune(const std::string& id) {
    for (const auto& rune : runeDefs()) if (rune.id == id) return &rune;
    return nullptr;
}

const EnchantDef* findEnchant(const std::string& id) {
    for (const auto& ench : enchantDefs()) if (ench.id == id) return &ench;
    return nullptr;
}

void addStat(StatMap& out, const std::string& stat, float amount) {
    if (stat.empty() || amount == 0.f) return;
    out[stat] += amount;
}

float statOf(const StatMap& stats, const std::string& stat) {
    const auto it = stats.find(stat);
    return it == stats.end() ? 0.f : it->second;
}

void socketStats(const std::vector<std::string>& sockets, StatMap& out,
                 std::string* outWord) {
    if (outWord) outWord->clear();
    for (const auto& id : sockets) {
        if (id.empty()) continue;
        std::string base;
        int tier = 1;
        splitSocketId(id, base, tier);
        if (const GemDef* gem = findGem(base)) {
            addStat(out, gem->stat, gem->amt * (float)std::pow(2.2, tier - 1));
        } else if (const RuneDef* rune = findRune(base)) {
            addStat(out, rune->stat, rune->amt);
        }
    }

    // A runeword must occupy the first N sockets in its authored order.
    for (const auto& word : runeWordDefs()) {
        if (word.runes.empty() || sockets.size() < word.runes.size()) continue;
        bool matches = true;
        for (size_t i = 0; i < word.runes.size(); ++i) {
            if (sockets[i] != word.runes[i]) { matches = false; break; }
        }
        if (!matches) continue;
        for (const auto& [stat, amount] : word.bonus) addStat(out, stat, amount);
        if (outWord) *outWord = word.id;
        break;
    }
}

void enchantStats(const std::string& enchantId, int tier, StatMap& out) {
    const EnchantDef* ench = findEnchant(enchantId);
    if (!ench || ench->amounts.empty()) return;
    const int index = std::max(0, std::min((int)ench->amounts.size() - 1, tier - 1));
    addStat(out, ench->stat, ench->amounts[(size_t)index]);
}

int socketsForKind(const std::string& kind) {
    const auto& rule = socketRule();
    if (kind == "tool") return rule.value("toolSockets", 2);
    if (kind == "rod") return rule.value("rodSockets", 2);
    return 0;
}

bool socketAccepts(const std::string& kind, const std::string& gemOrRuneId) {
    const auto& rule = socketRule();
    std::string base;
    int tier = 1;
    splitSocketId(gemOrRuneId, base, tier);
    (void)tier;
    const bool isGem = findGem(base) != nullptr;
    const bool isRune = findRune(base) != nullptr;
    if (!isGem && !isRune) return false;
    const char* key = isGem ? "gemKinds" : "runeKinds";
    const auto it = rule.find(key);
    if (it == rule.end() || !it->is_array()) return false;
    for (const auto& entry : *it) {
        if (entry.is_string() && entry.get<std::string>() == kind) return true;
    }
    return false;
}

bool validateItemContent(std::string& error) {
    error.clear();
    auto checkIds = [&error](const auto& defs, const char* where) {
        std::set<std::string> ids;
        for (const auto& def : defs) {
            if (def.id.empty()) { error = std::string(where) + ": empty id"; return false; }
            if (!ids.insert(def.id).second) {
                error = std::string(where) + ": duplicate id '" + def.id + "'";
                return false;
            }
        }
        return true;
    };
    if (!checkIds(gemDefs(), "gems") || !checkIds(runeDefs(), "runes") ||
        !checkIds(runeWordDefs(), "runewords") || !checkIds(enchantDefs(), "enchantments")) {
        return false;
    }
    if (gemDefs().empty() || runeDefs().empty() || enchantDefs().empty()) {
        error = "items: gems, runes and enchantments must all be authored";
        return false;
    }

    for (const auto& gem : gemDefs()) {
        if (!knownStat(gem.stat)) { error = "gem '" + gem.id + "': unknown stat '" + gem.stat + "'"; return false; }
        if (gem.amt == 0.f) { error = "gem '" + gem.id + "': amount is zero"; return false; }
        if (gem.tier < 1 || gem.tier > 5) { error = "gem '" + gem.id + "': tier out of range"; return false; }
    }
    for (const auto& rune : runeDefs()) {
        if (!knownStat(rune.stat)) { error = "rune '" + rune.id + "': unknown stat '" + rune.stat + "'"; return false; }
        if (rune.amt == 0.f) { error = "rune '" + rune.id + "': amount is zero"; return false; }
    }
    for (const auto& word : runeWordDefs()) {
        if (word.runes.size() < 2 || word.runes.size() > 4) {
            error = "runeword '" + word.id + "': needs 2-4 runes";
            return false;
        }
        for (const auto& id : word.runes) {
            if (!findRune(id)) { error = "runeword '" + word.id + "': unknown rune '" + id + "'"; return false; }
        }
        if (word.bonus.empty()) { error = "runeword '" + word.id + "': no bonus"; return false; }
        for (const auto& [stat, amount] : word.bonus) {
            if (!knownStat(stat)) { error = "runeword '" + word.id + "': unknown stat '" + stat + "'"; return false; }
            if (amount == 0.f) { error = "runeword '" + word.id + "': zero bonus for '" + stat + "'"; return false; }
        }
    }
    for (const auto& ench : enchantDefs()) {
        if (!knownStat(ench.stat)) { error = "enchantment '" + ench.id + "': unknown stat '" + ench.stat + "'"; return false; }
        if (ench.amounts.size() != 5) { error = "enchantment '" + ench.id + "': needs five tiers"; return false; }
        if (ench.cost <= 0) { error = "enchantment '" + ench.id + "': cost must be positive"; return false; }
        for (float amount : ench.amounts) {
            if (amount == 0.f) { error = "enchantment '" + ench.id + "': zero tier amount"; return false; }
        }
    }
    const auto& rule = socketRule();
    if (rule.empty()) { error = "items: socket rules are missing"; return false; }
    if (rule.value("maxSockets", 0) < 1) { error = "items: socket rule maxSockets must be positive"; return false; }
    for (const char* key : { "gemKinds", "runeKinds" }) {
        const auto it = rule.find(key);
        if (it == rule.end() || !it->is_array() || it->empty()) {
            error = std::string("items: socket rule '") + key + "' must be a non-empty array";
            return false;
        }
    }
    return true;
}

} // namespace dionite::loot
