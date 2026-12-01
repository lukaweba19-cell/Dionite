// ============================================================================
// Dionite — Loot: gems, runes, runewords and enchantments.
//
// These are the modifiers that live inside gear. Every table is authored in
// `assets/data/items.json`, validated at boot by `validateItemContent`, and
// consumed by `socketStats` / `enchantStats` so a socketed gem or a completed
// runeword changes the same stats the combat and lifestyle systems read.
// ============================================================================
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace dionite::loot {

struct GemDef {
    std::string id;
    std::string name;
    std::string color;
    std::string stat;
    float amt = 0.f;
    int tier = 1;
};

struct RuneDef {
    std::string id;
    std::string name;
    std::string symbol;
    std::string color;
    std::string stat;
    float amt = 0.f;
};

struct RuneWordDef {
    std::string id;
    std::string name;
    std::vector<std::string> runes;
    std::unordered_map<std::string, float> bonus;
    std::string desc;
};

struct EnchantDef {
    std::string id;
    std::string name;
    std::string stat;
    std::vector<float> amounts; // index 0 = tier 1
    int cost = 0;
    std::string desc;
};

using StatMap = std::unordered_map<std::string, float>;

const std::vector<GemDef>& gemDefs();
const std::vector<RuneDef>& runeDefs();
const std::vector<RuneWordDef>& runeWordDefs();
const std::vector<EnchantDef>& enchantDefs();

const GemDef* findGem(const std::string& id);
const RuneDef* findRune(const std::string& id);
const EnchantDef* findEnchant(const std::string& id);

void  addStat(StatMap& out, const std::string& stat, float amount);
float statOf(const StatMap& stats, const std::string& stat);

/// Adds every gem/rune in `sockets` (empty strings are empty sockets). When the
/// first N sockets contain a complete runeword in order, that word's bonus is
/// added too and `outWord` receives its id.
void socketStats(const std::vector<std::string>& sockets, StatMap& out,
                 std::string* outWord = nullptr);

/// Adds one enchantment's value at `tier` (1..5) to `out`.
void enchantStats(const std::string& enchantId, int tier, StatMap& out);

/// Number of sockets a gear kind rolls, from the authored socket rules.
int socketsForKind(const std::string& kind);
/// True when `gemOrRuneId` may be placed in a socket of `kind`.
bool socketAccepts(const std::string& kind, const std::string& gemOrRuneId);

/// Boot validation. Fails by name on duplicate ids, unknown stats, bad tiers,
/// dangling runeword runes or empty enchantment tables.
bool validateItemContent(std::string& error);

} // namespace dionite::loot
