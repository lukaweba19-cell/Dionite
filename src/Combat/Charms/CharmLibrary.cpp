#include "Combat/Charms/CharmLibrary.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace dionite::combat {
namespace {

using json = nlohmann::json;

bool effectKindFor(const std::string& value, CharmEffectKind& out) {
    if (value == "damagePercent") { out = CharmEffectKind::DamagePercent; return true; }
    if (value == "penetration")   { out = CharmEffectKind::Penetration; return true; }
    if (value == "pierce")        { out = CharmEffectKind::Pierce; return true; }
    return false;
}

} // namespace

bool CharmLibrary::loadFrom(const json& charms,
                            const std::function<bool(const std::string&)>& weaponExists,
                            std::string& error) {
    error.clear();
    if (!charms.is_array() || charms.empty()) {
        error = "charms: expected a non-empty array";
        return false;
    }

    std::vector<CharmDefinition> next;
    std::set<std::string> ids;
    for (const auto& row : charms) {
        if (!row.is_object()) {
            error = "charms: row is not an object";
            return false;
        }
        CharmDefinition charm;
        charm.id = row.value("id", std::string());
        charm.name = row.value("name", std::string());
        charm.description = row.value("description", std::string());
        if (charm.id.empty() || charm.name.empty()) {
            error = "charms: a charm has no id or name";
            return false;
        }
        if (!ids.insert(charm.id).second) {
            error = "charms: duplicate id '" + charm.id + "'";
            return false;
        }
        if (const auto weapon = row.find("weapon"); weapon != row.end()) {
            if (!weapon->is_string() || weapon->get<std::string>().empty()) {
                error = "charms: '" + charm.id + "' has an empty weapon restriction";
                return false;
            }
            charm.weapon = weapon->get<std::string>();
            if (!weaponExists || !weaponExists(charm.weapon)) {
                error = "charms: '" + charm.id + "' references unknown weapon '" +
                        charm.weapon + "'";
                return false;
            }
        }

        const auto effects = row.find("effects");
        if (effects == row.end() || !effects->is_array() || effects->empty()) {
            error = "charms: '" + charm.id + "' has no effects";
            return false;
        }
        for (const auto& entry : *effects) {
            if (!entry.is_object()) {
                error = "charms: '" + charm.id + "' has a non-object effect";
                return false;
            }
            CharmEffect effect;
            const auto kind = entry.find("kind");
            if (kind == entry.end() || !kind->is_string() ||
                !effectKindFor(kind->get<std::string>(), effect.kind)) {
                error = "charms: '" + charm.id + "' has an unknown effect kind";
                return false;
            }
            if (const auto type = entry.find("damageType"); type != entry.end()) {
                if (!type->is_string() ||
                    !parseDamageType(type->get<std::string>(), effect.damageType) ||
                    effect.damageType == DamageType::None) {
                    error = "charms: '" + charm.id + "' has an unknown damageType";
                    return false;
                }
            }
            if (effect.kind == CharmEffectKind::DamagePercent ||
                effect.kind == CharmEffectKind::Penetration) {
                if (effect.damageType == DamageType::None) {
                    error = "charms: '" + charm.id + "' effect needs a damageType";
                    return false;
                }
            }
            const auto amount = entry.find("amount");
            if (amount == entry.end() || !amount->is_number()) {
                error = "charms: '" + charm.id + "' effect has no numeric amount";
                return false;
            }
            effect.amount = amount->get<float>();
            if (!std::isfinite(effect.amount)) {
                error = "charms: '" + charm.id + "' effect amount is not finite";
                return false;
            }
            switch (effect.kind) {
                case CharmEffectKind::DamagePercent:
                    if (effect.amount < 0.f || effect.amount > 2.f) {
                        error = "charms: '" + charm.id + "' damagePercent is out of range";
                        return false;
                    }
                    break;
                case CharmEffectKind::Penetration:
                    if (effect.amount < 0.f || effect.amount > 1.f) {
                        error = "charms: '" + charm.id + "' penetration is out of range";
                        return false;
                    }
                    break;
                case CharmEffectKind::Pierce:
                    if (effect.amount < 1.f || effect.amount > 5.f ||
                        std::floor(effect.amount) != effect.amount) {
                        error = "charms: '" + charm.id + "' pierce is out of range";
                        return false;
                    }
                    break;
            }
            charm.effects.push_back(effect);
        }
        next.push_back(std::move(charm));
    }

    defs_ = std::move(next);
    return true;
}

const CharmDefinition* CharmLibrary::find(const std::string& id) const {
    for (const auto& charm : defs_) if (charm.id == id) return &charm;
    return nullptr;
}

CharmHit CharmLibrary::modifiersFor(const CharmDefinition& charm, DamageType type) const {
    CharmHit out;
    for (const auto& effect : charm.effects) {
        if (effect.kind == CharmEffectKind::Pierce) {
            out.pierce += (int)effect.amount;
        } else if (effect.damageType == type) {
            if (effect.kind == CharmEffectKind::DamagePercent) out.damagePercent += effect.amount;
            else if (effect.kind == CharmEffectKind::Penetration) out.penetration += effect.amount;
        }
    }
    out.penetration = std::min(out.penetration, 0.9f);
    return out;
}

float CharmLibrary::applyToHit(float amount, DamageType type, float resistance,
                               const CharmDefinition* charm) const {
    if (charm) {
        const CharmHit mods = modifiersFor(*charm, type);
        amount *= 1.f + mods.damagePercent;
        resistance -= mods.penetration;
    }
    return damageAfterResistance(amount, resistance);
}

} // namespace dionite::combat
