#include "Progression/Classes/ClassRegistry.h"

#include <set>

namespace dionite::progression {
namespace {

using json = nlohmann::json;

bool classIdFor(const std::string& codename, ClassId& out) {
    if (codename == "crusader")    { out = ClassId::Crusader; return true; }
    if (codename == "necromancer") { out = ClassId::Necromancer; return true; }
    if (codename == "sorcerer")    { out = ClassId::Sorcerer; return true; }
    if (codename == "ranger")      { out = ClassId::Ranger; return true; }
    if (codename == "monk")        { out = ClassId::Monk; return true; }
    if (codename == "barbarian")   { out = ClassId::Barbarian; return true; }
    if (codename == "artificer")   { out = ClassId::Artificer; return true; }
    if (codename == "warden")      { out = ClassId::Warden; return true; }
    if (codename == "corsair")     { out = ClassId::Corsair; return true; }
    if (codename == "voidwalker")  { out = ClassId::Voidwalker; return true; }
    if (codename == "echo_knight") { out = ClassId::EchoKnight; return true; }
    if (codename == "alchemist")   { out = ClassId::Alchemist; return true; }
    return false;
}

bool resourceKindFor(const std::string& codename, ResourceKind& out) {
    if (codename == "wrath")      { out = ResourceKind::Wrath; return true; }
    if (codename == "essence")    { out = ResourceKind::Essence; return true; }
    if (codename == "mana")       { out = ResourceKind::Mana; return true; }
    if (codename == "discipline") { out = ResourceKind::Discipline; return true; }
    if (codename == "spirit")     { out = ResourceKind::Spirit; return true; }
    if (codename == "rage")       { out = ResourceKind::Rage; return true; }
    return false;
}

float affinity(const json& row, const char* key) {
    const auto it = row.find("damageAffinity");
    if (it == row.end() || !it->is_object()) return 1.f;
    return it->value(key, 1.f);
}

} // namespace

bool ClassRegistry::loadFrom(const nlohmann::json& classes, std::string& error) {
    error.clear();
    // The registry is process-wide content shared by every runtime instance.
    // Reloading would invalidate ClassDefinition pointers held by live
    // runtimes, so the first successful load is authoritative.
    if (loaded_) return true;
    if (!classes.is_array() || classes.empty()) {
        error = "classes: expected a non-empty array";
        return false;
    }

    std::vector<ClassDefinition> next;
    std::set<std::string> codenames;
    for (const auto& row : classes) {
        if (!row.is_object()) {
            error = "classes: row is not an object";
            return false;
        }
        ClassDefinition d;
        d.codename = row.value("id", std::string());
        d.displayName = row.value("name", std::string());
        d.tagline = row.value("tagline", std::string());
        d.description = row.value("description", std::string());
        if (d.codename.empty() || d.displayName.empty()) {
            error = "classes: a class has no id or name";
            return false;
        }
        if (!codenames.insert(d.codename).second) {
            error = "classes: duplicate id '" + d.codename + "'";
            return false;
        }
        if (!classIdFor(d.codename, d.id)) {
            error = "classes: unknown class id '" + d.codename + "'";
            return false;
        }

        const auto resource = row.find("resource");
        if (resource == row.end() || !resource->is_object()) {
            error = "classes: '" + d.codename + "' has no resource object";
            return false;
        }
        d.resourceName = resource->value("name", std::string());
        d.resourceColorHex = resource->value("color", std::string());
        d.baseResource = resource->value("max", 0.f);
        d.resourceRegen = resource->value("regen", 0.f);
        d.resourcePerLevel = resource->value("perLevel", 0.f);
        if (!resourceKindFor(row.value("resourceKind", std::string()), d.resource)) {
            error = "classes: '" + d.codename + "' has an unknown resourceKind";
            return false;
        }

        d.baseHealth = row.value("baseHealth", 0.f);
        d.healthPerLevel = row.value("healthPerLevel", 0.f);
        d.armor = row.value("armor", 0.f);
        d.movementSpeed = row.value("moveSpeed", 0.f);
        if (d.baseHealth <= 0.f || d.movementSpeed <= 0.f || d.baseResource <= 0.f) {
            error = "classes: '" + d.codename + "' has invalid base stats";
            return false;
        }

        d.physicalBonus = affinity(row, "physical");
        d.fireBonus = affinity(row, "fire");
        d.coldBonus = affinity(row, "cold");
        d.shockBonus = affinity(row, "shock");
        d.holyBonus = affinity(row, "holy");
        d.shadowBonus = affinity(row, "shadow");
        d.poisonBonus = affinity(row, "poison");

        d.startingWeapon = row.value("startingWeapon", std::string());
        d.playerColorHex = row.value("playerColor", std::string());
        d.startingSkillId = row.value("startingSkillId", std::string());
        if (row.contains("startingPassives")) {
            if (!row["startingPassives"].is_array()) {
                error = "classes: '" + d.codename + "' startingPassives must be an array";
                return false;
            }
            for (const auto& passive : row["startingPassives"]) {
                if (!passive.is_string()) {
                    error = "classes: '" + d.codename + "' has a non-string passive id";
                    return false;
                }
                d.startingPassiveIds.push_back(passive.get<std::string>());
            }
        }
        d.portraitAsset = row.value("portrait", std::string());
        d.ambientThemeId = row.value("ambientTheme", std::string());
        d.lobbyEmote = row.value("lobbyEmote", std::string());
        if (d.startingSkillId.empty() || d.startingWeapon.empty() || d.playerColorHex.empty()) {
            error = "classes: '" + d.codename + "' has no startingSkillId, startingWeapon or playerColor";
            return false;
        }
        next.push_back(std::move(d));
    }

    defs_ = std::move(next);
    loaded_ = true;
    return true;
}

} // namespace dionite::progression
