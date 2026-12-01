// ============================================================================
// Dionite — Wildlife catalogue.
//
// Sixty animals across the five campaign regions. Twenty-four are tameable;
// taming is a persistent collection and grants a small permanent companion
// bonus. Animal rows are content in catalogues.json and boot fails by name
// when a row is malformed.
// ============================================================================
#pragma once
#include <string>
#include <vector>

namespace dionite::animals {

struct AnimalSpecies {
    std::string id;
    std::string name;
    std::string family;
    std::string trait;
    int biome = 0;
    int rarity = 1;
    int levelReq = 1;
    bool tameable = false;
    int goldCost = 0;
    float companionDamage = 0.f;
    float companionArmor = 0.f;
    float companionSpeed = 0.f;
};

const std::vector<AnimalSpecies>& species();
const AnimalSpecies* find(const std::string& id);
int indexOf(const std::string& id);

bool validateAnimalContent(std::string& error);

} // namespace dionite::animals
