#include "Lifestyle/Bazaar/BazaarSystem.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::bazaar {
namespace {

const std::vector<StockDef> kStock = {
    { "minor_tonic", "Minor Tonic", "Consumable", "One healing potion, brewed this morning.",
      StockKind::Potion, "", 1, 120, 1, 0, -1, 3, 300, -1 },
    { "greater_tonic", "Greater Tonic", "Consumable", "Two potions, cut with something bitter.",
      StockKind::Potion, "", 2, 320, 8, 0, 4, 2, 600, -1 },
    { "timber_cache", "Timber Cache", "Materials", "Twenty lengths of seasoned wildwood.",
      StockKind::Resource, "res_0_0", 20, 150, 1, 0, 0, 3, 420, -1 },
    { "stone_cache", "Stone Cache", "Materials", "Twenty quarried blocks.",
      StockKind::Resource, "res_1_0", 20, 160, 4, 0, 1, 3, 420, -1 },
    { "ore_cache", "Ore Cache", "Materials", "Twenty chunks of raw ore, Ashguild stamped.",
      StockKind::Resource, "res_2_0", 20, 240, 8, 200, 1, 2, 600, -1 },
    { "organic_cache", "Garden Cache", "Materials", "Fifteen bundles of living fibre.",
      StockKind::Resource, "res_4_0", 15, 240, 6, 0, 0, 2, 600, -1 },
    { "crystal_cache", "Crystal Cache", "Materials", "Ten shards that hum when held.",
      StockKind::Resource, "res_3_0", 10, 420, 12, 600, 4, 1, 900, -1 },
    { "circle_letter", "Circle Letter", "Reputation", "A sealed introduction to the Verdant Circle.",
      StockKind::Reputation, "verdant_circle", 150, 400, 5, 200, 0, 1, 900, -1 },
    { "guild_letter", "Guild Letter", "Reputation", "An Ashguild voucher naming your work.",
      StockKind::Reputation, "ashguild", 150, 400, 5, 200, 1, 1, 900, -1 },
    { "tide_letter", "Tide Letter", "Reputation", "A Tidewarden's chart with your name on it.",
      StockKind::Reputation, "tidewardens", 150, 400, 5, 200, 2, 1, 900, -1 },
    { "pilot_letter", "Pilot Letter", "Reputation", "Starfarer papers, properly stamped.",
      StockKind::Reputation, "starfarers", 150, 400, 5, 200, 3, 1, 900, -1 },
    { "market_letter", "Market Letter", "Reputation", "A Night Market token of standing.",
      StockKind::Reputation, "night_market", 150, 400, 5, 200, 4, 1, 900, -1 },
    { "reinforced_frame", "Reinforced Frame", "Upgrade", "Permanently gain 10 max health.",
      StockKind::Upgrade, "max_health", 10, 900, 6, 200, 1, 1, 1200, -1 },
    { "deep_lungs", "Deep Lungs", "Upgrade", "Permanently gain 10 max resource.",
      StockKind::Upgrade, "max_resource", 10, 800, 6, 200, 0, 1, 1200, -1 },
};

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

float readFloat(const std::string& json, const char* key, float fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return (float)std::atof(json.c_str() + at + needle.size());
}

} // namespace

const std::vector<StockDef>& stock() { return kStock; }

int indexOf(const std::string& id) {
    for (size_t i = 0; i < kStock.size(); ++i) {
        if (kStock[i].id == id) return (int)i;
    }
    return -1;
}

const char* kindName(StockKind kind) {
    switch (kind) {
    case StockKind::Resource: return "Resource";
    case StockKind::Reputation: return "Reputation";
    case StockKind::Upgrade: return "Upgrade";
    case StockKind::Potion:
    default: return "Potion";
    }
}

BazaarSystem::BazaarSystem() { reset(); }

void BazaarSystem::reset() {
    lots_.assign(kStock.size(), Lot{});
    for (size_t i = 0; i < lots_.size(); ++i) lots_[i].stock = kStock[i].maxStock;
}

void BazaarSystem::update(float dt) {
    if (dt <= 0.f) return;
    for (size_t i = 0; i < lots_.size() && i < kStock.size(); ++i) {
        Lot& lot = lots_[i];
        if (lot.stock >= kStock[i].maxStock) {
            lot.restock = 0.f;
            continue;
        }
        lot.restock += dt;
        if (lot.restock >= (float)kStock[i].restockSeconds) {
            lot.restock = 0.f;
            lot.stock = kStock[i].maxStock;
        }
    }
}

int BazaarSystem::stockLeft(int index) const {
    if (index < 0 || index >= (int)lots_.size()) return 0;
    return lots_[(size_t)index].stock;
}

int BazaarSystem::restockLeft(int index) const {
    if (index < 0 || index >= (int)lots_.size()) return 0;
    const Lot& lot = lots_[(size_t)index];
    if (lot.stock >= kStock[(size_t)index].maxStock) return 0;
    return std::max(0, kStock[(size_t)index].restockSeconds - (int)lot.restock);
}

int BazaarSystem::price(int index, float discountMultiplier) const {
    if (index < 0 || index >= (int)kStock.size()) return 0;
    const float mult = std::max(0.5f, std::min(1.f, discountMultiplier));
    return std::max(1, (int)((float)kStock[(size_t)index].basePrice * mult));
}

bool BazaarSystem::canBuy(int index, int playerLevel, int factionReputation,
                          int gold, float priceMultiplier, std::string* reason) const {
    auto fail = [reason](const std::string& text) {
        if (reason) *reason = text;
        return false;
    };
    if (index < 0 || index >= (int)kStock.size()) return fail("Unknown lot");
    if (index >= (int)lots_.size()) return fail("Unknown lot");
    const StockDef& def = kStock[(size_t)index];
    if (lots_[(size_t)index].stock <= 0) {
        return fail("Sold out — restocks in " +
                    std::to_string(restockLeft(index)) + "s");
    }
    if (playerLevel < def.levelReq) {
        return fail("Requires level " + std::to_string(def.levelReq));
    }
    if (factionReputation < def.minRep) {
        return fail("Requires " + std::to_string(def.minRep) + " faction reputation");
    }
    if (gold < price(index, priceMultiplier)) {
        return fail("Need " + std::to_string(price(index, priceMultiplier)) + " gold");
    }
    return true;
}

bool BazaarSystem::buy(int index, int playerLevel, int factionReputation,
                       float priceMultiplier, int* inoutGold, Purchase* out,
                       std::string* reason) {
    const int gold = inoutGold ? *inoutGold : 0;
    if (!canBuy(index, playerLevel, factionReputation, gold, priceMultiplier, reason)) {
        return false;
    }
    const StockDef& def = kStock[(size_t)index];
    const int cost = price(index, priceMultiplier);
    if (inoutGold) *inoutGold -= cost;

    Lot& lot = lots_[(size_t)index];
    --lot.stock;
    ++lot.bought;
    if (lot.stock < def.maxStock) lot.restock = 0.f;

    if (out) {
        out->kind = def.kind;
        out->payload = def.payload;
        out->amount = def.amount;
        out->faction = def.faction;
    }
    return true;
}

std::string BazaarSystem::serialize() const {
    std::string out = "{\"v\":1,\"lots\":[";
    for (size_t i = 0; i < lots_.size(); ++i) {
        if (i) out += ",";
        out += "{\"s\":" + std::to_string(lots_[i].stock) +
               ",\"t\":" + std::to_string((int)lots_[i].restock) +
               ",\"b\":" + std::to_string(lots_[i].bought) + "}";
    }
    out += "]}";
    return out;
}

bool BazaarSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    const size_t at = json.find("\"lots\":[");
    if (at == std::string::npos) return false;
    size_t cursor = at + 8;
    for (size_t i = 0; i < lots_.size(); ++i) {
        const size_t next = json.find('}', cursor);
        if (next == std::string::npos) break;
        const std::string chunk = json.substr(cursor, next - cursor);
        lots_[i].stock = std::max(0, std::min(kStock[i].maxStock, readInt(chunk, "s", kStock[i].maxStock)));
        lots_[i].restock = readFloat(chunk, "t", 0.f);
        lots_[i].bought = std::max(0, readInt(chunk, "b", 0));
        cursor = next + 1;
    }
    return true;
}

} // namespace dionite::bazaar
