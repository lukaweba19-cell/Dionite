#include "Lifestyle/Pets/PetSystem.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dionite::pets {
namespace {

constexpr float kBondPerSecond = 0.09f;
constexpr float kBondInCombatPerSecond = 0.22f;
constexpr float kFeedBond = 18.f;
constexpr int   kFeedCost = 40;
constexpr int   kXpPerLevel = 120;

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

void PetSystem::reset() {
    owned_.clear();
    slots_ = { -1, -1, -1 };
}

PetSystem::Record* PetSystem::findRecord(int speciesIndex) {
    for (auto& record : owned_) {
        if (record.species == speciesIndex) return &record;
    }
    return nullptr;
}

const PetSystem::Record* PetSystem::findRecord(int speciesIndex) const {
    for (const auto& record : owned_) {
        if (record.species == speciesIndex) return &record;
    }
    return nullptr;
}

bool PetSystem::owned(int speciesIndex) const {
    return findRecord(speciesIndex) != nullptr;
}

int PetSystem::bond(int speciesIndex) const {
    const Record* record = findRecord(speciesIndex);
    return record ? (int)record->bond : 0;
}

int PetSystem::petLevel(int speciesIndex) const {
    const Record* record = findRecord(speciesIndex);
    return record ? 1 + record->xp / kXpPerLevel : 0;
}

int PetSystem::unlockedSlots(int playerLevel) const {
    int slots = 1;
    if (playerLevel >= 10) slots = 2;
    if (playerLevel >= 25) slots = 3;
    return slots;
}

int PetSystem::summonedCount() const {
    int count = 0;
    for (int slot : slots_) {
        if (slot >= 0) ++count;
    }
    return count;
}

int PetSystem::slotSpecies(int slot) const {
    if (slot < 0 || slot >= kSlots) return -1;
    return slots_[(size_t)slot];
}

void PetSystem::addXp(Record& record, int amount) {
    record.xp = std::min(record.xp + amount, kXpPerLevel * 59);
}

bool PetSystem::adopt(int speciesIndex, int playerLevel, int* inoutGold) {
    const auto& all = species();
    if (speciesIndex < 0 || speciesIndex >= (int)all.size()) return false;
    if (owned(speciesIndex)) return false;
    const PetSpecies& pet = all[(size_t)speciesIndex];
    if (playerLevel < pet.unlockLevel) return false;
    if (inoutGold && *inoutGold < pet.goldCost) return false;

    if (inoutGold) *inoutGold -= pet.goldCost;
    owned_.push_back(Record{ speciesIndex, 5.f, 0 });
    return true;
}

bool PetSystem::toggleSummon(int speciesIndex, int playerLevel) {
    for (int slot = 0; slot < kSlots; ++slot) {
        if (slots_[(size_t)slot] == speciesIndex) {
            slots_[(size_t)slot] = -1;
            return true;
        }
    }
    if (!owned(speciesIndex)) return false;
    const int unlocked = unlockedSlots(playerLevel);
    for (int slot = 0; slot < unlocked; ++slot) {
        if (slots_[(size_t)slot] < 0) {
            slots_[(size_t)slot] = speciesIndex;
            return true;
        }
    }
    // All unlocked slots busy: replace the first one.
    slots_[0] = speciesIndex;
    return true;
}

void PetSystem::cycleSlot(int slot, int delta, int playerLevel) {
    if (slot < 0 || slot >= unlockedSlots(playerLevel)) return;
    if (owned_.empty()) {
        slots_[(size_t)slot] = -1;
        return;
    }
    int current = -1;
    for (int i = 0; i < (int)owned_.size(); ++i) {
        if (owned_[(size_t)i].species == slots_[(size_t)slot]) { current = i; break; }
    }
    int next = current + delta;
    if (next < 0) next = (int)owned_.size() - 1;
    if (next >= (int)owned_.size()) next = 0;
    slots_[(size_t)slot] = owned_[(size_t)next].species;
}

void PetSystem::clearSlot(int slot) {
    if (slot >= 0 && slot < kSlots) slots_[(size_t)slot] = -1;
}

bool PetSystem::feed(int speciesIndex, int* inoutGold) {
    Record* record = findRecord(speciesIndex);
    if (!record) return false;
    if (inoutGold) {
        if (*inoutGold < kFeedCost) return false;
        *inoutGold -= kFeedCost;
    }
    record->bond = std::min(record->bond + kFeedBond, kMaxBond);
    addXp(*record, 25);
    return true;
}

void PetSystem::update(float dt, bool inCombat) {
    if (dt <= 0.f) return;
    const float gain = (inCombat ? kBondInCombatPerSecond : kBondPerSecond) * dt;
    for (int slot : slots_) {
        Record* record = findRecord(slot);
        if (!record) continue;
        record->bond = std::min(record->bond + gain, kMaxBond);
        addXp(*record, inCombat ? 1 : 0);
    }
}

Bonuses PetSystem::bonus() const {
    Bonuses total;
    for (int slot : slots_) {
        const Record* record = findRecord(slot);
        if (!record) continue;
        const auto& all = species();
        if (record->species < 0 || record->species >= (int)all.size()) continue;
        const PetSpecies& pet = all[(size_t)record->species];
        const float scale = 0.5f + 0.5f * (record->bond / kMaxBond);
        const float levelScale = 1.f + 0.04f * (float)(petLevel(record->species) - 1);
        total.damage += pet.damage * scale * levelScale;
        total.armor += pet.armor * scale * levelScale;
        total.speed += pet.speed * scale;
        total.goldFind += pet.goldFind * scale;
        total.luck += pet.luck * scale;
    }
    return total;
}

std::string PetSystem::activeName(int playerLevel) const {
    const int unlocked = unlockedSlots(playerLevel);
    for (int slot = 0; slot < unlocked; ++slot) {
        const int index = slots_[(size_t)slot];
        if (index < 0) continue;
        const auto& all = species();
        if (index < (int)all.size()) return all[(size_t)index].name;
    }
    return std::string();
}

std::string PetSystem::serialize() const {
    std::string out = "{\"v\":1,\"slots\":[";
    out += std::to_string(slots_[0]) + "," + std::to_string(slots_[1]) + "," +
           std::to_string(slots_[2]) + "],\"owned\":[";
    for (size_t i = 0; i < owned_.size(); ++i) {
        const Record& record = owned_[i];
        const auto& all = species();
        const std::string id =
            (record.species >= 0 && record.species < (int)all.size())
                ? all[(size_t)record.species].id
                : std::string("unknown");
        char buffer[160];
        std::snprintf(buffer, sizeof(buffer),
                      "%s{\"id\":\"%s\",\"bond\":%.2f,\"xp\":%d}",
                      i ? "," : "", id.c_str(), (double)record.bond, record.xp);
        out += buffer;
    }
    out += "]}";
    return out;
}

bool PetSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();

    const size_t slotsAt = json.find("\"slots\":[");
    if (slotsAt != std::string::npos) {
        const char* cursor = json.c_str() + slotsAt + 9;
        for (int i = 0; i < kSlots; ++i) {
            slots_[(size_t)i] = (int)std::strtol(cursor, (char**)&cursor, 10);
            if (*cursor == ',') ++cursor;
        }
    }

    size_t at = 0;
    while ((at = json.find("{\"id\":\"", at)) != std::string::npos) {
        const size_t idStart = at + 7;
        const size_t idEnd = json.find('"', idStart);
        if (idEnd == std::string::npos) break;
        const std::string id = json.substr(idStart, idEnd - idStart);
        const size_t objectEnd = json.find('}', idEnd);
        if (objectEnd == std::string::npos) break;
        const std::string object = json.substr(idEnd, objectEnd - idEnd);

        const int speciesIndex = indexOf(id);
        if (speciesIndex >= 0 && !owned(speciesIndex)) {
            Record record;
            record.species = speciesIndex;
            record.bond = std::min(readFloat(object, "bond", 5.f), kMaxBond);
            record.xp = readInt(object, "xp", 0);
            owned_.push_back(record);
        }
        at = objectEnd;
    }

    // Drop slots pointing at pets that no longer exist.
    for (auto& slot : slots_) {
        if (slot >= 0 && !owned(slot)) slot = -1;
    }
    return true;
}

} // namespace dionite::pets
