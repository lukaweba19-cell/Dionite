// ============================================================================
// Dionite — Combat damage types.
//
// The identifiers are stable content tokens: weapon rows and enemy archetypes
// name them in JSON. Damage is reduced or increased by the target's resistance
// before it reaches HP; the result is clamped so a row cannot make a target
// immune or heal from a hit.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace dionite::combat {

enum class DamageType : uint8_t {
    Physical,
    Fire,
    Cold,
    Shock,
    Holy,
    Shadow,
    Poison,
    None
};

inline const char* damageTypeName(DamageType type) {
    switch (type) {
        case DamageType::Physical: return "physical";
        case DamageType::Fire:     return "fire";
        case DamageType::Cold:     return "cold";
        case DamageType::Shock:    return "shock";
        case DamageType::Holy:     return "holy";
        case DamageType::Shadow:   return "shadow";
        case DamageType::Poison:   return "poison";
        case DamageType::None:     return "none";
    }
    return "physical";
}

inline bool parseDamageType(const std::string& value, DamageType& out) {
    for (int i = 0; i <= (int)DamageType::Poison; ++i) {
        const auto type = (DamageType)i;
        if (value == damageTypeName(type)) {
            out = type;
            return true;
        }
    }
    if (value == "none") {
        out = DamageType::None;
        return true;
    }
    return false;
}

/// Resistance is a signed fraction: +0.25 takes 25% less, -0.25 takes 25% more.
inline float damageAfterResistance(float amount, float resistance) {
    if (amount <= 0.f) return 0.f;
    return amount * std::clamp(1.f - resistance, 0.1f, 2.f);
}

} // namespace dionite::combat
