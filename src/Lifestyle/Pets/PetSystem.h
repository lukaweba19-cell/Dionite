// ============================================================================
// Dionite — Pets: ownership, bonding and the three summon slots.
//
// Pets are adopted at the bazaar (gold + level gate), bonded by fighting with
// them summoned or by feeding them, and grant passive bonuses scaled by bond
// and pet level. Three slots unlock at player levels 1, 10 and 25. Save state
// is a compact JSON document under the "pets" key.
// ============================================================================
#pragma once

#include "Lifestyle/Pets/PetDatabase.h"

#include <array>
#include <string>
#include <vector>

namespace dionite::pets {

struct Bonuses {
    float damage = 0.f;
    float armor = 0.f;
    float speed = 0.f;
    float goldFind = 0.f;
    float luck = 0.f;
};

class PetSystem {
public:
    static constexpr int kSlots = 3;
    static constexpr float kMaxBond = 100.f;

    PetSystem() = default;

    void reset();
    void update(float dt, bool inCombat);

    /// Adopt a species. Fails when already owned, under-levelled or too poor.
    bool adopt(int speciesIndex, int playerLevel, int* inoutGold);
    /// Summon or dismiss a pet; fills the first free unlocked slot.
    bool toggleSummon(int speciesIndex, int playerLevel);
    /// Point a slot at a different owned pet (delta -1/+1 cycles owned list).
    void cycleSlot(int slot, int delta, int playerLevel);
    /// Spend gold to fill the bond bar.
    bool feed(int speciesIndex, int* inoutGold);
    /// Remove the pet in a slot.
    void clearSlot(int slot);

    bool owned(int speciesIndex) const;
    int  ownedCount() const { return (int)owned_.size(); }
    int  bond(int speciesIndex) const;
    int  petLevel(int speciesIndex) const;
    int  summonedCount() const;
    int  slotSpecies(int slot) const;
    int  unlockedSlots(int playerLevel) const;

    Bonuses bonus() const;
    std::string activeName(int playerLevel) const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    struct Record {
        int species = -1;
        float bond = 0.f;
        int xp = 0;
    };

    Record* findRecord(int speciesIndex);
    const Record* findRecord(int speciesIndex) const;
    void addXp(Record& record, int amount);

    std::vector<Record> owned_;
    std::array<int, kSlots> slots_ = { -1, -1, -1 };
};

} // namespace dionite::pets
