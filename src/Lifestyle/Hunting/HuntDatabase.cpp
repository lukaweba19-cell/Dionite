#include "Lifestyle/Hunting/HuntDatabase.h"

namespace dionite::hunting {
namespace {

struct FamilyTemplate {
    const char* family;
    const char* habitat;
    const char* names[5];
    const char* materialId;
    const char* materialName;
    const char* trophyName;
    Behaviour behaviour;
    int region;
};

constexpr FamilyTemplate kFamilies[] = {
    { "Deer",    "Forest", { "Roe Deer", "Ash Stag", "Mossback Elk", "White Hart", "Elderwood King" },
      "hide_soft", "Soft Hide", "Antler Crown", Behaviour::Skittish, 0 },
    { "Boar",    "Marsh",  { "Reed Sow", "Tusk Boar", "Bog Ripper", "Iron Snout", "Mire Tyrant" },
      "tusk_ivory", "Ivory Tusk", "Cracked Tusk", Behaviour::Aggressive, 1 },
    { "Wolf",    "Tundra", { "Grey Runner", "Frost Wolf", "Pack Leader", "Moon Howler", "Winter Fang" },
      "pelt_frost", "Frost Pelt", "Wolf Skull", Behaviour::Herd, 2 },
    { "Raptor",  "Cliffs", { "Dust Kite", "Rock Falcon", "Storm Talon", "Sun Eagle", "Sky Sovereign" },
      "feather_storm", "Storm Feather", "Talon Relic", Behaviour::Skittish, 3 },
    { "Serpent", "Ashlands", { "Cinder Adder", "Ember Coil", "Magma Viper", "Ash Wyrm", "Caldera Serpent" },
      "scale_ember", "Ember Scale", "Molten Fang", Behaviour::Nocturnal, 4 },
    { "Beast",   "Wilds",  { "River Otter", "Cave Bear", "Shadow Cat", "Dire Mammoth", "World Stag" },
      "bone_dense", "Dense Bone", "Beast Heart", Behaviour::Aggressive, 0 },
};

constexpr int kPerFamily = 5;

std::vector<Quarry> build() {
    std::vector<Quarry> out;
    out.reserve(sizeof(kFamilies) / sizeof(kFamilies[0]) * kPerFamily);
    for (const auto& family : kFamilies) {
        for (int i = 0; i < kPerFamily; ++i) {
            Quarry quarry;
            quarry.family = family.family;
            quarry.habitat = family.habitat;
            quarry.name = family.names[i];
            quarry.materialId = family.materialId;
            quarry.materialName = family.materialName;
            quarry.trophyName = family.trophyName;
            quarry.behaviour = family.behaviour;
            quarry.region = family.region;
            quarry.rarity = i + 1;
            quarry.levelReq = 1 + i * 8;
            quarry.trophyValue = 30 + i * 55;
            quarry.materialCount = 1 + i;
            quarry.xp = 20 + i * 18;
            quarry.id = std::string("quarry_") + family.family + "_" + std::to_string(i);
            out.push_back(std::move(quarry));
        }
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
    static const std::vector<Quarry> catalogue = build();
    return catalogue;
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
