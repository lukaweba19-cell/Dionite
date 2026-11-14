// ============================================================================
// Dionite — Boss Encounter Director (Diablo IV-style cinematic boss fights).
// Handles arena setup, intro cutscene, telegraphed mechanics, phase transition
// VFX, achievement triggers, post-kill cache reveal.
// ============================================================================
#pragma once
#include "Core/Math/Vector.h"
#include "Combat/AI/BossAI.h"
#include "Core/Content/CatalogData.h"
#include <string>
#include <vector>
#include <functional>

namespace dionite::combat {

struct BossArenaProp {
    math::Vec3 position;
    std::string assetId;    // "arena_pillar", "soul_brazier", "boss_throne", "rune_circle"
    float yaw = 0.f;
    float scale = 1.f;
    bool isLightSource = false;
    math::Vec3 lightColor{1.f, 0.4f, 0.2f};
    float lightRadius = 12.f;
};

struct BossCinematic {
    std::string introCameraPath;     // animation asset
    std::string introMusicId;
    std::string introVoiceId;
    std::vector<std::string> introTextLines;
    float       letterboxSeconds = 4.f;
};

struct BossMechanic {
    std::string id;
    std::string name;
    std::string description;
    float       telegraphSeconds = 1.2f;
    float       cooldown = 8.f;
    std::string telegraphVfx;       // "ring_red", "cone_orange", "rectangle_blue"
    std::string impactVfx;
    std::string sfxWarning;
    std::string sfxImpact;
    float       damage;
    float       radius;
};

struct BossEncounter {
    std::string id;
    std::string displayName;
    std::string subtitle;            // "Of the Shattered Ashes"
    std::string biomeId;
    math::Vec3  arenaCenter;
    float       arenaRadius = 36.f;
    std::vector<BossArenaProp> props;
    std::vector<BossMechanic>  phase1;
    std::vector<BossMechanic>  phase2;
    BossCinematic cinematic;
    std::string bossPortrait;
    std::string lootCache;          // "cache_ash_tyrant"
    std::string nameplateColor = "#E11D48";
    bool        showNameplate = true;
    bool        zoneWideAnnouncement = false;
    std::function<void()> onDefeat;
};

class BossEncounterLibrary {
public:
    static BossEncounterLibrary& instance() { static BossEncounterLibrary l; l.init(); return l; }
    const std::vector<BossEncounter>& all() const { return list_; }
    const BossEncounter* find(const std::string& id) const {
        for (auto& e : list_) if (e.id == id) return &e;
        return nullptr;
    }

private:
    void init() {
        if (!list_.empty()) return;

        auto point = [](const nlohmann::json& value, math::Vec3 fallback) {
            if (!value.is_array() || value.size() < 3) return fallback;
            return math::Vec3{ value[0].get<float>(), value[1].get<float>(),
                               value[2].get<float>() };
        };
        auto mechanics = [](const nlohmann::json& row, const char* key) {
            std::vector<BossMechanic> out;
            const auto it = row.find(key);
            if (it == row.end() || !it->is_array()) return out;
            for (const auto& m : *it) {
                BossMechanic mechanic;
                mechanic.id = m.value("id", std::string());
                mechanic.name = m.value("name", std::string());
                mechanic.description = m.value("description", std::string());
                mechanic.telegraphSeconds = m.value("telegraphSeconds", 1.2f);
                mechanic.cooldown = m.value("cooldown", 8.f);
                mechanic.telegraphVfx = m.value("telegraphVfx", std::string());
                mechanic.impactVfx = m.value("impactVfx", std::string());
                mechanic.sfxWarning = m.value("sfxWarning", std::string());
                mechanic.sfxImpact = m.value("sfxImpact", std::string());
                mechanic.damage = m.value("damage", 0.f);
                mechanic.radius = m.value("radius", 0.f);
                out.push_back(std::move(mechanic));
            }
            return out;
        };

        for (const auto& row : core::catalogueArray("bossEncounters")) {
            BossEncounter e;
            e.id = row.value("id", std::string());
            e.displayName = row.value("name", std::string());
            e.subtitle = row.value("subtitle", std::string());
            e.biomeId = row.value("biomeId", std::string());
            e.arenaCenter = point(row.value("arenaCenter", nlohmann::json::array()), math::Vec3{0, 0, 0});
            e.arenaRadius = row.value("arenaRadius", 36.f);
            e.bossPortrait = row.value("bossPortrait", std::string());
            e.lootCache = row.value("lootCache", std::string());
            e.nameplateColor = row.value("nameplateColor", std::string("#E11D48"));
            e.showNameplate = row.value("showNameplate", true);
            e.zoneWideAnnouncement = row.value("zoneWideAnnouncement", false);

            if (const auto it = row.find("cinematic"); it != row.end() && it->is_object()) {
                e.cinematic.introCameraPath = it->value("introCameraPath", std::string());
                e.cinematic.introMusicId = it->value("introMusicId", std::string());
                e.cinematic.introVoiceId = it->value("introVoiceId", std::string());
                e.cinematic.letterboxSeconds = it->value("letterboxSeconds", 4.f);
                if (const auto lines = it->find("introTextLines"); lines != it->end() && lines->is_array()) {
                    e.cinematic.introTextLines = lines->get<std::vector<std::string>>();
                }
            }

            if (const auto it = row.find("props"); it != row.end() && it->is_array()) {
                for (const auto& value : *it) {
                    BossArenaProp prop;
                    prop.position = point(value.value("position", nlohmann::json::array()), math::Vec3{0, 0, 0});
                    prop.assetId = value.value("assetId", std::string());
                    prop.yaw = value.value("yaw", 0.f);
                    prop.scale = value.value("scale", 1.f);
                    prop.isLightSource = value.value("isLightSource", false);
                    prop.lightColor = point(value.value("lightColor", nlohmann::json::array()), math::Vec3{1, 0.4f, 0.2f});
                    prop.lightRadius = value.value("lightRadius", 12.f);
                    e.props.push_back(std::move(prop));
                }
            }

            e.phase1 = mechanics(row, "phase1");
            e.phase2 = mechanics(row, "phase2");
            list_.push_back(std::move(e));
        }
    }

    std::vector<BossEncounter> list_;
};

// Runtime driver — pumps the encounter's mechanics by phase + cooldown.
class BossEncounterDriver {
public:
    void start(const BossEncounter& enc) {
        encounter_ = &enc;
        phase_ = 1;
        intro_ = enc.cinematic.letterboxSeconds;
        for (auto& m : enc.phase1) cooldowns_[m.id] = 1.5f;
        for (auto& m : enc.phase2) cooldowns_[m.id] = 1.5f;
    }

    void transitionPhase2() { phase_ = 2; }

    // Returns the mechanic that should be cast this frame (or nullptr).
    const BossMechanic* tick(float dt) {
        if (!encounter_) return nullptr;
        if (intro_ > 0) { intro_ -= dt; return nullptr; }
        auto& list = (phase_ == 1) ? encounter_->phase1 : encounter_->phase2;
        for (auto& m : list) {
            auto& cd = cooldowns_[m.id];
            cd -= dt;
            if (cd <= 0) { cd = m.cooldown; return &m; }
        }
        return nullptr;
    }

    int phase() const { return phase_; }
    bool inIntro() const { return intro_ > 0; }

private:
    const BossEncounter* encounter_ = nullptr;
    int phase_ = 1;
    float intro_ = 0.f;
    std::unordered_map<std::string, float> cooldowns_;
};

} // namespace dionite::combat
