#include "Space/PlanetGenerator.h"

#include "Lifestyle/Gathering/GatherDatabase.h"

namespace dionite::space {
namespace {

uint64_t mix(uint64_t x) {
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33;
    return x;
}

struct Rng {
    uint64_t state;
    uint32_t next() {
        state = mix(state + 0x9E3779B97F4A7C15ULL);
        return (uint32_t)(state >> 32);
    }
    int range(int lo, int hi) { return lo + (int)(next() % (uint32_t)(hi - lo + 1)); }
    float unit() { return (float)(next() % 10000u) / 10000.f; }
};

const char* kPrefix[] = { "Ash", "Vor", "Nym", "Kel", "Dra", "Sol", "Ith", "Ruv",
                          "Mor", "Zeph", "Tal", "Ora", "Xen", "Vey", "Cal", "Ur" };
const char* kMid[] = { "", "a", "e", "i", "o", "ae", "ia", "u" };
const char* kSuffix[] = { "ris", "th", "gard", "une", "ax", "or", "iel", "os",
                          "ara", "um", "eth", "is", "on", "yx", "ara", "or" };
const char* kTrait[] = {
    "winds carry iron dust", "the ground hums at night", "glass storms scour the plains",
    "crystal spires break the horizon", "the seas glow from below", "ruins predate the stars",
    "gravity sits heavy on the bones", "the air is thin and sweet",
    "fungal forests breathe light", "the crust is cracked and bleeding heat",
    "magnetic storms blind scanners", "everything here is twice as old",
    "the moons never set", "the soil remembers footsteps",
    "nothing casts a shadow at noon", "the oceans are fresh water",
};

std::string makeName(Rng& rng) {
    std::string name = kPrefix[rng.next() % (sizeof(kPrefix) / sizeof(kPrefix[0]))];
    name += kMid[rng.next() % (sizeof(kMid) / sizeof(kMid[0]))];
    name += kSuffix[rng.next() % (sizeof(kSuffix) / sizeof(kSuffix[0]))];
    // A numeric designator keeps duplicates readable and is seed-stable.
    const int designator = (int)(rng.next() % 900u) + 100;
    name += " ";
    name += std::to_string(designator);
    return name;
}

} // namespace

Planet generate(uint64_t seed) {
    Rng rng{ mix(seed ^ 0xD10A17E5EEDULL) };
    Planet planet;
    planet.seed = seed;
    planet.name = makeName(rng);

    rng.next();
    planet.biome = rng.range(0, 4);
    planet.size = rng.range(0, 3);
    planet.weather = rng.range(0, 5);
    planet.layout = rng.range(0, 7);
    planet.difficulty = rng.range(1, 10);
    planet.richness = 1.f + 0.10f * (float)rng.range(0, 15);
    planet.hazard = (rng.next() % 3u == 0) ? 0.5f * (float)rng.range(1, 6) : 0.f;
    planet.traits = kTrait[rng.next() % (sizeof(kTrait) / sizeof(kTrait[0]))];

    const auto& nodes = gathering::nodes();
    if (!nodes.empty()) {
        // Rarer worlds favour rarer nodes.
        const int poolSize = (int)nodes.size();
        const int base = (planet.difficulty - 1) * poolSize / 10;
        const int spread = poolSize / 5;
        int pick = base + (int)(rng.next() % (uint32_t)std::max(1, spread));
        pick = std::max(0, std::min(poolSize - 1, pick));
        planet.dominantResourceId = nodes[(size_t)pick].id;
        planet.dominantResourceName = nodes[(size_t)pick].name;
    }
    return planet;
}

Planet planetForIndex(uint64_t campaignSeed, int index) {
    const uint64_t seed = mix(campaignSeed ^ (0x9E3779B97F4A7C15ULL * (uint64_t)(index + 1)));
    return generate(seed ? seed : 1ULL);
}

int chartedPlanetCount() { return 8; }

} // namespace dionite::space
