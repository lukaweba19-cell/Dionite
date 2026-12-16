#include "Lifestyle/Animals/AnimalDatabase.h"

#include "Core/Content/CatalogData.h"
#include <set>
#include <utility>

namespace dionite::animals {

const std::vector<AnimalSpecies>& species() {
    return core::contentCached<std::vector<AnimalSpecies>>("animals.species", [] {
        std::vector<AnimalSpecies> out;
        for (const auto& row : core::catalogueArray("animals")) {
            AnimalSpecies a;
            a.id = row.value("id", std::string());
            a.name = row.value("name", std::string());
            a.family = row.value("family", std::string());
            a.trait = row.value("trait", std::string());
            a.biome = row.value("biome", 0);
            a.rarity = row.value("rarity", 1);
            a.levelReq = row.value("levelReq", 1);
            a.tameable = row.value("tameable", false);
            a.goldCost = row.value("goldCost", 0);
            a.companionDamage = row.value("companionDamage", 0.f);
            a.companionArmor = row.value("companionArmor", 0.f);
            a.companionSpeed = row.value("companionSpeed", 0.f);
            out.push_back(std::move(a));
        }
        return out;
    });
}

const AnimalSpecies* find(const std::string& id) {
    for (const auto& a : species()) if (a.id == id) return &a;
    return nullptr;
}

int indexOf(const std::string& id) {
    const auto& all = species();
    for (int i = 0; i < (int)all.size(); ++i) if (all[(size_t)i].id == id) return i;
    return -1;
}

bool validateAnimalContent(std::string& error) {
    error.clear();
    const auto& rows = core::catalogueArray("animals");
    if (rows.empty()) { error = "animals: expected a non-empty array"; return false; }
    std::set<std::string> ids;
    int tameable = 0;
    for (const auto& row : rows) {
        const std::string id = row.value("id", std::string());
        if (id.empty() || row.value("name", std::string()).empty() ||
            row.value("family", std::string()).empty()) {
            error = "animals: a row has no id, name or family";
            return false;
        }
        if (!ids.insert(id).second) { error = "animals: duplicate id '" + id + "'"; return false; }
        if (row.value("biome", -1) < 0 || row.value("biome", -1) > 4 ||
            row.value("levelReq", 0) < 1 || row.value("rarity", 0) < 1) {
            error = "animals: '" + id + "' has an invalid biome/level/rarity";
            return false;
        }
        if (row.value("tameable", false)) {
            ++tameable;
            if (row.value("goldCost", 0) <= 0) {
                error = "animals: tameable '" + id + "' has no goldCost";
                return false;
            }
        }
    }
    if (tameable != 24) {
        error = "animals: expected 24 tameable species, found " + std::to_string(tameable);
        return false;
    }
    return true;
}

} // namespace dionite::animals
