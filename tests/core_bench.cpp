// ============================================================================
// Dionite — headless core benchmark.
//
// Measures work the game actually does: fixed-step simulation ticks, save/load
// round-trips, parametric mesh generation and the action scan the UI performs
// every frame. Thresholds are deliberately conservative (an order of magnitude
// under what this host achieves) so the gate detects real regressions instead
// of flaking on a slow shared runner.
// ============================================================================
#include "Game/GameRuntime.h"
#include "Audio/SoundRecipes.h"
#include "Rendering/AssetFactory.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

using dionite::game::GameRuntime;

namespace {

using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

struct Result {
    std::string name;
    double value = 0.0;
    std::string unit;
    double threshold = 0.0;
    bool passed = true;
};

std::vector<Result> g_results;

void report(const std::string& name, double value, const std::string& unit, double threshold) {
    Result r;
    r.name = name;
    r.value = value;
    r.unit = unit;
    r.threshold = threshold;
    r.passed = value >= threshold;
    g_results.push_back(r);
    std::printf("%-28s %12.1f %-10s (min %.1f) %s\n",
                name.c_str(), value, unit.c_str(), threshold, r.passed ? "ok" : "FAIL");
}

} // namespace

int main(int argc, char** argv) {
    std::string jsonPath;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg.rfind("--json=", 0) == 0) jsonPath = arg.substr(7);
    }

    const std::string saveDir = "build/bench/save";
    std::error_code ec;
    std::filesystem::remove_all(saveDir, ec);
    std::filesystem::create_directories(saveDir, ec);

    GameRuntime rt;
    rt.resize(1707, 960);
    rt.boot(saveDir, /*classId=*/0, /*seed=*/99, /*hasSave=*/false);

    // -- 1. Fixed-step simulation -------------------------------------------
    for (int i = 0; i < 300; ++i) rt.tick(1.0f / 60.0f);  // warm caches
    const int kTicks = 20000;
    const auto tickStart = Clock::now();
    for (int i = 0; i < kTicks; ++i) rt.tick(1.0f / 60.0f);
    const double tickSeconds = secondsSince(tickStart);
    report("simulation ticks", (double)kTicks / std::max(1e-9, tickSeconds), "ticks/s", 500000.0);

    DIHud hud{};
    const bool hudOk = rt.fillHud(hud);
    if (!hudOk || !std::isfinite(hud.playerX)) {
        std::printf("FAIL: simulation produced an invalid HUD snapshot\n");
        return 1;
    }

    // -- 2. Save / load round-trip ------------------------------------------
    const int kSaves = 100;
    int loadedOk = 0;
    const auto saveStart = Clock::now();
    for (int i = 0; i < kSaves; ++i) {
        rt.saveNow();
        GameRuntime loaded;
        loaded.resize(1707, 960);
        loaded.boot(saveDir, /*classId=*/0, /*seed=*/99, /*hasSave=*/true);
        if (loaded.loadedFromSave() && loaded.hudGold() == rt.hudGold()) ++loadedOk;
        loaded.shutdown();
    }
    const double saveSeconds = secondsSince(saveStart);
    report("save+load round-trips", (double)kSaves / std::max(1e-9, saveSeconds), "round-trips/s", 150.0);
    if (loadedOk != kSaves) {
        std::printf("FAIL: only %d/%d saves reloaded with matching state\n", loadedOk, kSaves);
        return 1;
    }

    // -- 3. Parametric mesh generation --------------------------------------
    int meshes = 0;
    int triangles = 0;
    const auto meshStart = Clock::now();
    for (uint32_t seed = 1; seed <= 20; ++seed) {
        for (int kind = 0; kind < dionite::assets::kPropKindCount; ++kind) {
            for (int lod = 0; lod <= 2; ++lod) {
                const auto mesh = dionite::assets::buildMesh(
                    (dionite::assets::PropKind)kind, seed, lod);
                triangles += mesh.triangles;
                if (mesh.mesh.indices.empty()) {
                    std::printf("FAIL: empty mesh from the asset factory\n");
                    return 1;
                }
                ++meshes;
            }
        }
    }
    const double meshSeconds = secondsSince(meshStart);
    report("asset meshes", (double)meshes / std::max(1e-9, meshSeconds), "meshes/s", 40000.0);
    if (triangles <= 0) {
        std::printf("FAIL: asset factory produced no triangles\n");
        return 1;
    }

    // -- 4. Action catalogue scan (what the UI does each frame) -------------
    const int kScans = 2000;
    int enabled = 0;
    const auto scanStart = Clock::now();
    for (int i = 0; i < kScans; ++i) {
        for (int action = 0; action < rt.actionCount(); ++action) {
            GameRuntime::ActionState state;
            rt.actionState(action, 0, state);
            enabled += state.enabled ? 1 : 0;
        }
    }
    const double scanSeconds = secondsSince(scanStart);
    const double scans = (double)kScans * (double)rt.actionCount();
    report("action states", scans / std::max(1e-9, scanSeconds), "states/s", 2000000.0);

    // -- 5. Procedural recipe lookup ----------------------------------------
    const int kRecipes = 200000;
    double freq = 0.0;
    const auto recipeStart = Clock::now();
    for (int i = 0; i < kRecipes; ++i) {
        const auto recipe = dionite::audio::recipeFor(
            (dionite::audio::Sound)(1 + (i % ((int)dionite::audio::Sound::Count - 1))));
        freq += recipe.freqStart;
    }
    const double recipeSeconds = secondsSince(recipeStart);
    report("audio recipes", (double)kRecipes / std::max(1e-9, recipeSeconds), "lookups/s", 10000000.0);
    if (!(freq > 0.0)) {
        std::printf("FAIL: recipe lookup returned no frequencies\n");
        return 1;
    }

    rt.shutdown();

    if (!jsonPath.empty()) {
        std::FILE* f = std::fopen(jsonPath.c_str(), "wb");
        if (f) {
            std::fprintf(f, "{\n");
            for (size_t i = 0; i < g_results.size(); ++i) {
                const auto& r = g_results[i];
                std::fprintf(f,
                    "  \"%s\": { \"value\": %.3f, \"unit\": \"%s\", \"min\": %.1f, \"passed\": %s }%s\n",
                    r.name.c_str(), r.value, r.unit.c_str(), r.threshold,
                    r.passed ? "true" : "false", i + 1 == g_results.size() ? "" : ",");
            }
            std::fprintf(f, "}\n");
            std::fclose(f);
        }
    }

    int failures = 0;
    for (const auto& r : g_results) if (!r.passed) ++failures;
    std::printf("%s: %d/%d benchmarks pass\n", failures == 0 ? "BENCH PASS" : "BENCH FAIL",
                (int)g_results.size() - failures, (int)g_results.size());
    return failures == 0 ? 0 : 1;
}
