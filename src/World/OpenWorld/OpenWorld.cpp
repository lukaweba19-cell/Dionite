#include "World/OpenWorld/OpenWorld.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace dionite::world {
namespace {

using json = nlohmann::json;

bool getString(const json& row, const char* key, std::string& out) {
    auto it = row.find(key);
    if (it == row.end() || !it->is_string() || it->get<std::string>().empty()) return false;
    out = it->get<std::string>();
    return true;
}

bool getStringArray(const json& row, const char* key, std::vector<std::string>& out) {
    auto it = row.find(key);
    if (it == row.end() || !it->is_array() || it->empty()) return false;
    out.clear();
    for (const auto& v : *it) {
        if (!v.is_string() || v.get<std::string>().empty()) return false;
        out.push_back(v.get<std::string>());
    }
    return true;
}

bool finiteIn(float v, float lo, float hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}

bool validHex(const std::string& s) {
    if (s.size() != 7 || s[0] != '#') return false;
    for (size_t i = 1; i < s.size(); ++i) {
        const char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

float smooth(float t) { return t * t * (3.f - 2.f * t); }

} // namespace

int OpenWorld::floorDiv(int a, int b) {
    int q = a / b;
    int r = a % b;
    return (r != 0 && ((r < 0) != (b < 0))) ? q - 1 : q;
}

int OpenWorld::floorMod(int a, int b) {
    const int r = a % b;
    return r < 0 ? r + b : r;
}

uint64_t OpenWorld::mix(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

uint64_t OpenWorld::hash(int a, int b, uint64_t salt) const {
    const uint64_t av = (uint64_t)(uint32_t)a;
    const uint64_t bv = (uint64_t)(uint32_t)b;
    return mix(seed_ ^ mix(av | (bv << 32)) ^ (salt * 0xD1B54A32D192ED03ULL));
}

float OpenWorld::unit(int a, int b, uint64_t salt) const {
    return (float)((hash(a, b, salt) >> 11) * (1.0 / 9007199254740992.0));
}

bool OpenWorld::load(const json& doc, std::string& error) {
    error.clear();
    if (doc.is_null()) {
        error = "world.json: pack was not loaded by the manifest";
        return false;
    }
    if (!doc.is_object()) {
        error = "world.json: top level must be an object";
        return false;
    }
    auto biomesIt = doc.find("biomes");
    auto watersIt = doc.find("waters");
    auto poisIt = doc.find("pois");
    if (biomesIt == doc.end() || !biomesIt->is_array()) {
        error = "world.json: 'biomes' must be an array";
        return false;
    }
    if (biomesIt->size() != (size_t)kBiomeCount) {
        error = "world.json: expected " + std::to_string(kBiomeCount) + " biomes, got " +
                std::to_string(biomesIt->size());
        return false;
    }
    if (watersIt == doc.end() || !watersIt->is_array() || watersIt->empty()) {
        error = "world.json: 'waters' must be a non-empty array";
        return false;
    }
    if (poisIt == doc.end() || !poisIt->is_array() || poisIt->empty()) {
        error = "world.json: 'pois' must be a non-empty array";
        return false;
    }
    auto terrainIt = doc.find("terrain");
    if (terrainIt == doc.end() || !terrainIt->is_object()) {
        error = "world.json: 'terrain' must be an object";
        return false;
    }
    const float baseHeight = terrainIt->value("baseHeight", 0.8f);
    const float heightScale = terrainIt->value("heightScale", 1.f);
    const float waterLevel = terrainIt->value("waterLevel", 1.2f);
    if (!finiteIn(baseHeight, -100.f, 100.f) || !finiteIn(heightScale, 0.05f, 20.f) ||
        !finiteIn(waterLevel, -100.f, 100.f)) {
        error = "world.json: terrain baseHeight/heightScale/waterLevel are invalid";
        return false;
    }

    std::vector<WaterType> waters;
    std::unordered_map<std::string, int> waterIds;
    for (const auto& row : *watersIt) {
        if (!row.is_object()) { error = "world.json: water row is not an object"; return false; }
        WaterType w;
        if (!getString(row, "id", w.id) || !getString(row, "name", w.name)) {
            error = "world.json: every water needs id and name";
            return false;
        }
        if (!waterIds.emplace(w.id, (int)waters.size()).second) {
            error = "world.json: duplicate water id '" + w.id + "'";
            return false;
        }
        w.weight = row.value("weight", 1.f);
        w.minArea = row.value("minArea", 1.f);
        w.maxArea = row.value("maxArea", w.minArea);
        if (!finiteIn(w.weight, 0.001f, 1000.f) || !finiteIn(w.minArea, 1.f, 100000.f) ||
            !finiteIn(w.maxArea, w.minArea, 100000.f)) {
            error = "world.json: water '" + w.id + "' has invalid weight or area";
            return false;
        }
        waters.push_back(w);
    }

    std::vector<PoiType> pois;
    std::unordered_map<std::string, int> poiIds;
    for (const auto& row : *poisIt) {
        if (!row.is_object()) { error = "world.json: POI row is not an object"; return false; }
        PoiType p;
        if (!getString(row, "id", p.id) || !getString(row, "name", p.name)) {
            error = "world.json: every POI needs id and name";
            return false;
        }
        if (!poiIds.emplace(p.id, (int)pois.size()).second) {
            error = "world.json: duplicate POI id '" + p.id + "'";
            return false;
        }
        p.weight = row.value("weight", 1.f);
        p.radius = row.value("radius", 4.f);
        if (!finiteIn(p.weight, 0.001f, 1000.f) || !finiteIn(p.radius, 0.5f, 1000.f)) {
            error = "world.json: POI '" + p.id + "' has invalid weight or radius";
            return false;
        }
        pois.push_back(p);
    }

    std::vector<WeatherType> weather;
    std::unordered_map<std::string, int> weatherIds;
    auto weatherIt = doc.find("weather");
    if (weatherIt == doc.end() || !weatherIt->is_array() || weatherIt->empty()) {
        error = "world.json: 'weather' must be a non-empty array";
        return false;
    }
    for (const auto& row : *weatherIt) {
        if (!row.is_object()) { error = "world.json: weather row is not an object"; return false; }
        WeatherType w;
        if (!getString(row, "id", w.id) || !getString(row, "name", w.name) ||
            !getString(row, "particleColor", w.particleColorHex) ||
            !validHex(w.particleColorHex)) {
            error = "world.json: every weather needs id, name and #rrggbb particleColor";
            return false;
        }
        if (!weatherIds.emplace(w.id, (int)weather.size()).second) {
            error = "world.json: duplicate weather id '" + w.id + "'";
            return false;
        }
        w.density = row.value("density", 0.f);
        w.speed = row.value("speed", 0.f);
        w.wind = row.value("wind", 0.f);
        w.fogMul = row.value("fogMul", 1.f);
        w.ambientMul = row.value("ambientMul", 1.f);
        if (!finiteIn(w.density, 0.f, 1.f) || !finiteIn(w.speed, 0.f, 200.f) ||
            !finiteIn(w.wind, -100.f, 100.f) || !finiteIn(w.fogMul, 0.1f, 10.f) ||
            !finiteIn(w.ambientMul, 0.1f, 2.f)) {
            error = "world.json: weather '" + w.id + "' has invalid density/speed/wind/fog";
            return false;
        }
        weather.push_back(std::move(w));
    }

    std::vector<WorldBiome> biomes;
    std::unordered_map<std::string, bool> biomeIds;
    std::vector<bool> usedWaters(waters.size(), false);
    std::vector<bool> usedPois(pois.size(), false);
    std::vector<bool> usedWeather(weather.size(), false);
    for (const auto& row : *biomesIt) {
        if (!row.is_object()) { error = "world.json: biome row is not an object"; return false; }
        WorldBiome b;
        if (!getString(row, "id", b.id) || !getString(row, "name", b.name)) {
            error = "world.json: every biome needs id and name";
            return false;
        }
        if (!getString(row, "surface", b.surfaceHex) ||
            !getString(row, "waterColor", b.waterHex) ||
            !validHex(b.surfaceHex) || !validHex(b.waterHex)) {
            error = "world.json: biome '" + b.id + "' needs #rrggbb surface and waterColor";
            return false;
        }
        if (!biomeIds.emplace(b.id, true).second) {
            error = "world.json: duplicate biome id '" + b.id + "'";
            return false;
        }
        b.tier = row.value("tier", 1);
        b.waterChance = row.value("waterChance", 0.f);
        b.poiChance = row.value("poiChance", 0.f);
        if (b.tier < 1 || !finiteIn(b.waterChance, 0.f, 1.f) ||
            !finiteIn(b.poiChance, 0.f, 1.f)) {
            error = "world.json: biome '" + b.id + "' has invalid tier or chances";
            return false;
        }
        std::vector<std::string> waterRefs, poiRefs, weatherRefs;
        if (!getStringArray(row, "waters", waterRefs)) {
            error = "world.json: biome '" + b.id + "' needs a non-empty waters array";
            return false;
        }
        if (!getStringArray(row, "pois", poiRefs)) {
            error = "world.json: biome '" + b.id + "' needs a non-empty pois array";
            return false;
        }
        if (!getStringArray(row, "weather", weatherRefs)) {
            error = "world.json: biome '" + b.id + "' needs a non-empty weather array";
            return false;
        }
        for (const auto& ref : waterRefs) {
            auto it = waterIds.find(ref);
            if (it == waterIds.end()) {
                error = "world.json: biome '" + b.id + "' references unknown water '" + ref + "'";
                return false;
            }
            b.waters.push_back(it->second);
            usedWaters[(size_t)it->second] = true;
        }
        for (const auto& ref : poiRefs) {
            auto it = poiIds.find(ref);
            if (it == poiIds.end()) {
                error = "world.json: biome '" + b.id + "' references unknown POI '" + ref + "'";
                return false;
            }
            b.pois.push_back(it->second);
            usedPois[(size_t)it->second] = true;
        }
        for (const auto& ref : weatherRefs) {
            auto it = weatherIds.find(ref);
            if (it == weatherIds.end()) {
                error = "world.json: biome '" + b.id + "' references unknown weather '" + ref + "'";
                return false;
            }
            b.weather.push_back(it->second);
            usedWeather[(size_t)it->second] = true;
        }
        biomes.push_back(std::move(b));
    }
    for (size_t i = 0; i < waters.size(); ++i) {
        if (!usedWaters[i]) {
            error = "world.json: water '" + waters[i].id + "' is not used by any biome";
            return false;
        }
    }
    for (size_t i = 0; i < pois.size(); ++i) {
        if (!usedPois[i]) {
            error = "world.json: POI '" + pois[i].id + "' is not used by any biome";
            return false;
        }
    }
    for (size_t i = 0; i < weather.size(); ++i) {
        if (!usedWeather[i]) {
            error = "world.json: weather '" + weather[i].id + "' is not used by any biome";
            return false;
        }
    }

    biomes_ = std::move(biomes);
    waters_ = std::move(waters);
    pois_ = std::move(pois);
    weather_ = std::move(weather);
    terrainBase_ = baseHeight;
    terrainHeightScale_ = heightScale;
    waterLevel_ = waterLevel;
    loadedPack_ = true;
    loaded_.clear();
    generated_.clear();
    visited_.clear();
    discovered_.clear();
    hasCenter_ = false;
    return true;
}

void OpenWorld::reset(uint64_t seed) {
    seed_ = seed;
    loaded_.clear();
    generated_.clear();
    visited_.clear();
    discovered_.clear();
    hasCenter_ = false;
    centerCx_ = centerCy_ = 0;
    streamRevision_ = 0;
}

int OpenWorld::biomeAtChunk(int cx, int cy) const {
    if (biomes_.empty()) return 0;
    const int bx = floorDiv(cx, kBiomeBlock);
    const int by = floorDiv(cy, kBiomeBlock);
    const int offset = (int)(seed_ % (uint64_t)kBiomeCount);
    return floorMod(bx + 3 * by + offset, kBiomeCount);
}

int OpenWorld::biomeAtWorld(float x, float z) const {
    const int cx = (int)std::floor(x / kChunkSize);
    const int cy = (int)std::floor(z / kChunkSize);
    return biomeAtChunk(cx, cy);
}

int OpenWorld::weatherForBiome(int biome, double timeSeconds) const {
    if (weather_.empty() || biomes_.empty()) return 0;
    const int b = std::max(0, std::min((int)biomes_.size() - 1, biome));
    const auto& refs = biomes_[(size_t)b].weather;
    if (refs.empty()) return 0;
    const int64_t segment = (int64_t)std::floor(std::max(0.0, timeSeconds) / 90.0);
    std::vector<float> weights;
    weights.reserve(weather_.size());
    for (const auto& w : weather_) weights.push_back(w.density > 0.f ? 2.f + w.density : 1.6f);
    const float roll = unit(b, (int)(segment & 0x7fffffff), 53);
    const int picked = pickWeighted(refs, weights, roll);
    return picked < 0 ? refs.front() : picked;
}

int OpenWorld::weatherAtWorld(float x, float z, double timeSeconds) const {
    return weatherForBiome(biomeAtWorld(x, z), timeSeconds);
}

float OpenWorld::heightAt(float x, float z) const {
    // Two continuous bilinear octaves anchored on a fixed world grid. Chunk
    // borders sample the same lattice, so neighbouring chunks share a seam.
    const float cells[2] = { 16.f, 5.f };
    const float amps[2]  = { 7.0f, 1.8f };
    float h = terrainBase_;
    for (int o = 0; o < 2; ++o) {
        const float c = cells[o];
        const float gx = x / c;
        const float gz = z / c;
        const int x0 = (int)std::floor(gx);
        const int z0 = (int)std::floor(gz);
        const float fx = smooth(gx - (float)x0);
        const float fz = smooth(gz - (float)z0);
        const float a = unit(x0, z0, 101 + (uint64_t)o);
        const float b = unit(x0 + 1, z0, 101 + (uint64_t)o);
        const float cA = unit(x0, z0 + 1, 101 + (uint64_t)o);
        const float d = unit(x0 + 1, z0 + 1, 101 + (uint64_t)o);
        const float top = a + (b - a) * fx;
        const float bottom = cA + (d - cA) * fx;
        h += (top + (bottom - top) * fz) * amps[o] * terrainHeightScale_;
    }
    return h;
}

int OpenWorld::pickWeighted(const std::vector<int>& candidates,
                            const std::vector<float>& weights, float roll) const {
    float total = 0.f;
    for (int idx : candidates) total += weights[(size_t)idx];
    if (total <= 0.f) return candidates.empty() ? -1 : candidates.front();
    float t = roll * total;
    for (int idx : candidates) {
        t -= weights[(size_t)idx];
        if (t <= 0.f) return idx;
    }
    return candidates.back();
}

WorldChunk OpenWorld::chunkFor(int cx, int cy) const {
    WorldChunk out;
    out.cx = cx;
    out.cy = cy;
    out.biome = biomeAtChunk(cx, cy);
    out.height = heightAt(((float)cx + 0.5f) * kChunkSize,
                          ((float)cy + 0.5f) * kChunkSize);
    if (biomes_.empty()) return out;
    const WorldBiome& b = biomes_[(size_t)out.biome];

    if (b.waterChance > 0.f && !b.waters.empty() &&
        unit(cx, cy, 11) < b.waterChance) {
        std::vector<float> weights;
        weights.reserve(waters_.size());
        for (const auto& w : waters_) weights.push_back(w.weight);
        const int water = pickWeighted(b.waters, weights, unit(cx, cy, 13));
        if (water >= 0) {
            const WaterType& w = waters_[(size_t)water];
            out.hasWater = true;
            out.water = water;
            out.waterArea = w.minArea + (w.maxArea - w.minArea) * unit(cx, cy, 17);
            out.waterLevel = waterLevel_;
        }
    }

    if (b.poiChance > 0.f && !b.pois.empty() &&
        unit(cx, cy, 23) < b.poiChance) {
        std::vector<float> weights;
        weights.reserve(pois_.size());
        for (const auto& p : pois_) weights.push_back(p.weight);
        const int poi = pickWeighted(b.pois, weights, unit(cx, cy, 29));
        if (poi >= 0) {
            const PoiType& type = pois_[(size_t)poi];
            WorldPoi p;
            p.id = type.id;
            p.name = type.name;
            p.radius = type.radius;
            p.x = ((float)cx + 0.12f + 0.76f * unit(cx, cy, 31)) * kChunkSize;
            p.z = ((float)cy + 0.12f + 0.76f * unit(cx, cy, 37)) * kChunkSize;
            out.pois.push_back(std::move(p));
        }
    }
    return out;
}

const WorldChunk* OpenWorld::chunk(int cx, int cy) const {
    auto it = loaded_.find({ cx, cy });
    return it == loaded_.end() ? nullptr : &it->second;
}

const WorldChunk* OpenWorld::chunkAtWorld(float x, float z) const {
    return chunk((int)std::floor(x / kChunkSize), (int)std::floor(z / kChunkSize));
}

std::string OpenWorld::visitKey(int cx, int cy, int poiIndex) const {
    return std::to_string(cx) + ":" + std::to_string(cy) + ":" + std::to_string(poiIndex);
}

bool OpenWorld::poiVisited(int cx, int cy, int poiIndex) const {
    return visited_.count(visitKey(cx, cy, poiIndex)) != 0;
}

bool OpenWorld::markPoiVisited(int cx, int cy, int poiIndex) {
    if (poiIndex < 0) return false;
    return visited_.insert(visitKey(cx, cy, poiIndex)).second;
}

void OpenWorld::markNearbyPois(const std::vector<WorldChunk>& chunks, float x, float z) {
    for (const auto& ch : chunks) {
        for (size_t i = 0; i < ch.pois.size(); ++i) {
            const WorldPoi& p = ch.pois[i];
            const float dx = p.x - x;
            const float dz = p.z - z;
            const float reach = p.radius + 3.f;
            if (dx * dx + dz * dz <= reach * reach) {
                markPoiVisited(ch.cx, ch.cy, (int)i);
            }
        }
    }
}

void OpenWorld::update(float worldX, float worldZ) {
    if (!loadedPack_) return;
    const int ccx = (int)std::floor(worldX / kChunkSize);
    const int ccy = (int)std::floor(worldZ / kChunkSize);
    if (hasCenter_ && ccx == centerCx_ && ccy == centerCy_) {
        // Movement inside one chunk can still reach a POI; re-check the cache.
        std::vector<WorldChunk> cached;
        cached.reserve(loaded_.size());
        for (const auto& entry : loaded_) cached.push_back(entry.second);
        markNearbyPois(cached, worldX, worldZ);
        return;
    }
    centerCx_ = ccx;
    centerCy_ = ccy;
    hasCenter_ = true;
    ++streamRevision_;

    std::map<std::pair<int, int>, WorldChunk> next;
    std::vector<WorldChunk> all;
    all.reserve((size_t)(2 * kRadius + 1) * (size_t)(2 * kRadius + 1));
    for (int dy = -kRadius; dy <= kRadius; ++dy) {
        for (int dx = -kRadius; dx <= kRadius; ++dx) {
            const int cx = ccx + dx;
            const int cy = ccy + dy;
            WorldChunk ch = chunkFor(cx, cy);
            generated_.insert({ cx, cy });
            discovered_.insert(ch.biome);
            all.push_back(ch);
            next.emplace(std::make_pair(cx, cy), std::move(ch));
        }
    }
    loaded_ = std::move(next);
    markNearbyPois(all, worldX, worldZ);
}

bool OpenWorld::waterAtWorld(float x, float z) const {
    if (!std::isfinite(x) || !std::isfinite(z)) return true;
    const int cx = (int)std::floor(x / kChunkSize);
    const int cy = (int)std::floor(z / kChunkSize);
    const WorldChunk* ch = chunk(cx, cy);
    return ch ? ch->hasWater : false;
}

bool OpenWorld::standableAt(float x, float z) const {
    if (!std::isfinite(x) || !std::isfinite(z)) return false;
    const WorldChunk* ch = chunk((int)std::floor(x / kChunkSize),
                                 (int)std::floor(z / kChunkSize));
    return ch && !ch->hasWater;
}

bool OpenWorld::resolveMove(float fromX, float fromZ, float& toX, float& toZ) const {
    if (!std::isfinite(fromX) || !std::isfinite(fromZ) ||
        !std::isfinite(toX) || !std::isfinite(toZ)) return false;
    if (!standableAt(toX, toZ)) return false;
    // Refuse a step that crosses a water edge even if the destination is dry:
    // water is deep and blocking in this slice, not swimmable.
    if (waterAtWorld(fromX, fromZ) || waterAtWorld(toX, toZ)) return false;
    return true;
}

nlohmann::json OpenWorld::toJson() const {
    nlohmann::json j;
    j["seed"] = seed_;
    nlohmann::json generated = nlohmann::json::array();
    for (const auto& c : generated_) generated.push_back({ c.first, c.second });
    j["generated"] = std::move(generated);
    nlohmann::json visited = nlohmann::json::array();
    for (const auto& key : visited_) visited.push_back(key);
    j["visited"] = std::move(visited);
    nlohmann::json discovered = nlohmann::json::array();
    for (int b : discovered_) discovered.push_back(b);
    j["discovered"] = std::move(discovered);
    return j;
}

bool OpenWorld::fromJson(const nlohmann::json& doc, std::string& error) {
    error.clear();
    if (!doc.is_object()) {
        error = "save world state must be an object";
        return false;
    }
    if (!loadedPack_) {
        error = "save world state cannot load before the world pack";
        return false;
    }
    const uint64_t savedSeed = doc.value("seed", seed_);
    if (savedSeed != seed_) {
        // The caller resets with the save's seed before restoring; a mismatch
        // means the state belongs to another world and must not be adopted.
        error = "save world seed does not match the runtime seed";
        return false;
    }

    std::set<std::pair<int, int>> generated;
    auto genIt = doc.find("generated");
    if (genIt != doc.end()) {
        if (!genIt->is_array()) { error = "save world generated must be an array"; return false; }
        for (const auto& row : *genIt) {
            if (!row.is_array() || row.size() != 2 || !row[0].is_number_integer() ||
                !row[1].is_number_integer()) {
                error = "save world generated row must be [cx, cy]";
                return false;
            }
            generated.insert({ row[0].get<int>(), row[1].get<int>() });
        }
    }

    std::set<std::string> visited;
    auto visitIt = doc.find("visited");
    if (visitIt != doc.end()) {
        if (!visitIt->is_array()) { error = "save world visited must be an array"; return false; }
        for (const auto& row : *visitIt) {
            if (!row.is_string()) { error = "save world visited row must be a string"; return false; }
            visited.insert(row.get<std::string>());
        }
    }

    std::set<int> discovered;
    auto discIt = doc.find("discovered");
    if (discIt != doc.end()) {
        if (!discIt->is_array()) { error = "save world discovered must be an array"; return false; }
        for (const auto& row : *discIt) {
            if (!row.is_number_integer()) {
                error = "save world discovered row must be an integer";
                return false;
            }
            const int b = row.get<int>();
            if (b < 0 || b >= (int)biomes_.size()) {
                error = "save world discovered biome is out of range";
                return false;
            }
            discovered.insert(b);
        }
    }

    generated_ = std::move(generated);
    visited_ = std::move(visited);
    discovered_ = std::move(discovered);
    loaded_.clear();
    hasCenter_ = false;
    streamRevision_ = 0;
    return true;
}

} // namespace dionite::world
