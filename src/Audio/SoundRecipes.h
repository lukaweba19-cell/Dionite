// ============================================================================
// Dionite — Procedural audio recipes.
//
// There are no audio files: every sound is synthesised by the platform from a
// recipe the core owns. Keeping the recipes in C++ makes the whole soundscape
// testable, deterministic and identical across hosts, and lets the iOS synth
// simply render what the ABI reports instead of duplicating the table.
// ============================================================================
#pragma once

#include "Audio/AudioManager.h"

#include <cstdint>
#include <vector>

namespace dionite::audio {

enum class Waveform : int32_t {
    Sine = 0,
    Square,
    Saw,
    Triangle,
    Noise,
    Count
};

struct Recipe {
    Waveform wave = Waveform::Sine;
    float freqStart = 440.f;   // Hz at note-on
    float freqEnd = 440.f;     // Hz at note-off
    float duration = 0.2f;     // seconds
    float attack = 0.005f;     // seconds
    float decay = 0.12f;       // seconds
    float noiseMix = 0.f;      // 0..1 blended white noise
    float gain = 0.5f;         // 0..1
    int32_t harmonic = 1;      // 1 = fundamental only
};

/// Every synthesised sound id, in enum order (without None / Count).
const std::vector<Sound>& soundIds();

/// Deterministic recipe for one sound id. `None`/`Count` give a silent recipe.
Recipe recipeFor(Sound id);
int recipeIndex(Sound id);

} // namespace dionite::audio
