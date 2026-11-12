#include "Lifestyle/Economy/CurrencySystem.h"

#include <algorithm>
#include <cstdlib>

namespace dionite::economy {

const char* currencyName(Currency currency) {
    switch (currency) {
    case Currency::SoulFragment: return "Soul Fragments";
    case Currency::FishScale: return "Fish Scales";
    case Currency::Pearl: return "Pearls";
    case Currency::HuntMark: return "Hunt Marks";
    case Currency::BuildToken: return "Build Tokens";
    case Currency::BondEssence: return "Bond Essence";
    case Currency::Count:
    default: return "Currency";
    }
}

CurrencySystem::CurrencySystem() { reset(); }

void CurrencySystem::reset() { wallet_.assign((size_t)kCurrencyCount, 0); }

int CurrencySystem::count(Currency currency) const {
    const int index = (int)currency;
    if (index < 0 || index >= (int)wallet_.size()) return 0;
    return wallet_[(size_t)index];
}

int CurrencySystem::add(Currency currency, int amount) {
    const int index = (int)currency;
    if (index < 0 || index >= (int)wallet_.size() || amount <= 0) return 0;
    const int before = wallet_[(size_t)index];
    wallet_[(size_t)index] = std::min(999999, before + amount);
    return wallet_[(size_t)index] - before;
}

bool CurrencySystem::spend(Currency currency, int amount, std::string* reason) {
    const int index = (int)currency;
    if (index < 0 || index >= (int)wallet_.size()) {
        if (reason) *reason = "Unknown currency";
        return false;
    }
    if (amount <= 0) {
        if (reason) *reason = "Nothing to spend";
        return false;
    }
    if (wallet_[(size_t)index] < amount) {
        if (reason) {
            *reason = "Need " + std::to_string(amount - wallet_[(size_t)index]) + " more " +
                      currencyName(currency);
        }
        return false;
    }
    wallet_[(size_t)index] -= amount;
    return true;
}

int CurrencySystem::total() const {
    int sum = 0;
    for (int value : wallet_) sum += value;
    return sum;
}

std::string CurrencySystem::serialize() const {
    std::string out = "{\"v\":1,\"w\":[";
    for (size_t i = 0; i < wallet_.size(); ++i) {
        if (i) out += ",";
        out += std::to_string(wallet_[i]);
    }
    out += "]}";
    return out;
}

bool CurrencySystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();
    const size_t at = json.find("\"w\":[");
    if (at == std::string::npos) return false;
    const char* cursor = json.c_str() + at + 5;
    for (size_t i = 0; i < wallet_.size(); ++i) {
        while (*cursor == ' ' || *cursor == ',') ++cursor;
        if (*cursor == ']' || *cursor == '\0') break;
        wallet_[i] = std::max(0, std::min(999999, std::atoi(cursor)));
        while (*cursor && *cursor != ',' && *cursor != ']') ++cursor;
    }
    return true;
}

} // namespace dionite::economy
