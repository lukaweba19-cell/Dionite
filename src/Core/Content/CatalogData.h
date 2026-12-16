// ============================================================================
// Dionite — Shared catalogue document.
//
// `catalogues.json` is validated by ContentDb at boot (the manifest declares
// every array below). Registries read their rows from this document instead
// of carrying private compiled tables.
//
// Every loader resolves its file against `contentRoot()`. GameRuntime::boot
// points that root at the boot `contentDir`, so a host that runs outside the
// repository root (the iOS app bundle) reads the same files the manifest
// validator just checked.
// ============================================================================
#pragma once

#include <nlohmann/json.hpp>

#include <fstream>
#include <string>
#include <unordered_map>
#include <utility>

namespace dionite::core {

/// Directory holding the validated content packs. Defaults to the repository
/// layout so tools and tests can read packs without booting a runtime.
inline std::string& contentRootStorage() {
    static std::string root = "assets/data";
    return root;
}

inline const std::string& contentRoot() { return contentRootStorage(); }

inline void setContentRoot(const std::string& dir) {
    contentRootStorage() = dir.empty() ? std::string("assets/data") : dir;
}

/// Caches a table derived from the active content packs, keyed by content
/// root. A plain function-local static would freeze whichever root was active
/// on first use; GameRuntime's member systems are constructed before boot()
/// points the root at the app bundle, where the default relative path does
/// not exist. Keying by root lets a later boot load the real tables.
template <typename T, typename Loader>
const T& contentCached(const char* key, Loader loader) {
    static std::unordered_map<std::string, T> cache;
    const std::string id = contentRoot() + "\n" + key;
    const auto found = cache.find(id);
    if (found != cache.end()) return found->second;
    return cache.emplace(id, loader()).first->second;
}

/// Reads one pack file relative to the active content root and caches it by
/// full path. Keying the cache by path means switching roots never serves a
/// document parsed from the previous directory.
inline const nlohmann::json& packDocument(const char* file) {
    static std::unordered_map<std::string, nlohmann::json> cache;
    const std::string path = contentRoot() + "/" + file;
    const auto found = cache.find(path);
    if (found != cache.end()) return found->second;
    nlohmann::json value = nlohmann::json::object();
    std::ifstream in(path, std::ios::binary);
    if (in) {
        try {
            in >> value;
        } catch (const std::exception&) {
            value = nlohmann::json::object();
        }
    }
    return cache.emplace(path, std::move(value)).first->second;
}

inline const nlohmann::json& catalogues() { return packDocument("catalogues.json"); }

inline const nlohmann::json& catalogueArray(const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = catalogues();
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

/// Loot tables are a separate validated pack, shared by the shooter loot
/// roller and the content database.
inline const nlohmann::json& lootTables() { return packDocument("loot_tables.json"); }

inline const nlohmann::json& lootArray(const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = lootTables();
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

/// `items.json` is the validated pack for armour, trinkets, gems, runes,
/// runewords and enchantments. It is declared in the content manifest, so a
/// malformed pack fails boot before any registry reads it.
inline const nlohmann::json& itemPack() { return packDocument("items.json"); }

inline const nlohmann::json& itemArray(const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = itemPack();
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

/// Reads a small, separately authored content pack by file name. Used for the
/// skill-behaviour and campaign-layout registries so neither rewrites the large
/// catalogue document. The manifest still validates each declared array.
inline const nlohmann::json& contentPack(const char* file) { return packDocument(file); }

inline const nlohmann::json& packArray(const char* file, const char* key) {
    static const nlohmann::json empty = nlohmann::json::array();
    const auto& doc = contentPack(file);
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? *it : empty;
}

} // namespace dionite::core
