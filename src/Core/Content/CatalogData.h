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
#include <unordered_map>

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

/// `items.json` is the validated pack for armour, trinkets, gems, runes,
/// runewords and enchantments. It is declared in the content manifest, so a
/// malformed pack fails boot before any registry reads it.
inline const nlohmann::json& itemPack() {
    static const nlohmann::json doc = [] {
        std::ifstream in("assets/data/items.json", std::ios::binary);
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

inline const nlohmann::json& itemArray(const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = itemPack();
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

/// Reads a small, separately authored content pack by file name. Used for the
/// skill-behaviour and campaign-layout registries so neither rewrites the large
/// catalogue document. The manifest still validates each declared array.
inline const nlohmann::json& contentPack(const char* file) {
    static std::unordered_map<std::string, nlohmann::json> cache;
    const std::string key(file);
    const auto found = cache.find(key);
    if (found != cache.end()) return found->second;
    std::ifstream in(std::string("assets/data/") + file, std::ios::binary);
    nlohmann::json value = nlohmann::json::object();
    if (in) {
        try {
            in >> value;
        } catch (const std::exception&) {
            value = nlohmann::json::object();
        }
    }
    return cache.emplace(key, std::move(value)).first->second;
}

inline const nlohmann::json& packArray(const char* file, const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = contentPack(file);
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

} // namespace dionite::core
