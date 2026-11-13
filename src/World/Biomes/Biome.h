// ============================================================================
// Dionite — World: Biome definitions (5 biomes)
// ============================================================================
#pragma once
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include <unordered_map>

#include "Core/Content/CatalogData.h"

namespace dionite::world {

enum class BiomeId {
    VerdantWilds,
    AshenWastes,
    FrozenSpire,
    SunkenCrypts,
    SkyCitadel
};

struct BiomeDef {
    BiomeId id;
    std::string name;
    std::string fogColor;     // hex
    std::string ambientLight; // hex
    std::string musicId;
    float baseDifficulty;
    std::vector<std::string> enemyPool;
    std::vector<std::string> lootBoost; // rarities or loot tables
};

class BiomeRegistry {
public:
    static BiomeRegistry& instance() { static BiomeRegistry r; r.init(); return r; }

    const BiomeDef& get(BiomeId id) const { return defs_.at(id); }

    const std::unordered_map<BiomeId, BiomeDef>& all() const { return defs_; }

private:
    void init() {
        if (!defs_.empty()) return;
        for (const auto& row : core::catalogueArray("campaignBiomes")) {
            const std::string id = row.value("id", std::string());
            BiomeId biome = BiomeId::VerdantWilds;
            if (id == "ashen_wastes") biome = BiomeId::AshenWastes;
            else if (id == "frozen_spire") biome = BiomeId::FrozenSpire;
            else if (id == "sunken_crypts") biome = BiomeId::SunkenCrypts;
            else if (id == "sky_citadel") biome = BiomeId::SkyCitadel;

            BiomeDef def;
            def.id = biome;
            def.name = row.value("name", std::string());
            def.fogColor = row.value("fogColor", std::string());
            def.ambientLight = row.value("ambientLight", std::string());
            def.musicId = row.value("musicId", std::string());
            def.baseDifficulty = row.value("baseDifficulty", 1.f);
            if (const auto it = row.find("enemyPool"); it != row.end() && it->is_array()) {
                def.enemyPool = it->get<std::vector<std::string>>();
            }
            if (const auto it = row.find("lootBoost"); it != row.end() && it->is_array()) {
                def.lootBoost = it->get<std::vector<std::string>>();
            }
            defs_[biome] = std::move(def);
        }
    }
    std::unordered_map<BiomeId, BiomeDef> defs_;
};

} // namespace dionite::world
