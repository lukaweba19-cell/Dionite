#include "Audio/SoundRecipes.h"

#include <algorithm>
#include <cmath>

namespace dionite::audio {
namespace {

uint32_t mix32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

/// Build every recipe once, deterministically, from the sound id. Categories
/// share a base shape so combat sounds sit together, UI clicks stay short, etc.
std::vector<Recipe> buildRecipes() {
    std::vector<Recipe> out;
    const int count = (int)Sound::Count;
    out.reserve((size_t)count);
    for (int i = 0; i <= count; ++i) {
        const uint32_t h = mix32((uint32_t)i * 0x9e3779b1u + 0x1234u);
        const float r0 = (float)(h & 0xFF) / 255.f;
        const float r1 = (float)((h >> 8) & 0xFF) / 255.f;
        const float r2 = (float)((h >> 16) & 0xFF) / 255.f;
        Recipe r;
        r.wave = (Waveform)(i % (int)Waveform::Count);
        r.harmonic = 1 + (int)(r2 * 4.f);
        r.noiseMix = r1 * 0.35f;
        r.gain = 0.35f + r0 * 0.5f;
        r.attack = 0.002f + r1 * 0.01f;
        r.duration = 0.12f + r2 * 0.35f;
        r.decay = r.duration * (0.45f + r0 * 0.35f);

        const Sound id = (Sound)i;
        switch (id) {
        // -- weapons / combat: short, noisy, low-mid reports.
        case Sound::GunShot:
            r.wave = Waveform::Noise; r.freqStart = 220.f; r.freqEnd = 60.f;
            r.duration = 0.16f; r.noiseMix = 0.85f; r.gain = 0.8f; break;
        case Sound::GunShotHeavy:
            r.wave = Waveform::Noise; r.freqStart = 140.f; r.freqEnd = 40.f;
            r.duration = 0.32f; r.noiseMix = 0.9f; r.gain = 0.95f; r.harmonic = 1; break;
        case Sound::Swing:
            r.wave = Waveform::Noise; r.freqStart = 900.f; r.freqEnd = 320.f;
            r.duration = 0.14f; r.noiseMix = 0.7f; r.gain = 0.5f; break;
        case Sound::BowShot:
            r.wave = Waveform::Triangle; r.freqStart = 660.f; r.freqEnd = 220.f;
            r.duration = 0.12f; r.noiseMix = 0.4f; break;
        case Sound::Reload:
            r.wave = Waveform::Square; r.freqStart = 180.f; r.freqEnd = 140.f;
            r.duration = 0.1f; r.noiseMix = 0.3f; r.gain = 0.35f; break;
        case Sound::Impact:
            r.wave = Waveform::Noise; r.freqStart = 500.f; r.freqEnd = 90.f;
            r.duration = 0.09f; r.noiseMix = 0.6f; break;
        case Sound::CritHit:
            r.wave = Waveform::Square; r.freqStart = 1200.f; r.freqEnd = 420.f;
            r.duration = 0.2f; r.harmonic = 3; break;
        case Sound::EnemyHit:
            r.wave = Waveform::Saw; r.freqStart = 300.f; r.freqEnd = 160.f;
            r.duration = 0.1f; r.noiseMix = 0.25f; break;
        case Sound::EnemyDie:
            r.wave = Waveform::Saw; r.freqStart = 240.f; r.freqEnd = 55.f;
            r.duration = 0.45f; break;
        case Sound::BossDie:
            r.wave = Waveform::Noise; r.freqStart = 120.f; r.freqEnd = 30.f;
            r.duration = 1.4f; r.noiseMix = 0.4f; r.gain = 1.f; break;
        case Sound::BossRoar:
            r.wave = Waveform::Saw; r.freqStart = 95.f; r.freqEnd = 70.f;
            r.duration = 1.1f; r.harmonic = 5; r.noiseMix = 0.2f; break;
        case Sound::PlayerHurt:
            r.wave = Waveform::Triangle; r.freqStart = 380.f; r.freqEnd = 180.f;
            r.duration = 0.18f; break;
        case Sound::PlayerDeath:
            r.wave = Waveform::Sine; r.freqStart = 220.f; r.freqEnd = 55.f;
            r.duration = 1.2f; r.gain = 0.7f; break;

        // -- abilities: brighter, harmonic, swept.
        case Sound::CastFire:
            r.wave = Waveform::Noise; r.freqStart = 300.f; r.freqEnd = 700.f;
            r.duration = 0.4f; r.noiseMix = 0.55f; break;
        case Sound::CastFrost:
            r.wave = Waveform::Sine; r.freqStart = 880.f; r.freqEnd = 1320.f;
            r.duration = 0.45f; r.harmonic = 4; break;
        case Sound::CastShock:
            r.wave = Waveform::Square; r.freqStart = 700.f; r.freqEnd = 2100.f;
            r.duration = 0.22f; r.noiseMix = 0.15f; break;
        case Sound::CastHoly:
            r.wave = Waveform::Sine; r.freqStart = 523.f; r.freqEnd = 1046.f;
            r.duration = 0.7f; r.harmonic = 3; r.gain = 0.6f; break;
        case Sound::CastShadow:
            r.wave = Waveform::Saw; r.freqStart = 180.f; r.freqEnd = 90.f;
            r.duration = 0.6f; r.harmonic = 2; break;
        case Sound::Dash:
            r.wave = Waveform::Noise; r.freqStart = 800.f; r.freqEnd = 200.f;
            r.duration = 0.18f; r.noiseMix = 0.8f; r.gain = 0.45f; break;
        case Sound::Heal:
            r.wave = Waveform::Sine; r.freqStart = 440.f; r.freqEnd = 660.f;
            r.duration = 0.55f; r.harmonic = 2; break;
        case Sound::Ultimate:
            r.wave = Waveform::Saw; r.freqStart = 110.f; r.freqEnd = 440.f;
            r.duration = 1.0f; r.harmonic = 5; r.gain = 0.9f; break;

        // -- world / interaction
        case Sound::ChestOpen:
            r.wave = Waveform::Triangle; r.freqStart = 320.f; r.freqEnd = 480.f;
            r.duration = 0.35f; break;
        case Sound::MimicBite:
            r.wave = Waveform::Noise; r.freqStart = 600.f; r.freqEnd = 120.f;
            r.duration = 0.25f; r.noiseMix = 0.75f; break;
        case Sound::GoldPickup:
            r.wave = Waveform::Sine; r.freqStart = 1046.f; r.freqEnd = 1568.f;
            r.duration = 0.1f; r.gain = 0.4f; break;
        case Sound::ItemPickup:
            r.wave = Waveform::Triangle; r.freqStart = 660.f; r.freqEnd = 880.f;
            r.duration = 0.12f; break;
        case Sound::LegendaryDrop:
            r.wave = Waveform::Sine; r.freqStart = 523.f; r.freqEnd = 1046.f;
            r.duration = 0.9f; r.harmonic = 4; r.gain = 0.75f; break;
        case Sound::PotionDrink:
            r.wave = Waveform::Noise; r.freqStart = 250.f; r.freqEnd = 180.f;
            r.duration = 0.3f; r.noiseMix = 0.5f; r.gain = 0.35f; break;
        case Sound::Portal:
            r.wave = Waveform::Sine; r.freqStart = 200.f; r.freqEnd = 900.f;
            r.duration = 1.0f; r.harmonic = 6; break;
        case Sound::DoorOpen:
            r.wave = Waveform::Saw; r.freqStart = 150.f; r.freqEnd = 90.f;
            r.duration = 0.5f; r.noiseMix = 0.3f; break;
        case Sound::Shrine:
            r.wave = Waveform::Sine; r.freqStart = 392.f; r.freqEnd = 784.f;
            r.duration = 0.8f; r.harmonic = 3; break;
        case Sound::LevelUp:
            r.wave = Waveform::Triangle; r.freqStart = 523.f; r.freqEnd = 1046.f;
            r.duration = 0.7f; r.harmonic = 4; r.gain = 0.7f; break;
        case Sound::QuestAccept:
            r.wave = Waveform::Triangle; r.freqStart = 440.f; r.freqEnd = 587.f;
            r.duration = 0.3f; break;
        case Sound::QuestComplete:
            r.wave = Waveform::Sine; r.freqStart = 523.f; r.freqEnd = 783.f;
            r.duration = 0.6f; r.harmonic = 3; break;
        case Sound::SkillLearn:
            r.wave = Waveform::Sine; r.freqStart = 659.f; r.freqEnd = 987.f;
            r.duration = 0.45f; break;
        case Sound::CraftSuccess:
            r.wave = Waveform::Triangle; r.freqStart = 587.f; r.freqEnd = 880.f;
            r.duration = 0.35f; break;
        case Sound::CraftFail:
            r.wave = Waveform::Square; r.freqStart = 220.f; r.freqEnd = 146.f;
            r.duration = 0.3f; break;
        case Sound::BuyItem:
            r.wave = Waveform::Sine; r.freqStart = 880.f; r.freqEnd = 1174.f;
            r.duration = 0.14f; break;
        case Sound::SellItem:
            r.wave = Waveform::Sine; r.freqStart = 1174.f; r.freqEnd = 880.f;
            r.duration = 0.14f; break;
        case Sound::SocketGem:
            r.wave = Waveform::Square; r.freqStart = 1320.f; r.freqEnd = 1980.f;
            r.duration = 0.2f; r.harmonic = 2; break;
        case Sound::RuneWord:
            r.wave = Waveform::Saw; r.freqStart = 196.f; r.freqEnd = 392.f;
            r.duration = 0.9f; r.harmonic = 5; break;

        // -- UI: tiny and dry.
        case Sound::UIClick:
            r.wave = Waveform::Square; r.freqStart = 900.f; r.freqEnd = 700.f;
            r.duration = 0.035f; r.noiseMix = 0.05f; r.gain = 0.25f; r.harmonic = 1; break;
        case Sound::UIError:
            r.wave = Waveform::Square; r.freqStart = 220.f; r.freqEnd = 160.f;
            r.duration = 0.18f; r.gain = 0.3f; break;
        case Sound::TabSwitch:
            r.wave = Waveform::Triangle; r.freqStart = 620.f; r.freqEnd = 780.f;
            r.duration = 0.06f; r.gain = 0.25f; break;

        // -- events / meta
        case Sound::WorldEvent:
            r.wave = Waveform::Sine; r.freqStart = 174.f; r.freqEnd = 261.f;
            r.duration = 1.6f; r.harmonic = 2; r.gain = 0.5f; break;
        case Sound::Thunder:
            r.wave = Waveform::Noise; r.freqStart = 90.f; r.freqEnd = 35.f;
            r.duration = 2.2f; r.noiseMix = 0.95f; r.gain = 0.9f; break;
        case Sound::SpireFloor:
            r.wave = Waveform::Saw; r.freqStart = 130.f; r.freqEnd = 260.f;
            r.duration = 1.3f; r.harmonic = 4; break;
        case Sound::GhostSpawn:
            r.wave = Waveform::Sine; r.freqStart = 660.f; r.freqEnd = 330.f;
            r.duration = 0.85f; r.harmonic = 3; break;
        case Sound::Victory:
            r.wave = Waveform::Triangle; r.freqStart = 392.f; r.freqEnd = 784.f;
            r.duration = 1.4f; r.harmonic = 4; r.gain = 0.85f; break;

        case Sound::None:
        case Sound::Count:
        default:
            // Unrecognised ids fall back to the deterministic generic recipe.
            break;
        }

        r.freqStart = std::max(30.f, std::min(12000.f, r.freqStart));
        r.freqEnd = std::max(20.f, std::min(12000.f, r.freqEnd));
        r.duration = std::max(0.02f, std::min(3.f, r.duration));
        r.attack = std::max(0.001f, std::min(r.duration * 0.5f, r.attack));
        r.decay = std::max(0.01f, std::min(r.duration, r.decay));
        r.noiseMix = std::max(0.f, std::min(1.f, r.noiseMix));
        r.gain = std::max(0.05f, std::min(1.f, r.gain));
        r.harmonic = std::max(1, std::min(8, r.harmonic));
        out.push_back(r);
    }
    return out;
}

const std::vector<Recipe>& recipes() {
    static const std::vector<Recipe> table = buildRecipes();
    return table;
}

} // namespace

const std::vector<Sound>& soundIds() {
    static const std::vector<Sound> ids = [] {
        std::vector<Sound> v;
        for (int i = 1; i < (int)Sound::Count; ++i) v.push_back((Sound)i);
        return v;
    }();
    return ids;
}

Recipe recipeFor(Sound id) {
    const int index = (int)id;
    if (index <= 0 || index >= (int)recipes().size()) return Recipe{};
    return recipes()[(size_t)index];
}

int recipeIndex(Sound id) {
    const int index = (int)id;
    return (index > 0 && index < (int)Sound::Count) ? index : -1;
}

} // namespace dionite::audio
