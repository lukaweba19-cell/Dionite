// ============================================================================
// Dionite — Combat charms / special perks.
//
// Charms are authored in loot_tables.json and referenced by a weapon template.
// A weapon with no charm is unchanged. Effects are interpreted by the existing
// damage/resistance helper; there is no second damage pipeline.
// ============================================================================
#pragma once

#include "Combat/DamageType.h"

#include <nlohmann/json.hpp>
#include <functional>
#include <string>
#include <vector>

namespace dionite::combat {

enum class CharmEffectKind { DamagePercent, Penetration, Pierce };

struct CharmEffect {
    CharmEffectKind kind = CharmEffectKind::DamagePercent;
    DamageType damageType = DamageType::None;
    float amount = 0.f;
};

struct CharmDefinition {
    std::string id;
    std::string name;
    std::string description;
    std::string weapon;
    std::vector<CharmEffect> effects;
};

struct CharmHit {
    float damagePercent = 0.f;
    float penetration = 0.f;
    int pierce = 0;
};

class CharmLibrary {
public:
    static CharmLibrary& instance() {
        static CharmLibrary library;
        return library;
    }

    /// Replaces the charm catalogue. `weaponExists` validates optional weapon
    /// restrictions before any row is accepted. On failure the previous
    /// catalogue is left untouched and `error` names the bad row.
    bool loadFrom(const nlohmann::json& charms,
                  const std::function<bool(const std::string&)>& weaponExists,
                  std::string& error);

    const CharmDefinition* find(const std::string& id) const;
    const std::vector<CharmDefinition>& all() const { return defs_; }

    CharmHit modifiersFor(const CharmDefinition& charm, DamageType type) const;

    /// Applies charm damage bonuses and penetration, then routes through the
    /// shared resistance helper. This is the same function used by damageEnemy.
    float applyToHit(float amount, DamageType type, float resistance,
                     const CharmDefinition* charm) const;

private:
    std::vector<CharmDefinition> defs_;
};

} // namespace dionite::combat
