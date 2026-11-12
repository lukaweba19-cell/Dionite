// ============================================================================
// Dionite — Pets: the catalogue.
//
// 44 companions across twelve families. Each pet has a role, a rarity, a
// minimum player level and a passive package (damage, armour, move speed,
// gold find, luck). Everything is generated deterministically at startup so
// the catalogue stays in sync with the save format without data files.
// ============================================================================
#pragma once

#include <string>
#include <vector>

namespace dionite::pets {

enum class Role : int32_t {
    Combat = 0,   // flat damage + armour
    Utility,      // gold find + luck
    Mount,        // movement speed
    Spirit        // balanced, scales with bond
};

struct PetSpecies {
    std::string id;
    std::string name;
    std::string family;
    std::string trait;        // one-line flavour shown in the pet panel
    Role role = Role::Combat;
    int rarity = 1;           // 1..5
    int unlockLevel = 1;
    int goldCost = 0;         // adoption price at the bazaar
    float damage = 0.f;       // additive fraction, e.g. 0.06 = +6%
    float armor = 0.f;
    float speed = 0.f;
    float goldFind = 0.f;
    float luck = 0.f;
};

/// The full catalogue, built once.
const std::vector<PetSpecies>& species();

/// Null when the id is unknown (old saves, hand-edited files).
const PetSpecies* find(const std::string& id);

int indexOf(const std::string& id);

} // namespace dionite::pets
