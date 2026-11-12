#include "Lifestyle/Vehicles/TravelSystem.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::vehicles {
namespace {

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

void TravelSystem::reset() {
    owned_.clear();
    selected_ = -1;
    phase_ = Phase::Idle;
    stamina_ = kBaseStamina;
    progress_ = 0.f;
    travelTimer_ = 0.f;
    travelDuration_ = kBaseTravelSeconds;
    destination_ = -1;
    arrival_ = -1;
    spaceSeed_ = 0;
    spaceArrival_ = 0;
    status_.clear();
}

void TravelSystem::reject(const std::string& message) {
    phase_ = Phase::Rejected;
    status_ = message;
}

bool TravelSystem::acquire(int index, int playerLevel, int region, int* inoutGold,
                           std::string* reason) {
    const auto& all = vehicles();
    if (index < 0 || index >= (int)all.size()) {
        reject("Unknown vehicle");
        if (reason) *reason = status_;
        return false;
    }
    if (owned(index)) {
        reject("Already owned");
        if (reason) *reason = status_;
        return false;
    }
    const VehicleDef& def = all[(size_t)index];
    if (playerLevel < def.levelReq) {
        reject("Requires level " + std::to_string(def.levelReq));
        if (reason) *reason = status_;
        return false;
    }
    if (def.region >= 0 && def.region != region) {
        reject("Sold only in another region");
        if (reason) *reason = status_;
        return false;
    }
    if (inoutGold && *inoutGold < def.goldCost) {
        reject("Need " + std::to_string(def.goldCost) + " gold");
        if (reason) *reason = status_;
        return false;
    }

    if (inoutGold) *inoutGold -= def.goldCost;
    owned_.push_back(index);
    if (selected_ < 0) selected_ = index;
    status_ = "Acquired " + def.name;
    if (phase_ == Phase::Rejected) phase_ = Phase::Idle;
    return true;
}

bool TravelSystem::select(int index) {
    if (index < 0) {
        selected_ = -1;
        return true;
    }
    if (!owned(index)) return false;
    selected_ = index;
    return true;
}

bool TravelSystem::travelBegin(int region, int currentRegion, int unlockedRegions,
                               std::string* reason) {
    if (region < 0 || region > 4) {
        reject("Unknown destination");
        if (reason) *reason = status_;
        return false;
    }
    if (travelling()) {
        reject("Already travelling");
        if (reason) *reason = status_;
        return false;
    }
    if (selected_ < 0) {
        reject("Select a vehicle first");
        if (reason) *reason = status_;
        return false;
    }
    if (region == currentRegion) {
        reject("You are already there");
        if (reason) *reason = status_;
        return false;
    }
    if (region >= unlockedRegions) {
        reject("That region is still sealed");
        if (reason) *reason = status_;
        return false;
    }
    if (stamina_ < kTravelCost) {
        reject("Not enough travel stamina");
        if (reason) *reason = status_;
        return false;
    }

    const float speed = 1.f + travelSpeed();
    travelDuration_ = std::max(2.5f, kBaseTravelSeconds / speed);
    travelTimer_ = 0.f;
    progress_ = 0.f;
    destination_ = region;
    stamina_ -= kTravelCost;
    phase_ = Phase::Travelling;
    status_ = "Travelling…";
    return true;
}

bool TravelSystem::travelBeginSpace(uint64_t seed, std::string* reason) {
    if (seed == 0) {
        reject("Unknown planet");
        if (reason) *reason = status_;
        return false;
    }
    if (travelling()) {
        reject("Already travelling");
        if (reason) *reason = status_;
        return false;
    }
    if (stamina_ < kTravelCost) {
        reject("Not enough travel stamina");
        if (reason) *reason = status_;
        return false;
    }

    travelDuration_ = std::max(4.f, 14.f / (1.f + travelSpeed()));
    travelTimer_ = 0.f;
    progress_ = 0.f;
    destination_ = -2;   // space marker; the seed carries the destination
    spaceSeed_ = seed;
    stamina_ -= kTravelCost;
    phase_ = Phase::Travelling;
    status_ = "Leaving orbit…";
    return true;
}

uint64_t TravelSystem::takeSpaceArrival() {
    const uint64_t arrival = spaceArrival_;
    spaceArrival_ = 0;
    return arrival;
}

void TravelSystem::update(float dt) {
    if (dt <= 0.f) return;

    const float maxStamina = staminaMax();
    if (phase_ != Phase::Travelling) {
        stamina_ = std::min(maxStamina, stamina_ + dt * 3.f);
    } else {
        stamina_ = std::min(maxStamina, stamina_);
    }

    if (phase_ != Phase::Travelling) return;

    travelTimer_ += dt;
    progress_ = std::min(1.f, travelTimer_ / std::max(0.1f, travelDuration_));
    if (progress_ < 1.f) return;

    phase_ = Phase::Arrived;
    if (destination_ == -2) {
        spaceArrival_ = spaceSeed_;
        spaceSeed_ = 0;
    } else {
        arrival_ = destination_;
    }
    destination_ = -1;
    progress_ = 1.f;
    status_ = "Arrived";
}

int TravelSystem::takeArrival() {
    const int arrival = arrival_;
    arrival_ = -1;
    return arrival;
}

bool TravelSystem::owned(int index) const {
    for (int ownedIndex : owned_) {
        if (ownedIndex == index) return true;
    }
    return false;
}

const VehicleDef* TravelSystem::selectedDef() const {
    if (selected_ < 0 || selected_ >= (int)vehicles().size()) return nullptr;
    return &vehicles()[(size_t)selected_];
}

float TravelSystem::staminaMax() const {
    const VehicleDef* def = selectedDef();
    return kBaseStamina + (def ? def->staminaBonus : 0.f);
}

float TravelSystem::speedBonus() const {
    const VehicleDef* def = selectedDef();
    return def ? def->speedBonus : 0.f;
}

float TravelSystem::fishingLuck() const {
    const VehicleDef* def = selectedDef();
    return def ? def->fishingLuck : 0.f;
}

float TravelSystem::sellBonus() const {
    const VehicleDef* def = selectedDef();
    return def ? def->sellBonus : 0.f;
}

float TravelSystem::travelSpeed() const {
    const VehicleDef* def = selectedDef();
    return def ? def->travelSpeed : 0.f;
}

std::string TravelSystem::serialize() const {
    std::string out = "{\"v\":1,\"owned\":[";
    for (size_t i = 0; i < owned_.size(); ++i) {
        if (i) out += ",";
        out += std::to_string(owned_[i]);
    }
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "],\"selected\":%d,\"stamina\":%.2f", selected_,
                  (double)stamina_);
    out += buffer;
    std::snprintf(buffer, sizeof(buffer), ",\"dest\":%d,\"timer\":%.2f,\"dur\":%.2f,\"prog\":%.3f",
                  destination_, (double)travelTimer_, (double)travelDuration_,
                  (double)progress_);
    out += buffer;
    std::snprintf(buffer, sizeof(buffer), ",\"space\":%llu", (unsigned long long)spaceSeed_);
    out += buffer;
    out += "}";
    return out;
}

bool TravelSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();

    selected_ = readInt(json, "selected", -1);
    stamina_ = readFloat(json, "stamina", kBaseStamina);

    size_t at = json.find("\"owned\":[");
    if (at != std::string::npos) {
        const size_t end = json.find(']', at);
        if (end != std::string::npos) {
            const char* cursor = json.c_str() + at + 9;
            while (cursor < json.c_str() + end) {
                char* next = nullptr;
                const long value = std::strtol(cursor, &next, 10);
                if (next == cursor) break;
                if (value >= 0 && value < (long)vehicles().size()) {
                    owned_.push_back((int)value);
                }
                cursor = next;
                while (cursor < json.c_str() + end && (*cursor == ',' || *cursor == ' ')) ++cursor;
            }
        }
    }

    if (selected_ >= 0 && !owned(selected_)) selected_ = -1;

    const int dest = readInt(json, "dest", -1);
    const float timer = readFloat(json, "timer", 0.f);
    const uint64_t spaceSeed = (uint64_t)std::strtoull(
        json.c_str() + std::max<size_t>(0, json.find("\"space\":") == std::string::npos
                                                 ? 0 : json.find("\"space\":") + 8), nullptr, 10);
    if (dest == -2 && spaceSeed != 0) {
        destination_ = -2;
        spaceSeed_ = spaceSeed;
        travelTimer_ = timer;
        travelDuration_ = std::max(4.f, readFloat(json, "dur", 14.f));
        progress_ = std::min(0.99f, readFloat(json, "prog", 0.f));
        phase_ = Phase::Travelling;
    } else if (dest >= 0 && dest <= 4) {
        destination_ = dest;
        travelTimer_ = timer;
        travelDuration_ = std::max(2.5f, readFloat(json, "dur", kBaseTravelSeconds));
        progress_ = std::min(0.99f, readFloat(json, "prog", 0.f));
        phase_ = Phase::Travelling;
    } else {
        phase_ = owned_.empty() ? Phase::Idle : Phase::Arrived;
        progress_ = 0.f;
        destination_ = -1;
    }
    return true;
}

} // namespace dionite::vehicles
