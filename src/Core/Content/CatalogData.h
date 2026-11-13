// ============================================================================
// Dionite — Shared catalogue document.
//
// `assets/data/catalogues.json` is validated by ContentDb at boot (the
// manifest declares every array below). Registries read their rows from this
// one document instead of carrying private compiled tables.
// ============================================================================
#pragma once

#include <nlohmann/json.hpp>

#include <fstream>
#include <string>

namespace dionite::core {

inline const nlohmann::json& catalogues() {
    static const nlohmann::json doc = [] {
        std::ifstream in("assets/data/catalogues.json", std::ios::binary);
        nlohmann::json value = nlohmann::json::object();
        if (in) {
            try {
                in >> value;
            } catch (const std::exception&) {
                value = nlohmann::json::object();
            }
        }
        return value;
    }();
    return doc;
}

inline const nlohmann::json& catalogueArray(const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = catalogues();
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

/// Loot tables are a separate validated pack, shared by the shooter loot
/// roller and the content database.
inline const nlohmann::json& lootTables() {
    static const nlohmann::json doc = [] {
        std::ifstream in("assets/data/loot_tables.json", std::ios::binary);
        nlohmann::json value = nlohmann::json::object();
        if (in) {
            try {
                in >> value;
            } catch (const std::exception&) {
                value = nlohmann::json::object();
            }
        }
        return value;
    }();
    return doc;
}

inline const nlohmann::json& lootArray(const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = lootTables();
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

} // namespace dionite::core
