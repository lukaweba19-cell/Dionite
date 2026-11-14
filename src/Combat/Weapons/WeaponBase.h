// ============================================================================
// Dionite — Combat: Weapon base (modular guns + Fortnite-style mods)
// ============================================================================
#pragma once
#include "Combat/Charms/CharmLibrary.h"
#include "Combat/DamageType.h"
#include "Core/Math/Vector.h"
#include "Core/Math/Random.h"
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace dionite::combat {

enum class WeaponKind { Pistol, SMG, Shotgun, Rifle, Launcher, Staff, Wand, Bow, Crossbow, Cannon };

enum class WeaponFirePattern { Single, Spread, Piercing, Explosive };

struct ProjectileSpec {
    math::Vec3 origin;
    math::Vec3 velocity;
    float damage = 0.f;
    DamageType damageType = DamageType::Physical;
    std::string color;
    std::string charmId;
    float radius = 0.55f;
    float lifetime = 1.7f;
    int pierce = 0;
    float explodeDmg = 0.f;
    float explodeRadius = 0.f;
};

struct WeaponMod {
    std::string id;
    std::string name;
    std::string slot; // "barrel","scope","magazine","stock","muzzle","grip"
    float dmgMult = 1.f;
    float fireRateMult = 1.f;
    float spreadMult = 1.f;
    float magazineAdd = 0;
    float projSpeedMult = 1.f;
    std::string projVfx;
};

struct WeaponEnchantment {
    std::string id;
    std::string name;
    std::string description;
    // Hook executed on hit / on kill (see Enchantments.h for handlers)
    enum class Trigger { OnHit, OnKill, OnCrit, OnReload } trigger = Trigger::OnHit;
};

struct WeaponBase {
    std::string id;
    std::string displayName;
    WeaponKind kind = WeaponKind::Pistol;
    DamageType damageType = DamageType::Physical;
    float damage = 0.f;
    float fireRate = 0.f;
    float projectileSpeed = 0.f;
    float spread = 0.f;
    int   magazineSize = 0;
    int   pellets = 1;
    float reloadTime = 0.f;
    std::string projColor;
    float burnDmg = 0.f;
    float slow = 0.f;
    float explodeDmg = 0.f;
    float explodeRadius = 0.f;
    int   pierce = 0;
    float projectileRadius = 0.55f;
    float projectileLifetime = 1.7f;
    WeaponFirePattern firePattern = WeaponFirePattern::Single;
    std::string charmId;
    std::vector<WeaponMod> mods;
    std::vector<WeaponEnchantment> enchantments;
    std::vector<std::string> socketedGems;
    std::vector<std::string> socketedRunes; // ordered

    float currentFireCd = 0.f;
    int   currentMagazine = 0;
    bool  reloading = false;
    float reloadTimer = 0.f;
};

class WeaponSystem {
public:
    /// Replaces the template catalogue from the JSON weapons array. No
    /// hardcoded fallback: invalid rows are a named content error.
    static bool loadFrom(const nlohmann::json& weapons, std::string& error);
    static bool hasTemplate(const std::string& id);
    static int templateCount();

    // Fires the weapon if cooldown allows. Returns true if it fired.
    bool fire(WeaponBase& w, const math::Vec3& origin, const math::Vec3& dir,
              math::Random& rng,
              std::function<void(const ProjectileSpec&)> spawnProj) {
        if (w.currentFireCd > 0 || w.reloading) return false;
        if (w.currentMagazine <= 0) { w.reloading = true; w.reloadTimer = w.reloadTime; return false; }

        float effDmg = w.damage; float effSpread = w.spread; float effSpeed = w.projectileSpeed;
        for (auto& m : w.mods) { effDmg *= m.dmgMult; effSpread *= m.spreadMult; effSpeed *= m.projSpeedMult; }

        int pellets = std::max(1, w.pellets);
        int charmPierce = 0;
        if (const auto* charm = CharmLibrary::instance().find(w.charmId)) {
            charmPierce = CharmLibrary::instance().modifiersFor(*charm, w.damageType).pierce;
        }
        for (int i = 0; i < pellets; ++i) {
            math::Vec3 d = dir;
            float a = (rng.unit() - 0.5f) * effSpread * 2.f;
            float cs = std::cos(a), sn = std::sin(a);
            math::Vec3 rd{ d.x * cs - d.z * sn, d.y, d.x * sn + d.z * cs };
            ProjectileSpec spec;
            spec.origin = origin;
            spec.velocity = rd.normalized() * effSpeed;
            spec.damage = effDmg;
            spec.damageType = w.damageType;
            spec.color = w.projColor;
            spec.radius = w.projectileRadius;
            spec.lifetime = w.projectileLifetime;
            spec.pierce = w.pierce + charmPierce;
            spec.charmId = w.charmId;
            if (w.firePattern == WeaponFirePattern::Explosive) {
                spec.explodeDmg = w.explodeDmg;
                spec.explodeRadius = w.explodeRadius;
            }
            spawnProj(spec);
        }
        w.currentFireCd = w.fireRate;
        w.currentMagazine -= 1;
        return true;
    }

    void update(WeaponBase& w, float dt) {
        if (w.currentFireCd > 0) w.currentFireCd -= dt;
        if (w.reloading) {
            w.reloadTimer -= dt;
            if (w.reloadTimer <= 0) {
                w.reloading = false;
                w.currentMagazine = w.magazineSize;
                for (auto& m : w.mods) w.currentMagazine += (int)m.magazineAdd;
            }
        }
    }

    static WeaponBase fromTemplate(const std::string& id);
    static const std::vector<WeaponBase>& templates();
    static bool validateCharmReferences(const CharmLibrary& charms, std::string& error);
};

} // namespace dionite::combat
