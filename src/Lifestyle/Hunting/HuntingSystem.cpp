#include "Lifestyle/Hunting/HuntingSystem.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dionite::hunting {
namespace {

float clamp01(float v) { return std::max(0.f, std::min(1.f, v)); }

int readInt(const std::string& json, const char* key, int fallback) {
    const std::string needle = std::string("\"") + key + "\":";
    const size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    return std::atoi(json.c_str() + at + needle.size());
}

int trophyValueOf(const std::string& id) {
    const Quarry* quarry = find(id);
    return quarry ? quarry->trophyValue : 10;
}

} // namespace

void HuntingSystem::reset() {
    phase_ = Phase::Idle;
    outcome_ = Outcome::None;
    quarryIndex_ = -1;
    stalkTimer_ = 0.f;
    stalkProgress_ = 0.f;
    stalkTicks_ = 0;
    status_.clear();
    progress_.clear();
    trophies_.clear();
    materials_.clear();
}

void HuntingSystem::dismiss() {
    phase_ = Phase::Idle;
    outcome_ = Outcome::None;
    quarryIndex_ = -1;
    stalkTimer_ = 0.f;
    stalkProgress_ = 0.f;
    stalkTicks_ = 0;
    status_.clear();
}

QuarryProgress& HuntingSystem::progressRef(int quarryIndex) {
    for (auto& entry : progress_) {
        if (entry.id == quarries()[(size_t)quarryIndex].id) return entry;
    }
    QuarryProgress fresh;
    fresh.id = quarries()[(size_t)quarryIndex].id;
    progress_.push_back(fresh);
    return progress_.back();
}

const QuarryProgress* HuntingSystem::progressFor(int quarryIndex) const {
    if (quarryIndex < 0 || quarryIndex >= (int)quarries().size()) return nullptr;
    const std::string& id = quarries()[(size_t)quarryIndex].id;
    for (const auto& entry : progress_) {
        if (entry.id == id) return &entry;
    }
    return nullptr;
}

int HuntingSystem::discoveredCount() const {
    int count = 0;
    for (const auto& entry : progress_) {
        if (entry.discovered) ++count;
    }
    return count;
}

int HuntingSystem::totalDefeats() const {
    int count = 0;
    for (const auto& entry : progress_) count += entry.defeats;
    return count;
}

bool HuntingSystem::begin(int quarryIndex, Approach approach, const Context& context) {
    const auto& all = quarries();
    if (quarryIndex < 0 || quarryIndex >= (int)all.size()) return false;
    if (busy()) return false;
    if (!context.nearTracks) {
        status_ = "You need fresh tracks to start a hunt";
        return false;
    }
    const Quarry& quarry = all[(size_t)quarryIndex];
    if (context.playerLevel < quarry.levelReq) {
        status_ = "You are not experienced enough for this quarry";
        return false;
    }

    QuarryProgress& progress = progressRef(quarryIndex);
    progress.discovered = 1;
    ++progress.attempts;

    quarryIndex_ = quarryIndex;
    approach_ = approach;
    phase_ = Phase::Stalking;
    outcome_ = Outcome::None;
    stalkTimer_ = 0.f;
    stalkProgress_ = 0.f;
    stalkTicks_ = 0;
    stalkDuration_ = approach == Approach::Track ? 4.5f : 2.4f;
    rng_ = 0x9e3779b9u ^ (uint32_t)(quarryIndex * 2654435761u) ^ (uint32_t)(progress.attempts * 97u);
    status_ = approach == Approach::Track
        ? "Following the trail…"
        : "Circling downwind for an ambush…";
    return true;
}

void HuntingSystem::update(float dt, const Context& context) {
    nearTracks_ = context.nearTracks;
    if (dt <= 0.f) return;
    if (phase_ != Phase::Stalking && phase_ != Phase::Encounter) return;

    if (phase_ == Phase::Stalking) {
        stalkTimer_ += dt;
        stalkProgress_ = clamp01(stalkTimer_ / std::max(0.1f, stalkDuration_));

        // One spook check halfway along the stalk.
        if (stalkProgress_ > 0.5f && stalkTicks_ == 0) {
            stalkTicks_ = 1;
            const Quarry& quarry = quarries()[(size_t)quarryIndex_];
            float spook = 0.08f;
            if (quarry.behaviour == Behaviour::Skittish) {
                spook = approach_ == Approach::Ambush ? 0.34f : 0.06f;
            } else if (quarry.behaviour == Behaviour::Aggressive) {
                spook = approach_ == Approach::Track ? 0.14f : 0.05f;
            } else if (quarry.behaviour == Behaviour::Herd) {
                spook = approach_ == Approach::Track ? 0.07f : 0.11f;
            } else {
                spook = context.timeOfDay == 3 ? 0.06f : 0.18f;
            }
            rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
            const float roll = (float)(rng_ % 1000u) / 1000.f;
            if (roll < spook) {
                ++progressRef(quarryIndex_).attempts;
                finish(Outcome::Escaped, "The quarry spooked and fled");
                return;
            }
        }

        if (stalkProgress_ >= 1.f) {
            phase_ = Phase::Encounter;
            stalkTimer_ = 0.f;
            status_ = "In range — strike now";
        }
        return;
    }

    // Encounter: the animal will not wait forever.
    stalkTimer_ += dt;
    stalkProgress_ = clamp01(stalkTimer_ / 12.f);
    if (stalkTimer_ >= 12.f) {
        finish(Outcome::Escaped, "The quarry slipped away");
    }
}

Outcome HuntingSystem::strike(const Context& context, int* outTrophyUnits, int* outMaterialUnits) {
    if (phase_ != Phase::Encounter || quarryIndex_ < 0) return Outcome::None;

    const Quarry& quarry = quarries()[(size_t)quarryIndex_];
    float chance = 0.62f;
    chance += (float)(context.playerLevel - quarry.levelReq) * 0.012f;
    chance += context.luckBonus * 0.25f;
    chance -= (float)(quarry.rarity - 1) * 0.055f;

    if (approach_ == Approach::Track) {
        switch (quarry.behaviour) {
            case Behaviour::Skittish: chance += 0.16f; break;
            case Behaviour::Aggressive: chance -= 0.06f; break;
            case Behaviour::Herd: chance += 0.06f; break;
            case Behaviour::Nocturnal: chance -= 0.04f; break;
        }
    } else {
        switch (quarry.behaviour) {
            case Behaviour::Skittish: chance -= 0.14f; break;
            case Behaviour::Aggressive: chance += 0.16f; break;
            case Behaviour::Herd: chance += 0.02f; break;
            case Behaviour::Nocturnal: chance += 0.02f; break;
        }
    }
    if (quarry.behaviour == Behaviour::Nocturnal) {
        chance += context.timeOfDay == 3 ? 0.10f : -0.08f;
    }
    chance = std::max(0.08f, std::min(0.95f, chance));

    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    const float roll = (float)(rng_ % 1000u) / 1000.f;

    QuarryProgress& progress = progressRef(quarryIndex_);
    if (roll < chance) {
        ++progress.defeats;
        const int trophies = 1;
        const int matUnits = quarry.materialCount;
        addStack(trophies_, quarry.trophyName, trophies);
        addStack(materials_, quarry.materialId, matUnits);
        if (outTrophyUnits) *outTrophyUnits = trophies;
        if (outMaterialUnits) *outMaterialUnits = matUnits;
        finish(Outcome::Success, "Clean kill — trophy and materials collected");
        return Outcome::Success;
    }

    float injury = approach_ == Approach::Ambush ? 0.45f : 0.30f;
    if (quarry.behaviour == Behaviour::Aggressive) injury += 0.20f;
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    const float injuryRoll = (float)(rng_ % 1000u) / 1000.f;
    if (injuryRoll < injury) {
        finish(Outcome::Injured, "The quarry turned on you");
        return Outcome::Injured;
    }
    finish(Outcome::Escaped, "Your strike went wide and the quarry bolted");
    return Outcome::Escaped;
}

void HuntingSystem::finish(Outcome outcome, const char* message) {
    outcome_ = outcome;
    phase_ = outcome == Outcome::Success ? Phase::Success
           : outcome == Outcome::Injured ? Phase::Injured
           : Phase::Escaped;
    stalkTimer_ = 0.f;
    stalkProgress_ = 1.f;
    status_ = message ? message : "";
}

void HuntingSystem::addStack(std::vector<std::pair<std::string, int>>& stack,
                            const std::string& id, int units) {
    if (units <= 0) return;
    for (auto& entry : stack) {
        if (entry.first == id) {
            entry.second += units;
            return;
        }
    }
    stack.emplace_back(id, units);
}

int HuntingSystem::trophyUnits(const std::string& id) const {
    for (const auto& entry : trophies_) {
        if (entry.first == id) return entry.second;
    }
    return 0;
}

int HuntingSystem::materialUnits(const std::string& id) const {
    for (const auto& entry : materials_) {
        if (entry.first == id) return entry.second;
    }
    return 0;
}

int HuntingSystem::totalTrophyUnits() const {
    int count = 0;
    for (const auto& entry : trophies_) count += entry.second;
    return count;
}

int HuntingSystem::totalMaterialUnits() const {
    int count = 0;
    for (const auto& entry : materials_) count += entry.second;
    return count;
}

int HuntingSystem::sellTrophies() {
    int gold = 0;
    for (const auto& entry : trophies_) gold += trophyValueOf(entry.first) * entry.second;
    trophies_.clear();
    return gold;
}

int HuntingSystem::sellMaterials() {
    int gold = 0;
    for (const auto& entry : materials_) gold += 8 * entry.second;
    materials_.clear();
    return gold;
}

std::string HuntingSystem::serialize() const {
    std::string out = "{\"v\":1,\"progress\":[";
    for (size_t i = 0; i < progress_.size(); ++i) {
        const QuarryProgress& entry = progress_[i];
        char buffer[160];
        std::snprintf(buffer, sizeof(buffer),
                      "%s{\"id\":\"%s\",\"d\":%d,\"w\":%d,\"a\":%d}",
                      i ? "," : "", entry.id.c_str(), entry.discovered, entry.defeats,
                      entry.attempts);
        out += buffer;
    }
    out += "],\"trophies\":[";
    for (size_t i = 0; i < trophies_.size(); ++i) {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "%s{\"id\":\"%s\",\"n\":%d}",
                      i ? "," : "", trophies_[i].first.c_str(), trophies_[i].second);
        out += buffer;
    }
    out += "],\"materials\":[";
    for (size_t i = 0; i < materials_.size(); ++i) {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "%s{\"id\":\"%s\",\"n\":%d}",
                      i ? "," : "", materials_[i].first.c_str(), materials_[i].second);
        out += buffer;
    }
    out += "]}";
    return out;
}

bool HuntingSystem::deserialize(const std::string& json) {
    if (json.empty()) return false;
    reset();

    size_t at = json.find("\"progress\":[");
    if (at != std::string::npos) {
        const size_t arrayEnd = json.find(']', at);
        size_t cursor = at;
        while ((cursor = json.find("{\"id\":\"", cursor)) != std::string::npos
               && cursor < arrayEnd) {
            const size_t idStart = cursor + 7;
            const size_t idEnd = json.find('"', idStart);
            if (idEnd == std::string::npos) break;
            QuarryProgress entry;
            entry.id = json.substr(idStart, idEnd - idStart);
            const size_t objectEnd = json.find('}', idEnd);
            if (objectEnd == std::string::npos) break;
            const std::string object = json.substr(idEnd, objectEnd - idEnd);
            entry.discovered = readInt(object, "d", 0);
            entry.defeats = readInt(object, "w", 0);
            entry.attempts = readInt(object, "a", 0);
            if (!entry.id.empty()) progress_.push_back(entry);
            cursor = objectEnd;
        }
    }

    const size_t trophiesAt = json.find("\"trophies\":[");
    if (trophiesAt != std::string::npos) {
        const size_t arrayEnd = json.find(']', trophiesAt);
        size_t cursor = trophiesAt;
        while ((cursor = json.find("{\"id\":\"", cursor)) != std::string::npos
               && cursor < arrayEnd) {
            const size_t idStart = cursor + 7;
            const size_t idEnd = json.find('"', idStart);
            if (idEnd == std::string::npos) break;
            const std::string id = json.substr(idStart, idEnd - idStart);
            const size_t objectEnd = json.find('}', idEnd);
            if (objectEnd == std::string::npos) break;
            const std::string object = json.substr(idEnd, objectEnd - idEnd);
            addStack(trophies_, id, readInt(object, "n", 0));
            cursor = objectEnd;
        }
    }

    const size_t materialsAt = json.find("\"materials\":[");
    if (materialsAt != std::string::npos) {
        const size_t arrayEnd = json.find(']', materialsAt);
        size_t cursor = materialsAt;
        while ((cursor = json.find("{\"id\":\"", cursor)) != std::string::npos
               && cursor < arrayEnd) {
            const size_t idStart = cursor + 7;
            const size_t idEnd = json.find('"', idStart);
            if (idEnd == std::string::npos) break;
            const std::string id = json.substr(idStart, idEnd - idStart);
            const size_t objectEnd = json.find('}', idEnd);
            if (objectEnd == std::string::npos) break;
            const std::string object = json.substr(idEnd, objectEnd - idEnd);
            addStack(materials_, id, readInt(object, "n", 0));
            cursor = objectEnd;
        }
    }
    return true;
}

} // namespace dionite::hunting
