// ============================================================================
// Dionite — WS2 open-world backend.
//
// The campaign still runs inside hand-sized dungeon instances. This layer is
// the streamed outdoors: a deterministic lattice of chunks around the player,
// with biomes, continuous height, water bodies and POIs defined by
// assets/data/world.json. No table in this file is content.
//
// Design note (recorded in docs/IMPLEMENTATION-PLAN.md): WS2 generates the
// logical world (biome, height, water, POIs, visit/discovery state) and streams
// it; the outdoor mesh renderer is deliberately not part of this backend slice.
// ============================================================================
#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace dionite::world {

struct WorldBiome {
    std::string id, name;
    int   tier = 1;
    std::string surfaceHex, waterHex;
    float waterChance = 0.f;
    float poiChance = 0.f;
    std::vector<int> waters;   // indices into waters()
    std::vector<int> pois;     // indices into poiTypes()
    std::vector<int> weather;  // indices into weatherTypes()
};

struct WaterType {
    std::string id, name;
    float weight = 1.f;
    float minArea = 1.f, maxArea = 1.f;
};

struct PoiType {
    std::string id, name;
    float weight = 1.f;
    float radius = 1.f;
};

struct WeatherType {
    std::string id, name;
    std::string particleColorHex = "#cfe8ff";
    float density = 0.f;
    float speed = 0.f;
    float wind = 0.f;
    float fogMul = 1.f;
    float ambientMul = 1.f;
};

struct WorldPoi {
    std::string id, name;
    float x = 0.f, z = 0.f;
    float radius = 0.f;
};

struct WorldChunk {
    int cx = 0, cy = 0;
    int biome = 0;
    float height = 0.f;
    bool hasWater = false;
    int water = -1;
    float waterLevel = 0.f;
    float waterArea = 0.f;
    std::vector<WorldPoi> pois;
};

class OpenWorld {
public:
    static constexpr float kChunkSize = 64.f;
    static constexpr int   kRadius = 2;
    static constexpr int   kBiomeCount = 9;
    static constexpr int   kBiomeBlock = 2; // chunks per biome cell
    static constexpr int   kMeshCells = 8; // 8 m terrain cells per chunk

    /// Validates and adopts a world pack from ContentDb. A missing/short/
    /// inconsistent pack is a named error; never a fallback.
    bool load(const nlohmann::json& doc, std::string& error);

    /// Starts (or restarts) the world for a persisted seed. Clears all streamed,
    /// generated, visited and discovered state.
    void reset(uint64_t seed);

    /// Streams a radius around a world-space point and marks nearby POIs visited.
    /// Idempotent for the same centre; generated history is retained.
    void update(float worldX, float worldZ);

    /// Pure chunk generation (no cache mutation), useful for probes/tests.
    WorldChunk chunkFor(int cx, int cy) const;

    const WorldChunk* chunk(int cx, int cy) const;
    const WorldChunk* chunkAtWorld(float x, float z) const;

    int biomeAtChunk(int cx, int cy) const;
    int biomeAtWorld(float x, float z) const;
    /// Deterministic weather for a biome and game-time segment (90 s).
    int weatherForBiome(int biome, double timeSeconds) const;
    int weatherAtWorld(float x, float z, double timeSeconds) const;
    const std::vector<WeatherType>& weatherTypes() const { return weather_; }
    float heightAt(float x, float z) const;
    float waterLevel() const { return waterLevel_; }

    /// True when the streamed chunk under the point is loaded and is water.
    /// Water is deliberately blocked for traversal in this slice (deep water).
    bool waterAtWorld(float x, float z) const;
    /// True only when a loaded, dry chunk exists under the point. A missing
    /// chunk is never standable, so the player cannot fall through while
    /// streaming catches up.
    bool standableAt(float x, float z) const;
    /// Resolves a horizontal step against the streamed surface. Returns false
    /// for water, missing chunks and non-finite input.
    bool resolveMove(float fromX, float fromZ, float& toX, float& toZ) const;

    int loadedCount() const { return (int)loaded_.size(); }
    int generatedCount() const { return (int)generated_.size(); }
    int visitedCount() const { return (int)visited_.size(); }
    int discoveredBiomeCount() const { return (int)discovered_.size(); }

    uint64_t seed() const { return seed_; }
    const std::vector<WorldBiome>& biomes() const { return biomes_; }
    const std::vector<WaterType>& waters() const { return waters_; }
    const std::vector<PoiType>& poiTypes() const { return pois_; }
    const std::set<std::pair<int, int>>& generatedChunks() const { return generated_; }
    const std::set<int>& discoveredBiomes() const { return discovered_; }
    int streamRevision() const { return streamRevision_; }
    const std::map<std::pair<int, int>, WorldChunk>& loadedChunks() const { return loaded_; }

    bool poiVisited(int cx, int cy, int poiIndex) const;
    bool markPoiVisited(int cx, int cy, int poiIndex);

    /// Stable, sorted JSON so save blobs are byte-identical across runs.
    nlohmann::json toJson() const;
    bool fromJson(const nlohmann::json& doc, std::string& error);

private:
    static int floorDiv(int a, int b);
    static int floorMod(int a, int b);
    static uint64_t mix(uint64_t x);
    uint64_t hash(int a, int b, uint64_t salt) const;
    float unit(int a, int b, uint64_t salt) const;
    int pickWeighted(const std::vector<int>& candidates, const std::vector<float>& weights,
                     float roll) const;
    void markNearbyPois(const std::vector<WorldChunk>& chunks, float x, float z);
    std::string visitKey(int cx, int cy, int poiIndex) const;

    bool loadedPack_ = false;
    uint64_t seed_ = 0;
    std::vector<WorldBiome> biomes_;
    std::vector<WaterType> waters_;
    std::vector<PoiType> pois_;
    std::vector<WeatherType> weather_;

    std::map<std::pair<int, int>, WorldChunk> loaded_;
    std::set<std::pair<int, int>> generated_;
    std::set<std::string> visited_;
    std::set<int> discovered_;
    int centerCx_ = 0, centerCy_ = 0;
    bool hasCenter_ = false;
    int streamRevision_ = 0;
    float terrainBase_ = 1.5f;
    float terrainHeightScale_ = 1.f;
    float waterLevel_ = 1.2f;
};

} // namespace dionite::world
