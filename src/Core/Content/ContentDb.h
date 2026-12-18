// ============================================================================
// Dionite — Content database.
//
// JSON is the source of truth for content. This loader reads the manifest,
// validates every declared pack, and exposes typed document views. It never
// falls back to a hardcoded table: a missing or invalid pack is a named error.
// ============================================================================
#pragma once

#include <nlohmann/json.hpp>
#include <memory>
#include <string>

namespace dionite::core {

class ContentDb {
public:
    /// Loads `<dir>/manifest.json` and every pack it declares. On failure the
    /// previous contents are left untouched and `error` names the file and
    /// reason. Returns false; never throws.
    bool loadFromDirectory(const std::string& dir, std::string& error);

    bool loaded() const { return loaded_; }
    int  classCount() const;
    int  biomeCount() const;
    int  weaponCount() const;

    const nlohmann::json& classes() const { return classes_; }
    const nlohmann::json& biomes() const { return biomes_; }
    const nlohmann::json& world() const { return world_; }
    bool worldLoaded() const { return !world_.is_null(); }
    const nlohmann::json& weapons() const { return weapons_; }
    const nlohmann::json& lootRules() const { return lootRules_; }
    const nlohmann::json& charms() const { return charms_; }
    const nlohmann::json& perks() const { return perks_; }
    const nlohmann::json& catalogues() const;
    /// Opening slice pack (assets/data/opening.json): starting zone, tutorial, town.
    const nlohmann::json& opening() const { return opening_; }

    const nlohmann::json* classById(const std::string& id) const;
    const nlohmann::json* biomeById(const std::string& id) const;
    const nlohmann::json* weaponById(const std::string& id) const;

private:
    bool loaded_ = false;
    nlohmann::json classes_ = nlohmann::json::array();
    nlohmann::json biomes_ = nlohmann::json::array();
    nlohmann::json world_ = nlohmann::json();
    nlohmann::json weapons_ = nlohmann::json::array();
    nlohmann::json lootRules_ = nlohmann::json::array();
    nlohmann::json charms_ = nlohmann::json::array();
    std::shared_ptr<const nlohmann::json> catalogues_;
    nlohmann::json perks_ = nlohmann::json::array();
    nlohmann::json opening_ = nlohmann::json();
};

} // namespace dionite::core
