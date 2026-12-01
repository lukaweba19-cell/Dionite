// ============================================================================
// Dionite — Fishing: the playable loop.
//
// Cast (hold to charge) -> wait -> bite window -> hook -> reel minigame
// (tension vs. progress, driven by rod power, line strength and the fish's
// stamina) -> land -> keep for the collection or sell for gold.
//
// Waters are biome-specific; time of day, weather, rod luck, bait and the
// displayed aquarium all change what bites. State serialises into the save.
// ============================================================================
#pragma once

#include "Lifestyle/Fishing/FishDatabase.h"

#include <array>
#include <string>
#include <vector>

namespace dionite::fishing {

enum class Phase : int32_t {
    Idle = 0, Charging, Waiting, Bite, Reeling, Landed, Escaped
};

struct Context {
    int region = 0;
    int timeOfDay = 0;       // 0 dawn, 1 day, 2 dusk, 3 night
    int weather = 0;         // 0 clear, 1 rain, 2 storm, 3 fog, 4 snow, 5 heat
    bool nearWater = false;
    float luckBonus = 0.f;   // pets, aquarium, perks
    float powerBonus = 0.f;  // pets, perks
};

struct CatchRecord {
    std::string speciesId;
    float bestWeight = 0.f;
    int count = 0;
};

class FishingSystem {
public:
    static constexpr int kAquariumSlots = 6;

    FishingSystem() = default;

    /// Full reset (new character). Keeps nothing.
    void reset();
    /// Clears only the in-flight cast; progression and the collection stay.
    void dismiss();
    void update(float dt, const Context& context);

    // -- Input --------------------------------------------------------------
    /// Hold to charge a cast; releasing casts. Ignored when a cast is already
    /// in flight.
    void castHold(bool held, const Context& context);
    /// Attempt to set the hook during the bite window.
    void hook();
    /// Hold while the fish is fighting.
    void reel(bool held);
    /// Resolve a landed fish: keep (collection) or sell (gold).
    bool resolve(bool keep, int* outGold = nullptr);

    void cycleRod(int delta);
    void cycleBait(int delta);

    // -- State --------------------------------------------------------------
    Phase phase() const { return phase_; }
    bool busy() const { return phase_ != Phase::Idle; }
    bool awaitingDecision() const { return phase_ == Phase::Landed; }
    bool nearWater() const { return nearWater_; }

    float castPower() const { return castPower_; }
    float tension() const { return tension_; }
    float stamina() const { return stamina_; }
    float progress() const { return progress_; }
    int   hookedRarity() const { return hooked_ ? hooked_->rarity : 0; }
    float hookedWeight() const { return hookedWeight_; }
    std::string hookedName() const { return hooked_ ? hooked_->name : std::string(); }
    std::string status() const { return status_; }

    int level() const { return level_; }
    int xp() const { return xp_; }
    float xpFraction() const;
    int goldEarned() const { return goldEarned_; }
    int rodIndex() const { return rodIndex_; }
    int baitIndex() const { return baitIndex_; }
    int rodCount() const;
    int baitCount() const;
    bool rodUnlocked(int index) const;
    bool baitUnlocked(int index) const;
    const RodDef& rod() const;
    const BaitDef* bait() const;
    /// Gems, runes and enchantments socketed into the equipped rod.
    void setRodBonus(float luck, float power, float line);
    float rodLuck() const;
    float rodPower() const;
    float rodLine() const;
    /// Crafting material from the fish that was just resolved, if any.
    const std::string& lastDropId() const { return lastDropId_; }
    int lastDropCount() const { return lastDropCount_; }

    const std::vector<CatchRecord>& log() const { return log_; }
    int logCount() const { return (int)log_.size(); }

    /// Aquarium slots hold species indices (-1 empty). Displayed fish grant a
    /// small luck bonus by rarity.
    const std::array<int, kAquariumSlots>& aquarium() const { return aquarium_; }
    bool aquariumPut(int slot, int speciesIndex);
    int  aquariumTake(int slot);
    float aquariumLuck() const;

    std::string serialize() const;
    bool deserialize(const std::string& json);

private:
    const FishSpecies* chooseSpecies(const Context& context) const;
    void landFish();
    void escape(const char* reason);
    void addLog(const FishSpecies& species, float weight);
    void addXp(int amount);

    Phase phase_ = Phase::Idle;
    bool  castHeld_ = false;
    bool  reeling_ = false;
    float castPower_ = 0.f;
    float biteTimer_ = 0.f;
    float reactionTimer_ = 0.f;
    float tension_ = 0.f;
    float stamina_ = 1.f;
    float progress_ = 0.f;
    float hookedWeight_ = 0.f;
    float fightTime_ = 0.f;
    const FishSpecies* hooked_ = nullptr;
    std::vector<const FishSpecies*> candidates_;
    bool nearWater_ = false;
    std::string status_;

    float rodLuckBonus_ = 0.f;
    float rodPowerBonus_ = 0.f;
    float rodLineBonus_ = 0.f;
    std::string lastDropId_;
    int lastDropCount_ = 0;

    int rodIndex_ = 0;
    int baitIndex_ = 0;
    int baitLeft_ = 25;
    int level_ = 1;
    int xp_ = 0;
    int goldEarned_ = 0;

    std::vector<CatchRecord> log_;
    std::array<int, kAquariumSlots> aquarium_ = { -1, -1, -1, -1, -1, -1 };
};

} // namespace dionite::fishing
