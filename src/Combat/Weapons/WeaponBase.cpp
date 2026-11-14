#include "WeaponBase.h"

#include <set>

namespace dionite::combat {
namespace {

using json = nlohmann::json;

std::vector<WeaponBase> g_templates;

bool kindFor(const std::string& value, WeaponKind& out) {
    if (value == "Pistol")   { out = WeaponKind::Pistol; return true; }
    if (value == "SMG")      { out = WeaponKind::SMG; return true; }
    if (value == "Shotgun")  { out = WeaponKind::Shotgun; return true; }
    if (value == "Rifle")    { out = WeaponKind::Rifle; return true; }
    if (value == "Launcher") { out = WeaponKind::Launcher; return true; }
    if (value == "Staff")    { out = WeaponKind::Staff; return true; }
    if (value == "Wand")     { out = WeaponKind::Wand; return true; }
    if (value == "Bow")      { out = WeaponKind::Bow; return true; }
    if (value == "Crossbow") { out = WeaponKind::Crossbow; return true; }
    if (value == "Cannon")   { out = WeaponKind::Cannon; return true; }
    return false;
}

bool firePatternFor(const std::string& value, WeaponFirePattern& out) {
    if (value == "single")    { out = WeaponFirePattern::Single; return true; }
    if (value == "spread")    { out = WeaponFirePattern::Spread; return true; }
    if (value == "piercing")  { out = WeaponFirePattern::Piercing; return true; }
    if (value == "explosive") { out = WeaponFirePattern::Explosive; return true; }
    return false;
}

} // namespace

bool WeaponSystem::loadFrom(const nlohmann::json& weapons, std::string& error) {
    error.clear();
    if (!weapons.is_array() || weapons.empty()) {
        error = "weapons: expected a non-empty array";
        return false;
    }

    std::vector<WeaponBase> next;
    std::set<std::string> ids;
    for (const auto& row : weapons) {
        if (!row.is_object()) {
            error = "weapons: row is not an object";
            return false;
        }
        WeaponBase w;
        w.id = row.value("id", std::string());
        w.displayName = row.value("name", std::string());
        if (w.id.empty() || w.displayName.empty()) {
            error = "weapons: a template has no id or name";
            return false;
        }
        if (!ids.insert(w.id).second) {
            error = "weapons: duplicate id '" + w.id + "'";
            return false;
        }
        if (!kindFor(row.value("weaponKind", std::string()), w.kind)) {
            error = "weapons: '" + w.id + "' has an unknown weaponKind";
            return false;
        }
        if (const auto type = row.find("damageType"); type != row.end()) {
            if (!type->is_string() ||
                !parseDamageType(type->get<std::string>(), w.damageType)) {
                error = "weapons: '" + w.id + "' has an unknown damageType";
                return false;
            }
        }
        if (const auto pattern = row.find("firePattern"); pattern != row.end()) {
            if (!pattern->is_string() ||
                !firePatternFor(pattern->get<std::string>(), w.firePattern)) {
                error = "weapons: '" + w.id + "' has an unknown firePattern";
                return false;
            }
        }
        if (const auto charm = row.find("charm"); charm != row.end()) {
            if (!charm->is_string() || charm->get<std::string>().empty()) {
                error = "weapons: '" + w.id + "' has an empty charm";
                return false;
            }
            w.charmId = charm->get<std::string>();
        }
        w.pierce = row.value("pierce", 0);
        w.projectileRadius = row.value("projectileRadius", 0.55f);
        w.projectileLifetime = row.value("projectileLifetime", 1.7f);
        w.damage = row.value("dmg", 0.f);
        w.fireRate = row.value("fireRate", 0.f);
        w.projectileSpeed = row.value("projectileSpeed", 0.f);
        w.spread = row.value("spread", 0.f);
        w.magazineSize = row.value("magazine", 0);
        w.pellets = row.value("pellets", 1);
        w.reloadTime = row.value("reloadTime", 1.6f);
        w.projColor = row.value("projColor", std::string("#ffffff"));
        w.burnDmg = row.value("burnDmg", 0.f);
        w.slow = row.value("slow", 0.f);
        w.explodeDmg = row.value("explodeDmg", 0.f);
        w.explodeRadius = row.value("explodeRadius", 0.f);
        if (w.damage <= 0.f || w.fireRate <= 0.f || w.projectileSpeed <= 0.f ||
            w.magazineSize <= 0 || w.pellets < 1 || w.reloadTime <= 0.f ||
            w.pierce < 0 || w.projectileRadius <= 0.f ||
            w.projectileLifetime <= 0.f || w.explodeDmg < 0.f ||
            w.explodeRadius < 0.f) {
            error = "weapons: '" + w.id + "' has invalid combat stats";
            return false;
        }
        if (w.firePattern == WeaponFirePattern::Spread && w.pellets < 2) {
            error = "weapons: '" + w.id + "' uses spread without pellets";
            return false;
        }
        if (w.firePattern == WeaponFirePattern::Piercing && w.pierce < 1) {
            error = "weapons: '" + w.id + "' uses piercing without pierce";
            return false;
        }
        if (w.firePattern == WeaponFirePattern::Explosive &&
            (w.explodeDmg <= 0.f || w.explodeRadius <= 0.f)) {
            error = "weapons: '" + w.id + "' uses explosive without blast stats";
            return false;
        }
        w.currentMagazine = w.magazineSize;
        next.push_back(std::move(w));
    }

    g_templates = std::move(next);
    return true;
}

bool WeaponSystem::hasTemplate(const std::string& id) {
    for (const auto& w : g_templates) if (w.id == id) return true;
    return false;
}

int WeaponSystem::templateCount() { return (int)g_templates.size(); }

const std::vector<WeaponBase>& WeaponSystem::templates() { return g_templates; }

bool WeaponSystem::validateCharmReferences(const CharmLibrary& charms, std::string& error) {
    for (const auto& weapon : g_templates) {
        if (!weapon.charmId.empty() && !charms.find(weapon.charmId)) {
            error = "weapons: '" + weapon.id + "' references unknown charm '" +
                    weapon.charmId + "'";
            return false;
        }
    }
    return true;
}

WeaponBase WeaponSystem::fromTemplate(const std::string& id) {
    for (const auto& w : g_templates) {
        if (w.id == id) return w;
    }
    // No hardcoded fallback. A missing id yields an inert weapon and boot
    // validation reports the unknown template before gameplay starts.
    WeaponBase missing;
    missing.id = id;
    return missing;
}

} // namespace dionite::combat
