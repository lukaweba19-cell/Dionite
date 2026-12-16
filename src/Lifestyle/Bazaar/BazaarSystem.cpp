#include "Lifestyle/Bazaar/BazaarSystem.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::bazaar {
namespace {

StockKind kindFrom(const std::string& value) {
    if (value == "Resource") return StockKind::Resource;
    if (value == "Reputation") return StockKind::Reputation;
    if (value == "Upgrade") return StockKind::Upgrade;
    return StockKind::Potion;
}

std::vector<StockDef> build() {
    std::vector<StockDef> out;
    for (const auto& row : core::catalogueArray("bazaar")) {
        StockDef def;
        def.id = row.value("id", std::string());
        def.name = row.value("name", std::string());
        def.category = row.value("category", std::string());
        def.description = row.value("description", std::string());
        def.kind = kindFrom(row.value("kind", std::string()));
        def.payload = row.value("payload", std::string());
        def.amount = row.value("amount", 1);
        def.basePrice = row.value("basePrice", 100);
        def.levelReq = row.value("levelReq", 1);
        def.minRep = row.value("minRep", 0);
        def.faction = row.value("faction", -1);
        def.maxStock = row.value("maxStock", 1);
        def.restockSeconds = row.value("restockSeconds", 300);
        def.region = row.value("region", -1);
        out.push_back(std::move(def));
    }
    return out;
}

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

const std::vector<StockDef>& stock() {
    return core::contentCached<std::vector<StockDef>>("bazaar.stock",
                                                      [] { return build(); });
}

int indexOf(const std::string& id) {
    for (size_t i = 0; i < stock().size(); ++i) {
        if (stock()[i].id == id) return (int)i;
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
    lots_.assign(stock().size(), Lot{});
    for (size_t i = 0; i < lots_.size(); ++i) lots_[i].stock = stock()[i].maxStock;
}

void BazaarSystem::update(float dt) {
    if (dt <= 0.f) return;
    for (size_t i = 0; i < lots_.size() && i < stock().size(); ++i) {
        Lot& lot = lots_[i];
        if (lot.stock >= stock()[i].maxStock) {
            lot.restock = 0.f;
            continue;
        }
        lot.restock += dt;
        if (lot.restock >= (float)stock()[i].restockSeconds) {
            lot.restock = 0.f;
            lot.stock = stock()[i].maxStock;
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
    if (lot.stock >= stock()[(size_t)index].maxStock) return 0;
    return std::max(0, stock()[(size_t)index].restockSeconds - (int)lot.restock);
}

int BazaarSystem::price(int index, float discountMultiplier) const {
    if (index < 0 || index >= (int)stock().size()) return 0;
    const float mult = std::max(0.5f, std::min(1.f, discountMultiplier));
    return std::max(1, (int)((float)stock()[(size_t)index].basePrice * mult));
}

bool BazaarSystem::canBuy(int index, int playerLevel, int factionReputation,
                          int gold, float priceMultiplier, std::string* reason) const {
    auto fail = [reason](const std::string& text) {
        if (reason) *reason = text;
        return false;
    };
    if (index < 0 || index >= (int)stock().size()) return fail("Unknown lot");
    if (index >= (int)lots_.size()) return fail("Unknown lot");
    const StockDef& def = stock()[(size_t)index];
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
    const StockDef& def = stock()[(size_t)index];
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
        lots_[i].stock = std::max(0, std::min(stock()[i].maxStock, readInt(chunk, "s", stock()[i].maxStock)));
        lots_[i].restock = readFloat(chunk, "t", 0.f);
        lots_[i].bought = std::max(0, readInt(chunk, "b", 0));
        cursor = next + 1;
    }
    return true;
}

} // namespace dionite::bazaar
