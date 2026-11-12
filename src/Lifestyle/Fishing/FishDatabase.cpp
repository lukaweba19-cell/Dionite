#include "Lifestyle/Fishing/FishDatabase.h"

#include <algorithm>
#include <array>
#include <cstdio>

namespace dionite::fishing {
namespace {

struct FamilyDef {
    const char* name;
    const char* adjectives[5];
    const char* nouns[8];
    Water water;
    const char* drop;
    uint32_t colorA;
    uint32_t colorB;
    int shape;
};

const FamilyDef kFamilies[] = {
    { "Riverborn", { "Swift", "Silver", "Reed", "Rill", "Dawn" },
      { "Trout", "Dace", "Grayling", "Chub", "Minnow", "Barbel", "Smelt", "Rudd" },
      Water::River, "scale_river", 0xffb8c78c, 0xff4a5a3a, 0 },
    { "Lake", { "Still", "Mirror", "Lily", "Deep", "Pale" },
      { "Perch", "Bream", "Carp", "Tench", "Pike", "Roach", "Ide", "Zander" },
      Water::Lake, "scale_lake", 0xff8fc4b0, 0xff1f3a33, 1 },
    { "Saltwater", { "Tidal", "Brass", "Coral", "Salt", "Gull" },
      { "Snapper", "Mackerel", "Bass", "Grouper", "Wrasse", "Mullet", "Porgy", "Gar" },
      Water::Coastal, "scale_salt", 0xff5fb0d8, 0xff123048, 1 },
    { "Abyssal", { "Blind", "Trench", "Gloom", "Hadal", "Maw" },
      { "Angler", "Gulper", "Lantern", "Cusk", "Grenadier", "Slickhead", "Snipe", "Viper" },
      Water::Ocean, "oil_abyss", 0xff6a3f8f, 0xff0b0614, 0 },
    { "Glimmer", { "Glass", "Spark", "Lumen", "Star", "Shimmer" },
      { "Fin", "Eel", "Ray", "Sardine", "Needle", "Veil", "Wisp", "Dart" },
      Water::UndergroundPool, "scale_glimmer", 0xff7ff0e0, 0xff103a44, 3 },
    { "Ember", { "Cinder", "Molten", "Pyre", "Ash", "Scorch" },
      { "Fin", "Koi", "Pike", "Eel", "Barb", "Snapper", "Ray", "Goby" },
      Water::Fountain, "oil_ember", 0xffff8a3c, 0xff3a0d05, 1 },
    { "Frost", { "Rime", "Glacier", "Pale", "Hail", "Snow" },
      { "Char", "Whitefish", "Cisco", "Sculpin", "Cod", "Flounder", "Smelt", "Burbot" },
      Water::Pond, "scale_frost", 0xffbfeaff, 0xff1a3d55, 0 },
    { "Storm", { "Thunder", "Squall", "Volt", "Rift", "Hail" },
      { "Marlin", "Tuna", "Swordfish", "Tarpon", "Wahoo", "Sailfish", "Bonito", "Cobia" },
      Water::Ocean, "oil_storm", 0xff9fd0ff, 0xff1b2350, 2 },
    { "Venom", { "Bile", "Spine", "Fang", "Murk", "Rot" },
      { "Catfish", "Stingray", "Lionfish", "Moray", "Weever", "Puffer", "Stonefish", "Eel" },
      Water::UndergroundPool, "eye_venom", 0xff8fc23a, 0xff18240a, 3 },
    { "Spectral", { "Ghost", "Hollow", "Grave", "Pale", "Wraith" },
      { "Koi", "Carp", "Eel", "Ray", "Perch", "Minnow", "Bream", "Pike" },
      Water::SkyLake, "scale_spectral", 0xffd8d0ff, 0xff2a2438, 0 },
    { "Void", { "Null", "Eclipse", "Umbra", "Astral", "Nether" },
      { "Leviathan", "Drifter", "Manta", "Lamprey", "Serpent", "Devourer", "Herald", "Wisp" },
      Water::SkyLake, "scale_void", 0xffb06cff, 0xff0a0014, 2 },
    { "Alloy", { "Iron", "Brass", "Chrome", "Rust", "Quicksilver" },
      { "Fin", "Darter", "Ray", "Pike", "Barb", "Carp", "Goby", "Eel" },
      Water::Waterfall, "ore_alloy", 0xffc8ccd4, 0xff3a3f46, 1 },
    { "Verdant", { "Moss", "Bloom", "Root", "Fern", "Thorn" },
      { "Koi", "Carp", "Perch", "Eel", "Goby", "Bream", "Minnow", "Dace" },
      Water::Pond, "herb_verdant", 0xff9ee06a, 0xff1e3a12, 3 },
    { "Jewel", { "Ruby", "Opal", "Topaz", "Onyx", "Pearl" },
      { " Tetra", "Barb", "Danio", "Rasbora", "Gourami", "Guppy", "Molly", "Platy" },
      Water::Fountain, "gem_jewel", 0xffffd0f0, 0xff40102a, 1 },
    { "Titan", { "Colossal", "Ancient", "World", "Thunder", "Crown" },
      { "Sturgeon", "Arapaima", "Catfish", "Grouper", "Marlin", "Tuna", "Pike", "Leviathan" },
      Water::Lake, "scale_titan", 0xffd8b06a, 0xff2a1c0a, 2 },
    { "Relic", { "First", "Elder", "Sunken", "Rune", "Crown" },
      { "Idol", "Reliquary", "Sigil", "Vessel", "Effigy", "Coin", "Tablet", "Diadem" },
      Water::Waterfall, "relic_shard", 0xffffe08a, 0xff3a2a08, 2 },
};

const char* kRarePrefix[6] = { "", "", "Elder ", "Ancient ", "Mythic ", "Cosmic " };

uint32_t mix(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float unit(uint32_t seed, int salt) {
    return (float)(mix(seed + (uint32_t)salt * 0x9E3779B9u) & 0xFFFFFFu) / 16777215.f;
}

const int kRarityPrice[6] = { 8, 26, 70, 190, 520, 1500 };

} // namespace

const char* waterName(Water water) {
    switch (water) {
        case Water::Pond: return "Pond";
        case Water::Lake: return "Lake";
        case Water::River: return "River";
        case Water::Waterfall: return "Waterfall";
        case Water::UndergroundPool: return "Underground Pool";
        case Water::Coastal: return "Coastal Shallows";
        case Water::Ocean: return "Deep Ocean";
        case Water::SkyLake: return "Sky Lake";
        case Water::Fountain: return "Magical Fountain";
        default: return "Water";
    }
}

const char* rarityName(int rarity) {
    static const char* names[6] = { "Common", "Uncommon", "Rare", "Epic", "Legendary", "Mythic" };
    return names[std::max(0, std::min(5, rarity))];
}

FishDatabase::FishDatabase() {
    const int familyCount = (int)(sizeof(kFamilies) / sizeof(kFamilies[0]));
    fish_.reserve((size_t)familyCount * 20);
    familyNames_.reserve((size_t)familyCount);

    for (int f = 0; f < familyCount; ++f) {
        const FamilyDef& family = kFamilies[f];
        familyNames_.emplace_back(family.name);
        for (int i = 0; i < 20; ++i) {
            const uint32_t seed = mix((uint32_t)(f * 131 + i * 977 + 17));
            FishSpecies fish;
            fish.family = family.name;
            fish.water = family.water;
            fish.shape = family.shape;
            fish.colorA = family.colorA;
            fish.colorB = family.colorB;

            const int adjective = i % 5;
            const int noun = (i / 5) % 8;
            const int rarityRoll = (int)(unit(seed, 1) * 100.f);
            int rarity = 0;
            if (rarityRoll >= 99) rarity = 5;
            else if (rarityRoll >= 94) rarity = 4;
            else if (rarityRoll >= 85) rarity = 3;
            else if (rarityRoll >= 70) rarity = 2;
            else if (rarityRoll >= 45) rarity = 1;

            fish.rarity = rarity;
            fish.boss = ((f * 20 + i) % 8) == 0;
            fish.relic = f == 15;
            fish.parasite = f == 8 && (i % 4) == 0;
            fish.migratory = f == 11 && (i % 5) == 0;

            std::string base = std::string(kRarePrefix[rarity]) + family.adjectives[adjective]
                             + " " + family.nouns[noun];
            if (fish.boss) base = "Colossal " + base;
            if (fish.relic) base = base + " Relic";
            fish.name = base;
            fish.id = std::string("fish_") + std::to_string(f) + "_" + std::to_string(i);
            fish.dropId = family.drop;
            fish.dropCount = 1 + (rarity >= 3 ? 1 : 0);

            // Every region gets a broad slice; each family favours its home
            // region plus two neighbours so no water is dead.
            fish.biomeMask = (1 << (f % 5)) | (1 << ((f + 2) % 5)) | (1 << ((f + 4) % 5));
            if (fish.migratory) fish.biomeMask = 0x1F;

            fish.timeMask = 0xF;
            if (unit(seed, 2) < 0.55f) fish.timeMask = 1 << (int)(unit(seed, 3) * 4.f);
            fish.weatherMask = 0x3F;
            if (unit(seed, 4) < 0.6f) fish.weatherMask = 1 << (int)(unit(seed, 5) * 6.f);

            const float scale = 1.f + (float)f * 0.05f + (float)rarity * 0.35f;
            fish.minWeight = (0.18f + unit(seed, 6) * 0.9f) * scale;
            fish.maxWeight = fish.minWeight * (2.1f + unit(seed, 7) * 1.4f + rarity * 0.25f);
            if (fish.boss) {
                fish.minWeight *= 18.f;
                fish.maxWeight *= 26.f;
            }

            fish.basePrice = (int)(kRarityPrice[rarity] * (0.8f + unit(seed, 8) * 0.7f)
                                   * (1.f + (float)f * 0.06f));
            if (fish.boss) fish.basePrice *= 9;
            if (fish.relic) fish.basePrice *= 3;

            fish.power = 0.55f + rarity * 0.22f + unit(seed, 9) * 0.35f + (fish.boss ? 1.4f : 0.f);
            fish.stamina = 0.7f + rarity * 0.18f + unit(seed, 10) * 0.4f + (fish.boss ? 1.2f : 0.f);
            fish.speed = 0.6f + rarity * 0.12f + unit(seed, 11) * 0.4f;

            fish_.push_back(std::move(fish));
        }
    }

    rods_ = {
        { "rod_wooden", "Weathered Rod", 1, 1, 0.85f, 0.00f, 0.85f, 0.80f, 0,
          "A plain rod. It catches fish; that is the whole promise." },
        { "rod_oak", "Reinforced Oak", 2, 2, 1.00f, 0.05f, 1.00f, 0.95f, 0,
          "Oak spine, brass guides. Reliable in rain." },
        { "rod_steelspine", "Steelspine", 3, 3, 1.18f, 0.10f, 1.15f, 1.05f, 0,
          "A blade of a rod. Line hums under load." },
        { "rod_willow", "Enchanted Willow", 4, 5, 1.10f, 0.20f, 1.05f, 1.20f, 1,
          "Reels small fish in on its own. The willow is patient." },
        { "rod_deeprod", "Abyssal Deeprod", 5, 7, 1.25f, 0.25f, 1.35f, 1.10f, 0,
          "Hauled up from a trench. Still dripping something." },
        { "rod_cosmic", "Cosmic Angler", 6, 10, 1.35f, 0.35f, 1.30f, 1.35f, 3,
          "Its line is a thread of starlight. Rare fish notice." },
        { "rod_tidewhisper", "Tidewhisper", 7, 14, 1.30f, 0.30f, 1.45f, 1.40f, 1,
          "A named rod that murmurs the depth of the water." },
        { "rod_hollowcrown", "Hollow Crown", 8, 18, 1.45f, 0.40f, 1.40f, 1.25f, 2,
          "Sometimes the line returns with two fish on it." },
        { "rod_stormcaller", "Stormcaller", 9, 22, 1.40f, 0.45f, 1.55f, 1.50f, 4,
          "Calls one family of fish through any weather." },
        { "rod_gravecurrent", "Gravecurrent", 10, 28, 1.55f, 0.50f, 1.60f, 1.35f, 3,
          "The current runs the wrong way. The fish do not seem to mind." },
        { "rod_sunkenchoir", "Sunken Choir", 11, 34, 1.65f, 0.60f, 1.70f, 1.45f, 1,
          "It sings. You have decided not to ask." },
        { "rod_worldspine", "Worldspine", 12, 40, 1.80f, 0.75f, 1.85f, 1.60f, 2,
          "Made from something that used to hold a world together." },
    };

    baits_ = {
        { "bait_worm", "Worm", 1, 0.00f, -1, 25, "Honest bait for honest fish." },
        { "bait_minnow", "Minnow", 2, 0.06f, -1, 20, "A small fish that attracts larger ones." },
        { "bait_shrimp", "Shrimp", 3, 0.10f, 2, 18, "Saltwater families bite faster." },
        { "bait_glowmoth", "Glowmoth", 5, 0.16f, 4, 14, "Shimmers in the dark water." },
        { "bait_ember", "Ember Larva", 7, 0.20f, 5, 12, "Warm to the touch. Ember fish approve." },
        { "bait_frostroe", "Frost Roe", 10, 0.24f, 6, 12, "Cold enough to numb the fingers." },
        { "bait_spirit", "Spirit Bait", 14, 0.32f, 9, 8, "Attracts what should not still be swimming." },
        { "bait_cosmic", "Cosmic Lure", 20, 0.45f, 11, 5, "It was not made for fish. It works anyway." },
    };
}

const FishDatabase& FishDatabase::instance() {
    static FishDatabase database;
    return database;
}

const FishSpecies* FishDatabase::find(const std::string& id) const {
    for (const auto& fish : fish_) {
        if (fish.id == id) return &fish;
    }
    return nullptr;
}

int FishDatabase::familyIndex(const std::string& name) const {
    for (size_t i = 0; i < familyNames_.size(); ++i) {
        if (familyNames_[i] == name) return (int)i;
    }
    return -1;
}

void FishDatabase::candidates(int regionBit, int timeOfDay, int weather,
                              std::vector<const FishSpecies*>& out) const {
    out.clear();
    const int regionMask = 1 << std::max(0, std::min(4, regionBit));
    const int timeMask = 1 << std::max(0, std::min(3, timeOfDay));
    const int weatherMask = 1 << std::max(0, std::min(5, weather));
    for (const auto& fish : fish_) {
        if ((fish.biomeMask & regionMask) == 0) continue;
        if ((fish.timeMask & timeMask) == 0) continue;
        if ((fish.weatherMask & weatherMask) == 0) continue;
        out.push_back(&fish);
    }
    // A region must always be fishable, even in a bad weather window.
    if (out.empty()) {
        for (const auto& fish : fish_) {
            if (fish.biomeMask & regionMask) out.push_back(&fish);
        }
    }
}

} // namespace dionite::fishing
