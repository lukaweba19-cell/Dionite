#include "Lifestyle/Hunting/HuntDatabase.h"

#include "Core/Content/CatalogData.h"

#include <algorithm>

namespace dionite::hunting {
namespace {

std::vector<Quarry> load() {
    std::vector<Quarry> out;
    for (const auto& row : core::catalogueArray("quarry")) {
        Quarry quarry;
        quarry.id = row.value("id", std::string());
        quarry.name = row.value("name", std::string());
        quarry.family = row.value("family", std::string());
        quarry.habitat = row.value("habitat", std::string());
        quarry.materialId = row.value("materialId", std::string());
        quarry.materialName = row.value("materialName", std::string());
        quarry.trophyName = row.value("trophyName", std::string());
        const int behaviour = row.value("behaviour", 0);
        quarry.behaviour = (Behaviour)std::max(0, std::min((int)Behaviour::Nocturnal, behaviour));
        quarry.rarity = row.value("rarity", 1);
        quarry.levelReq = row.value("levelReq", 1);
        quarry.region = row.value("region", 0);
        quarry.trophyValue = row.value("trophyValue", 25);
        quarry.materialCount = row.value("materialCount", 1);
        quarry.xp = row.value("xp", 20);
        out.push_back(std::move(quarry));
    }
    return out;
}

} // namespace

const char* behaviourName(Behaviour behaviour) {
    switch (behaviour) {
        case Behaviour::Skittish: return "Skittish";
        case Behaviour::Aggressive: return "Aggressive";
        case Behaviour::Herd: return "Herd";
        case Behaviour::Nocturnal: return "Nocturnal";
    }
    return "Unknown";
}

const std::vector<Quarry>& quarries() {
    return core::contentCached<std::vector<Quarry>>("hunt.quarries",
                                                    [] { return load(); });
}

int indexOf(const std::string& id) {
    const auto& all = quarries();
    for (int i = 0; i < (int)all.size(); ++i) {
        if (all[(size_t)i].id == id) return i;
    }
    return -1;
}

const Quarry* find(const std::string& id) {
    const int index = indexOf(id);
    return index < 0 ? nullptr : &quarries()[(size_t)index];
}

} // namespace dionite::hunting
