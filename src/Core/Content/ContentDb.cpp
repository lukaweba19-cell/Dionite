#include "Core/Content/ContentDb.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <unordered_map>

namespace dionite::core {
namespace {

using json = nlohmann::json;

struct CachedJson {
    std::filesystem::file_time_type mtime{};
    std::uintmax_t size = 0;
    std::shared_ptr<const json> doc;
};

bool readJson(const std::string& path, std::shared_ptr<const json>& out, std::string& error) {
    std::error_code ec;
    const auto mtime = std::filesystem::last_write_time(path, ec);
    const auto size = std::filesystem::file_size(path, ec);
    static std::unordered_map<std::string, CachedJson> cache;
    if (!ec) {
        const auto it = cache.find(path);
        if (it != cache.end() && it->second.mtime == mtime && it->second.size == size) {
            out = it->second.doc;
            return true;
        }
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = path + ": cannot open";
        return false;
    }
    auto parsed = std::make_shared<json>();
    try {
        in >> *parsed;
    } catch (const std::exception& e) {
        error = path + ": " + e.what();
        return false;
    }
    if (!parsed->is_object()) {
        error = path + ": top level must be an object";
        return false;
    }
    out = parsed;
    if (!ec) cache[path] = CachedJson{ mtime, size, parsed };
    return true;
}

bool requireArray(const json& doc, const std::string& key, const std::string& path,
                  const json*& out, std::string& error) {
    auto it = doc.find(key);
    if (it == doc.end() || !it->is_array() || it->empty()) {
        error = path + ": '" + key + "' must be a non-empty array";
        return false;
    }
    out = &*it;
    return true;
}

bool validateIds(const json& rows, const std::string& where,
                 std::set<std::string>& ids, std::string& error) {
    for (const auto& row : rows) {
        if (!row.is_object()) {
            error = where + ": row is not an object";
            return false;
        }
        const auto id = row.find("id");
        if (id == row.end() || !id->is_string() || id->get<std::string>().empty()) {
            error = where + ": row has no string id";
            return false;
        }
        const std::string value = id->get<std::string>();
        if (!ids.insert(value).second) {
            error = where + ": duplicate id '" + value + "'";
            return false;
        }
        const auto name = row.find("name");
        if (name != row.end() && (!name->is_string() || name->get<std::string>().empty())) {
            error = where + ": '" + value + "' has an empty name";
            return false;
        }
    }
    return true;
}

} // namespace

bool ContentDb::loadFromDirectory(const std::string& dir, std::string& error) {
    error.clear();
    const std::string root = dir.empty() ? std::string(".") : dir;
    const std::string manifestPath = root + "/manifest.json";

    std::shared_ptr<const json> manifestPtr;
    if (!readJson(manifestPath, manifestPtr, error)) return false;
    const json& manifest = *manifestPtr;
    if (manifest.value("$schema", std::string()) != "dionite-content-manifest-v1") {
        error = manifestPath + ": unexpected $schema";
        return false;
    }
    if (!manifest.value("version", 0)) {
        error = manifestPath + ": version must be a positive integer";
        return false;
    }
    const auto packsIt = manifest.find("packs");
    if (packsIt == manifest.end() || !packsIt->is_array() || packsIt->empty()) {
        error = manifestPath + ": 'packs' must be a non-empty array";
        return false;
    }

    json classes = json::array();
    json biomes = json::array();
    json world;
    json weapons = json::array();
    json lootRules = json::array();
    json charms = json::array();
    json perks = json::array();
    json opening;
    std::shared_ptr<const json> catalogues;

    for (const auto& pack : *packsIt) {
        if (!pack.is_object()) {
            error = manifestPath + ": pack entry is not an object";
            return false;
        }
        const std::string file = pack.value("file", std::string());
        if (file.empty()) {
            error = manifestPath + ": pack has no file";
            return false;
        }
        const std::string path = root + "/" + file;
        std::shared_ptr<const json> docPtr;
        if (!readJson(path, docPtr, error)) return false;
        const json& doc = *docPtr;
        if (pack.value("id", std::string()) == "opening") opening = doc;

        if (pack.contains("root")) {
            const std::string key = pack.value("root", std::string());
            const json* rows = nullptr;
            if (!requireArray(doc, key, path, rows, error)) return false;
            std::set<std::string> ids;
            if (!validateIds(*rows, path + ":" + key, ids, error)) return false;
            if (pack.value("id", std::string()) == "classes") classes = *rows;
            if (pack.value("id", std::string()) == "biomes") biomes = *rows;
            if (pack.value("id", std::string()) == "world") world = doc;
            if (pack.value("id", std::string()) == "catalogues") catalogues = docPtr;
        }
        if (pack.contains("arrays")) {
            const auto& arrays = pack["arrays"];
            if (!arrays.is_array() || arrays.empty()) {
                error = manifestPath + ": pack arrays must be a non-empty array";
                return false;
            }
            for (const auto& item : arrays) {
                if (!item.is_string()) {
                    error = manifestPath + ": pack array name is not a string";
                    return false;
                }
                const std::string key = item.get<std::string>();
                const json* rows = nullptr;
                if (!requireArray(doc, key, path, rows, error)) return false;
                std::set<std::string> ids;
                if (!validateIds(*rows, path + ":" + key, ids, error)) return false;
                if (key == "weapons") weapons = *rows;
                if (key == "lootRules") lootRules = *rows;
                if (key == "charms") charms = *rows;
                if (key == "perks") perks = *rows;
            }
            if (pack.value("id", std::string()) == "world") world = doc;
            if (pack.value("id", std::string()) == "catalogues") catalogues = docPtr;
        }
    }

    if (classes.empty()) {
        error = manifestPath + ": no classes pack was loaded";
        return false;
    }
    if (biomes.empty()) {
        error = manifestPath + ": no biomes pack was loaded";
        return false;
    }
    if (weapons.empty()) {
        error = manifestPath + ": no weapons were loaded";
        return false;
    }
    if (opening.is_null() || !opening.is_object()) {
        error = manifestPath + ": no opening pack was loaded";
        return false;
    }

    classes_ = std::move(classes);
    opening_ = std::move(opening);
    biomes_ = std::move(biomes);
    world_ = std::move(world);
    weapons_ = std::move(weapons);
    lootRules_ = std::move(lootRules);
    charms_ = std::move(charms);
    perks_ = std::move(perks);
    catalogues_ = std::move(catalogues);
    loaded_ = true;
    return true;
}

const json& ContentDb::catalogues() const {
    static const json empty = json::object();
    return catalogues_ ? *catalogues_ : empty;
}

int ContentDb::classCount() const { return (int)classes_.size(); }
int ContentDb::biomeCount() const { return (int)biomes_.size(); }
int ContentDb::weaponCount() const { return (int)weapons_.size(); }

const json* ContentDb::classById(const std::string& id) const {
    for (const auto& row : classes_) if (row.value("id", std::string()) == id) return &row;
    return nullptr;
}

const json* ContentDb::biomeById(const std::string& id) const {
    for (const auto& row : biomes_) if (row.value("id", std::string()) == id) return &row;
    return nullptr;
}

const json* ContentDb::weaponById(const std::string& id) const {
    for (const auto& row : weapons_) if (row.value("id", std::string()) == id) return &row;
    return nullptr;
}

} // namespace dionite::core
