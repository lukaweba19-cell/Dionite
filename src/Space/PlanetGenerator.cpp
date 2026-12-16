#include "Space/PlanetGenerator.h"

#include "Core/Content/CatalogData.h"
#include "Lifestyle/Gathering/GatherDatabase.h"

#include <set>
#include <vector>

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

struct PlanetNaming {
    std::vector<std::string> prefix, mid, suffix, trait;
};

const PlanetNaming& naming() {
    return core::contentCached<PlanetNaming>("space.planetNaming", []() {
        PlanetNaming out;
        const auto& rows = core::catalogueArray("planetNaming");
        if (rows.empty()) return out;
        const auto& row = rows[0];
        auto read = [&row](const char* key, std::vector<std::string>& into) {
            const auto it = row.find(key);
            if (it == row.end() || !it->is_array()) return;
            for (const auto& value : *it) {
                if (value.is_string()) into.push_back(value.get<std::string>());
            }
        };
        read("prefix", out.prefix);
        read("mid", out.mid);
        read("suffix", out.suffix);
        read("trait", out.trait);
        return out;
    });
}

const std::string& pick(const std::vector<std::string>& values, uint32_t index) {
    static const std::string empty;
    if (values.empty()) return empty;
    return values[index % values.size()];
}

std::string makeName(Rng& rng) {
    const PlanetNaming& n = naming();
    std::string name = pick(n.prefix, rng.next());
    name += pick(n.mid, rng.next());
    name += pick(n.suffix, rng.next());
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

    const auto& archetypes = core::catalogueArray("planetArchetypes");
    if (!archetypes.empty()) {
        const auto& arch = archetypes[(size_t)(rng.next() % archetypes.size())];
        planet.biome = std::max(0, std::min(4, arch.value("biome", 0)));
        planet.size = arch.value("size", 0);
        planet.weather = std::max(0, std::min(5, arch.value("weather", 0)));
        planet.layout = arch.value("layout", 0);
        planet.difficulty = std::max(1, std::min(10, arch.value("difficulty", 1)));
        planet.richness = arch.value("richness", 1.f);
        planet.hazard = arch.value("hazard", 0.f);
        planet.traits = arch.value("trait", pick(naming().trait, rng.next()));
    } else {
        rng.next();
        planet.biome = rng.range(0, 4);
        planet.size = rng.range(0, 3);
        planet.weather = rng.range(0, 5);
        planet.layout = rng.range(0, 7);
        planet.difficulty = rng.range(1, 10);
        planet.richness = 1.f + 0.10f * (float)rng.range(0, 15);
        planet.hazard = (rng.next() % 3u == 0) ? 0.5f * (float)rng.range(1, 6) : 0.f;
        planet.traits = pick(naming().trait, rng.next());
    }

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

bool validatePlanetContent(std::string& error) {
    const auto& rows = core::catalogueArray("planetNaming");
    if (rows.size() != 1) {
        error = "planetNaming must contain exactly one naming row";
        return false;
    }
    const auto& n = naming();
    if (n.prefix.empty() || n.mid.empty() || n.suffix.empty() || n.trait.empty()) {
        error = "planetNaming row must declare non-empty prefix, mid, suffix and trait arrays";
        return false;
    }
    const auto& archetypes = core::catalogueArray("planetArchetypes");
    if (archetypes.empty()) {
        error = "planetArchetypes must contain a non-empty array";
        return false;
    }
    std::set<std::string> ids;
    for (const auto& row : archetypes) {
        const std::string id = row.value("id", std::string());
        if (id.empty() || row.value("name", std::string()).empty()) {
            error = "planetArchetypes: a row has no id/name";
            return false;
        }
        if (!ids.insert(id).second) { error = "planetArchetypes: duplicate id '" + id + "'"; return false; }
        if (row.value("difficulty", 0) < 1 || row.value("difficulty", 0) > 10 ||
            row.value("richness", 0.f) <= 0.f || row.value("hazard", 0.f) < 0.f) {
            error = "planetArchetypes: '" + id + "' has invalid difficulty/richness/hazard";
            return false;
        }
    }
    return true;
}

} // namespace dionite::space
