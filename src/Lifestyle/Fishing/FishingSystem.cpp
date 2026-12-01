#include "Lifestyle/Fishing/FishingSystem.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace dionite::fishing {
namespace {

using json = nlohmann::json;

int rodCountImpl() { return (int)FishDatabase::instance().rods().size(); }
int baitCountImpl() { return (int)FishDatabase::instance().baits().size(); }

int xpForLevel(int level) {
    return (int)(90.0 * std::pow((double)level, 1.35));
}

int rarityWeight(int rarity) {
    static const int weights[6] = { 1000, 420, 150, 48, 12, 2 };
    return weights[std::max(0, std::min(5, rarity))];
}

} // namespace

void FishingSystem::reset() {
    phase_ = Phase::Idle;
    castHeld_ = false;
    reeling_ = false;
    castPower_ = 0.f;
    biteTimer_ = 0.f;
    reactionTimer_ = 0.f;
    tension_ = 0.f;
    stamina_ = 1.f;
    progress_ = 0.f;
    hookedWeight_ = 0.f;
    fightTime_ = 0.f;
    hooked_ = nullptr;
    nearWater_ = false;
    status_.clear();
    rodIndex_ = 0;
    baitIndex_ = 0;
    baitLeft_ = 25;
    level_ = 1;
    xp_ = 0;
    goldEarned_ = 0;
    log_.clear();
    aquarium_ = { -1, -1, -1, -1, -1, -1 };
}

void FishingSystem::dismiss() {
    phase_ = Phase::Idle;
    castHeld_ = false;
    reeling_ = false;
    castPower_ = 0.f;
    biteTimer_ = 0.f;
    reactionTimer_ = 0.f;
    tension_ = 0.f;
    stamina_ = 1.f;
    progress_ = 0.f;
    hookedWeight_ = 0.f;
    fightTime_ = 0.f;
    hooked_ = nullptr;
}

int FishingSystem::rodCount() const { return rodCountImpl(); }
int FishingSystem::baitCount() const { return baitCountImpl(); }

bool FishingSystem::rodUnlocked(int index) const {
    const auto& rods = FishDatabase::instance().rods();
    if (index < 0 || index >= (int)rods.size()) return false;
    return level_ >= rods[(size_t)index].unlockLevel;
}

bool FishingSystem::baitUnlocked(int index) const {
    const auto& baits = FishDatabase::instance().baits();
    if (index < 0 || index >= (int)baits.size()) return false;
    return level_ >= baits[(size_t)index].unlockLevel;
}

const RodDef& FishingSystem::rod() const {
    const auto& rods = FishDatabase::instance().rods();
    return rods[(size_t)std::max(0, std::min((int)rods.size() - 1, rodIndex_))];
}

void FishingSystem::setRodBonus(float luck, float power, float line) {
    rodLuckBonus_ = luck;
    rodPowerBonus_ = power;
    rodLineBonus_ = line;
}

float FishingSystem::rodLuck() const { return rod().luck + rodLuckBonus_; }
float FishingSystem::rodPower() const { return rod().power + rodPowerBonus_; }
float FishingSystem::rodLine() const { return rod().line + rodLineBonus_; }

const BaitDef* FishingSystem::bait() const {
    const auto& baits = FishDatabase::instance().baits();
    if (baitIndex_ < 0 || baitIndex_ >= (int)baits.size()) return nullptr;
    return &baits[(size_t)baitIndex_];
}

void FishingSystem::cycleRod(int delta) {
    if (delta == 0) return;
    const int count = rodCount();
    for (int step = 1; step <= count; ++step) {
        int next = (rodIndex_ + (delta > 0 ? step : -step)) % count;
        if (next < 0) next += count;
        if (rodUnlocked(next)) { rodIndex_ = next; break; }
    }
}

void FishingSystem::cycleBait(int delta) {
    if (delta == 0) return;
    const int count = baitCount();
    for (int step = 1; step <= count; ++step) {
        int next = (baitIndex_ + (delta > 0 ? step : -step)) % count;
        if (next < 0) next += count;
        if (baitUnlocked(next)) { baitIndex_ = next; baitLeft_ = 15; break; }
    }
}

float FishingSystem::aquariumLuck() const {
    float luck = 0.f;
    const auto& fish = FishDatabase::instance().all();
    for (int index : aquarium_) {
        if (index < 0 || index >= (int)fish.size()) continue;
        luck += 0.04f + 0.035f * (float)fish[(size_t)index].rarity;
    }
    return luck;
}

bool FishingSystem::aquariumPut(int slot, int speciesIndex) {
    if (slot < 0 || slot >= kAquariumSlots) return false;
    const auto& fish = FishDatabase::instance().all();
    if (speciesIndex < 0 || speciesIndex >= (int)fish.size()) return false;
    // Only species actually landed may be displayed.
    bool owned = false;
    for (const auto& record : log_) {
        if (record.speciesId == fish[(size_t)speciesIndex].id) { owned = true; break; }
    }
    if (!owned) return false;
    aquarium_[(size_t)slot] = speciesIndex;
    return true;
}

int FishingSystem::aquariumTake(int slot) {
    if (slot < 0 || slot >= kAquariumSlots) return -1;
    const int previous = aquarium_[(size_t)slot];
    aquarium_[(size_t)slot] = -1;
    return previous;
}

float FishingSystem::xpFraction() const {
    const int requirement = xpForLevel(level_);
    return requirement > 0 ? std::max(0.f, std::min(1.f, (float)xp_ / (float)requirement)) : 0.f;
}

void FishingSystem::addXp(int amount) {
    xp_ += std::max(0, amount);
    while (level_ < 60 && xp_ >= xpForLevel(level_)) {
        xp_ -= xpForLevel(level_);
        ++level_;
        status_ = "Fishing level " + std::to_string(level_) + "!";
    }
}

void FishingSystem::castHold(bool held, const Context& context) {
    nearWater_ = context.nearWater;
    if (held) {
        if (phase_ == Phase::Idle) {
            if (!context.nearWater) {
                status_ = "Stand at the water's edge to fish.";
                return;
            }
            phase_ = Phase::Charging;
            castPower_ = 0.f;
            castHeld_ = true;
            status_ = "Charging the cast...";
        }
        return;
    }

    castHeld_ = false;
    if (phase_ != Phase::Charging) return;
    if (!context.nearWater) {
        phase_ = Phase::Idle;
        status_ = "The water is out of reach.";
        return;
    }

    const RodDef& equipped = rod();
    const float power = std::max(0.15f, castPower_);
    candidates_.clear();
    FishDatabase::instance().candidates(context.region, context.timeOfDay, context.weather,
                                        candidates_);
    const float reach = 0.55f + equipped.cast * 0.45f + power * 0.55f;
    biteTimer_ = std::max(0.45f, 3.6f - equipped.cast * 1.4f - power * 1.2f)
               * (0.65f + 0.7f * (1.f - reach * 0.35f));
    reactionTimer_ = 0.f;
    tension_ = 0.f;
    progress_ = 0.f;
    stamina_ = 1.f;
    hooked_ = nullptr;
    phase_ = Phase::Waiting;
    status_ = "The line settles. Watch the float.";
}

void FishingSystem::hook() {
    if (phase_ == Phase::Bite) {
        const RodDef& equipped = rod();
        reactionTimer_ = 0.f;
        tension_ = 0.18f;
        progress_ = 0.f;
        fightTime_ = 0.f;
        stamina_ = hooked_ ? std::max(0.25f, hooked_->stamina) : 1.f;
        phase_ = Phase::Reeling;
        status_ = "Hooked! Keep the line taut.";
        (void)equipped;
    } else if (phase_ == Phase::Waiting) {
        status_ = "Nothing has bitten yet.";
    }
}

void FishingSystem::reel(bool held) {
    reeling_ = held;
}

void FishingSystem::update(float dt, const Context& context) {
    nearWater_ = context.nearWater;
    if (dt <= 0.f) return;

    const RodDef& equipped = rod();

    switch (phase_) {
        case Phase::Idle:
            break;

        case Phase::Charging:
            if (!castHeld_) break;
            castPower_ = std::min(1.f, castPower_ + dt * 1.35f);
            break;

        case Phase::Waiting: {
            biteTimer_ -= dt;
            if (biteTimer_ <= 0.f) {
                hooked_ = chooseSpecies(context);
                if (!hooked_) {
                    phase_ = Phase::Idle;
                    status_ = "The water is empty.";
                    break;
                }
                phase_ = Phase::Bite;
                reactionTimer_ = 1.05f + equipped.cast * 0.35f;
                status_ = "A bite! Set the hook.";
            }
            break;
        }

        case Phase::Bite:
            reactionTimer_ -= dt;
            if (reactionTimer_ <= 0.f) escape("It spat the hook and vanished.");
            break;

        case Phase::Reeling: {
            if (!hooked_) { phase_ = Phase::Idle; break; }
            fightTime_ += dt;
            const float fishPower = hooked_->power;
            const float line = rodLine();
            const float reelPower = (rodPower() + context.powerBonus) * 0.55f;
            const float staminaFactor = 0.45f + stamina_ * 0.75f;

            if (reeling_) {
                progress_ += dt * reelPower / std::max(0.4f, fishPower * 0.55f + 0.35f);
                tension_ += dt * fishPower * hooked_->speed * staminaFactor
                          / std::max(0.5f, line);
                stamina_ -= dt * (0.16f + reelPower * 0.12f) / std::max(0.5f, hooked_->power);
            } else {
                progress_ -= dt * 0.10f;
                tension_ -= dt * (0.42f + line * 0.18f);
                stamina_ += dt * 0.035f;
            }

            progress_ = std::max(0.f, std::min(1.f, progress_));
            tension_ = std::max(0.f, std::min(1.15f, tension_));
            stamina_ = std::max(0.f, std::min(1.35f, stamina_));

            if (tension_ >= 1.f) {
                escape("The line snapped. Whatever it was, it is gone.");
            } else if (progress_ >= 1.f) {
                landFish();
            } else if (fightTime_ > 45.f) {
                escape("The fish outlasted you.");
            }
            break;
        }

        case Phase::Landed:
        case Phase::Escaped:
            break;
    }
}

const FishSpecies* FishingSystem::chooseSpecies(const Context& context) const {
    if (candidates_.empty()) return nullptr;

    const BaitDef* currentBait = bait();
    const int baitFamily = currentBait ? currentBait->familyBias : -1;
    const float rarityLuck = rodLuck() + context.luckBonus + aquariumLuck()
                           + (currentBait ? currentBait->rarityBonus : 0.f);

    // Pick a fish, then apply a luck re-roll: stronger rods and baits bias the
    // draw toward the rare end of the table without ever excluding commons.
    const FishSpecies* best = nullptr;
    int bestWeight = -1;
    unsigned seed = (unsigned)(context.region * 7919 + context.timeOfDay * 104729
                              + context.weather * 1299709 + log_.size() * 31 + level_ * 17
                              + (int)(tension_ * 1000.f));
    for (int attempt = 0; attempt < 3; ++attempt) {
        seed = seed * 1664525u + 1013904223u;
        int total = 0;
        for (const auto* species : candidates_) {
            int weight = rarityWeight(species->rarity);
            if (baitFamily >= 0
                && FishDatabase::instance().familyIndex(species->family) == baitFamily) {
                weight *= 3;
            }
            weight = (int)((float)weight * (1.f + rarityLuck * (float)species->rarity * 0.55f));
            total += std::max(1, weight);
        }
        int roll = (int)(seed % (unsigned)std::max(1, total));
        for (const auto* species : candidates_) {
            int weight = rarityWeight(species->rarity);
            if (baitFamily >= 0
                && FishDatabase::instance().familyIndex(species->family) == baitFamily) {
                weight *= 3;
            }
            weight = std::max(1, (int)((float)weight
                     * (1.f + rarityLuck * (float)species->rarity * 0.55f)));
            roll -= weight;
            if (roll < 0) {
                if (bestWeight < 0 || species->rarity > best->rarity) {
                    best = species;
                    bestWeight = species->rarity;
                }
                break;
            }
        }
    }
    if (!best && !candidates_.empty()) best = candidates_.front();
    return best;
}

void FishingSystem::landFish() {
    if (!hooked_) { phase_ = Phase::Idle; return; }

    const float roll = 0.25f + (float)((log_.size() * 37 + hooked_->rarity * 11) % 100) / 100.f;
    hookedWeight_ = hooked_->minWeight + (hooked_->maxWeight - hooked_->minWeight) * roll;
    phase_ = Phase::Landed;
    status_ = "Landed: " + hooked_->name + " (" + rarityName(hooked_->rarity) + ")";
    addXp(12 + hooked_->rarity * 22);
}

void FishingSystem::escape(const char* reason) {
    if (hooked_) {
        addXp(3);
    }
    hooked_ = nullptr;
    hookedWeight_ = 0.f;
    tension_ = 0.f;
    progress_ = 0.f;
    stamina_ = 1.f;
    phase_ = Phase::Escaped;
    status_ = reason ? reason : "It got away.";
}

void FishingSystem::addLog(const FishSpecies& species, float weight) {
    for (auto& record : log_) {
        if (record.speciesId == species.id) {
            record.count += 1;
            record.bestWeight = std::max(record.bestWeight, weight);
            return;
        }
    }
    CatchRecord record;
    record.speciesId = species.id;
    record.bestWeight = weight;
    record.count = 1;
    log_.push_back(std::move(record));
}

bool FishingSystem::resolve(bool keep, int* outGold) {
    if (phase_ != Phase::Landed || !hooked_) return false;

    const FishSpecies& species = *hooked_;
    lastDropId_ = species.dropId;
    lastDropCount_ = std::max(0, species.dropCount);
    const float weightFactor = species.minWeight > 0.f
        ? hookedWeight_ / std::max(0.01f, species.minWeight) : 1.f;
    int gold = (int)((float)species.basePrice * (0.7f + weightFactor * 0.5f));
    int quantity = 1;
    if (rod().special == 2 && species.rarity <= 2) {
        quantity = 2;
        gold *= 2;
        status_ = "Lucky strike — two fish on the line!";
    }

    if (keep) {
        addLog(species, hookedWeight_);
        status_ = "Kept " + species.name + " (" + std::to_string(quantity) + ")";
    } else {
        goldEarned_ += gold;
        status_ = "Sold " + species.name + " for " + std::to_string(gold) + " gold.";
    }

    if (outGold) *outGold = gold;
    addXp(6 + species.rarity * 4);
    if (baitLeft_ > 0) --baitLeft_;
    hooked_ = nullptr;
    hookedWeight_ = 0.f;
    tension_ = 0.f;
    progress_ = 0.f;
    stamina_ = 1.f;
    castPower_ = 0.f;
    phase_ = Phase::Idle;
    return true;
}

std::string FishingSystem::serialize() const {
    json j;
    j["level"] = level_;
    j["xp"] = xp_;
    j["goldEarned"] = goldEarned_;
    j["rod"] = rodIndex_;
    j["bait"] = baitIndex_;
    j["baitLeft"] = baitLeft_;

    json log = json::array();
    for (const auto& record : log_) {
        log.push_back({ { "id", record.speciesId }, { "w", record.bestWeight },
                        { "c", record.count } });
    }
    j["log"] = log;

    json tank = json::array();
    for (int index : aquarium_) tank.push_back(index);
    j["aquarium"] = tank;
    return j.dump();
}

bool FishingSystem::deserialize(const std::string& text) {
    if (text.empty()) return false;
    try {
        json j = json::parse(text);
        if (!j.is_object()) return false;

        level_ = std::max(1, std::min(60, j.value("level", 1)));
        xp_ = std::max(0, j.value("xp", 0));
        goldEarned_ = std::max(0, j.value("goldEarned", 0));
        rodIndex_ = std::max(0, std::min(rodCount() - 1, j.value("rod", 0)));
        baitIndex_ = std::max(0, std::min(baitCount() - 1, j.value("bait", 0)));
        baitLeft_ = std::max(0, j.value("baitLeft", 25));

        log_.clear();
        if (j.contains("log") && j["log"].is_array()) {
            for (const auto& entry : j["log"]) {
                CatchRecord record;
                record.speciesId = entry.value("id", std::string());
                record.bestWeight = (float)entry.value("w", 0.0);
                record.count = std::max(1, entry.value("c", 1));
                if (!record.speciesId.empty()) log_.push_back(std::move(record));
            }
        }

        aquarium_ = { -1, -1, -1, -1, -1, -1 };
        if (j.contains("aquarium") && j["aquarium"].is_array()) {
            const auto& tank = j["aquarium"];
            for (int slot = 0; slot < kAquariumSlots && slot < (int)tank.size(); ++slot) {
                aquarium_[(size_t)slot] = tank[(size_t)slot].get<int>();
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace dionite::fishing
