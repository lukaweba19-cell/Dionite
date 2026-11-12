// ============================================================================
// Dionite — Bazaar: the gold sink that turns coin into real supplies.
//
// Stock is a fixed catalogue of finite lots: potions, resource caches, faction
// introductions and permanent upgrades. Each lot has a level gate, a
// reputation gate with its vendor faction and a per-restock quantity. Buying
// spends gold, grants the effect and earns reputation with that faction, which
// in turn discounts everything that faction sells.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::bazaar {

enum class StockKind : int32_t { Potion = 0, Resource, Reputation, Upgrade };

struct StockDef {
    std::string id;
    std::string name;
    std::string category;
    std::string description;
    StockKind kind = StockKind::Potion;
    std::string payload;      // resource id / faction id / upgrade id
    int amount = 1;           // potions, resource units or reputation
    int basePrice = 100;
    int levelReq = 1;
    int minRep = 0;           // reputation required with `faction`
    int faction = -1;         // vendor faction index (-1 = unaffiliated)
    int maxStock = 1;         // lots per restock
    int restockSeconds = 300;
    int region = -1;          // -1 = sold anywhere
};

const std::vector<StockDef>& stock();
int indexOf(const std::string& id);
const char* kindName(StockKind kind);

struct Purchase {
    StockKind kind = StockKind::Potion;
    std::string payload;
    int amount = 0;
    int faction = -1;
};

class BazaarSystem {
public:
    BazaarSystem();

    void reset();
    void update(float dt);

    int stockLeft(int index) const;
    int restockLeft(int index) const;
    /// Price after the vendor faction's reputation discount.
    int price(int index, float discountMultiplier = 1.f) const;

    /// Gate check plus purchase. Spends gold only on success.
    bool buy(int index, int playerLevel, int factionReputation, float priceMultiplier,
             int* inoutGold, Purchase* out, std::string* reason);

    /// Gates checked without spending (for UI state).
    bool canBuy(int index, int playerLevel, int factionReputation,
                int gold, float priceMultiplier, std::string* reason = nullptr) const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    struct Lot {
        int stock = 0;
        float restock = 0.f;
        int bought = 0;
    };
    std::vector<Lot> lots_;
};

} // namespace dionite::bazaar
