// ============================================================================
// Dionite — Infinite planets: deterministic generation from a 64-bit seed.
//
// A planet's name, biome, difficulty, resource richness, hazard, dominant
// resource and layout parameters are all derived from its seed, so the same
// seed always produces the same world and every new seed produces a new one.
// Names are assembled from syllables; nothing here is a fixed planet list.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>

namespace dionite::space {

struct Planet {
    uint64_t seed = 0;
    std::string name;
    std::string traits;              // generated feature line
    int biome = 0;                   // 0..4, maps to the world's region art
    int difficulty = 1;              // 1..10
    int size = 0;                    // layout scale hint
    int weather = 0;                 // 0..5
    int layout = 0;                  // generation variant
    float richness = 1.f;            // resource yield multiplier
    float hazard = 0.f;              // damage per second while on the surface
    std::string dominantResourceId;  // gathering node id favoured here
    std::string dominantResourceName;
};

/// Validate the JSON planet-naming pack before the world starts. Planet names
/// and traits are content, not compiled tables.
bool validatePlanetContent(std::string& error);

/// Deterministic: generate(seed) == generate(seed).
Planet generate(uint64_t seed);

/// The discovery index used by the shipyard: planet N of this campaign.
Planet planetForIndex(uint64_t campaignSeed, int index);

/// Stable count of charted destinations (planets are endless; this is the
/// initial chart the shipyard shows).
int chartedPlanetCount();

} // namespace dionite::space
