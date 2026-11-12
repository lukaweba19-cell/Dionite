#include "Lifestyle/Pets/PetDatabase.h"

#include <algorithm>

namespace dionite::pets {
namespace {

struct FamilyTemplate {
    const char* family;
    const char* names[4];
    const char* trait;
    Role role;
};

constexpr FamilyTemplate kFamilies[] = {
    { "Wolf",    { "Ash Pup", "Frost Fang", "Dusk Howler", "Alpha Ember" },   "Hunts beside you and never breaks stride.", Role::Combat },
    { "Cat",     { "Lantern Kitten", "Shadow Prowler", "Gilded Mau", "Nine Lives" }, "Quiet paws, loud luck.", Role::Utility },
    { "Drake",   { "Cinder Whelp", "Reef Drake", "Stormscale", "Void Drake" },  "A whelp today, a wyrm at bond 100.", Role::Combat },
    { "Sprite",  { "Dew Sprite", "Ember Fae", "Mist Piper", "Starling Fae" },   "Mends small wounds between fights.", Role::Spirit },
    { "Golem",   { "Pebble Sentry", "Basalt Ward", "Runed Colossus", "Mountain Heart" }, "Stands in front of the blade for you.", Role::Combat },
    { "Phoenix", { "Cinder Chick", "Sunfeather", "Ashborn", "Dawn Eternal" },   "Returns once per run when you fall.", Role::Spirit },
    { "Wisp",    { "Marsh Wisp", "Coinlight", "Vein Seeker", "Hoard Wisp" },    "Sniffs out gold in dead stone.", Role::Utility },
    { "Turtle",  { "Moss Shell", "Tide Walker", "Iron Carapace", "World Turtle" }, "Slow, unbothered, very hard to kill.", Role::Combat },
    { "Serpent", { "Reed Snake", "Venom Coil", "Sand Viper", "Eclipse Serpent" }, "Strikes whatever you strike.", Role::Combat },
    { "Owl",     { "Dusk Owl", "Rune Owl", "Blind Seer", "Moon Archivist" },     "Finds what others walk past.", Role::Utility },
    { "Fox",     { "Rust Kit", "Snow Vixen", "Trickster", "Nine-Tail" },         "Faster feet, lighter pockets for enemies.", Role::Mount },
    { "Beetle",  { "Copper Beetle", "Jade Scarab", "Ember Shell", "Sun Scarab" }, "Carries more than it should.", Role::Utility },
};

constexpr int kPerFamily = 4;

std::vector<PetSpecies> build() {
    std::vector<PetSpecies> out;
    out.reserve(sizeof(kFamilies) / sizeof(kFamilies[0]) * kPerFamily);
    for (const auto& family : kFamilies) {
        for (int i = 0; i < kPerFamily; ++i) {
            PetSpecies pet;
            pet.family = family.family;
            pet.name = family.names[i];
            pet.trait = family.trait;
            pet.role = family.role;
            pet.rarity = i + 1;
            pet.unlockLevel = 1 + i * 9;
            pet.goldCost = 150 * (i + 1) * (i + 1);
            pet.id = std::string("pet_") + family.family + "_" + std::to_string(i);

            const float tier = 0.6f + 0.35f * (float)i;
            switch (pet.role) {
                case Role::Combat:
                    pet.damage = 0.04f * tier;
                    pet.armor = 0.03f * tier;
                    break;
                case Role::Utility:
                    pet.goldFind = 0.06f * tier;
                    pet.luck = 0.02f * tier;
                    break;
                case Role::Mount:
                    pet.speed = 0.03f * tier;
                    pet.luck = 0.01f * tier;
                    break;
                case Role::Spirit:
                    pet.damage = 0.02f * tier;
                    pet.armor = 0.02f * tier;
                    pet.luck = 0.015f * tier;
                    break;
            }
            out.push_back(std::move(pet));
        }
    }
    return out;
}

} // namespace

const std::vector<PetSpecies>& species() {
    static const std::vector<PetSpecies> catalogue = build();
    return catalogue;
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
