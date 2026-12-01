// ============================================================================
// Dionite — Progression: Skill definition + classification (Diablo-style)
//
// Categories (and their rules):
//   Basic        — generator. No cost. No cooldown. Always usable.
//   Core         — spender. Costs resource. Usually no/short cooldown.
//   Defensive    — protective. Cooldown-gated. May cost a small resource amount.
//   Mobility     — dash/teleport. Cooldown-gated. May cost resource.
//   Utility      — support/CC. Cooldown-gated. Costs vary.
//   Ultimate     — signature. Long cooldown. Costs full resource pool typically.
//   Passive      — always on; modifies stats/triggers (no cost, no cooldown).
// ============================================================================
#pragma once
#include "Progression/Classes/ClassRegistry.h"
#include "Core/Content/CatalogData.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include <set>
#include <unordered_map>
#include <utility>

namespace dionite::progression {

enum class SkillCategory : uint8_t {
    Basic, Core, Defensive, Mobility, Utility, Ultimate, Passive
};

inline const char* categoryName(SkillCategory c) {
    switch (c) {
        case SkillCategory::Basic:     return "Basic";
        case SkillCategory::Core:      return "Core";
        case SkillCategory::Defensive: return "Defensive";
        case SkillCategory::Mobility:  return "Mobility";
        case SkillCategory::Utility:   return "Utility";
        case SkillCategory::Ultimate:  return "Ultimate";
        case SkillCategory::Passive:   return "Passive";
    }
    return "?";
}

enum class DamageType : uint8_t {
    Physical, Fire, Cold, Shock, Holy, Shadow, Poison, None
};

enum class SkillVerb : uint8_t {
    None, Projectile, Nova, Beam, Chain, Melee, Dash, Heal, Shield, Buff, Dot, Passive
};

inline const char* skillVerbName(SkillVerb verb) {
    switch (verb) {
        case SkillVerb::Projectile: return "projectile";
        case SkillVerb::Nova:       return "nova";
        case SkillVerb::Beam:       return "beam";
        case SkillVerb::Chain:      return "chain";
        case SkillVerb::Melee:      return "melee";
        case SkillVerb::Dash:       return "dash";
        case SkillVerb::Heal:       return "heal";
        case SkillVerb::Shield:     return "shield";
        case SkillVerb::Buff:       return "buff";
        case SkillVerb::Dot:        return "dot";
        case SkillVerb::Passive:    return "passive";
        case SkillVerb::None:       break;
    }
    return "none";
}

inline bool parseSkillVerb(const std::string& value, SkillVerb& out) {
    for (int i = 0; i <= (int)SkillVerb::Passive; ++i) {
        const auto verb = (SkillVerb)i;
        if (value == skillVerbName(verb)) { out = verb; return true; }
    }
    return false;
}

/// The authored behaviour for one skill. Every skill names a verb and the
/// parameters that verb consumes; two skills never share the same resolved
/// signature because the numbers come from the skill's own content row.
struct SkillBehaviour {
    SkillVerb verb = SkillVerb::None;
    int   projectiles = 1;
    float speed = 0.f;
    int   pierce = 0;
    float spread = 0.f;
    float blastRadius = 0.f;
    float healPct = 0.f;
    float shieldSeconds = 0.f;
    int   chains = 0;
    float dashDistance = 0.f;
    float dotDps = 0.f;
    float dotSeconds = 0.f;
    float buffDamagePct = 0.f;
    float buffSeconds = 0.f;
    int   knockback = 0;
    std::string passiveStat;
    float passiveAmount = 0.f;
};

struct SkillRank {
    int rank;                  // 0..4 typically
    float damageMult;          // multiplier applied to base damage
    float cooldownMult;        // 1.0 default; ranks can reduce
    float resourceCostMult;    // 1.0 default; ranks can reduce
    std::string flavor;        // optional rank flavor text
};

struct SkillDefinition {
    std::string id;
    std::string name;
    ClassId classId;
    SkillCategory category;
    DamageType damageType;
    std::string description;
    float baseDamage;          // 0 for non-damaging utilities
    float resourceCost;        // 0 means no cost
    float resourceGenerate;    // > 0 for basic generators
    float cooldown;            // 0 means no cooldown
    float castTime;            // 0 = instant
    float radius;              // for AoE (0 = single-target)
    float range;               // 0 = melee, > 0 = ranged
    float duration;            // for buffs / DoT
    int   maxRank = 5;
    int   unlockLevel = 1;
    std::vector<SkillRank> ranks;
    std::vector<std::string> tags;   // "melee","ranged","summon","aoe","cc","heal",...
    std::vector<std::string> synergies; // ids of skills that buff this one
    std::string iconAsset;
    std::string animClip;
    std::string sfxId;
    std::string vfxId;
    SkillBehaviour behaviour;
};

class SkillLibrary {
public:
    static SkillLibrary& instance() { static SkillLibrary l; l.init(); return l; }

    const SkillDefinition* find(const std::string& id) const {
        auto it = byId_.find(id);
        return it == byId_.end() ? nullptr : &it->second;
    }

    std::vector<const SkillDefinition*> all() const {
        std::vector<const SkillDefinition*> out;
        out.reserve(order_.size());
        for (const auto& id : order_) out.push_back(&byId_.at(id));
        return out;
    }

    std::vector<const SkillDefinition*> forClass(ClassId c) const {
        std::vector<const SkillDefinition*> out;
        for (const auto& id : order_) {
            const auto& s = byId_.at(id);
            if (s.classId == c) out.push_back(&s);
        }
        return out;
    }

    std::vector<const SkillDefinition*> forClassAndCategory(ClassId c, SkillCategory cat) const {
        std::vector<const SkillDefinition*> out;
        for (const auto& id : order_) {
            const auto& s = byId_.at(id);
            if (s.classId == c && s.category == cat) out.push_back(&s);
        }
        return out;
    }

    size_t totalCount() const { return byId_.size(); }

    /// Boot gate: every loaded skill must name a known verb and carry the
    /// parameters that verb consumes. Fails by skill id, never falls back.
    static bool validateBehaviours(std::string& error);

private:
    void addRanks(SkillDefinition& s, int max = 5) {
        s.maxRank = max;
        for (int r = 0; r < max; ++r) {
            s.ranks.push_back({r,
                1.f + r * 0.25f,                      // +25% dmg per rank
                std::max(0.5f, 1.f - r * 0.10f),      // -10% cd per rank, floor 0.5
                std::max(0.5f, 1.f - r * 0.08f),      // -8% cost per rank
                r == 0 ? "" : (r == max - 1 ? "Mastery" : "Empowered")
            });
        }
    }

    void add(SkillDefinition s) {
        if (s.ranks.empty()) addRanks(s);
        if (byId_.find(s.id) == byId_.end()) order_.push_back(s.id);
        byId_[s.id] = std::move(s);
    }

    void init() {
        if (!byId_.empty()) return;
        auto classFor = [](const std::string& v, ClassId& out) {
            if (v == "Crusader") { out = ClassId::Crusader; return true; }
            if (v == "Necromancer") { out = ClassId::Necromancer; return true; }
            if (v == "Sorcerer") { out = ClassId::Sorcerer; return true; }
            if (v == "Ranger") { out = ClassId::Ranger; return true; }
            if (v == "Monk") { out = ClassId::Monk; return true; }
            if (v == "Barbarian") { out = ClassId::Barbarian; return true; }
            if (v == "Artificer") { out = ClassId::Artificer; return true; }
            if (v == "Warden") { out = ClassId::Warden; return true; }
            if (v == "Corsair") { out = ClassId::Corsair; return true; }
            if (v == "Voidwalker") { out = ClassId::Voidwalker; return true; }
            if (v == "EchoKnight") { out = ClassId::EchoKnight; return true; }
            if (v == "Alchemist") { out = ClassId::Alchemist; return true; }
            return false;
        };
        auto categoryFor = [](const std::string& v, SkillCategory& out) {
            if (v == "Basic") { out = SkillCategory::Basic; return true; }
            if (v == "Core") { out = SkillCategory::Core; return true; }
            if (v == "Defensive") { out = SkillCategory::Defensive; return true; }
            if (v == "Mobility") { out = SkillCategory::Mobility; return true; }
            if (v == "Utility") { out = SkillCategory::Utility; return true; }
            if (v == "Ultimate") { out = SkillCategory::Ultimate; return true; }
            if (v == "Passive") { out = SkillCategory::Passive; return true; }
            return false;
        };
        auto damageFor = [](const std::string& v, DamageType& out) {
            if (v == "Physical") { out = DamageType::Physical; return true; }
            if (v == "Fire") { out = DamageType::Fire; return true; }
            if (v == "Cold") { out = DamageType::Cold; return true; }
            if (v == "Shock") { out = DamageType::Shock; return true; }
            if (v == "Holy") { out = DamageType::Holy; return true; }
            if (v == "Shadow") { out = DamageType::Shadow; return true; }
            if (v == "Poison") { out = DamageType::Poison; return true; }
            if (v == "None") { out = DamageType::None; return true; }
            return false;
        };
        std::unordered_map<std::string, const nlohmann::json*> behaviourRows;
        for (const auto& row : core::packArray("skill_behaviours.json", "behaviours")) {
            const std::string id = row.value("id", std::string());
            if (!id.empty()) behaviourRows[id] = &row;
        }

        for (const auto& row : core::catalogueArray("skills")) {
            SkillDefinition s;
            s.id = row.value("id", std::string());
            s.name = row.value("name", std::string());
            s.description = row.value("description", std::string());
            const std::string cls = row.value("classId", std::string());
            const std::string cat = row.value("category", std::string());
            const std::string dmg = row.value("damageType", std::string());
            if (s.id.empty() || s.name.empty() ||
                !classFor(cls, s.classId) || !categoryFor(cat, s.category) ||
                !damageFor(dmg, s.damageType)) continue;
            s.baseDamage = row.value("baseDamage", 0.f);
            s.resourceCost = row.value("resourceCost", 0.f);
            s.resourceGenerate = row.value("resourceGenerate", 0.f);
            s.cooldown = row.value("cooldown", 0.f);
            s.castTime = row.value("castTime", 0.f);
            s.radius = row.value("radius", 0.f);
            s.range = row.value("range", 0.f);
            s.duration = row.value("duration", 0.f);
            if (const auto it = behaviourRows.find(s.id); it != behaviourRows.end()) {
                const auto& b = *it->second;
                s.behaviour.projectiles = b.value("projectiles", 1);
                s.behaviour.speed = b.value("speed", 0.f);
                s.behaviour.pierce = b.value("pierce", 0);
                s.behaviour.spread = b.value("spread", 0.f);
                s.behaviour.blastRadius = b.value("blastRadius", 0.f);
                s.behaviour.healPct = b.value("healPct", 0.f);
                s.behaviour.shieldSeconds = b.value("shieldSeconds", 0.f);
                s.behaviour.chains = b.value("chains", 0);
                s.behaviour.dashDistance = b.value("dashDistance", 0.f);
                s.behaviour.dotDps = b.value("dotDps", 0.f);
                s.behaviour.dotSeconds = b.value("dotSeconds", 0.f);
                s.behaviour.buffDamagePct = b.value("buffDamagePct", 0.f);
                s.behaviour.buffSeconds = b.value("buffSeconds", 0.f);
                s.behaviour.knockback = b.value("knockback", 0);
                s.behaviour.passiveStat = b.value("passiveStat", std::string());
                s.behaviour.passiveAmount = b.value("passiveAmount", 0.f);
                (void)parseSkillVerb(b.value("verb", std::string()), s.behaviour.verb);
            }
            add(std::move(s));
        }
    }

    std::unordered_map<std::string, SkillDefinition> byId_;
    std::vector<std::string> order_;
};

inline bool SkillLibrary::validateBehaviours(std::string& error) {
    error.clear();
    const SkillLibrary& lib = instance();
    if (lib.order_.empty()) {
        error = "skills: no skill rows loaded";
        return false;
    }
    const std::set<std::string> passiveStats = {
        "healthMax", "dmgPct", "critChance", "defenseFlat", "manaMax",
        "lifesteal", "fireRatePct", "allRes"
    };
    for (const auto& id : lib.order_) {
        const SkillDefinition& s = lib.byId_.at(id);
        const SkillBehaviour& b = s.behaviour;
        const auto fail = [&error, &id](const std::string& why) {
            error = "skill '" + id + "': " + why;
            return false;
        };
        if (b.verb == SkillVerb::None)
            return fail("no authored behaviour verb");
        if (b.projectiles < 1 || b.projectiles > 6)
            return fail("projectiles out of range");
        if (b.speed < 8.f || b.speed > 60.f)
            return fail("projectile speed out of range");
        if (b.pierce < 0 || b.pierce > 6)
            return fail("pierce out of range");
        if (b.spread < 0.f || b.spread > 0.3f)
            return fail("spread out of range");
        switch (b.verb) {
            case SkillVerb::Projectile:
                if (b.speed <= 0.f || b.blastRadius <= 0.f)
                    return fail("projectile needs speed and blastRadius");
                break;
            case SkillVerb::Nova:
            case SkillVerb::Beam:
                if (b.blastRadius < 1.f || b.blastRadius > 12.f)
                    return fail("blastRadius out of range");
                break;
            case SkillVerb::Chain:
                if (b.chains < 1 || b.chains > 6)
                    return fail("chains out of range");
                break;
            case SkillVerb::Heal:
                if (b.healPct < 0.05f || b.healPct > 0.6f)
                    return fail("healPct out of range");
                break;
            case SkillVerb::Shield:
                if (b.shieldSeconds < 0.5f || b.shieldSeconds > 8.f)
                    return fail("shieldSeconds out of range");
                break;
            case SkillVerb::Dash:
                if (b.dashDistance < 2.f || b.dashDistance > 20.f)
                    return fail("dashDistance out of range");
                break;
            case SkillVerb::Buff:
                if (b.buffDamagePct <= 0.f || b.buffSeconds < 1.f)
                    return fail("buff needs damage and duration");
                break;
            case SkillVerb::Dot:
                if (b.dotDps <= 0.f || b.dotSeconds < 1.f)
                    return fail("dot needs damage and duration");
                if (b.blastRadius < 1.f || b.blastRadius > 12.f)
                    return fail("dot blastRadius out of range");
                break;
            case SkillVerb::Passive:
                if (b.passiveStat.empty() || passiveStats.count(b.passiveStat) == 0)
                    return fail("unknown passive stat");
                if (b.passiveAmount == 0.f)
                    return fail("passive amount is zero");
                break;
            case SkillVerb::Melee:
            case SkillVerb::None:
                break;
        }
    }
    return true;
}

} // namespace dionite::progression
