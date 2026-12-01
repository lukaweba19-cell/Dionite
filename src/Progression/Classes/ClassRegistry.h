// ============================================================================
// Dionite — Progression: Class registry.
//
// The catalogue lives in assets/data/classes.json and is loaded at boot. The
// registry has no hardcoded fallback: an invalid or missing class pack is a
// named boot error.
// ============================================================================
#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace dionite::progression {

enum class ClassId : uint8_t {
    Crusader,
    Necromancer,
    Sorcerer,
    Ranger,
    Monk,
    Barbarian,
    Artificer,
    Warden,
    Corsair,
    Voidwalker,
    EchoKnight,
    Alchemist,
};

enum class ResourceKind : uint8_t { Wrath, Essence, Mana, Discipline, Spirit, Rage };

struct ClassDefinition {
    ClassId id = ClassId::Crusader;
    std::string codename;
    std::string displayName;
    std::string tagline;
    std::string description;
    ResourceKind resource = ResourceKind::Wrath;
    std::string resourceName;
    std::string resourceColorHex;

    // Base stats at level 1
    float baseHealth = 0.f;
    float healthPerLevel = 0.f;
    float baseResource = 0.f;
    float resourcePerLevel = 0.f;
    float resourceRegen = 0.f;
    float armor = 0.f;
    float movementSpeed = 0.f;

    // Class-affinity damage bonuses (multiplicative)
    float physicalBonus = 1.f;
    float fireBonus = 1.f;
    float coldBonus = 1.f;
    float shockBonus = 1.f;
    float holyBonus = 1.f;
    float shadowBonus = 1.f;
    float poisonBonus = 1.f;

    std::string startingWeapon;
    std::string playerColorHex;

    std::string startingSkillId;
    std::vector<std::string> startingPassiveIds;
    std::string portraitAsset;
    std::string ambientThemeId;
    std::string lobbyEmote;
};

class ClassRegistry {
public:
    static ClassRegistry& instance() { static ClassRegistry r; return r; }

    /// Replaces the registry from the JSON class array. All rows must have a
    /// known codename and the required numeric fields.
    bool loadFrom(const nlohmann::json& classes, std::string& error);

    bool loaded() const { return loaded_; }
    const std::vector<ClassDefinition>& all() const { return defs_; }

    const ClassDefinition* find(ClassId id) const {
        for (auto& d : defs_) if (d.id == id) return &d;
        return nullptr;
    }
    const ClassDefinition* findByCodename(const std::string& s) const {
        for (auto& d : defs_) if (d.codename == s) return &d;
        return nullptr;
    }

private:
    std::vector<ClassDefinition> defs_;
    bool loaded_ = false;
};

} // namespace dionite::progression
