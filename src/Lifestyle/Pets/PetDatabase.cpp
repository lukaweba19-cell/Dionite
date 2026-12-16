#include "Lifestyle/Pets/PetDatabase.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>

namespace dionite::pets {
namespace {

std::vector<PetSpecies> load() {
    std::vector<PetSpecies> out;
    for (const auto& row : core::catalogueArray("pets")) {
        PetSpecies pet;
        pet.id = row.value("id", std::string());
        pet.name = row.value("name", std::string());
        pet.family = row.value("family", std::string());
        pet.trait = row.value("trait", std::string());
        const int role = row.value("role", 0);
        pet.role = (Role)std::max(0, std::min((int)Role::Spirit, role));
        pet.rarity = row.value("rarity", 1);
        pet.unlockLevel = row.value("unlockLevel", 1);
        pet.goldCost = row.value("goldCost", 0);
        pet.damage = row.value("damage", 0.f);
        pet.armor = row.value("armor", 0.f);
        pet.speed = row.value("speed", 0.f);
        pet.goldFind = row.value("goldFind", 0.f);
        pet.luck = row.value("luck", 0.f);
        out.push_back(std::move(pet));
    }
    return out;
}

} // namespace

const std::vector<PetSpecies>& species() {
    return core::contentCached<std::vector<PetSpecies>>("pets.species",
                                                        [] { return load(); });
}

int indexOf(const std::string& id) {
    const auto& all = species();
    for (int i = 0; i < (int)all.size(); ++i) {
        if (all[(size_t)i].id == id) return i;
    }
    return -1;
}

const PetSpecies* find(const std::string& id) {
    const int index = indexOf(id);
    return index < 0 ? nullptr : &species()[(size_t)index];
}

} // namespace dionite::pets
