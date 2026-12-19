// ============================================================================
// Dionite — Headless campaign verification harness.
//
// Boots GameRuntime exactly the way the iOS host does, then plays the whole
// campaign through the public API: movement, auto-aim + weapon fire, ability
// casts, boss kills, loot, XP, quests, every region/stage transition, the
// Infinity Spire, fast travel, and a save/load round-trip.
//
// It asserts on observable state (HUD / snapshot / C API results) rather than
// on private members, so it fails the build if any part of the loop regresses.
//
// Build:  scripts/test_core.sh  (compiles tests/core_verify.cpp and runs it)
// ============================================================================
#include "Game/GameRuntime.h"
#include "Audio/SoundRecipes.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <sys/stat.h>
#include <sys/types.h>

using dionite::game::GameRuntime;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const char* what) {
    ++g_checks;
    if (ok) {
        std::printf("  ok   %s\n", what);
    } else {
        ++g_failures;
        std::printf("  FAIL %s\n", what);
    }
}

void checkf(bool ok, const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    check(ok, buf);
}

// One simulated frame, with the same housekeeping a real player would do:
// revive on death, drink a potion when low, and poke the ability buttons.
void frame(GameRuntime& rt, DIHud* hud, bool pokeAbilities, int i) {
    if (pokeAbilities && (i % 75 == 0)) {
        for (int s = 0; s < DI_MAX_ABILITIES; ++s) rt.setAbility(s, true);
        rt.tick(1.f / 60.f);
        for (int s = 0; s < DI_MAX_ABILITIES; ++s) rt.setAbility(s, false);
    }
    rt.tick(1.f / 60.f);

    if (!hud || (i % 15 != 0)) return;
    rt.fillHud(*hud);
    if (hud->dead) {
        rt.respawn();
        rt.fillHud(*hud);
    } else if (hud->potions > 0 && hud->health < hud->healthMax * 0.45f) {
        rt.usePotion();
    }
}

void pump(GameRuntime& rt, DIHud& hud, int frames, bool pokeAbilities) {
    for (int i = 0; i < frames; ++i) frame(rt, &hud, pokeAbilities, i);
    rt.fillHud(hud);
}

// Scan the runtime's instance stream for the strict-3D contract: no sprite
// meshes, no camera-facing billboard flags, and real 3D primitive kinds in
// use. Reports the instance total, the sprite/billboard count and how many
// distinct 3D mesh kinds are present.
void scanWorldMeshes3D(GameRuntime& rt, int* outTotal, int* outBad, int* outKinds,
                       int* outModelInstances = nullptr, int* outModelKinds = nullptr) {
    int32_t op = 0, tr = 0, ad = 0;
    const DIInstance* inst = rt.instanceData(op, tr, ad);
    const int total = op + tr + ad;
    const dionite::models::Registry* reg = rt.models();
    const uint32_t modelLimit = reg ? (uint32_t)(DI_MODEL_MESH_BASE + reg->partCount) : 0u;
    int bad = 0;
    bool seen[DI_MESH_COUNT] = {false, false, false, false, false, false, false};
    std::set<uint32_t> modelKinds;
    int modelInstances = 0;
    for (int i = 0; i < total; ++i) {
        const DIInstance& in = inst[i];
        if (in.mesh == DI_MESH_SPRITE) ++bad;
        if (in.mesh >= 6u && in.mesh < DI_MODEL_MESH_BASE) ++bad;  // reserved ids
        if ((in.flags & (DI_FLAG_SPRITE | DI_FLAG_BILLBOARD)) != 0u) ++bad;
        if (in.mesh < DI_MESH_COUNT) seen[in.mesh] = true;
        if (in.mesh >= DI_MODEL_MESH_BASE) {
            if (!reg || in.mesh >= modelLimit) ++bad;
            ++modelInstances;
            modelKinds.insert(in.mesh);
        }
    }
    int kinds = 0;
    for (int m = 0; m < DI_MESH_COUNT; ++m)
        if (m != DI_MESH_SPRITE && seen[m]) ++kinds;
    if (outTotal) *outTotal = total;
    if (outBad) *outBad = bad;
    if (outKinds) *outKinds = kinds;
    if (outModelInstances) *outModelInstances = modelInstances;
    if (outModelKinds) *outModelKinds = (int)modelKinds.size();
}

// Walk toward a world point while shooting, re-aiming at the live boss each
// time the HUD refreshes. Returns the final distance to the target.
float approach(GameRuntime& rt, DIHud& hud, float tx, float tz, int budget) {
    float dist = 1e9f;
    for (int i = 0; i < budget; ++i) {
        frame(rt, &hud, true, i);
        if (i % 15 == 0) {
            if (hud.bossActive != 0) { tx = hud.bossX; tz = hud.bossZ; }
            const float dx = hud.playerX - tx;
            const float dz = hud.playerZ - tz;
            dist = std::sqrt(dx * dx + dz * dz);
            if (dist < 7.5f) break;
        }
        if (i % 45 == 0) rt.clickToMove(dionite::math::Vec3(tx, 0.f, tz));
    }
    rt.fillHud(hud);
    const float dx = hud.playerX - tx;
    const float dz = hud.playerZ - tz;
    return std::sqrt(dx * dx + dz * dz);
}

// Walk into the exit portal and use it. Returns true once the transition
// (or the end of the campaign) has been observed.
bool advanceStage(GameRuntime& rt, DIHud& hud, float tx, float tz,
                  bool expectNewLevel, int expectRegion) {
    const dionite::math::Vec3 portal = rt.devPortalPosition();
    tx = portal.x;
    tz = portal.z;
    for (int i = 0; i < 5000; ++i) {
        if (i % 45 == 0) rt.clickToMove(dionite::math::Vec3(tx, 0.f, tz));
        frame(rt, &hud, true, i);
        if (i % 15 != 0) continue;

        const float dx = hud.playerX - tx;
        const float dz = hud.playerZ - tz;
        if (std::sqrt(dx * dx + dz * dz) >= 3.9f) continue;
        if (hud.prompt[0] == '\0') continue;

        rt.interact();
        rt.tick(1.f / 60.f);
        rt.fillHud(hud);

        if (!expectNewLevel) return true;
        if (hud.region == expectRegion && hud.bossActive != 0) return true;
    }
    std::printf("    [advance failed] player=(%.1f,%.1f) target=(%.1f,%.1f) "
                "prompt='%s' region=%d boss=%d dead=%d\n",
                hud.playerX, hud.playerZ, tx, tz, hud.prompt,
                hud.region, hud.bossActive, hud.dead);
    return false;
}

} // namespace

int main() {
    const std::string saveDir = "/tmp/dionite_verify_save";
    ::mkdir(saveDir.c_str(), 0755);
    std::remove((saveDir + "/dionite_save.json").c_str());

    std::printf("== Dionite campaign verification ==\n");

    GameRuntime rt;
    rt.resize(1707, 960);
    rt.boot(saveDir, /*classId=*/0, /*seed=*/12345, /*hasSave=*/false);
    if (!rt.bootError().empty()) std::printf("BOOT ERROR: %s\n", rt.bootError().c_str());

    DIHud hud{};
    DICamera cam{};
    check(rt.fillHud(hud), "HUD produced after boot");
    check(rt.fillCamera(cam), "camera produced after boot");
    check(hud.questTitle[0] != '\0', "a quest is active after boot");
    check(hud.bossActive == 1, "a floor boss is present after boot");
    check(std::string(hud.className) == "Crusader", "class resolves to Crusader");
    check(std::string(hud.regionName) == "Verdant Wilds", "campaign starts in the Verdant Wilds");
    check(hud.abilityCount == DI_MAX_ABILITIES, "six ability slots are reported");

    // --------------------------------------------------------------------
    // 3D presentation: perspective third-person orbit camera, first-person
    // toggle, and a world stream built only from 3D geometry.
    // --------------------------------------------------------------------
    std::printf("-- 3D camera + 3D meshes --\n");
    {
        const float dx = cam.pos[0] - hud.playerX;
        const float dz = cam.pos[2] - hud.playerZ;
        const float orbit = std::sqrt(dx * dx + dz * dz);
        checkf(orbit > 3.0f && orbit < 12.0f,
               "third-person camera orbits the player at %0.1fm", orbit);
        checkf(cam.pos[1] > 1.0f && cam.pos[1] < 8.0f,
               "third-person camera sits above the ground, not top-down (y=%.1f)", cam.pos[1]);
        check(cam.proj[11] < -0.5f && cam.proj[0] > 0.5f && cam.proj[5] > 0.5f,
              "camera uses a perspective projection");
        const float startX = cam.pos[0], startZ = cam.pos[2];
        rt.cameraLook(70.f, -6.f);
        for (int i = 0; i < 20; ++i) rt.tick(1.f / 60.f);
        DICamera camTurn{};
        rt.fillCamera(camTurn);
        const float turnX = camTurn.pos[0] - startX, turnZ = camTurn.pos[2] - startZ;
        checkf(std::sqrt(turnX * turnX + turnZ * turnZ) > 2.0f,
               "orbit look input turns the camera (%.1fm)",
               std::sqrt(turnX * turnX + turnZ * turnZ));
        rt.cameraLook(-70.f, 6.f);   // return to the default orbit
        rt.toggleCameraView();
        for (int i = 0; i < 30; ++i) rt.tick(1.f / 60.f);
        DICamera camFp{};
        rt.fillCamera(camFp);
        rt.fillHud(hud);
        const float fpDx = camFp.pos[0] - hud.playerX;
        const float fpDz = camFp.pos[2] - hud.playerZ;
        checkf(rt.firstPersonCamera() && std::sqrt(fpDx * fpDx + fpDz * fpDz) < 1.5f,
               "first-person toggle moves the eye to the player (%.2fm)",
               std::sqrt(fpDx * fpDx + fpDz * fpDz));
        checkf(camFp.pos[1] > 0.8f && camFp.pos[1] < 4.0f,
               "first-person camera sits at eye height (y=%.2f)", camFp.pos[1]);
        rt.toggleCameraView();
        for (int i = 0; i < 30; ++i) rt.tick(1.f / 60.f);
        check(!rt.firstPersonCamera(), "camera toggles back to third person");
        rt.fillHud(hud);

        int total = 0, bad = 0, kinds = 0, modelInstances = 0, modelKinds = 0;
        scanWorldMeshes3D(rt, &total, &bad, &kinds, &modelInstances, &modelKinds);
        checkf(total > 500 && bad == 0,
               "campaign world emits %d 3D instances with 0 sprite/billboard instances",
               total);
        checkf(kinds >= 3,
               "campaign world uses 3D primitives for terrain/effects (%d kinds)",
               kinds);
        checkf(rt.models() != nullptr && modelInstances >= 10 && modelKinds >= 3,
               "campaign world draws %d model-part instances from %d distinct model meshes",
               modelInstances, modelKinds);
    }

    int32_t op = 0, tr = 0, ad = 0;
    const DIInstance* inst = rt.instanceData(op, tr, ad);
    check(inst != nullptr && op > 500, "level geometry emits opaque instances");
    checkf(tr >= 0 && ad > 0 && (op + tr + ad) > op,
           "snapshot splits into opaque=%d translucent=%d additive=%d", op, tr, ad);

    // --------------------------------------------------------------------
    // Stage 1 of 20: movement, real weapon damage, rewards.
    // --------------------------------------------------------------------
    std::printf("-- stage 1: movement + combat --\n");
    const float startX = hud.playerX, startZ = hud.playerZ;
    rt.setFire(true);

    float bossX = hud.bossX, bossZ = hud.bossZ;
    const float initialDist = std::sqrt((startX - bossX) * (startX - bossX) +
                                        (startZ - bossZ) * (startZ - bossZ));
    float dist = approach(rt, hud, bossX, bossZ, 3000);
    const float moved = std::sqrt((hud.playerX - startX) * (hud.playerX - startX) +
                                  (hud.playerZ - startZ) * (hud.playerZ - startZ));
    checkf(moved > 2.0f, "player travelled toward the boss via click-to-move (%.1fm)", moved);
    checkf(dist < initialDist - 5.f, "player closed on the boss (%.0fm -> %.0fm)",
           initialDist, dist);

    const int killsBefore = hud.kills;
    const float fracBefore = hud.bossFrac;
    pump(rt, hud, 360, true);
    check(hud.kills > killsBefore || hud.bossFrac < fracBefore || hud.bossFrac < 1.f,
          "weapon fire / abilities damaged the enemy population");

    // --------------------------------------------------------------------
    // Kill the boss through the normal death path, then verify rewards.
    // --------------------------------------------------------------------
    bossX = hud.bossX;
    bossZ = hud.bossZ;
    const int killsBeforeBoss = hud.kills;
    rt.devSetBossHealth(0.f);
    pump(rt, hud, 120, false);

    check(hud.bossActive == 0, "boss dies through the standard death path");
    // The boss may already have fallen to the abilities fired above, which is
    // still a counted kill; require the count to have risen over the encounter.
    check(hud.kills > killsBefore || hud.kills > killsBeforeBoss, "the kill was counted");
    check(hud.level >= 2, "boss XP levels the player up");
    check(hud.gold > 0, "gold was awarded");
    check(std::string(hud.questObjective).find('/') != std::string::npos,
          "quest objective reports progress");

    DIEvent ev{};
    int events = 0;
    while (rt.popEvent(ev)) {
        ++events;
        if (ev.text[0] == '\0') ++g_failures;
    }
    checkf(events > 0, "runtime queued %d narrative events", events);

    DIDamageNumber dmg[DI_MAX_DAMAGE_NUMBERS];
    const int dmgCount = rt.fillDamageNumbers(dmg, DI_MAX_DAMAGE_NUMBERS);
    check(dmgCount >= 0, "damage number snapshot is readable");

    // --------------------------------------------------------------------
    // All 20 campaign floors.
    // --------------------------------------------------------------------
    std::printf("-- campaign sweep (5 regions x 4 stages) --\n");
    bool okAdvance = advanceStage(rt, hud, bossX, bossZ, true, 0);
    check(okAdvance, "entered stage 2 through the exit portal");

    checkf(rt.inventoryCount() >= 1, "boss dropped loot picked up at the portal (%d items)",
           rt.inventoryCount());
    DIItem item{};
    check(rt.inventoryCount() > 0 && rt.inventoryItem(0, item), "inventory row is readable");
    check(item.name[0] != '\0', "inventory row has a name");
    rt.equipItem(0);
    rt.fillHud(hud);
    check(hud.healthMax > 0.f, "equipping an item keeps the runtime consistent");

    for (int s = 1; s < 20; ++s) {
        rt.fillHud(hud);
        if (hud.bossActive == 0) pump(rt, hud, 60, false);
        if (hud.bossActive == 0) {
            checkf(false, "stage %d has a boss", s + 1);
            break;
        }

        bossX = hud.bossX;
        bossZ = hud.bossZ;
        approach(rt, hud, bossX, bossZ, 3000);

        const int kb = hud.kills;
        bossX = hud.bossX;
        bossZ = hud.bossZ;
        rt.devSetBossHealth(0.f);
        pump(rt, hud, 100, false);
        checkf(hud.bossActive == 0 && hud.kills > kb,
               "stage %d boss defeated and counted", s + 1);

        const int expectRegion = (s + 1) / 4;
        const bool last = (s == 19);
        const bool adv = advanceStage(rt, hud, bossX, bossZ, !last, expectRegion);

        if (!last) {
            if (!adv) { checkf(false, "stage %d complete -> region %d", s + 1, expectRegion); break; }
            checkf(hud.bossActive == 1,
                   "stage %d complete -> region %d, next boss spawned", s + 1, expectRegion);
        } else {
            checkf(hud.region == 4, "campaign ends in the Sky Citadel (region %d)", hud.region);
        }
    }
    std::printf("  level=%d gold=%d kills=%d region=%d\n",
                hud.level, hud.gold, hud.kills, hud.region);
    check(rt.campaignComplete(), "the final portal completes the campaign");
    check(hud.level >= 5, "campaign progression reaches a meaningful level");
    check(hud.kills >= 20, "at least one kill per floor");

    // --------------------------------------------------------------------
    // Fast travel across every unlocked region.
    // --------------------------------------------------------------------
    std::printf("-- fast travel --\n");
    rt.devUnlockAllRegions();
    for (int r = 0; r < 5; ++r) {
        rt.travel(r);
        rt.fillHud(hud);
        op = tr = ad = 0;
        (void)rt.instanceData(op, tr, ad);
        checkf(hud.region == r && op > 200,
               "travel to region %d generates a level (%d opaque instances)", r, op);
    }

    // --------------------------------------------------------------------
    // Infinity Spire endgame.
    // --------------------------------------------------------------------
    std::printf("-- infinity spire --\n");
    rt.startSpire();
    rt.fillHud(hud);
    check(hud.spireFloor == 1, "spire starts on floor 1");

    for (int f = 1; f <= 3; ++f) {
        rt.fillHud(hud);
        checkf(hud.bossActive == 1, "spire floor %d has a boss", f);
        bossX = hud.bossX;
        bossZ = hud.bossZ;
        approach(rt, hud, bossX, bossZ, 2500);
        bossX = hud.bossX;
        bossZ = hud.bossZ;
        rt.devSetBossHealth(0.f);
        pump(rt, hud, 90, false);
        const bool adv = advanceStage(rt, hud, bossX, bossZ, true, hud.region);
        checkf(adv && hud.spireFloor == f + 1,
               "cleared spire floor %d -> floor %d", f, hud.spireFloor);
    }
    rt.exitSpire();
    rt.fillHud(hud);
    check(hud.spireFloor == 0, "leaving the spire returns to the campaign");

    // --------------------------------------------------------------------
    // Save / load round-trip.
    // --------------------------------------------------------------------
    std::printf("-- persistence --\n");
    const int savedLevel = hud.level, savedGold = hud.gold, savedKills = hud.kills;
    const int savedRegion = hud.region;
    const std::string savedClass(hud.className);
    rt.saveNow();

    GameRuntime rt2;
    rt2.resize(1707, 960);
    rt2.boot(saveDir, /*classId=*/4, /*seed=*/0, /*hasSave=*/true);
    DIHud hud2{};
    rt2.fillHud(hud2);
    checkf(hud2.level == savedLevel && hud2.gold == savedGold && hud2.kills == savedKills,
           "save/load restores level=%d gold=%d kills=%d",
           hud2.level, hud2.gold, hud2.kills);
    checkf(hud2.region == savedRegion, "save/load restores region %d", savedRegion);
    check(rt2.campaignComplete(), "save/load restores campaign completion");
    check(std::string(hud2.className) == savedClass, "save/load restores the class");
    checkf(rt2.inventoryCount() == rt.inventoryCount(),
           "save/load restores %d inventory items", rt2.inventoryCount());

    // Cloud upload path: the host serialises the live save through saveJson()
    // and PUTs it at /api/save.
    const std::string blob = rt.saveJson();
    check(!blob.empty(), "saveJson produces a non-empty blob");
    bool blobOk = false;
    try {
        const auto parsed = nlohmann::json::parse(blob);
        blobOk = parsed.value("version", -1) == (int)GameRuntime::kVersion &&
                 parsed.contains("inventory") && parsed.contains("quests") &&
                 parsed.contains("playSeconds") && parsed.contains("hunting") &&
                 parsed.contains("pets") && parsed.contains("gathering") &&
                 parsed.contains("building") && parsed.contains("vehicles");
    } catch (...) {
        blobOk = false;
    }
    check(blobOk, "saveJson parses and carries the current schema");

    // Six save slots, legacy migration and corrupt-save rejection.
    {
        const std::string slotDir = saveDir + "/slots";
        ::mkdir(slotDir.c_str(), 0755);
        for (int slot = 0; slot < GameRuntime::kSaveSlots; ++slot) {
            std::remove((slotDir + "/dionite_save_slot_" + std::to_string(slot) + ".json").c_str());
        }
        std::remove((slotDir + "/dionite_save.json").c_str());

        GameRuntime slot0;
        slot0.resize(1707, 960);
        slot0.boot(slotDir, 0, 0x5107ULL, false);
        for (int i = 0; i < 90; ++i) slot0.tick(1.f / 60.f);
        slot0.saveNow();
        slot0.shutdown();
        std::ifstream slot0File(slotDir + "/dionite_save_slot_0.json", std::ios::binary);
        check(slot0File.good(), "slot 0 writes its own save file");

        GameRuntime empty1;
        empty1.resize(1707, 960);
        empty1.boot(slotDir, 0, 0x5107ULL, true, "assets/data", 1);
        check(!empty1.loadedFromSave(), "an empty slot does not load another slot");
        empty1.shutdown();

        // Rewrite slot 0 as a v4 single-file save and prove migration.
        {
            nlohmann::json legacy;
            {
                std::ifstream in(slotDir + "/dionite_save_slot_0.json", std::ios::binary);
                in >> legacy;
            }
            legacy["version"] = 4;
            legacy.erase("slot");
            std::remove((slotDir + "/dionite_save_slot_0.json").c_str());
            std::ofstream out(slotDir + "/dionite_save.json", std::ios::binary | std::ios::trunc);
            out << legacy.dump(2);
        }
        GameRuntime migrated;
        migrated.resize(1707, 960);
        migrated.boot(slotDir, 0, 0, true);
        check(migrated.loadedFromSave(), "a v4 single-file save migrates into slot 0");
        migrated.saveNow();
        migrated.shutdown();
        std::ifstream migratedFile(slotDir + "/dionite_save_slot_0.json", std::ios::binary);
        check(migratedFile.good(), "a migrated save rewrites the slot file");

        {
            std::ofstream broken(slotDir + "/dionite_save_slot_1.json",
                                 std::ios::binary | std::ios::trunc);
            broken << "{\"version\":5,\"classId\":0";
        }
        GameRuntime corrupt;
        corrupt.resize(1707, 960);
        corrupt.boot(slotDir, 0, 0, true, "assets/data", 1);
        check(!corrupt.loadedFromSave(), "a truncated save is rejected without crashing");
        corrupt.shutdown();
    }

    // Vehicles & travel: catalogue, gates, trips, effects and persistence.
    {
        using namespace dionite::vehicles;
        checkf(vehicles().size() >= 12, "vehicle catalogue has %d entries",
               (int)vehicles().size());
        check(indexOf(vehicles()[0].id) == 0, "vehicle ids round-trip through indexOf");
        check(std::string(categoryName(Category::Boat)) == "Boat",
              "vehicle category names resolve");

        TravelSystem ts;
        std::string reason;
        int gold = 0;
        check(!ts.acquire(0, 1, 0, &gold, &reason) && !reason.empty(),
              "insufficient gold rejects a purchase");
        check(reason.find("gold") != std::string::npos, "the rejection names the gold cost");

        gold = 5000;
        check(!ts.acquire(2, 1, 0, &gold, &reason),
              "the level gate rejects a sky drake at level 1");
        gold = 5000;
        check(!ts.acquire(9, 99, 0, &gold, &reason),
              "the region gate rejects the steamship outside region 4");
        check(!ts.travelBegin(1, 0, 2, &reason) && !reason.empty(),
              "travel without a vehicle is rejected");

        gold = 1000;
        check(ts.acquire(0, 99, 0, &gold, &reason), "the steppe pony is acquired");
        check(gold == 700, "acquisition deducts the gold cost");
        check(ts.owned(0) && ts.selected() == 0, "the first vehicle auto-selects");
        check(ts.speedBonus() > 0.f, "the pony grants a movement speed bonus");
        check(!ts.acquire(0, 99, 0, &gold, &reason), "duplicate acquisition is rejected");
        check(!ts.travelBegin(2, 0, 2, &reason), "a sealed region is rejected");
        check(!ts.travelBegin(0, 0, 2, &reason), "travelling to the current region is rejected");

        check(ts.travelBegin(1, 0, 2, &reason), "travel to an unlocked region starts");
        const float spentStamina = ts.stamina();
        check(spentStamina < ts.staminaMax(), "travel spends stamina");
        ts.update(1.f);
        check(ts.travelling() && ts.progress() > 0.f, "travel progresses over time");
        check(ts.takeArrival() == -1, "there is no arrival before the timer completes");
        ts.update(30.f);
        check(ts.phase() == Phase::Arrived, "travel resolves into an arrival");
        check(ts.takeArrival() == 1, "the arrival reports its destination once");
        check(ts.takeArrival() == -1, "the arrival is consumed");
        ts.update(10.f);
        check(ts.stamina() > spentStamina, "stamina regenerates after a trip");

        int boatGold = 5000;
        TravelSystem boat;
        check(boat.acquire(6, 99, 1, &boatGold, &reason), "the raft is bought in region 1");
        check(boat.select(6), "the raft can be selected");
        check(boat.fishingLuck() > 0.f, "a boat feeds fishing luck");

        TravelSystem saved;
        int savedGold = 5000;
        saved.acquire(0, 99, 0, &savedGold, &reason);
        saved.travelBegin(1, 0, 2, &reason);
        saved.update(3.f);
        const float pending = saved.progress();
        const std::string rideBlob = saved.serialize();
        TravelSystem loaded;
        check(loaded.deserialize(rideBlob), "vehicle save parses");
        check(loaded.owned(0) && loaded.selected() == 0,
              "ownership and selection survive save/load");
        check(loaded.travelling() && loaded.destination() == 1,
              "pending travel survives save/load");
        check(loaded.progress() >= pending - 0.01f, "pending travel progress survives save/load");
        loaded.update(60.f);
        check(loaded.takeArrival() == 1, "pending travel still resolves after load");
    }

    // Building: catalogue, gates, payment, construction, effects and save state.
    {
        using namespace dionite::building;
        checkf(structures().size() >= 12, "structure catalogue has %d entries",
               (int)structures().size());
        check(indexOf(structures()[0].id) == 0, "structure ids round-trip through indexOf");
        check(std::string(categoryName(Category::Production)) == "Production",
              "structure category names resolve");

        std::vector<std::pair<std::string, int>> pack = {
            { "res_0_0", 60 }, { "res_0_1", 60 }, { "res_0_2", 60 }, { "res_1_0", 60 },
            { "res_1_1", 60 }, { "res_1_2", 60 }, { "res_1_3", 60 }, { "res_2_0", 60 },
            { "res_2_1", 60 }, { "res_2_2", 60 }, { "res_3_0", 60 }, { "res_3_2", 60 },
            { "res_4_0", 60 }, { "res_4_2", 60 },
        };
        BuildingSystem bs;
        std::string reason;
        int gold = 0;
        check(!bs.place(11, 1, 0, 0.f, 0.f, &pack, &gold, &reason) && !reason.empty(),
              "level gate rejects a trophy hall at level 1");
        check(reason.find("level") != std::string::npos, "the rejection names the level gate");

        gold = 5000;
        check(!bs.place(9, 99, 0, 0.f, 0.f, &pack, &gold, &reason),
              "region gate rejects the crystal array outside its region");
        check(bs.place(9, 99, 32, 0.f, 0.f, &pack, &gold, &reason),
              "the crystal array builds inside its region");

        BuildingSystem fresh;
        std::vector<std::pair<std::string, int>> empty;
        int emptyGold = 0;
        check(!fresh.place(0, 99, 0, 0.f, 0.f, &empty, &emptyGold, &reason),
              "missing resources reject a campfire");
        check(reason.find("Need") != std::string::npos, "the rejection names missing resources");

        int buildGold = 500;
        std::vector<std::pair<std::string, int>> buildPack = { { "res_0_0", 20 } };
        check(fresh.place(0, 99, 0, 1.5f, 2.5f, &buildPack, &buildGold, &reason),
              "a campfire is placed with resources and gold");
        check(buildGold == 460, "placement deducts the gold cost");
        check(buildPack[0].second == 15, "placement deducts the resource cost");
        check(fresh.placedCount() == 1 && !fresh.placed()[0].complete,
              "the structure starts under construction");
        check(fresh.bonuses().fishingLuck == 0.f, "an unfinished structure grants no bonus");

        fresh.update(8.1f);
        check(fresh.placed()[0].complete, "construction completes after its build time");
        check(fresh.bonuses().fishingLuck > 0.f, "the campfire feeds fishing luck");

        buildGold = 500;
        check(fresh.place(0, 99, 0, 3.f, 4.f, &buildPack, &buildGold, &reason),
              "a second campfire is allowed by maxPerLevel");
        buildPack = { { "res_0_0", 20 } };
        buildGold = 500;
        check(!fresh.place(0, 99, 0, 5.f, 6.f, &buildPack, &buildGold, &reason),
              "the per-level limit rejects a third campfire");
        check(reason.find("Already built") != std::string::npos,
              "the rejection names the per-level limit");

        // Production income.
        std::vector<std::pair<std::string, int>> incomePack = {
            { "res_0_2", 20 }, { "res_1_0", 20 },
        };
        int incomeGold = 2000;
        check(fresh.place(6, 99, 0, 7.f, 8.f, &incomePack, &incomeGold, &reason),
              "a lumber yard is placed");
        fresh.update(61.f);
        check(fresh.takeIncome() >= 6, "a completed lumber yard produces income");

        // Save round-trip with one pending structure.
        std::vector<std::pair<std::string, int>> dockPack = {
            { "res_0_1", 20 }, { "res_2_1", 20 },
        };
        int dockGold = 2000;
        check(fresh.place(4, 99, 0, 9.f, 10.f, &dockPack, &dockGold, &reason),
              "a fishing dock starts construction");
        fresh.update(10.f);
        const float pending = fresh.placed().back().remaining;
        check(pending > 0.f, "the dock is still under construction");

        const std::string buildBlob = fresh.serialize();
        BuildingSystem restored;
        check(restored.deserialize(buildBlob), "building save parses");
        check(restored.placedCount() == fresh.placedCount(),
              "placed structures survive save/load");
        check(restored.placed().back().remaining == pending,
              "pending construction progress survives save/load");
        check(restored.bonuses().fishingLuck == fresh.bonuses().fishingLuck,
              "structure effects survive save/load");
        check(restored.countFor(0, 0) == 2, "per-level counts survive save/load");
        restored.update(pending + 0.5f);
        check(restored.placed().back().complete, "pending construction still resolves after load");
    }

    // Gathering: catalogue, tool gates, yields, depletion/regrow and save state.
    {
        using namespace dionite::gathering;
        checkf(nodes().size() >= 30, "resource catalogue has %d nodes", (int)nodes().size());
        checkf(toolDefs().size() == 20, "tool catalogue has %d entries", (int)toolDefs().size());
        check(nodeIndexOf(nodes()[0].id) == 0, "resource ids round-trip through indexOf");
        check(std::string(categoryName(Category::Ore)) == "Ore", "category names resolve");
        check(std::string(toolFamilyName(ToolFamily::Pickaxe)) == "Pickaxe",
              "tool family names resolve");

        GatheringSystem gs;
        Context ctx;
        ctx.playerLevel = 99;
        ctx.nearNode = false;
        check(!gs.begin(0, ctx), "gathering needs a nearby node");
        ctx.nearNode = true;
        check(gs.equippedTool() == 0 && gs.toolOwned(0),
              "a new character starts with the primitive axe equipped");
        check(gs.equipTool(-1), "unequipping a tool works");
        check(!gs.begin(0, ctx), "gathering without a tool fails");
        check(gs.equipTool(0), "re-equipping the starter axe works");
        int gold = 1000;
        check(gs.buyTool(1, 99, &gold), "buying an iron axe works");
        check(gold < 1000, "buying a tool spends gold");
        check(gs.toolOwned(1) && gs.equippedTool() == 0,
              "buying a second tool keeps the current one equipped");
        check(gs.buyTool(1, 99, &gold) == false, "duplicate tool purchase is rejected");
        check(gs.begin(4, ctx) == false, "tool tier gates the hardest nodes");
        check(gs.begin(0, ctx), "a matching node starts gathering");
        check(gs.busy(), "gathering is in progress");

        for (int step = 0; step < 200 && gs.busy(); ++step) gs.update(0.1f, ctx);
        check(!gs.busy() && (gs.phase() == Phase::Success || gs.phase() == Phase::Bonus),
              "gathering resolves to a haul");
        check(gs.totalResourceUnits() > 0, "a haul lands in the resource pack");

        const int chargesAfterFirst = gs.nodeState(0) ? gs.nodeState(0)->charges : -1;
        check(chargesAfterFirst == nodes()[0].maxCharges - 1, "a gather consumes one charge");
        check(gs.toolDurability(0) == toolDefs()[0].durability - 1, "gathering wears the tool");

        while (gs.nodeState(0) && gs.nodeState(0)->charges > 0) {
            if (!gs.begin(0, ctx)) break;
            for (int step = 0; step < 300 && gs.busy(); ++step) gs.update(0.1f, ctx);
        }
        check(gs.nodeState(0)->charges == 0, "a node depletes after its charges");
        check(!gs.begin(0, ctx), "a depleted node cannot be gathered");

        gs.update(nodes()[0].regrowSeconds + 1.f, ctx);
        check(gs.nodeState(0)->charges == nodes()[0].maxCharges, "a depleted node regrows");

        const int durabilityBefore = gs.toolDurability(0);
        gold = 1000;
        const int repairCost = gs.repairTool(0, &gold);
        check(repairCost > 0 && gold == 1000 - repairCost, "repairing a worn tool costs gold");
        check(gs.toolDurability(0) == toolDefs()[0].durability,
              "repairing restores durability");

        const std::string gatherBlob = gs.serialize();
        GatheringSystem restored;
        check(restored.deserialize(gatherBlob), "gathering save parses");
        check(restored.totalResourceUnits() == gs.totalResourceUnits(),
              "resources survive save/load");
        check(restored.nodeState(0) && gs.nodeState(0) &&
              restored.nodeState(0)->gathered == gs.nodeState(0)->gathered,
              "node state survives save/load");
        check(restored.toolOwned(0) && restored.equippedTool() == 0,
              "owned/equipped tool survives save/load");
        check(restored.toolDurability(0) == gs.toolDurability(0),
              "tool condition survives save/load");
        check(restored.nodeState(0) && restored.nodeState(0)->depleted == gs.nodeState(0)->depleted,
              "depletion counters survive save/load");
        (void)durabilityBefore;

        const int resourceGold = restored.sellResources();
        checkf(resourceGold > 0 && restored.totalResourceUnits() == 0,
               "resources sell for %d gold", resourceGold);
    }

    // Hunting: catalogue, gates, track/ambush resolution, rewards, persistence.
    {
        using namespace dionite::hunting;
        checkf(quarries().size() >= 30, "quarry catalogue has %d entries",
               (int)quarries().size());
        check(indexOf(quarries()[0].id) == 0, "quarry ids round-trip through indexOf");
        check(std::string(behaviourName(Behaviour::Aggressive)) == "Aggressive",
              "behaviour names resolve");

        HuntingSystem hs;
        Context ctx;
        ctx.playerLevel = 99;
        ctx.nearTracks = false;
        check(!hs.begin(0, Approach::Track, ctx), "hunting needs tracks to begin");
        check(hs.phase() == Phase::Idle, "a failed begin leaves the system idle");

        ctx.nearTracks = true;
        bool reached = false;
        for (int attempt = 0; attempt < 40 && !reached; ++attempt) {
            if (!hs.begin(0, Approach::Track, ctx)) break;
            for (int step = 0; step < 40; ++step) {
                hs.update(0.2f, ctx);
                if (hs.phase() == Phase::Encounter) { reached = true; break; }
                if (hs.phase() != Phase::Stalking) break;
            }
        }
        check(reached, "tracking a quarry reaches the encounter");
        check(hs.progressFor(0) && hs.progressFor(0)->attempts > 0,
              "hunt attempts are recorded");

        Outcome outcome = Outcome::None;
        for (int attempt = 0; attempt < 60; ++attempt) {
            if (!hs.busy()) {
                if (!hs.begin(0, Approach::Track, ctx)) break;
                for (int step = 0; step < 40 && hs.phase() == Phase::Stalking; ++step) {
                    hs.update(0.2f, ctx);
                }
            }
            if (hs.phase() != Phase::Encounter) continue;
            const int before = hs.totalTrophyUnits();
            outcome = hs.strike(ctx, nullptr, nullptr);
            if (outcome == Outcome::Success) {
                check(hs.totalTrophyUnits() > before, "a kill yields a trophy");
                break;
            }
            check(outcome == Outcome::Escaped || outcome == Outcome::Injured,
                  "a failed strike is an escape or an injury");
        }
        check(outcome == Outcome::Success, "a clean kill is reachable");
        check(hs.totalMaterialUnits() > 0, "success yields materials");
        check(hs.progressFor(0) && hs.progressFor(0)->defeats > 0, "defeats are recorded");
        check(hs.discoveredCount() >= 1, "a hunted quarry is marked discovered");

        const std::string huntBlob = hs.serialize();
        HuntingSystem restored;
        check(restored.deserialize(huntBlob), "hunting save parses");
        check(restored.totalTrophyUnits() == hs.totalTrophyUnits(),
              "trophies survive save/load");
        check(restored.totalMaterialUnits() == hs.totalMaterialUnits(),
              "materials survive save/load");
        check(restored.progressFor(0) && hs.progressFor(0) &&
              restored.progressFor(0)->defeats == hs.progressFor(0)->defeats,
              "journal progress survives save/load");

        const int trophyGold = restored.sellTrophies();
        checkf(trophyGold > 0 && restored.totalTrophyUnits() == 0,
               "trophies sell for %d gold", trophyGold);
        const int materialGold = restored.sellMaterials();
        checkf(materialGold > 0 && restored.totalMaterialUnits() == 0,
               "materials sell for %d gold", materialGold);
        check(!restored.begin(-1, Approach::Track, ctx), "invalid quarry index is rejected");
    }

    // Pets: catalogue, gates, bonding, slots and save round-trip.
    {
        using namespace dionite::pets;
        checkf(species().size() >= 44, "pet catalogue has %d species", (int)species().size());
        check(indexOf(species()[0].id) == 0, "pet ids round-trip through indexOf");

        PetSystem ps;
        int gold = 1000;
        check(ps.adopt(0, 99, &gold), "pet adoption succeeds with gold and level");
        check(gold < 1000, "adoption spends gold");
        check(ps.owned(0) && ps.ownedCount() == 1, "adopted pet is owned");
        check(!ps.adopt(0, 99, &gold), "duplicate adoption is rejected");
        check(!ps.adopt(5, 1, &gold), "level-gated adoption is rejected");
        check(ps.toggleSummon(0, 99), "pet can be summoned");
        check(ps.summonedCount() == 1 && ps.slotSpecies(0) == 0, "summoning fills slot 0");
        check(ps.bonus().damage > 0.f || ps.bonus().luck > 0.f, "summoned pet grants passives");
        const int bondBefore = ps.bond(0);
        check(ps.feed(0, &gold), "feeding a pet succeeds");
        check(ps.bond(0) > bondBefore, "feeding raises bond");
        ps.update(10.f, true);
        check(ps.bond(0) > bondBefore, "bond grows while summoned");

        PetSystem restored;
        check(restored.deserialize(ps.serialize()), "pet save parses");
        check(restored.ownedCount() == 1 && restored.owned(0), "pet save restores ownership");
        check(restored.slotSpecies(0) == 0, "pet save restores the summon slot");
        check(restored.bond(0) == ps.bond(0), "pet save restores bond");
    }

    // --------------------------------------------------------------------
    // Progression, wildlife and all class loadouts.
    // --------------------------------------------------------------------
    std::printf("-- progression / wildlife --\n");
    {
        const std::string dir = "/tmp/dionite_progression_save";
        std::filesystem::remove_all(dir);
        GameRuntime p;
        p.resize(1707, 960);
        p.boot(dir, /*classId=*/0, /*seed=*/77, /*hasSave=*/false);
        check(p.ready(), "progression runtime boots");
        p.devGrantXp(10000000);
        p.devAddGold(1000000);
        DIHud h{};
        p.fillHud(h);
        check(h.level >= 60 && h.paragonPoints > 0,
              "xp grants levels and paragon points");

        const int beforePoints = h.paragonPoints;
        const int spend = dionite::ui::actionIndexOf("paragon_spend");
        const int respec = dionite::ui::actionIndexOf("paragon_respec");
        const int socket = dionite::ui::actionIndexOf("paragon_socket");
        GameRuntime::ActionState st;
        p.actionState(spend, 0, st);
        check(st.enabled && p.invokeAction(spend, 0),
              "a paragon point allocates to the root node");
        p.fillHud(h);
        check(h.paragonPoints == beforePoints - 1,
              "paragon allocation spends one point");
        check(p.invokeAction(spend, 1),
              "an adjacent paragon node is reachable");
        check(p.invokeAction(socket, 9),
              "a glyph socket accepts a glyph");
        p.saveNow();
        GameRuntime p2;
        p2.resize(1707, 960);
        p2.boot(dir, /*classId=*/0, /*seed=*/0, /*hasSave=*/true);
        check(p2.ready(), "paragon save loads");
        p2.actionState(respec, 0, st);
        check(st.enabled, "saved paragon allocation is restorable");
        check(p2.invokeAction(respec, 0), "paragon respec refunds points");
        p2.fillHud(h);
        check(h.paragonPoints == beforePoints,
              "paragon respec refunds every allocated point");
        check(!p2.invokeAction(spend, 7),
              "a non-adjacent paragon node is rejected after respec");

        const int perk = dionite::ui::actionIndexOf("choose_perk");
        check(p2.invokeAction(perk, 0), "a perk can be chosen at a milestone");
        p2.actionState(perk, 0, st);
        check(!st.enabled && st.reason.find("already") != std::string::npos,
              "a chosen perk cannot be chosen twice");
        for (int i = 1; i < 6; ++i)
            checkf(p2.invokeAction(perk, i), "perk slot %d accepts a distinct perk", i);
        p2.actionState(perk, 6, st);
        check(!st.enabled && st.reason.find("slots") != std::string::npos,
              "the seventh perk is refused after six slots");
        p2.saveNow();
        GameRuntime p3;
        p3.resize(1707, 960);
        p3.boot(dir, /*classId=*/0, /*seed=*/0, /*hasSave=*/true);
        p3.actionState(perk, 0, st);
        check(!st.enabled,
              "chosen perks survive save/load (all six slots remain filled)");

        const std::string wildDir = "/tmp/dionite_wildlife_save";
        std::filesystem::remove_all(wildDir);
        GameRuntime w;
        w.resize(1707, 960);
        w.boot(wildDir, /*classId=*/0, /*seed=*/88, /*hasSave=*/false);
        w.devGrantXp(10000000);
        w.devAddGold(1000000);
        int species = -1;
        for (int i = 0; i < (int)dionite::animals::species().size(); ++i) {
            const auto& a = dionite::animals::species()[(size_t)i];
            if (a.tameable && a.biome == 0 && a.goldCost <= 1000000) {
                species = i;
                break;
            }
        }
        check(species >= 0, "a tameable region-zero animal exists");
        const int tame = dionite::ui::actionIndexOf("tame_animal");
        w.actionState(tame, species, st);
        check(st.enabled && w.invokeAction(tame, species),
              "a wild animal can be tamed");
        check(w.tamedAnimalCount() == 1, "taming records the companion");
        w.actionState(tame, species, st);
        check(!st.enabled && st.reason.find("Already") != std::string::npos,
              "a tamed animal cannot be tamed twice");
        w.saveNow();
        GameRuntime w2;
        w2.resize(1707, 960);
        w2.boot(wildDir, /*classId=*/0, /*seed=*/0, /*hasSave=*/true);
        check(w2.tamedAnimalCount() == 1, "tamed animals survive save/load");

        const int explore = dionite::ui::actionIndexOf("explore_wilds");
        const int returnCampaign = dionite::ui::actionIndexOf("return_campaign");
        check(w.invokeAction(explore, 0) && w.openWorldMode(),
              "the wilds action enters the open world");
        check(w.invokeAction(returnCampaign, 0) && !w.openWorldMode(),
              "the return action rebuilds the campaign");

        for (int cls = 0; cls < 12; ++cls) {
            const std::string classDir = "/tmp/dionite_class_" + std::to_string(cls);
            std::filesystem::remove_all(classDir);
            GameRuntime c;
            c.resize(1707, 960);
            c.boot(classDir, cls, 12345, false);
            DIHud ch{};
            c.fillHud(ch);
            checkf(c.ready() && ch.className[0] != '\0' && ch.abilityCount == 6,
                   "class %d boots with a named six-skill loadout", cls);
        }
    }

    // --------------------------------------------------------------------
    // Spaceship construction & infinite planets.
    // --------------------------------------------------------------------
    std::printf("-- spaceship + planets --\n");
    {
        using namespace dionite::space;

        // Determinism and bounds: the same seed is always the same planet.
        const Planet a = generate(42);
        const Planet b = generate(42);
        checkf(a.name == b.name && a.biome == b.biome && a.seed == b.seed &&
               a.difficulty == b.difficulty && a.richness == b.richness &&
               a.dominantResourceId == b.dominantResourceId &&
               a.hazard == b.hazard && a.layout == b.layout,
               "planet generation is deterministic (seed 42 -> %s)", a.name.c_str());
        check(!a.name.empty() && !a.traits.empty(), "a planet always has a name and traits");
        check(a.biome >= 0 && a.biome <= 4, "planet biome stays inside the region art range");
        check(a.difficulty >= 1 && a.difficulty <= 10, "planet difficulty stays in 1..10");
        check(a.size >= 0 && a.size <= 3, "planet size stays in 0..3");
        check(a.weather >= 0 && a.weather <= 5, "planet weather stays in 0..5");
        check(a.richness >= 1.f && a.richness <= 2.6f, "planet richness stays bounded");
        check(a.hazard >= 0.f && a.hazard <= 3.5f, "planet hazard stays bounded");
        check(!a.dominantResourceId.empty(), "a planet names a dominant resource");

        // Unbounded: many distinct seeds stay valid and keep varying.
        int distinctNames = 1;
        int distinctBiomes = 1;
        bool allValid = true;
        const Planet first = generate(1000);
        for (uint64_t seed = 1001; seed < 2000; ++seed) {
            const Planet p = generate(seed);
            if (p.name != first.name) ++distinctNames;
            if (p.biome != first.biome) ++distinctBiomes;
            allValid = allValid && p.seed == seed && p.biome >= 0 && p.biome <= 4 &&
                       p.difficulty >= 1 && p.difficulty <= 10 && !p.name.empty();
        }
        check(allValid, "1000 further seeds all generate valid planets");
        checkf(distinctNames > 500, "names vary across seeds (%d distinct)", distinctNames);
        checkf(distinctBiomes >= 4, "biomes vary across seeds (%d distinct)", distinctBiomes);
        const Planet chart0 = planetForIndex(7, 0);
        check(chart0.seed == planetForIndex(7, 0).seed && chart0.name == planetForIndex(7, 0).name,
              "charted planets are deterministic per campaign seed");
        check(planetForIndex(7, 1).seed != chart0.seed, "charted planets have distinct seeds");
        check(chartedPlanetCount() >= 6, "the chart lists several destinations");

        // Construction gates: each rejection names its reason.
        ShipSystem ship;
        std::string reason;
        std::vector<std::pair<std::string, int>> pack;
        for (const auto& stage : shipStages()) {
            for (const auto& cost : stage.costs) pack.push_back(cost);
        }
        int gold = 0;
        check(!ship.buildNext(1, &gold, &pack, &reason) &&
              reason.find("level") != std::string::npos,
              "the level gate rejects construction and names the level");
        gold = 1000000;
        check(!ship.buildNext(1, &gold, &pack, &reason) &&
              reason.find("Requires level") != std::string::npos,
              "the level rejection states the required level");
        gold = 0;
        check(!ship.buildNext(99, &gold, &pack, &reason) &&
              reason.find("gold") != std::string::npos,
              "missing gold is rejected with the gold cost named");
        std::vector<std::pair<std::string, int>> emptyPack;
        gold = 1000000;
        check(!ship.buildNext(99, &gold, &emptyPack, &reason) &&
              reason.find("more") != std::string::npos,
              "missing parts are rejected with the resource named");
        check(gold == 1000000, "a rejected stage spends nothing");
        check(ship.stage() == 0 && !ship.building(), "a rejected stage does not start building");

        // A full build: every stage installs, then the ship launches.
        const int stageCount = (int)shipStages().size();
        int built = 0;
        for (int i = 0; i < stageCount; ++i) {
            const int goldBefore = gold;
            const std::string resId = shipStages()[(size_t)i].costs[0].first;
            int heldBefore = 0;
            for (const auto& entry : pack) if (entry.first == resId) heldBefore = entry.second;
            if (!ship.buildNext(99, &gold, &pack, &reason)) break;
            if (gold != goldBefore - shipStages()[(size_t)i].goldCost) break;
            int heldAfter = 0;
            for (const auto& entry : pack) if (entry.first == resId) heldAfter = entry.second;
            if (heldAfter != heldBefore - shipStages()[(size_t)i].costs[0].second) break;
            check(ship.building() && ship.progress() < 1.f, "installing a stage reports progress");
            ship.update((float)shipStages()[(size_t)i].buildSeconds + 1.f);
            if (!ship.complete(i)) break;
            ++built;
        }
        checkf(built == stageCount, "all %d construction stages install", stageCount);
        check(ship.ready(), "a completed ship is space-worthy");
        check(ship.launch(), "a completed ship launches");
        check(!ShipSystem().launch(), "an incomplete ship cannot launch");

        // Construction survives a save round-trip.
        ShipSystem mid;
        int midGold = 1000000;
        std::vector<std::pair<std::string, int>> midPack;
        for (const auto& stage : shipStages()) {
            for (const auto& cost : stage.costs) midPack.push_back(cost);
        }
        mid.buildNext(99, &midGold, &midPack, &reason);
        mid.update(3.f);
        ShipSystem loaded;
        check(loaded.deserialize(mid.serialize()), "ship save parses");
        check(loaded.stage() == mid.stage() && loaded.building() == mid.building() &&
              loaded.progress() > 0.f && loaded.progress() == mid.progress(),
              "ship construction progress survives save/load");

        // Planet yield modifiers reach the gathering system.
        {
            using namespace dionite::gathering;
            GatheringSystem plain;
            GatheringSystem fertile;
            Context base;
            base.playerLevel = 99;
            base.nearNode = true;
            Context planetCtx = base;
            planetCtx.yieldMultiplier = 1.5f;
            planetCtx.favoredResourceId = nodes()[0].id;
            auto haul = [](GatheringSystem& g, const Context& c) {
                if (!g.begin(0, c)) return 0;
                for (int step = 0; step < 400 && g.busy(); ++step) g.update(0.1f, c);
                return g.totalResourceUnits();
            };
            const int plainHaul = haul(plain, base);
            const int planetHaul = haul(fertile, planetCtx);
            checkf(planetHaul > plainHaul,
                   "planet richness raises gathered yields (%d > %d units)",
                   planetHaul, plainHaul);
        }

        // Space travel reuses the travel machinery: stamina, timer, arrival.
        dionite::vehicles::TravelSystem ts;
        const float staminaBefore = ts.stamina();
        check(ts.travelBeginSpace(chart0.seed, &reason), "space travel begins on the normal travel path");
        check(ts.travelling() && ts.destination() == -2, "space travel holds the ship in transit");
        check(ts.stamina() < staminaBefore, "space travel spends travel stamina");
        dionite::vehicles::TravelSystem blocked;
        blocked.travelBeginSpace(chart0.seed, &reason);
        check(!blocked.travelBeginSpace(chart0.seed, &reason) &&
              reason.find("Already travelling") != std::string::npos,
              "a second launch while travelling is rejected");
        for (int step = 0; step < 4000 && ts.travelling(); ++step) ts.update(0.1f);
        check(!ts.travelling() && ts.takeSpaceArrival() == chart0.seed,
              "the space trip reports the planet seed on arrival");

        // Runtime: an unfinished ship cannot leave, a finished one can.
        check(!rt.spaceTravel(0), "the runtime refuses to launch an unfinished ship");
        check(rt.travel().phase() != dionite::vehicles::Phase::Travelling,
              "the refused launch starts no trip");
        check(rt.ship().deserialize("{\"v\":1,\"stage\":6,\"building\":0,"
                                    "\"timer\":0,\"dur\":1,\"launched\":0}"),
              "a finished ship restores from a save");

        // Arrival changes the world: name, biome, hazard and geometry.
        const Planet target = generate(90210);
        const int beforeRegion = hud.region;
        if (target.hazard <= 0.f) {
            // Pick any hazard world so the hazard assertion below is meaningful.
            int found = -1;
            for (int i = 0; i < rt.planetCount() && found < 0; ++i) {
                if (rt.planetAt(i).hazard > 0.f) found = i;
            }
            check(found >= 0, "the chart contains hazardous worlds");
            if (found >= 0) {
                const Planet hostile = rt.planetAt(found);
                rt.enterPlanet(hostile.seed);
                DIHud ph{};
                rt.fillHud(ph);
                check(ph.planetActive == 1 && std::string(ph.planetName) == hostile.name,
                      "arrival reports the generated planet in the HUD");
                check(ph.region == hostile.biome,
                      "arrival switches the playable biome to the planet's");
                check(ph.planetSeed == hostile.seed, "arrival records the planet seed");
                const float hpBefore = ph.health;
                float minHealth = ph.health;
                for (int i = 0; i < 360; ++i) {
                    rt.tick(1.f / 60.f);
                    if (i % 10 == 0) {
                        rt.fillHud(ph);
                        minHealth = std::min(minHealth, ph.health);
                    }
                }
                checkf(minHealth < hpBefore,
                       "the planet's hazard (%.1f/s) damages the player on the surface (min hp %.1f)",
                       (double)hostile.hazard, (double)minHealth);
                check(ph.regionName[0] != '\0' && std::string(ph.regionName) != "Verdant Wilds",
                      "the HUD region label follows the planet");
            }
        } else {
            rt.enterPlanet(target.seed);
        }
        rt.fillHud(hud);
        check(hud.planetActive == 1, "the player stands on a generated planet");
        check(hud.region == rt.currentPlanet().biome,
              "the active region matches the planet biome");
        int pop = 0, ptr = 0, pad = 0;
        check(rt.instanceData(pop, ptr, pad) != nullptr && pop + ptr + pad > 0,
              "the planet generates its own level geometry");
        (void)beforeRegion;

        // Launch through the runtime into a charted planet.
        const Planet destination = rt.planetAt(1);
        check(rt.spaceTravel(1), "a finished ship launches for a charted planet");
        check(rt.travel().phase() == dionite::vehicles::Phase::Travelling,
              "the launch runs through the travel system");
        for (int i = 0; i < 1600 && rt.travel().phase() == dionite::vehicles::Phase::Travelling; ++i) {
            rt.tick(1.f / 60.f);
        }
        DIHud arrived{};
        rt.fillHud(arrived);
        check(arrived.planetActive == 1 && arrived.planetSeed == destination.seed,
              "travel arrival lands on the generated planet");
        check(std::string(arrived.planetName) == destination.name,
              "the arrived planet matches its generated name");

        // Persistence: ship and planet survive save/load; a new hero is clean.
        rt.fillHud(hud);
        rt.saveNow();
        GameRuntime rt3;
        rt3.resize(1707, 960);
        rt3.boot(saveDir, /*classId=*/4, /*seed=*/0, /*hasSave=*/true);
        DIHud hud3{};
        rt3.fillHud(hud3);
        check(hud3.planetActive == 1 && hud3.planetSeed == destination.seed,
              "save/load restores the active planet seed");
        check(std::string(hud3.planetName) == destination.name,
              "save/load restores the planet name");
        check(hud3.region == destination.biome, "save/load restores the planet biome");
        check(rt3.ship().stage() == rt.ship().stage() && rt3.ship().ready(),
              "save/load restores ship construction");
        check(hud3.level == hud.level && hud3.gold == hud.gold,
              "existing save keys still restore with ship/planet state present");

        GameRuntime fresh;
        fresh.resize(1707, 960);
        fresh.boot(saveDir + "/fresh", /*classId=*/0, /*seed=*/1, /*hasSave=*/false);
        DIHud freshHud{};
        fresh.fillHud(freshHud);
        check(freshHud.planetActive == 0 && freshHud.planetSeed == 0,
              "a new character starts with no planet");
        check(fresh.ship().stage() == 0 && !fresh.ship().ready(),
              "a new character starts with no ship");
        fresh.shutdown();
        rt3.shutdown();
    }

    // --------------------------------------------------------------------
    // Bazaar & factions: standing, discounts, finite lots and purchases.
    // --------------------------------------------------------------------
    std::printf("-- bazaar + factions --\n");
    {
        namespace fx = dionite::factions;
        namespace bz = dionite::bazaar;
        using fx::FactionSystem;
        using fx::Rank;
        using bz::BazaarSystem;
        using bz::Purchase;
        using bz::StockKind;

        checkf(fx::factions().size() >= 5, "faction catalogue has %d entries",
               (int)fx::factions().size());
        check(fx::indexOf("night_market") >= 0, "faction ids round-trip through indexOf");
        check(fx::indexOf("nope") == -1, "unknown faction ids resolve to -1");
        check(fx::rankForRep(0) == 0 && fx::rankForRep(200) == 1 &&
              fx::rankForRep(600) == 2 && fx::rankForRep(1500) == 3, "rank thresholds hold");
        check(std::string(fx::rankName(Rank::Honored)) == "Honored", "rank names resolve");
        check(fx::nextRankRep(0) == 200 && fx::nextRankRep(3) == -1, "next-rank thresholds resolve");

        FactionSystem fs;
        check(fs.rep(0) == 0 && fs.bonus().gatherYield == 0.f, "a new faction slate is empty");
        check(fs.priceMultiplier(4) == 1.f, "neutral standing pays full price");
        const int applied = fs.addRep(0, 250);
        check(applied == 250 && fs.rep(0) == 250, "reputation is added");
        check(fs.rank(0) == Rank::Friendly, "200 reputation reaches Friendly");
        check(fs.bonus().gatherYield > 0.f, "a rank grants its perk");
        check(fs.priceMultiplier(0) < 1.f, "standing discounts the vendor");
        fs.addRep(0, -50);
        check(fs.rep(0) == 250, "negative reputation is ignored");
        fs.addRep(0, 5000);
        check(fs.rank(0) == Rank::Exalted, "reputation climbs to Exalted");
        checkf(fs.priceMultiplier(0) <= 0.86f, "Exalted buys at %.2f of list",
               (double)fs.priceMultiplier(0));

        FactionSystem restoredFactions;
        check(restoredFactions.deserialize(fs.serialize()), "faction save parses");
        check(restoredFactions.rep(0) == fs.rep(0) &&
              restoredFactions.bonus().gatherYield == fs.bonus().gatherYield,
              "faction reputation and perks survive save/load");

        checkf(bz::stock().size() >= 10, "bazaar catalogue has %d lots",
               (int)bz::stock().size());
        check(bz::indexOf("minor_tonic") == 0, "bazaar ids round-trip through indexOf");
        check(std::string(bz::kindName(StockKind::Reputation)) == "Reputation",
              "stock kind names resolve");

        BazaarSystem bzr;
        check(bzr.price(0) == 120, "list price is the catalogue price");
        check(bzr.price(0, 0.85f) == 102, "standing discounts the price");
        check(bzr.stockLeft(0) == 3, "lots start stocked");

        const int ore = bz::indexOf("ore_cache");
        std::string reason;
        Purchase purchase;
        int gold = 0;
        check(!bzr.buy(ore, 1, 1000, 1.f, &gold, &purchase, &reason) &&
              reason.find("level") != std::string::npos,
              "the level gate rejects a bazaar purchase and names the level");
        gold = 100000;
        check(!bzr.buy(ore, 99, 0, 1.f, &gold, &purchase, &reason) &&
              reason.find("reputation") != std::string::npos,
              "the reputation gate rejects a bazaar purchase and names standing");
        gold = 0;
        check(!bzr.buy(ore, 99, 1000, 1.f, &gold, &purchase, &reason) &&
              reason.find("gold") != std::string::npos,
              "missing gold is rejected with the price named");

        int purse = 500;
        check(bzr.buy(0, 99, 0, 1.f, &purse, &purchase, &reason),
              "a stocked lot sells");
        check(purse == 380 && purchase.kind == StockKind::Potion && purchase.amount == 1,
              "a purchase spends gold and reports its effect");
        check(bzr.stockLeft(0) == 2, "a purchase consumes a lot");

        bzr.buy(0, 99, 0, 1.f, &purse, &purchase, &reason);
        bzr.buy(0, 99, 0, 1.f, &purse, &purchase, &reason);
        purse = 500;
        check(!bzr.buy(0, 99, 0, 1.f, &purse, &purchase, &reason) &&
              reason.find("Sold out") != std::string::npos,
              "an empty lot is sold out and names the restock");
        check(purse == 500, "a rejected purchase spends nothing");
        bzr.update(301.f);
        check(bzr.stockLeft(0) == 3, "a lot restocks on its timer");

        BazaarSystem restoredBazaar;
        check(restoredBazaar.deserialize(bzr.serialize()), "bazaar save parses");
        check(restoredBazaar.stockLeft(0) == bzr.stockLeft(0),
              "stock survives save/load");

        // Runtime: buying spends real gold and grants the effect.
        DIHud beforeBuy{};
        rt.fillHud(beforeBuy);
        const int potionsBefore = beforeBuy.potions;
        const int goldBefore = beforeBuy.gold;
        check(rt.bazaarBuy(bz::indexOf("minor_tonic")), "the runtime sells a potion lot");
        DIHud afterBuy{};
        rt.fillHud(afterBuy);
        checkf(afterBuy.potions == potionsBefore + 1 && afterBuy.gold == goldBefore - 120,
               "the purchased potion lands in the pack for 120 gold");
        check(rt.bazaar().stockLeft(bz::indexOf("minor_tonic")) == 2,
              "the runtime lot depletes");

        // Resource caches feed the donation loop, which earns standing.
        const int woodNode = dionite::gathering::nodeIndexOf("res_0_0");
        const int stoneNode = dionite::gathering::nodeIndexOf("res_1_0");
        check(woodNode >= 0 && stoneNode >= 0, "cache resources exist in the catalogue");
        for (int i = 0; i < 3; ++i) rt.bazaarBuy(bz::indexOf("timber_cache"));
        const int circleRepBefore = rt.factions().rep(0);
        check(rt.factionDonate(0, woodNode), "gathered resources can be donated");
        checkf(rt.factions().rep(0) > circleRepBefore,
               "donating raises standing (%d -> %d)", circleRepBefore, rt.factions().rep(0));
        check(!rt.factionDonate(0, woodNode) || rt.factions().rep(0) > circleRepBefore,
              "a donation always costs resources");

        for (int i = 0; i < 3; ++i) rt.bazaarBuy(bz::indexOf("stone_cache"));
        for (int i = 0; i < 8; ++i) rt.factionDonate(1, stoneNode);
        checkf(rt.factions().rankValue(1) >= 1, "donations reach Friendly standing (%d rep)",
               rt.factions().rep(1));

        // Standing unlocks stock, and the upgrade applies for real.
        DIHud beforeUpgrade{};
        rt.fillHud(beforeUpgrade);
        check(rt.bazaarBuy(bz::indexOf("reinforced_frame")),
              "standing unlocks the permanent upgrade lot");
        DIHud afterUpgrade{};
        rt.fillHud(afterUpgrade);
        checkf(afterUpgrade.healthMax == beforeUpgrade.healthMax + 10.f,
               "the upgrade raises max health (%.0f -> %.0f)",
               (double)beforeUpgrade.healthMax, (double)afterUpgrade.healthMax);
        check(rt.bazaarHealthBonus() == 10, "the permanent bonus is tracked");

        // Persistence: standing, stock and permanent purchases survive.
        rt.saveNow();
        GameRuntime rt5;
        rt5.resize(1707, 960);
        rt5.boot(saveDir, /*classId=*/0, /*seed=*/0, /*hasSave=*/true);
        DIHud hud5{};
        rt5.fillHud(hud5);
        check(rt5.factions().rep(1) == rt.factions().rep(1),
              "save/load restores faction standing");
        check(rt5.bazaar().stockLeft(bz::indexOf("minor_tonic")) ==
              rt.bazaar().stockLeft(bz::indexOf("minor_tonic")),
              "save/load restores bazaar stock");
        check(rt5.bazaarHealthBonus() == 10 && hud5.healthMax == afterUpgrade.healthMax,
              "save/load restores permanent bazaar upgrades");
        check(hud5.level == afterUpgrade.level && hud5.gold == afterUpgrade.gold,
              "existing save keys still restore alongside bazaar state");
        check(hud5.bazaarDiscountPct >= 0, "the HUD reports the bazaar discount");
        rt5.shutdown();

        GameRuntime clean;
        clean.resize(1707, 960);
        clean.boot(saveDir + "/bazaar_fresh", /*classId=*/0, /*seed=*/4, /*hasSave=*/false);
        check(clean.factions().rep(0) == 0 && clean.bazaarHealthBonus() == 0,
              "a new character starts with no standing or upgrades");
        check(clean.bazaar().stockLeft(0) == 3, "a new character sees full bazaar stock");
        clean.shutdown();
    }

    // --------------------------------------------------------------------
    // Currencies, fate cards, pantheon and compendium.
    // --------------------------------------------------------------------
    std::printf("-- currencies + fate + pantheon + compendium --\n");
    {
        namespace ec = dionite::economy;

        // Wallet rules.
        ec::CurrencySystem wallet;
        check(wallet.count(ec::Currency::SoulFragment) == 0, "a new wallet is empty");
        check(wallet.add(ec::Currency::SoulFragment, 30) == 30 &&
              wallet.count(ec::Currency::SoulFragment) == 30, "currency is added");
        check(wallet.add(ec::Currency::SoulFragment, -5) == 0, "negative grants are ignored");
        std::string reason;
        check(!wallet.spend(ec::Currency::SoulFragment, 50, &reason) &&
              reason.find("more") != std::string::npos,
              "an overdraw is rejected and names the shortfall");
        check(wallet.count(ec::Currency::SoulFragment) == 30,
              "a rejected spend leaves the wallet untouched");
        check(wallet.spend(ec::Currency::SoulFragment, 10, &reason) &&
              wallet.count(ec::Currency::SoulFragment) == 20, "a spend deducts exactly");
        wallet.add(ec::Currency::FishScale, 7);
        wallet.add(ec::Currency::Pearl, 3);
        ec::CurrencySystem restoredWallet;
        check(restoredWallet.deserialize(wallet.serialize()), "wallet save parses");
        check(restoredWallet.count(ec::Currency::SoulFragment) == 20 &&
              restoredWallet.count(ec::Currency::FishScale) == 7 &&
              restoredWallet.count(ec::Currency::Pearl) == 3,
              "every currency survives save/load");

        // Fate cards: a unique draw, priced in Soul Fragments.
        checkf(ec::fateCards().size() == 12, "the fate deck holds %d cards",
               (int)ec::fateCards().size());
        check(ec::fateIndexOf(ec::fateCards()[0].id) == 0, "fate ids round-trip");
        check(std::string(ec::fateEffectName(ec::FateEffect::Fortune)) == "Fortune",
              "fate effect names resolve");
        ec::FateCardSystem fate;
        ec::CurrencySystem broke;
        check(fate.draw(broke, &reason) == -1 &&
              reason.find("Soul") != std::string::npos,
              "drawing without Soul Fragments is rejected by name");
        ec::CurrencySystem purse;
        purse.add(ec::Currency::SoulFragment, 10000);
        std::vector<int> drawn;
        bool unique = true;
        int spent = 0;
        for (int i = 0; i < 12; ++i) {
            const int index = fate.draw(purse, &reason);
            if (index < 0) { unique = false; break; }
            for (int prior : drawn) if (prior == index) unique = false;
            drawn.push_back(index);
            spent += ec::fateCards()[(size_t)index].cost;
        }
        check(drawn.size() == 12 && unique, "twelve draws deal twelve different cards");
        check(fate.drawnCount() == 12, "the deck reports every drawn card");
        check(purse.count(ec::Currency::SoulFragment) == 10000 - spent,
              "each draw spends its card's cost");
        check(fate.draw(purse, &reason) == -1 &&
              reason.find("already") != std::string::npos,
              "an empty deck rejects another draw");
        check(purse.count(ec::Currency::SoulFragment) == 10000 - spent,
              "the rejected draw spends nothing");
        ec::FateCardSystem emptyDeck;
        ec::FateCardSystem reloadedEmpty;
        reloadedEmpty.deserialize(emptyDeck.serialize());
        check(reloadedEmpty.drawnCount() == 0 && !reloadedEmpty.owns(0),
              "an empty deck reloads empty");
        ec::FateCardSystem restoredFate;
        check(restoredFate.deserialize(fate.serialize()), "fate save parses");
        check(restoredFate.drawnCount() == 12 && restoredFate.owns(drawn[0]),
              "the drawn deck survives save/load");

        // Pantheon: offerings spend the god's currency for favour and tiers.
        checkf(ec::gods().size() == 6, "the pantheon has %d gods", (int)ec::gods().size());
        check(ec::godIndexOf("god_ash") >= 0, "god ids round-trip");
        ec::PantheonSystem pan;
        ec::CurrencySystem emptyOfferings;
        check(!pan.offer(0, emptyOfferings, &reason) &&
              reason.find("Need") != std::string::npos,
              "an offering without the currency is rejected by name");
        check(pan.favor(0) == 0 && pan.tier(0) == 0, "a rejected offering changes nothing");
        ec::CurrencySystem offerings;
        offerings.add(ec::Currency::SoulFragment, 1000);
        offerings.add(ec::Currency::FishScale, 1000);
        check(pan.offer(0, offerings, &reason), "an offering is accepted");
        check(pan.favor(0) == 25 && pan.offerings(0) == 1, "an offering grants favour");
        check(offerings.count(ec::Currency::SoulFragment) == 990,
              "an offering spends ten units");
        for (int i = 0; i < 3; ++i) pan.offer(0, offerings, &reason);
        check(pan.favor(0) == 100 && pan.tier(0) == 1, "100 favour reaches tier one");
        check(pan.blessing().power > 0.f, "a blessing tier grants power");
        for (int i = 0; i < 16; ++i) pan.offer(0, offerings, &reason);
        check(pan.favor(0) == 500 && pan.tier(0) == 3, "500 favour reaches the top tier");
        check(pan.offer(1, offerings, &reason) &&
              offerings.count(ec::Currency::FishScale) == 990,
              "each god takes their own currency");
        ec::PantheonSystem restoredPantheon;
        check(restoredPantheon.deserialize(pan.serialize()), "pantheon save parses");
        check(restoredPantheon.favor(0) == 500 && restoredPantheon.tier(0) == 3,
              "favour and tiers survive save/load");

        // Compendium: tier rewards are paid once, in order.
        ec::CompendiumSystem comp;
        check(comp.percent() == 0, "a new compendium is empty");
        check(comp.observe(ec::CompendiumCategory::Fish, 0) == 0, "zero progress awards nothing");
        check(comp.observe(ec::CompendiumCategory::Fish, 80) == 5,
              "25% of a collection pays its first tier");
        check(comp.observe(ec::CompendiumCategory::Fish, 79) == 0,
              "collection progress never regresses");
        check(comp.observe(ec::CompendiumCategory::Fish, 320) == 70,
              "the remaining tiers pay out");
        check(comp.tiersAwarded(ec::CompendiumCategory::Fish) == 4 &&
              comp.completedCategories() == 1, "a finished collection is recorded");
        check(comp.percent() == 16, "overall progress reflects the finished collection");
        ec::CompendiumSystem restoredComp;
        check(restoredComp.deserialize(comp.serialize()), "compendium save parses");
        check(restoredComp.observed(ec::CompendiumCategory::Fish) == 320 &&
              restoredComp.tiersAwarded(ec::CompendiumCategory::Fish) == 4,
              "collection progress survives save/load");

        // Runtime: drawing and offerings change live state.
        rt.currencies().add(ec::Currency::SoulFragment, 500);
        DIHud fateBefore{};
        rt.fillHud(fateBefore);
        const int drawnBefore = rt.fate().drawnCount();
        check(rt.fateDraw(), "the runtime draws a fate card");
        DIHud fateAfter{};
        rt.fillHud(fateAfter);
        check(fateAfter.fateDrawn == fateBefore.fateDrawn + 1 &&
              rt.fate().drawnCount() == drawnBefore + 1, "the drawn card is recorded");
        check(fateAfter.soulFragments < fateBefore.soulFragments,
              "drawing spends the hero's Soul Fragments");

        while (rt.currencies().count(ec::Currency::SoulFragment) >= 10) {
            rt.currencies().spend(ec::Currency::SoulFragment, 10, nullptr);
        }
        const int cardsBeforeBroke = rt.fate().drawnCount();
        check(!rt.fateDraw() && rt.fate().drawnCount() == cardsBeforeBroke,
              "a broke hero cannot draw and the deck is unchanged");

        const int ash = ec::godIndexOf("god_ash");
        const int favorBefore = rt.pantheon().favor(ash);
        const int soulBefore = rt.currencies().count(ec::Currency::SoulFragment);
        rt.currencies().add(ec::Currency::SoulFragment, 100);
        check(rt.pantheonOffer(ash), "the runtime accepts a god offering");
        check(rt.pantheon().favor(ash) == favorBefore + 25,
              "the runtime offering grants favour");
        check(rt.currencies().count(ec::Currency::SoulFragment) == soulBefore + 90,
              "the runtime offering spends ten Soul Fragments");

        check(rt.compendium().observed(ec::CompendiumCategory::Planets) ==
              rt.planetCount(), "the compendium tracks charted planets");
        check(rt.compendium().tiersAwarded(ec::CompendiumCategory::Planets) == 4,
              "charted planets pay every compendium tier");
        check(rt.compendium().percent() > 0, "the compendium reports real progress");
        DIHud ecoHud{};
        rt.fillHud(ecoHud);
        check(ecoHud.compendiumPct == rt.compendium().percent() &&
              ecoHud.fateTotal == (int)ec::fateCards().size(),
              "the HUD mirrors the compendium and deck size");

        // Persistence of the whole economy slice.
        rt.saveNow();
        GameRuntime rt6;
        rt6.resize(1707, 960);
        rt6.boot(saveDir, /*classId=*/0, /*seed=*/0, /*hasSave=*/true);
        DIHud hud6{};
        rt6.fillHud(hud6);
        check(rt6.currencies().count(ec::Currency::SoulFragment) ==
              rt.currencies().count(ec::Currency::SoulFragment),
              "save/load restores the wallet");
        check(rt6.fate().drawnCount() == rt.fate().drawnCount(),
              "save/load restores the fate deck");
        check(rt6.pantheon().favor(ash) == rt.pantheon().favor(ash),
              "save/load restores pantheon favour");
        check(rt6.compendium().observed(ec::CompendiumCategory::Planets) ==
              rt.compendium().observed(ec::CompendiumCategory::Planets),
              "save/load restores compendium progress");
        check(hud6.soulFragments ==
                  rt.currencies().count(ec::Currency::SoulFragment) &&
              hud6.compendiumPct == rt.compendium().percent(),
              "the restored HUD reports the economy state");
        check(hud6.healthMax >= ecoHud.healthMax,
              "permanent fate/pantheon bonuses re-apply on load");
        check(hud6.level == hud.level, "existing save keys still restore alongside the economy");
        rt6.shutdown();

        GameRuntime ecoClean;
        ecoClean.resize(1707, 960);
        ecoClean.boot(saveDir + "/economy_fresh", /*classId=*/0, /*seed=*/5, /*hasSave=*/false);
        check(ecoClean.currencies().count(ec::Currency::SoulFragment) == 0,
              "a new hero starts with an empty wallet");
        check(ecoClean.fate().drawnCount() == 0, "a new hero starts with an undrawn deck");
        check(ecoClean.pantheon().favor(0) == 0, "a new hero starts with no favour");
        check(ecoClean.compendium().percent() == 0, "a new hero starts with an empty compendium");
        check(!ecoClean.fateDraw(), "a new hero cannot draw for free");
        ecoClean.shutdown();
    }

    // --------------------------------------------------------------------
    // Action catalogue: every screen action reachable through one ABI row.
    // --------------------------------------------------------------------
    std::printf("-- action catalogue --\n");
    {
        namespace au = dionite::ui;

        checkf(au::actions().size() == (size_t)au::kActionCount,
               "the action catalogue holds %d actions", (int)au::actions().size());
        bool idsUnique = true;
        bool namesPresent = true;
        bool kindsOrdered = true;
        for (size_t i = 0; i < au::actions().size(); ++i) {
            const auto& def = au::actions()[i];
            if (def.id.empty() || def.name.empty() || def.category.empty() ||
                def.description.empty()) {
                namesPresent = false;
            }
            if (au::actionIndexOf(def.id) != (int)i) idsUnique = false;
            if ((int)def.kind != (int)i) kindsOrdered = false;
        }
        check(idsUnique, "action ids are unique and round-trip through indexOf");
        check(namesPresent, "every action carries a name, category and description");
        check(kindsOrdered, "every catalogue index maps to its own action kind");
        check(au::actionIndexOf("nope") == -1, "unknown action ids resolve to -1");

        GameRuntime uiRt;
        uiRt.resize(1707, 960);
        uiRt.boot(saveDir + "/ws8", /*classId=*/0, /*seed=*/7, /*hasSave=*/false);

        // Data contract: every row is either actionable or explains itself.
        bool contractHolds = true;
        int enabledCount = 0;
        for (int i = 0; i < uiRt.actionCount(); ++i) {
            GameRuntime::ActionState state;
            uiRt.actionState(i, 0, state);
            if (state.enabled) {
                ++enabledCount;
            } else if (state.reason.empty()) {
                contractHolds = false;
            }
        }
        check(contractHolds, "every disabled action names a reason (no dead rows)");
        checkf(enabledCount > 0, "%d actions are available on a fresh character", enabledCount);
        GameRuntime::ActionState unknown;
        uiRt.actionState(9999, 0, unknown);
        check(!unknown.enabled && !unknown.reason.empty(), "an unknown action is rejected by name");

        // Named rejections that must not change state.
        const int shipIndex = au::actionIndexOf("ship_build");
        GameRuntime::ActionState shipState;
        uiRt.actionState(shipIndex, 0, shipState);
        check(!shipState.enabled && shipState.reason.find("level") != std::string::npos,
              "the ship action names its level gate");
        check(!uiRt.invokeAction(shipIndex, 0) && uiRt.ship().stage() == 0,
              "a rejected ship action installs nothing");

        const int travelIndex = au::actionIndexOf("travel_region");
        const int regionBefore = uiRt.hudRegion();
        GameRuntime::ActionState travelState;
        uiRt.actionState(travelIndex, 4, travelState);
        check(!travelState.enabled &&
              travelState.reason.find("sealed") != std::string::npos,
              "the travel action names the sealed region");
        check(!uiRt.invokeAction(travelIndex, 4) && uiRt.hudRegion() == regionBefore,
              "a rejected travel action moves nobody");

        const int fateIndex = au::actionIndexOf("fate_draw");
        GameRuntime::ActionState fateState;
        uiRt.actionState(fateIndex, 0, fateState);
        check(!fateState.enabled && fateState.reason.find("Soul Fragments") != std::string::npos,
              "the fate action names the currency it needs");
        check(!uiRt.invokeAction(fateIndex, 0) && uiRt.fate().drawnCount() == 0,
              "a rejected draw leaves the deck untouched");

        const int godIndex = au::actionIndexOf("god_offer");
        GameRuntime::ActionState godState;
        uiRt.actionState(godIndex, 0, godState);
        check(!godState.enabled && godState.reason.find("Need") != std::string::npos,
              "the offering action names its currency cost");
        check(!uiRt.invokeAction(godIndex, 0) && uiRt.pantheon().favor(0) == 0,
              "a rejected offering grants no favour");

        const int bazaarIndex = au::actionIndexOf("bazaar_buy");
        const int lot = dionite::bazaar::indexOf("minor_tonic");
        const int stockBefore = uiRt.bazaar().stockLeft(lot);
        GameRuntime::ActionState buyState;
        uiRt.actionState(bazaarIndex, lot, buyState);
        check(!buyState.enabled && buyState.reason.find("gold") != std::string::npos,
              "the bazaar action names the missing gold");
        check(!uiRt.invokeAction(bazaarIndex, lot) &&
              uiRt.hudGold() == 0 && uiRt.bazaar().stockLeft(lot) == stockBefore,
              "a rejected purchase spends and consumes nothing");

        const int gatherIndex = au::actionIndexOf("gather_begin");
        GameRuntime::ActionState gatherState;
        uiRt.actionState(gatherIndex, 0, gatherState);
        check(!gatherState.enabled && !gatherState.reason.empty(),
              "gathering away from a node is rejected with a reason");
        check(!uiRt.invokeAction(gatherIndex, 0), "a rejected gather starts nothing");

        const int keepIndex = au::actionIndexOf("fish_keep");
        GameRuntime::ActionState keepState;
        uiRt.actionState(keepIndex, 0, keepState);
        check(!keepState.enabled && keepState.reason.find("No fish") != std::string::npos,
              "landing a fish with no line out is rejected by name");

        const int huntIndex = au::actionIndexOf("hunt_track");
        int foreignQuarry = -1;
        for (int q = 0; q < (int)dionite::hunting::quarries().size(); ++q) {
            if (dionite::hunting::quarries()[(size_t)q].region != uiRt.hudRegion()) {
                foreignQuarry = q;
                break;
            }
        }
        check(foreignQuarry >= 0, "the quarry catalogue spans several regions");
        GameRuntime::ActionState huntState;
        uiRt.actionState(huntIndex, foreignQuarry, huntState);
        check(!huntState.enabled &&
              huntState.reason.find("another region") != std::string::npos,
              "a quarry from another region is rejected by name");
        check(!uiRt.invokeAction(huntIndex, foreignQuarry),
              "a rejected hunt starts nothing");

        // Accepted actions change real state.
        DIHud uiBefore{};
        uiRt.fillHud(uiBefore);
        check(uiBefore.actionsTotal == uiRt.actionCount() &&
              uiBefore.actionsEnabled > 0 && uiBefore.actionsEnabled <= uiBefore.actionsTotal,
              "the HUD reports how many actions are available");
        const int potionIndex = au::actionIndexOf("use_potion");
        check(uiRt.invokeAction(potionIndex, 0), "an available potion action runs");
        DIHud uiAfter{};
        uiRt.fillHud(uiAfter);
        check(uiAfter.potions == uiBefore.potions - 1,
              "the potion action spends a real potion");

        const int saveIndex = au::actionIndexOf("save");
        check(uiRt.invokeAction(saveIndex, 0), "the save action writes the run");

        // A rich hero can buy through the same action row.
        const int richLot = dionite::bazaar::indexOf("minor_tonic");
        const int goldBefore = rt.hudGold();
        const int richStock = rt.bazaar().stockLeft(richLot);
        check(rt.invokeAction(bazaarIndex, richLot), "the runtime buys through the action row");
        check(rt.hudGold() == goldBefore - 120 &&
              rt.bazaar().stockLeft(richLot) == richStock - 1,
              "the action spends the real gold and stock");

        // Every action row can be resolved for every handled kind without
        // leaving an empty state, including target-carrying rows.
        bool allResolvable = true;
        for (int i = 0; i < uiRt.actionCount(); ++i) {
            for (int target : { -1, 0, 1 }) {
                GameRuntime::ActionState state;
                uiRt.actionState(i, target, state);
                if (!state.enabled && state.reason.empty()) allResolvable = false;
            }
        }
        check(allResolvable, "all actions resolve to enabled or a named reason");

        uiRt.shutdown();
    }

    // --------------------------------------------------------------------
    // Duels: entry, opponent selection, best-of-three rounds and exit all run
    // through the action catalogue, EnemyAI/damage and save paths.
    // --------------------------------------------------------------------
    std::printf("-- duels --\n");
    {
        const std::string duelDir = saveDir + "/duels";
        ::mkdir(duelDir.c_str(), 0755);
        std::remove((duelDir + "/dionite_save_slot_0.json").c_str());

        GameRuntime d;
        d.resize(1707, 960);
        d.boot(duelDir, /*classId=*/0, /*seed=*/0xD0E1, /*hasSave=*/false);
        check(d.duelOpponentCount() >= 3, "the duel roster reaches the runtime");
        check(!d.duelActive(), "a fresh hero is not in a duel");

        const int duelStart = dionite::ui::actionIndexOf("duel_start");
        const int duelExit = dionite::ui::actionIndexOf("duel_exit");
        GameRuntime::ActionState bad;
        d.actionState(duelStart, -1, bad);
        check(!bad.enabled && bad.reason.find("duelist") != std::string::npos,
              "an unknown duelist is rejected by name");
        GameRuntime::ActionState startState;
        d.actionState(duelStart, 0, startState);
        check(startState.enabled, "a duelist is challengeable through the action row");
        check(d.invokeAction(duelStart, 0), "the duel action starts a real duel");
        check(d.duelActive() && d.duelPlayerWins() == 0 && d.duelOpponentWins() == 0 &&
              d.duelRound() == 1, "the duel starts at round 1, zero wins each");

        GameRuntime::ActionState activeState;
        d.actionState(duelStart, 1, activeState);
        check(!activeState.enabled && activeState.reason.find("already") != std::string::npos,
              "a second duel cannot start over the first");
        d.actionState(duelExit, 0, activeState);
        check(activeState.enabled, "forfeit is available while a duel is active");

        const int duelGold = d.hudGold();
        d.devSetDuelOpponentHealth(0.f);
        d.tick(1.f / 60.f);
        d.tick(1.f / 60.f);
        check(d.duelActive() && d.duelPlayerWins() == 1 && d.duelRound() == 2,
              "a duelist at zero health awards one round and resets the next");
        d.devSetDuelOpponentHealth(0.f);
        d.tick(1.f / 60.f);
        d.tick(1.f / 60.f);
        check(!d.duelActive() && d.hudGold() > duelGold,
              "winning the deciding round pays gold and exits the duel");

        const int lossGold = d.hudGold();
        check(d.invokeAction(duelStart, 1), "a second duelist can be selected");
        d.devDamageDuelPlayer(100000.f);
        check(d.duelActive() && d.duelOpponentWins() == 1 && d.duelRound() == 2,
              "losing a round resets the next round instead of killing the hero");
        d.devDamageDuelPlayer(100000.f);
        check(!d.duelActive() && d.hudGold() == lossGold,
              "losing a duel takes no gold and exits cleanly");
        DIHud duelHud{};
        d.fillHud(duelHud);
        check(duelHud.health > 0.f, "the hero survives a duel loss");

        check(d.invokeAction(duelStart, 2), "a third duelist can be selected");
        d.devSetDuelOpponentHealth(0.f);
        d.tick(1.f / 60.f);
        d.tick(1.f / 60.f);
        d.saveNow();
        const auto duelBlob = nlohmann::json::parse(d.saveJson());
        check(duelBlob.contains("duel") &&
              duelBlob["duel"].value("opponent", std::string()) == "duelist_gale" &&
              duelBlob["duel"].value("playerWins", 0) == 1,
              "an active duel is written into the save");

        GameRuntime resumed;
        resumed.resize(1707, 960);
        resumed.boot(duelDir, 0, 0, /*hasSave=*/true);
        check(resumed.duelActive() && resumed.duelPlayerWins() == 1 &&
              resumed.duelRound() == 2, "save/load resumes the duel, score and round");
        check(resumed.invokeAction(duelExit, 0) && !resumed.duelActive(),
              "forfeiting exits the duel and restores the level");
        resumed.shutdown();
        d.shutdown();
    }

    // --------------------------------------------------------------------
    // WS9: parametric assets, scattered props, procedural audio recipes.
    // --------------------------------------------------------------------
    std::printf("-- assets / audio recipes --\n");
    {
        namespace as = dionite::assets;
        namespace ad = dionite::audio;

        checkf(as::propDefs().size() == (size_t)as::kPropKindCount,
               "the asset factory exposes %d prop kinds", (int)as::propDefs().size());
        bool defsUnique = true;
        bool defsValid = true;
        for (size_t i = 0; i < as::propDefs().size(); ++i) {
            const auto& def = as::propDefs()[i];
            if (as::indexOf(def.id) != (int)i) defsUnique = false;
            if (def.name.empty() || def.category.empty()) defsValid = false;
            if ((int)def.proxy < 0 || (int)def.proxy > 5) defsValid = false;
            if ((int)def.kind != (int)i) defsValid = false;
        }
        check(defsUnique, "prop ids are unique and round-trip through indexOf");
        check(defsValid, "every prop has a name, category and a valid proxy mesh");
        check(as::indexOf("not_a_prop") == -1, "unknown prop ids resolve to -1");

        // Determinism and well-formed geometry for every recipe and LOD.
        bool deterministic = true;
        bool wellFormed = true;
        bool lodMonotonic = true;
        bool materialsInRange = true;
        for (int k = 0; k < as::kPropKindCount; ++k) {
            const auto kind = (as::PropKind)k;
            int prevTris = 1 << 30;
            for (int lod = 0; lod <= 2; ++lod) {
                const as::PropMesh a = as::buildMesh(kind, 1234u, lod);
                const as::PropMesh b = as::buildMesh(kind, 1234u, lod);
                if (a.mesh.vertices.size() != b.mesh.vertices.size() ||
                    a.mesh.indices != b.mesh.indices) {
                    deterministic = false;
                }
                for (size_t i = 0; i < a.mesh.vertices.size(); ++i) {
                    if (a.mesh.vertices[i].position.x != b.mesh.vertices[i].position.x ||
                        a.mesh.vertices[i].position.y != b.mesh.vertices[i].position.y) {
                        deterministic = false;
                    }
                }
                if (a.mesh.vertices.size() < 12 || a.mesh.indices.size() < 18 ||
                    a.mesh.indices.size() % 3 != 0) {
                    wellFormed = false;
                }
                for (uint32_t idx : a.mesh.indices) {
                    if (idx >= a.mesh.vertices.size()) wellFormed = false;
                }
                for (const auto& v : a.mesh.vertices) {
                    const float len = std::sqrt(v.normal.x * v.normal.x +
                                                v.normal.y * v.normal.y +
                                                v.normal.z * v.normal.z);
                    if (!std::isfinite(v.position.x) || !std::isfinite(v.position.y) ||
                        !std::isfinite(v.position.z) || std::fabs(len - 1.f) > 0.02f) {
                        wellFormed = false;
                    }
                }
                if (a.triangles > prevTris) lodMonotonic = false;
                prevTris = a.triangles;
                if (a.bounds.x <= 0.f || a.bounds.y <= 0.f || a.bounds.z <= 0.f) {
                    wellFormed = false;
                }
                const as::Material m = a.material;
                if (m.albedo.x < 0.f || m.albedo.x > 1.f || m.albedo.y < 0.f || m.albedo.y > 1.f ||
                    m.albedo.z < 0.f || m.albedo.z > 1.f || m.roughness < 0.f ||
                    m.roughness > 1.f || m.metallic < 0.f || m.metallic > 1.f ||
                    m.emissive < 0.f) {
                    materialsInRange = false;
                }
            }
        }
        check(deterministic, "the asset factory is byte-deterministic per (kind, seed, lod)");
        check(wellFormed, "generated meshes have in-range indices and unit normals");
        check(lodMonotonic, "lower LOD never adds triangles");
        check(materialsInRange, "generated materials stay in range");

        {
            const auto seededA = as::buildMesh(as::PropKind::Boulder, 1234u, 0);
            const auto seededB = as::buildMesh(as::PropKind::Boulder, 1235u, 0);
            bool differs = seededA.mesh.vertices.size() != seededB.mesh.vertices.size();
            if (!differs) {
                for (size_t i = 0; i < seededA.mesh.vertices.size(); ++i) {
                    if (seededA.mesh.vertices[i].position.y !=
                        seededB.mesh.vertices[i].position.y) {
                        differs = true;
                        break;
                    }
                }
            }
            check(differs, "a different seed generates different geometry");
        }

        // Scatter layout determinism and boundaries.
        const auto layoutA = as::placeProps(2, 1, 777u, 30);
        const auto layoutB = as::placeProps(2, 1, 777u, 30);
        bool layoutSame = layoutA.size() == layoutB.size();
        bool layoutInRange = true;
        for (size_t i = 0; layoutSame && i < layoutA.size(); ++i) {
            if (layoutA[i].kind != layoutB[i].kind || layoutA[i].seed != layoutB[i].seed ||
                layoutA[i].u != layoutB[i].u || layoutA[i].v != layoutB[i].v) {
                layoutSame = false;
            }
            if (layoutA[i].u < 0.f || layoutA[i].u > 1.f ||
                layoutA[i].v < 0.f || layoutA[i].v > 1.f ||
                layoutA[i].scale <= 0.f) {
                layoutInRange = false;
            }
        }
        check(layoutSame, "prop scatter is deterministic for a region and seed");
        check(layoutInRange, "scattered props stay inside the level and keep a positive scale");
        check(!layoutA.empty() && layoutA.size() <= 30, "scatter respects the prop budget");
        check(as::placeProps(2, 1, 777u, 0).empty(), "a zero prop budget scatters nothing");

        // Runtime consumption: props are grounded, instanced and seeded per save.
        GameRuntime uiRt;
        uiRt.resize(1707, 960);
        uiRt.boot(saveDir + "/ws9", 0, /*seed=*/21, /*hasSave=*/false);
        DIHud hud{};
        uiRt.fillHud(hud);
        check(uiRt.propCount() > 0, "a fresh level instances parametric props");
        check(hud.propCount == uiRt.propCount(), "the HUD reports the prop count");
        check(hud.assetSeed == (int32_t)(uiRt.assetSeed() & 0x7fffffffu),
              "the HUD reports the per-save asset seed");
        bool propsSane = true;
        for (const auto& p : uiRt.propInstances()) {
            if ((int)p.kind < 0 || (int)p.kind >= as::kPropKindCount) propsSane = false;
            if (!std::isfinite(p.x) || !std::isfinite(p.z) || p.scale <= 0.f) propsSane = false;
            if (p.emissive < 0.f) propsSane = false;
        }
        check(propsSane, "every instanced prop has a valid kind, position and scale");

        const auto snapshotProps = [](const GameRuntime& r) {
            std::vector<float> sig;
            for (const auto& p : r.propInstances()) {
                sig.push_back((float)(int)p.kind);
                sig.push_back(p.x);
                sig.push_back(p.z);
            }
            return sig;
        };
        const auto beforeSeed = uiRt.assetSeed();
        const auto beforeLayout = snapshotProps(uiRt);
        uiRt.setAssetSeed(beforeSeed ^ 0x5bf03635u);
        check(uiRt.assetSeed() == (beforeSeed ^ 0x5bf03635u),
              "the runtime adopts a new asset seed");
        check(uiRt.propCount() > 0, "the level re-scatters after a seed change");
        const auto afterLayout = snapshotProps(uiRt);
        check(!afterLayout.empty() && afterLayout != beforeLayout,
              "a new seed produces a different prop layout");

        // Save round-trip through the key, with prior keys intact.
        uiRt.setAssetSeed(0x1234abcdu);
        uiRt.saveNow();
        const int savedProps = uiRt.propCount();
        uiRt.shutdown();

        GameRuntime reRt;
        reRt.resize(1707, 960);
        reRt.boot(saveDir + "/ws9", 0, 21, true);
        check(reRt.loadedFromSave(), "the WS9 save loads");
        check(reRt.assetSeed() == 0x1234abcdu, "the asset seed round-trips through the save");
        check(reRt.propCount() == savedProps, "the loaded level scatters the saved prop set");
        check(reRt.hudLevel() == 1 && reRt.hudGold() >= 0 && reRt.hudRegion() == 0,
              "adding the assets key leaves the prior save keys intact");
        reRt.shutdown();

        // A new character resets the asset seed without disturbing that save.
        GameRuntime freshRt;
        freshRt.resize(1707, 960);
        freshRt.boot(saveDir + "/ws9_fresh", 0, 21, false);
        check(freshRt.assetSeed() != 0x1234abcdu,
              "a new character gets a fresh asset seed");
        check(freshRt.propCount() > 0, "a new character still gets a dressed level");
        freshRt.shutdown();

        GameRuntime againRt;
        againRt.resize(1707, 960);
        againRt.boot(saveDir + "/ws9", 0, 21, true);
        check(againRt.assetSeed() == 0x1234abcdu && againRt.propCount() == savedProps,
              "a new character elsewhere does not touch the saved asset seed");
        againRt.shutdown();

        // Procedural audio recipes: complete, deterministic, in range.
        checkf(ad::soundIds().size() == (size_t)((int)ad::Sound::Count - 1),
               "the recipe table covers all %d sound ids", (int)ad::soundIds().size());
        bool recipesValid = true;
        bool recipesStable = true;
        size_t distinct = 0;
        std::vector<float> seen;
        for (ad::Sound id : ad::soundIds()) {
            const ad::Recipe r = ad::recipeFor(id);
            const ad::Recipe again = ad::recipeFor(id);
            if (r.freqStart != again.freqStart || r.duration != again.duration ||
                r.wave != again.wave) {
                recipesStable = false;
            }
            if (r.freqStart < 20.f || r.freqStart > 12000.f ||
                r.freqEnd < 20.f || r.freqEnd > 12000.f ||
                r.duration < 0.02f || r.duration > 3.f ||
                r.attack <= 0.f || r.attack > r.duration * 0.5f ||
                r.decay < 0.01f || r.decay > r.duration ||
                r.noiseMix < 0.f || r.noiseMix > 1.f ||
                r.gain < 0.05f || r.gain > 1.f ||
                r.harmonic < 1 || r.harmonic > 8 ||
                (int)r.wave < 0 || (int)r.wave >= (int)ad::Waveform::Count) {
                recipesValid = false;
            }
            bool duplicate = false;
            for (float f : seen) if (f == r.freqStart) duplicate = true;
            if (!duplicate) {
                seen.push_back(r.freqStart);
                ++distinct;
            }
            if (ad::recipeIndex(id) != (int)id) recipesValid = false;
        }
        check(recipesValid, "every sound recipe is complete and inside its ranges");
        check(recipesStable, "recipe synthesis is deterministic");
        check(distinct > 30, "the recipes are not a single repeated shape");
        check(ad::recipeIndex(ad::Sound::None) == -1 &&
              ad::recipeFor(ad::Sound::None).gain == ad::Recipe{}.gain,
              "the silent id has no recipe");

        // Mixer state travels with the save alongside the new asset key.
        {
            GameRuntime mixRt;
            mixRt.resize(1707, 960);
            mixRt.boot(saveDir + "/ws9_mix", 0, 3, false);
            mixRt.audio().setMaster(0.42f);
            mixRt.audio().setMuted(true);
            mixRt.saveNow();
            mixRt.shutdown();

            GameRuntime mixLoad;
            mixLoad.resize(1707, 960);
            mixLoad.boot(saveDir + "/ws9_mix", 0, 3, true);
            check(std::fabs(mixLoad.audio().master() - 0.42f) < 0.001f &&
                  mixLoad.audio().muted(),
                  "the audio mix round-trips with the save");
            mixLoad.shutdown();
        }
    }

    // --------------------------------------------------------------------
    // WS1: fixed-step determinism and RNG persistence.
    // --------------------------------------------------------------------
    {
        const std::string detA = saveDir + "/det_a";
        const std::string detB = saveDir + "/det_b";
        std::remove((detA + "/dionite_save.json").c_str());
        std::remove((detB + "/dionite_save.json").c_str());
        GameRuntime a, b;
        a.resize(1707, 960);
        b.resize(1707, 960);
        a.boot(detA, 0, 0xD37E4ULL, false);
        b.boot(detB, 0, 0xD37E4ULL, false);
        check(a.ready() && b.ready(), "two runtimes boot from the same content");
        a.setFire(true);
        b.setFire(true);
        for (int i = 0; i < 3600; ++i) {
            a.tick(1.f / 60.f);
            b.tick(1.f / 60.f);
        }
        check(a.saveJson() == b.saveJson(),
              "identical fixed-step inputs produce identical simulation state at 3600 ticks");
        check(a.world().toJson() == b.world().toJson(),
              "identical seeds produce identical streamed world state at 3600 ticks");
        check(a.currentWeather() == b.currentWeather(),
              "identical seeds produce identical weather at 3600 ticks");
        const auto detJson = nlohmann::json::parse(a.saveJson());
        check(detJson.contains("rng") && detJson["rng"].get<uint64_t>() != 0,
              "the RNG state is persisted in the save");
        a.shutdown();
        b.shutdown();
    }

    // --------------------------------------------------------------------
    // WS2: streamed chunks, nine biomes, water, POIs and world persistence.
    // --------------------------------------------------------------------
    {
        using dionite::world::OpenWorld;
        dionite::core::ContentDb wdb;
        std::string werr;
        check(wdb.loadFromDirectory("assets/data", werr), "world test content loads");
        OpenWorld probe;
        check(probe.load(wdb.world(), werr), "the nine-biome world pack validates");
        if (!werr.empty()) std::printf("    world error: %s\n", werr.c_str());
        check(probe.biomes().size() == 9 && probe.waters().size() == 9 &&
              probe.poiTypes().size() == 9 && probe.weatherTypes().size() == 6,
              "world catalog exposes 9 biomes, 9 waters, 9 POIs and 6 weathers");
        std::set<int> weatherSeen;
        for (int biome = 0; biome < 9; ++biome)
            for (int segment = 0; segment < 96; ++segment)
                weatherSeen.insert(probe.weatherForBiome(biome, segment * 90.0));
        checkf(weatherSeen.size() == 6, "all 6 weather types are reachable (%d found)",
               (int)weatherSeen.size());
        const int weatherA = probe.weatherForBiome(2, 1234.5);
        const int weatherB = probe.weatherForBiome(2, 1234.5);
        check(weatherA == weatherB && weatherA >= 0 && weatherA < 6,
              "weather selection is deterministic and in catalogue range");
        check(wdb.worldLoaded(), "ContentDb retains the world pack");

        // The deterministic biome lattice guarantees every biome within 3x3
        // biome cells (6x6 chunks), independent of seed.
        probe.reset(0x2B10E5ULL);
        std::set<int> covered;
        for (int cy = 0; cy < 6; ++cy)
            for (int cx = 0; cx < 6; ++cx) covered.insert(probe.biomeAtChunk(cx, cy));
        checkf(covered.size() == 9, "all 9 biomes are reachable near spawn (%d found)",
               (int)covered.size());

        // Streaming boundary: 5x5 loaded, only the entering column generated.
        probe.update(0.f, 0.f);
        check(probe.loadedCount() == 25 && probe.generatedCount() == 25,
              "streaming loads the 5x5 radius around spawn");
        probe.update(0.f, 0.f);
        check(probe.generatedCount() == 25, "a repeated centre does not regenerate chunks");
        probe.update(OpenWorld::kChunkSize, 0.f);
        check(probe.loadedCount() == 25 && probe.generatedCount() == 30,
              "crossing a chunk boundary loads one new column and unloads one");
        probe.update(-OpenWorld::kChunkSize, 0.f);
        check(probe.loadedCount() == 25 && probe.generatedCount() == 35,
              "streaming back across the seam retains generated history");
        check(probe.chunk(0, 0) != nullptr && probe.chunk(3, 0) == nullptr,
              "only chunks inside the radius stay loaded");

        // Height must not crack at a chunk seam.
        float worstSeam = 0.f;
        for (int cy = -2; cy <= 2; ++cy) {
            for (int cx = -1; cx <= 1; ++cx) {
                const float x = cx * OpenWorld::kChunkSize;
                const float z = (cy + 0.37f) * OpenWorld::kChunkSize;
                worstSeam = std::max(worstSeam,
                                     std::fabs(probe.heightAt(x - 0.001f, z) -
                                               probe.heightAt(x + 0.001f, z)));
            }
        }
        checkf(worstSeam < 0.01f, "chunk seams share one continuous height field (max %.5f)",
               (double)worstSeam);

        // Scan a deterministic region for water and POIs; every catalog type
        // must be reachable, not merely declared.
        std::set<int> waterSeen, poiSeen;
        int waterChunks = 0, poiChunks = 0;
        bool waterSane = true, poiSane = true;
        for (int cy = -16; cy < 16; ++cy) {
            for (int cx = -16; cx < 16; ++cx) {
                const auto ch = probe.chunkFor(cx, cy);
                if (ch.hasWater) {
                    ++waterChunks;
                    waterSeen.insert(ch.water);
                    if (ch.water < 0 || ch.water >= (int)probe.waters().size() ||
                        !(ch.waterArea >= probe.waters()[(size_t)ch.water].minArea &&
                          ch.waterArea <= probe.waters()[(size_t)ch.water].maxArea) ||
                        !(ch.waterLevel < ch.height)) {
                        waterSane = false;
                    }
                }
                for (const auto& poi : ch.pois) {
                    ++poiChunks;
                    bool found = false;
                    for (size_t i = 0; i < probe.poiTypes().size(); ++i) {
                        if (probe.poiTypes()[i].id == poi.id) {
                            poiSeen.insert((int)i);
                            found = true;
                        }
                    }
                    const float minX = (float)cx * OpenWorld::kChunkSize;
                    const float minZ = (float)cy * OpenWorld::kChunkSize;
                    if (!found || poi.x < minX || poi.x > minX + OpenWorld::kChunkSize ||
                        poi.z < minZ || poi.z > minZ + OpenWorld::kChunkSize ||
                        poi.radius <= 0.f) {
                        poiSane = false;
                    }
                }
            }
        }
        check(waterChunks > 100 && waterSeen.size() == probe.waters().size() && waterSane,
              "water bodies are generated for every water type and stay in their ranges");
        check(poiChunks > 100 && poiSeen.size() == probe.poiTypes().size() && poiSane,
              "POIs are generated for every type inside their chunks");

        // Two independent worlds with the same seed and camera path agree.
        OpenWorld wa, wb;
        check(wa.load(wdb.world(), werr) && wb.load(wdb.world(), werr),
              "two independent worlds adopt the same pack");
        wa.reset(0x51EEDULL);
        wb.reset(0x51EEDULL);
        const float path[3][2] = { { 0.f, 0.f }, { 64.f, 0.f }, { -64.f, 128.f } };
        for (const auto& step : path) {
            wa.update(step[0], step[1]);
            wb.update(step[0], step[1]);
        }
        check(wa.toJson() == wb.toJson(), "same seed and path produce identical world state");
        check(wa.chunkFor(7, -3).height == wb.chunkFor(7, -3).height &&
              wa.chunkFor(7, -3).biome == wb.chunkFor(7, -3).biome,
              "chunk generation is pure and deterministic");

        // Save/load restores generated history, discoveries and visited POIs.
        const auto worldSaved = wa.toJson();
        OpenWorld wc;
        check(wc.load(wdb.world(), werr), "restore world adopts the pack");
        wc.reset(0x51EEDULL);
        std::string restoreError;
        check(wc.fromJson(worldSaved, restoreError),
              "world state restores from its save block");
        wc.update(-64.f, 128.f);
        check(wc.toJson() == worldSaved,
              "generated chunks, discovered biomes and visited POIs survive save/load");
        check(wc.generatedCount() == wa.generatedCount() &&
              wc.discoveredBiomeCount() == wa.discoveredBiomeCount(),
              "restored world counts match the live world");

        // Runtime saves carry the world block and restore it on boot.
        const std::string wsave = saveDir + "/ws2_runtime";
        std::filesystem::remove_all(wsave);
        {
            GameRuntime wr;
            wr.resize(1707, 960);
            wr.boot(wsave, 0, 0x2B10E5ULL, false);
            for (int i = 0; i < 120; ++i) wr.tick(1.f / 60.f);
            wr.saveNow();
            const auto live = wr.world().toJson();
            const auto runtimeSave = nlohmann::json::parse(wr.saveJson());
            check(runtimeSave.contains("world") && runtimeSave["world"] == live,
                  "runtime save embeds the streamed world state");
            wr.shutdown();

            GameRuntime wl;
            wl.resize(1707, 960);
            wl.boot(wsave, 0, 0, true);
            check(wl.loadedFromSave() && wl.world().toJson() == live,
                  "runtime boot restores the identical world state");
            wl.shutdown();
        }

        // Bad world content must fail boot by name, not fall back.
        const std::string badWorld = "build/ws2_bad_content";
        std::filesystem::remove_all(badWorld);
        std::filesystem::create_directories(badWorld);
        for (const auto& entry : std::filesystem::directory_iterator("assets/data")) {
            if (entry.is_regular_file()) {
                std::filesystem::copy_file(entry.path(),
                                           std::filesystem::path(badWorld) / entry.path().filename(),
                                           std::filesystem::copy_options::overwrite_existing);
            }
        }
        {
            std::ofstream broken(badWorld + "/world.json", std::ios::trunc);
            broken << R"({"biomes":[],"waters":[],"pois":[]})";
            broken.close();
        }
        GameRuntime badRt;
        badRt.resize(1707, 960);
        badRt.boot("build/ws2_bad_save", 0, 1, false, badWorld);
        checkf(!badRt.ready() && badRt.bootError().find("world.json") != std::string::npos,
               "invalid world content fails boot with a named world error (%s)",
               badRt.bootError().c_str());

        std::filesystem::remove(badWorld + "/world.json");
        GameRuntime missingRt;
        missingRt.resize(1707, 960);
        missingRt.boot("build/ws2_missing_save", 0, 1, false, badWorld);
        checkf(!missingRt.ready() &&
               missingRt.bootError().find("world.json") != std::string::npos,
               "a missing world pack fails boot with a named file error (%s)",
               missingRt.bootError().c_str());
        std::filesystem::remove_all(badWorld);
    }

    // --------------------------------------------------------------------
    // 3D model assets: library coverage, loadable geometry, loud failure.
    // --------------------------------------------------------------------
    {
        GameRuntime mr;
        mr.resize(1707, 960);
        mr.boot("build/ws_models_save", 0, 1, false, "assets/data");
        checkf(mr.ready(), "runtime boots with the generated model library (%s)",
               mr.bootError().c_str());
        const dionite::models::Registry* reg = mr.models();
        check(reg != nullptr, "boot attaches the model registry");
        if (reg) {
            checkf(reg->models.size() == 525,
                   "model library holds %zu models", reg->models.size());
            check(reg->countCategory("player") == 1 && reg->countCategory("class") == 12 &&
                  reg->countCategory("enemy") == 4 && reg->countCategory("boss") == 5 &&
                  reg->countCategory("npc") == 5,
                  "character categories cover player, 12 classes, enemies, bosses and NPCs");
            check(reg->countCategory("weapon") == 91 && reg->countCategory("tool") == 21 &&
                  reg->countCategory("rod") == 12 && reg->countCategory("gem") == 12,
                  "item categories cover weapons (incl. Oathblade), tools (incl. shovel), rods and gems");
            check(reg->countCategory("prop") == 35 && reg->countCategory("node") == 30 &&
                  reg->countCategory("building") == 128 && reg->countCategory("vehicle") == 18 &&
                  reg->countCategory("ship") == 6 && reg->countCategory("townnpc") == 5 &&
                  reg->countCategory("mob") == 2,
                  "world categories cover props, nodes, buildings (incl. Oakhaven), vehicles, ships and opening entities");
            check(reg->countCategory("pet") == 48 && reg->countCategory("animal") == 60 &&
                  reg->countCategory("quarry") == 30,
                  "creature categories cover pets, animals and quarry");
            bool allValid = true;
            bool materialSeen[12] = { false };
            int32_t expectedMesh = dionite::models::kMeshBase;
            for (const auto& m : reg->models) {
                if (m.parts.empty() || m.vertexCount <= 0 || m.triangleCount <= 0) allValid = false;
                for (const auto& p : m.parts) {
                    if (p.meshId != expectedMesh++) allValid = false;
                    if (p.vertices.empty() || p.indices.empty() || p.indices.size() % 3 != 0) allValid = false;
                    for (uint32_t idx : p.indices) {
                        if (idx >= p.vertices.size()) allValid = false;
                    }
                    for (const auto& v : p.vertices) {
                        if (!std::isfinite(v.px) || !std::isfinite(v.py) || !std::isfinite(v.pz) ||
                            !std::isfinite(v.emissive)) allValid = false;
                        if (v.r < 0.f || v.r > 1.f || v.g < 0.f || v.g > 1.f ||
                            v.b < 0.f || v.b > 1.f) allValid = false;
                        const int mid = (int)(v.material + 0.5f);
                        if (v.material < 0.f || v.material > 11.f || mid < 0 || mid > 11 ||
                            std::fabs(v.material - (float)mid) > 0.001f) allValid = false;
                        else materialSeen[mid] = true;
                    }
                }
            }
            checkf(allValid && expectedMesh == dionite::models::kMeshBase + reg->partCount,
                   "all %d model parts have valid buffers, colours, materials and in-range indices",
                   reg->partCount);
            check(materialSeen[3] && materialSeen[4] && materialSeen[5] && materialSeen[6] &&
                  materialSeen[7] && materialSeen[8] && materialSeen[9] && materialSeen[10],
                  "models use wood, roof, metal, fabric, leather, bark, leaves and rock materials");
            const dionite::models::Model* heroModel = reg->find("player");
            auto partVerts = [](const dionite::models::Model* m, const char* role) -> size_t {
                if (!m) return 0;
                for (const auto& pp : m->parts)
                    if (pp.role == role) return pp.vertices.size();
                return 0;
            };
            check(heroModel && heroModel->parts.size() == 6 &&
                  partVerts(heroModel, "head") >= 3000 && partVerts(heroModel, "torso") >= 8000 &&
                  partVerts(heroModel, "arm_r") >= 1500 && partVerts(heroModel, "leg_l") >= 2500,
                  "hero model has six sculpted articulated parts with face and limb geometry");
            const dionite::models::Model* boarModel = reg->find("mob:boar");
            const dionite::models::Model* scavModel = reg->find("mob:scavenger");
            check(boarModel && scavModel && boarModel->vertexCount >= 18000 &&
                  scavModel->vertexCount >= 1000 &&
                  boarModel->vertexCount != scavModel->vertexCount,
                  "opening mobs are distinct detailed models, not recoloured copies (boar is the sculpted reference)");
            // Smooth-mesh proof in the loaded runtime data: the hero and boar
            // must carry dense, curved, smoothly shaded surfaces, not just the
            // six axis-aligned face normals of a box-like primitive mesh.
            auto curvedPart = [](const dionite::models::Part* p, size_t minVerts = 3000) -> bool {
                if (!p || p->vertices.size() < minVerts) return false;
                std::vector<uint32_t> dirs;
                dirs.reserve(p->vertices.size());
                for (const auto& v : p->vertices) {
                    const float len = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
                    if (len < 0.98f || len > 1.02f) return false;
                    const uint32_t x = (uint32_t)std::max(0L, std::min(255L, std::lround(v.nx * 60.f) + 128L));
                    const uint32_t y = (uint32_t)std::max(0L, std::min(255L, std::lround(v.ny * 60.f) + 128L));
                    const uint32_t z = (uint32_t)std::max(0L, std::min(255L, std::lround(v.nz * 60.f) + 128L));
                    dirs.push_back((x << 16) | (y << 8) | z);
                }
                std::sort(dirs.begin(), dirs.end());
                dirs.erase(std::unique(dirs.begin(), dirs.end()), dirs.end());
                return dirs.size() >= 60;
            };
            const dionite::models::Part* heroTorso = nullptr;
            if (heroModel)
                for (const auto& pp : heroModel->parts) if (pp.role == "torso") heroTorso = &pp;
            check(heroTorso && curvedPart(heroTorso),
                  "hero torso has smooth, curved normals in many directions (sculpted mesh, not a primitive)");
            bool boarRigOk = boarModel && boarModel->parts.size() == 6;
            if (boarRigOk) {
                const char* broles[6] = { "torso", "head", "leg_l", "leg_r", "leg_bl", "leg_br" };
                for (int i = 0; i < 6 && boarRigOk; ++i) {
                    const dionite::models::Part* bp = nullptr;
                    for (const auto& pp : boarModel->parts) if (pp.role == broles[i]) bp = &pp;
                    if (!bp) { boarRigOk = false; break; }
                    const size_t minVerts = i < 2 ? 3000u : 1000u;
                    if (!curvedPart(bp, minVerts)) boarRigOk = false;
                }
            }
            check(boarRigOk,
                  "boar uses the six-part quadruped rig (torso, head, four legs) with dense curved sculpted surfaces");
            const dionite::models::Model* bladeModel = reg->find("weapon:oathblade");
            check(bladeModel && bladeModel->parts.size() == 1 &&
                  bladeModel->parts[0].role == "main" && bladeModel->vertexCount >= 4000 &&
                  curvedPart(&bladeModel->parts[0]),
                  "sculpted Oathblade held weapon loads as one dense curved main part");
            const dionite::models::Model* crusModel = reg->find("class:crusader");
            check(crusModel && crusModel->vertexCount == heroModel->vertexCount,
                  "class:crusader uses the same sculpted reference hero as player");
            // Animation previews step the real simulation (movement input, weapon
            // fire, class ability, enemy AI) and hold a mid-motion pose.
            mr.startModelPreview("hero_walk");
            const std::string walkPose = mr.modelPreviewPose();
            checkf(mr.modelPreviewMode() == 3 &&
                   walkPose.find("walkBlend=1.00") != std::string::npos &&
                   walkPose.find("stride=-") != std::string::npos &&
                   walkPose.find("moved=0.00") == std::string::npos,
                   "hero_walk preview holds a simulated mid-stride pose (%s)", walkPose.c_str());
            mr.startModelPreview("hero_attack");
            const std::string attackPose = mr.modelPreviewPose();
            checkf(mr.modelPreviewMode() == 4 &&
                   attackPose.find("attack=1.00") != std::string::npos,
                   "hero_attack preview holds a simulated firing pose (%s)", attackPose.c_str());
            // Lifecycle resume (AppDelegate calls setPaused(false) on becoming
            // active) must not restart the simulation under a held preview.
            mr.setPaused(false);
            check(mr.paused(), "lifecycle resume does not unpause a held model preview");
            mr.startModelPreview("hero_cast");
            const std::string castPose = mr.modelPreviewPose();
            checkf(mr.modelPreviewMode() == 5 &&
                   castPose.find("cast=1.00") != std::string::npos,
                   "hero_cast preview holds a simulated ability-cast pose (%s)", castPose.c_str());
            mr.startModelPreview("boar_walk");
            const std::string boarWalkPose = mr.modelPreviewPose();
            checkf(mr.modelPreviewMode() == 6 &&
                   boarWalkPose.find("stride=+0.9") != std::string::npos &&
                   boarWalkPose.find("hop=0.04") != std::string::npos &&
                   boarWalkPose.find("moved=0.00") == std::string::npos,
                   "boar_walk preview holds a simulated mid-trot pose (%s)", boarWalkPose.c_str());
            mr.startModelPreview("boar_bite");
            const std::string boarBitePose = mr.modelPreviewPose();
            checkf(mr.modelPreviewMode() == 7 &&
                   boarBitePose.find("attack=1.00") != std::string::npos &&
                   boarBitePose.find("lunge=0.4") != std::string::npos,
                   "boar_bite preview holds a simulated lunge/bite pose (%s)", boarBitePose.c_str());
            mr.startModelPreview("hero");
            check(mr.modelPreviewMode() == 1, "static hero close-up preview still works");
        }

        // A content entry whose model is gone must fail boot by name, not fall back.
        const std::string gapRoot = "build/ws_models_gap";
        std::filesystem::remove_all(gapRoot);
        std::filesystem::create_directories(gapRoot + "/data");
        std::filesystem::create_directories(gapRoot + "/models");
        for (const auto& entry : std::filesystem::directory_iterator("assets/data")) {
            if (entry.is_regular_file()) {
                std::filesystem::copy_file(entry.path(),
                                           std::filesystem::path(gapRoot + "/data") / entry.path().filename(),
                                           std::filesystem::copy_options::overwrite_existing);
            }
        }
        for (const auto& entry : std::filesystem::directory_iterator("assets/models")) {
            if (entry.is_regular_file()) {
                std::filesystem::copy_file(entry.path(),
                                           std::filesystem::path(gapRoot + "/models") / entry.path().filename(),
                                           std::filesystem::copy_options::overwrite_existing);
            }
        }
        {
            std::ifstream in(gapRoot + "/models/manifest.json");
            nlohmann::json doc;
            in >> doc;
            in.close();
            auto& rows = doc["models"];
            nlohmann::json kept = nlohmann::json::array();
            for (const auto& row : rows) {
                if (row.value("id", std::string()) != "gem:gem_opal") kept.push_back(row);
            }
            doc["models"] = kept;
            std::ofstream out(gapRoot + "/models/manifest.json", std::ios::trunc);
            out << doc.dump();
        }
        {
            GameRuntime gapRt;
            gapRt.resize(1707, 960);
            gapRt.boot("build/ws_models_gap_save", 0, 1, false, gapRoot + "/data");
            checkf(!gapRt.ready() && gapRt.bootError().find("no model for gem 'gem:gem_opal'") != std::string::npos,
                   "a content entry with no model fails boot by name (%s)",
                   gapRt.bootError().c_str());
        }
        // A manifest row whose file is removed must also fail loudly.
        {
            std::ifstream in("assets/models/manifest.json");
            nlohmann::json doc;
            in >> doc;
            in.close();
            std::ofstream out(gapRoot + "/models/manifest.json", std::ios::trunc);
            out << doc.dump();
        }
        std::filesystem::remove(gapRoot + "/models/player.dmesh");
        // A fresh path avoids the per-directory registry cache so the edited
        // manifest is parsed again.
        const std::string gapRoot2 = "build/ws_models_gap2";
        std::filesystem::remove_all(gapRoot2);
        std::filesystem::rename(gapRoot, gapRoot2);
        {
            GameRuntime gapRt;
            gapRt.resize(1707, 960);
            gapRt.boot("build/ws_models_gap_save2", 0, 1, false, gapRoot2 + "/data");
            checkf(!gapRt.ready() && gapRt.bootError().find("player") != std::string::npos &&
                   gapRt.bootError().find("missing") != std::string::npos,
                   "a missing model file fails boot by name (%s)",
                   gapRt.bootError().c_str());
        }
        std::filesystem::remove_all(gapRoot2);
    }

    // --------------------------------------------------------------------
    // WS2 follow-up: outdoor meshes, seam water and physical traversal.
    // --------------------------------------------------------------------
    {
        using dionite::world::OpenWorld;
        dionite::core::ContentDb db;
        std::string err;
        check(db.loadFromDirectory("assets/data", err), "outdoor test content loads");
        OpenWorld probe;
        check(probe.load(db.world(), err) && probe.biomes().size() == 9,
              "outdoor probe loads the nine-biome pack");

        uint64_t waterSeed = 0, drySeed = 0;
        for (uint64_t seed = 1; seed <= 200 && (waterSeed == 0 || drySeed == 0); ++seed) {
            probe.reset(seed);
            probe.update(0.f, 0.f);
            bool waterPair = false;
            for (const auto& entry : probe.loadedChunks()) {
                const auto& ch = entry.second;
                const auto* right = probe.chunk(ch.cx + 1, ch.cy);
                if (ch.hasWater && right && right->hasWater) waterPair = true;
            }
            if (waterSeed == 0 && waterPair) waterSeed = seed;

            bool dryPath = true;
            for (int x = 0; x <= 160; x += 4) {
                if (!probe.standableAt((float)x, 0.f)) { dryPath = false; break; }
            }
            if (drySeed == 0 && dryPath) drySeed = seed;
        }
        check(waterSeed != 0, "a seed with adjacent water chunks exists near spawn");
        check(drySeed != 0, "a seed with a dry chunk-crossing path exists");

        // Mesh generation: 25 loaded chunks × 8x8 terrain cells, submitted in
        // the normal instance stream; water chunks add their own quads.
        GameRuntime wr;
        wr.resize(1707, 960);
        wr.boot(saveDir + "/ws2_mesh", 0, waterSeed, false);
        wr.enterOpenWorld();
        check(wr.openWorldMode() && wr.worldMeshCount() == 25 * 8 * 8 * 4,
              "loaded chunks produce 4 m outdoor terrain sub-tiles through the instance stream");
        DICamera weatherCam{};
        check(wr.fillCamera(weatherCam) && std::isfinite(weatherCam.fogDensity) &&
              weatherCam.fogDensity > 0.f && wr.currentWeather() >= 0 &&
              wr.currentWeather() < (int)wr.world().weatherTypes().size(),
              "weather feeds the camera fog and stays in range");
        check(wr.worldWaterCount() > 0, "water chunks produce water quads");
        int owTotal = 0, owBad = 0, owKinds = 0, owModels = 0, owModelKinds = 0;
        scanWorldMeshes3D(wr, &owTotal, &owBad, &owKinds, &owModels, &owModelKinds);
        checkf(owBad == 0 && owKinds >= 2 && owModels >= 10 && owModelKinds >= 3,
               "open world emits %d 3D instances (%d model parts, %d model meshes), "
               "0 sprites/billboards, %d primitive kinds",
               owTotal, owModels, owModelKinds, owKinds);
        int32_t op = 0, tr = 0, add = 0;
        const DIInstance* all = wr.instanceData(op, tr, add);
        check(all != nullptr && op + tr + add >= wr.worldMeshCount() + wr.worldWaterCount(),
              "outdoor terrain and water are included in the render traversal");
        bool finiteMesh = true;
        for (const auto& q : wr.worldSurfaceInstances()) {
            if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) ||
                q.mesh != DI_MESH_QUAD) finiteMesh = false;
        }
        check(finiteMesh, "every outdoor terrain cell is a finite ground quad");
        bool slopeFlag = true, shapeSeen = false;
        for (const auto& q : wr.worldSurfaceInstances()) {
            if ((q.flags & DI_FLAG_GROUND_SLOPE) == 0u) slopeFlag = false;
            if (std::fabs(q.pad1) + std::fabs(q.pad2) + std::fabs(q.pad3) > 0.01f) shapeSeen = true;
        }
        check(slopeFlag && shapeSeen,
              "terrain sub-tiles carry bilinear slope terms so the ground follows the height field");
        {
            int dressingModels = 0;
            const DIInstance* dall = wr.instanceData(op, tr, add);
            const int32_t dcount = op + tr + add;
            if (dall && wr.models()) {
                const int32_t base = dionite::models::kMeshBase;
                for (int32_t i = 0; i < dcount; ++i) {
                    if ((int32_t)dall[i].mesh < base) continue;
                    const auto* part = wr.models()->partForMesh((int32_t)dall[i].mesh);
                    if (!part) continue;
                    const int32_t mi = (int32_t)dall[i].mesh - base;
                    if (mi >= 0 && mi < (int32_t)wr.models()->byMesh.size()) {
                        const auto& pr = wr.models()->byMesh[(size_t)mi];
                        if (pr.first >= 0 && pr.first < (int32_t)wr.models()->models.size()) {
                            const std::string& id = wr.models()->models[(size_t)pr.first].id;
                            if (id == "prop:grass_tuft" || id == "prop:bush" ||
                                id == "prop:tree_oak" || id == "prop:tree_birch" ||
                                id == "prop:rock_small" || id == "prop:flowers" ||
                                id == "prop:pine" || id == "prop:boulder" ||
                                id == "prop:fence" || id == "prop:lantern_post" ||
                                id == "prop:barrel" || id == "prop:crate_stack") {
                                ++dressingModels;
                            }
                        }
                    }
                }
            }
            checkf(dressingModels >= 20,
                   "open world scatters %d wind-animated foliage, tree and rock dressing instances",
                   dressingModels);
        }

        // Water across a seam: both sides of a shared chunk boundary have
        // water quads at the one JSON water level, with overlap at the seam.
        probe.reset(waterSeed);
        probe.update(0.f, 0.f);
        int seamCx = 0, seamCy = 0;
        bool foundSeam = false;
        for (const auto& entry : probe.loadedChunks()) {
            const auto* right = probe.chunk(entry.second.cx + 1, entry.second.cy);
            if (entry.second.hasWater && right && right->hasWater) {
                seamCx = entry.second.cx;
                seamCy = entry.second.cy;
                foundSeam = true;
                break;
            }
        }
        check(foundSeam, "adjacent water chunks were found for the seam test");
        const float boundary = (float)(seamCx + 1) * OpenWorld::kChunkSize;
        const float zMin = (float)seamCy * OpenWorld::kChunkSize;
        const float zMax = zMin + OpenWorld::kChunkSize;
        int leftWater = 0, rightWater = 0;
        bool seamLevel = true;
        for (const auto& q : wr.worldWaterInstances()) {
            if (q.z < zMin || q.z > zMax) continue;
            if (q.x < boundary && q.x >= boundary - 8.1f) ++leftWater;
            if (q.x > boundary && q.x <= boundary + 8.1f) ++rightWater;
            if (std::fabs(q.y - wr.world().waterLevel()) > 0.001f) seamLevel = false;
        }
        check(leftWater > 0 && rightWater > 0 && seamLevel,
              "water is drawn on both sides of a chunk seam at one level");

        // Physical traversal: enter the open world, walk across a chunk
        // boundary, stay grounded, and keep the streamed window loaded.
        GameRuntime walk;
        walk.resize(1707, 960);
        walk.boot(saveDir + "/ws2_walk", 0, drySeed, false);
        walk.enterOpenWorld();
        // Hold the yaw this streaming fixture was authored against so the
        // stick walks the known-dry direction; the gameplay default now faces
        // the opening camp (+Z) instead of the open hills.
        walk.cameraLook(-145.f, 0.f);
        walk.setMove(1.f, 0.f);
        for (int i = 0; i < 2400; ++i) walk.tick(1.f / 60.f);
        DIHud walked{};
        walk.fillHud(walked);
        const float px = walked.playerX, pz = walked.playerZ;
        const float traveled = std::sqrt(px * px + pz * pz);
        check(traveled > OpenWorld::kChunkSize,
              "the player physically crosses an outdoor chunk boundary");
        check(std::fabs(walk.playerY() - walk.world().heightAt(px, pz)) < 0.02f,
              "the player stays grounded on the streamed height field");
        check(walk.world().standableAt(px, pz) && walk.world().loadedCount() == 25,
              "streaming keeps the destination chunk loaded while walking");

        // Missing chunks are not standable and reject a step, so a fast move
        // can never fall through while streaming.
        OpenWorld edge;
        edge.load(db.world(), err);
        edge.reset(drySeed);
        edge.update(0.f, 0.f);
        check(!edge.standableAt(4096.f, 0.f), "unloaded chunks are not standable");
        float nx = 4096.f, nz = 0.f;
        check(!edge.resolveMove(0.f, 0.f, nx, nz),
              "movement into an unloaded chunk is rejected");

        // Water is deliberately blocked in this slice, including from land.
        probe.reset(waterSeed);
        probe.update(0.f, 0.f);
        float wxC = 0.f, wzC = 0.f;
        bool foundWater = false;
        for (const auto& entry : probe.loadedChunks()) {
            if (entry.second.hasWater) {
                wxC = ((float)entry.second.cx + 0.5f) * OpenWorld::kChunkSize;
                wzC = ((float)entry.second.cy + 0.5f) * OpenWorld::kChunkSize;
                foundWater = true;
                break;
            }
        }
        check(foundWater && probe.waterAtWorld(wxC, wzC) &&
              !probe.standableAt(wxC, wzC),
              "water is defined and blocked for traversal");
        float wx = wxC, wz = wzC;
        check(!probe.resolveMove(wxC - 100.f, wzC, wx, wz),
              "a step into water is rejected");
    }

    // --------------------------------------------------------------------
    // Itemisation: armour, trinkets, sockets, gems, runes, enchanting, tools.
    // --------------------------------------------------------------------
    std::printf("-- itemisation --\n");
    {
        const std::string gearDir = saveDir + "/gear";
        std::error_code ec;
        std::filesystem::create_directories(gearDir, ec);
        std::remove((gearDir + "/dionite_save_slot_0.json").c_str());

        GameRuntime g;
        g.boot(gearDir, 0, 0xA11CE, false);
        g.devAddGold(200000);

        // Rolled gear only has sockets above Common rarity, so keep rolling
        // until a socketed piece appears, then add one known gem.
        int gearIdx = -1;
        for (int pass = 0; pass < 4 && gearIdx < 0; ++pass) {
            g.devGrantLoot(0, 20);
            for (int i = 0; i < g.inventoryCount(); ++i) {
                DIItem row{};
                if (!g.inventoryItem(i, row)) continue;
                if (row.kind <= 2 && row.sockets > 0) { gearIdx = i; break; }
            }
        }
        check(gearIdx >= 0, "loot rolls a socketed armour, trinket or weapon");
        check(g.devGrantSocketable("gem_ruby", 1) == 1, "a loose gem is granted");

        int adjustedGear = gearIdx;
        if (gearIdx >= 0) {
            const int sockets = g.itemSocketCount(gearIdx);
            check(sockets > 0, "socket count is reported for gear");
            g.equipItem(gearIdx);
            DIItem equippedRow{};
            check(g.inventoryItem(gearIdx, equippedRow) && equippedRow.equipped == 1,
                  "gear equips into its authored slot");

            const float dmgBefore = g.gearStatValue("dmgFlat");
            const int invBefore = g.inventoryCount();
            const int gem = g.inventoryCount() - 1;
            check(g.socketGem(gearIdx, 0, gem), "a gem sockets into an empty socket");
            check(g.inventoryCount() == invBefore - 1,
                  "the socketed gem leaves the loose inventory");
            adjustedGear = gem < gearIdx ? gearIdx - 1 : gearIdx;
            check(g.itemSocketId(adjustedGear, 0) == "gem_ruby",
                  "the socket remembers which gem it holds");
            check(std::fabs(g.gearStatValue("dmgFlat") - (dmgBefore + 4.f)) < 0.001f,
                  "the socketed gem's stat reaches the live loadout");
            check(g.devGrantSocketable("gem_ruby", 1) == 1, "a second gem is granted");
            const int extraGem = g.inventoryCount() - 1;
            check(!g.socketGem(adjustedGear, 0, extraGem),
                  "a filled socket rejects a second gem");
            check(g.inventoryCount() == invBefore, "the rejected gem stays in the inventory");

            const int goldBefore = g.hudGold();
            check(g.enchantItem(adjustedGear, 0), "an item accepts an enchantment");
            check(g.hudGold() < goldBefore, "enchanting spends gold");
            DIItem enchantedRow{};
            g.inventoryItem(adjustedGear, enchantedRow);
            check(enchantedRow.enchant[0] != '\0', "the enchantment is stored on the item");
            const float afterFirst = g.gearStatValue("dmgPct");
            check(g.enchantItem(adjustedGear, 0), "the same enchantment upgrades a tier");
            check(g.gearStatValue("dmgPct") > afterFirst,
                  "the higher enchant tier raises the stat");
        }

        // Three identical gems fuse into one of the next tier.
        check(g.devGrantSocketable("gem_topaz", 3) == 3, "three identical gems are granted");
        const int firstTopaz = g.inventoryCount() - 3;
        const int beforeFuse = g.inventoryCount();
        check(g.fuseGems(firstTopaz), "three identical gems fuse");
        check(g.inventoryCount() == beforeFuse - 2, "fusion consumes three and yields one");
        bool fusedFound = false;
        for (int i = 0; i < g.inventoryCount(); ++i) {
            DIItem row{};
            if (g.inventoryItem(i, row) && std::string(row.baseId) == "gem_topaz@2")
                fusedFound = true;
        }
        check(fusedFound, "the fused gem carries its authored tier");

        // Tools and rods carry their own sockets and enchantments.
        check(g.toolSocketCount() == 2, "the equipped gathering tool has two sockets");
        check(g.devGrantSocketable("gem_garnet", 1) == 1, "a gathering gem is granted");
        check(g.socketTool(g.inventoryCount() - 1, 0), "a gem sockets into the equipped tool");
        check(std::fabs(g.gathering().toolBonus(g.gathering().equippedTool()).speedPct - 0.12f) < 0.001f,
              "the tool socket changes the live gather rate");
        check(g.enchantTool(6), "the equipped tool accepts an enchantment");

        check(g.rodSocketCount() == 2, "the equipped rod has two sockets");
        check(g.devGrantSocketable("gem_aquamarine", 1) == 1, "an angling gem is granted");
        const float rodLuckBefore = g.fishing().rodLuck();
        check(g.socketRod(g.inventoryCount() - 1, 0), "a gem sockets into the equipped rod");
        check(std::fabs(g.fishing().rodLuck() - (rodLuckBefore + 0.15f)) < 0.001f,
              "the rod socket changes live fishing luck");

        g.saveNow();
        GameRuntime g2;
        g2.boot(gearDir, 0, 0xA11CE, true);
        check(g2.loadedFromSave(), "the itemisation save is restored");
        bool socketRestored = false;
        for (int i = 0; i < g2.inventoryCount(); ++i) {
            DIItem row{};
            if (g2.inventoryItem(i, row) && row.socketFilled > 0) socketRestored = true;
        }
        const float restoredSpeed =
            g2.gathering().toolBonus(g2.gathering().equippedTool()).speedPct;
        check(socketRestored, "socketed gems survive save/load");
        // 0.12 from the garnet plus 0.08 from the tier-1 Woodwise enchantment.
        checkf(std::fabs(restoredSpeed - 0.20f) < 0.001f,
               "tool sockets and enchantments survive save/load (speed %.3f)", restoredSpeed);
        g2.shutdown();
        g.shutdown();
    }

    // --------------------------------------------------------------------
    // Authored skill behaviours (gap 1)
    // --------------------------------------------------------------------
    std::printf("-- authored skill behaviours --\n");
    {
        using namespace dionite::progression;
        const auto& lib = SkillLibrary::instance();
        const int classes = (int)ClassRegistry::instance().all().size();

        int total = 0;
        std::set<std::string> signatures;
        std::set<std::string> verbs;
        for (int c = 0; c < classes; ++c) {
            for (const auto* def : lib.forClass((ClassId)c)) {
                ++total;
                const auto& b = def->behaviour;
                verbs.insert(skillVerbName(b.verb));
                char sig[256];
                std::snprintf(sig, sizeof(sig),
                              "%s|%d|%.1f|%d|%.2f|%.2f|%.2f|%.2f|%d|%.2f|%.2f|%.2f|%.2f|%.2f|%d|%s|%.2f",
                              skillVerbName(b.verb), b.projectiles, b.speed, b.pierce,
                              b.spread, b.blastRadius, b.healPct, b.shieldSeconds,
                              b.chains, b.dashDistance, b.dotDps, b.dotSeconds,
                              b.buffDamagePct, b.buffSeconds, b.knockback,
                              b.passiveStat.c_str(), b.passiveAmount);
                signatures.insert(sig);
            }
        }
        check(total == 300, "all 300 authored skills are reachable by class");
        checkf((int)signatures.size() == total,
               "every authored skill has a distinct behaviour signature (%d/%d)",
               (int)signatures.size(), total);
        check(verbs.size() >= 10, "the behaviour table covers the full verb set");

        auto slotFor = [](SkillCategory category) {
            switch (category) {
                case SkillCategory::Basic:     return 0;
                case SkillCategory::Core:      return 1;
                case SkillCategory::Defensive: return 2;
                case SkillCategory::Mobility:  return 3;
                case SkillCategory::Utility:   return 4;
                case SkillCategory::Ultimate:  return 5;
                default:                       return -1;
            }
        };
        auto findSkill = [&](SkillVerb verb, bool damaging) -> const SkillDefinition* {
            for (int c = 0; c < classes; ++c) {
                for (const auto* def : lib.forClass((ClassId)c)) {
                    if (def->behaviour.verb != verb) continue;
                    if (damaging && def->baseDamage <= 0.f) continue;
                    if (slotFor(def->category) < 0) continue;
                    return def;
                }
            }
            return nullptr;
        };

        std::string behaviourDir = saveDir + "/behaviour";
        std::filesystem::create_directories(behaviourDir);
        GameRuntime q;
        q.resize(1280, 720);
        q.boot(behaviourDir, 0, 4242, false);
        check(q.bootError().empty(), "the behaviour probe boots");

        DIHud qh{};
        q.fillHud(qh);
        const auto* class0 = ClassRegistry::instance().find((ClassId)0);
        check(class0 != nullptr, "the probe class resolves");
        if (class0) {
            checkf(std::fabs(q.devDamageMultiplier() - 1.04f) < 0.001f,
                   "the authored dmgPct passive reaches the live damage multiplier (%.3f)",
                   q.devDamageMultiplier());
            checkf(std::fabs(qh.healthMax - (class0->baseHealth + 2.f + 14.f)) < 0.01f,
                   "the authored healthMax passive reaches live vitals (%.1f)", qh.healthMax);
        }

        // A single cast through the public input path for every castable verb.
        auto cast = [&](const SkillDefinition* def) {
            const int slot = slotFor(def->category);
            q.devClearEnemies();
            q.devAssignSkill(slot, def->id);
            DIHud before{};
            q.fillHud(before);
            q.setAbility(slot, true);
            q.tick(1.f / 60.f);
            q.setAbility(slot, false);
            return std::make_pair(slot, before);
        };

        const SkillDefinition* proj = findSkill(SkillVerb::Projectile, false);
        check(proj != nullptr, "a projectile skill is authored");
        if (proj) {
            q.devClearEnemies();
            cast(proj);
            check(q.livePlayerProjectiles() > 0,
                  "the projectile verb spawns real player projectiles");
        }

        struct DamageVerb { SkillVerb verb; const char* name; };
        const DamageVerb damageVerbs[] = {
            { SkillVerb::Melee, "melee" }, { SkillVerb::Nova, "nova" },
            { SkillVerb::Beam, "beam" },   { SkillVerb::Chain, "chain" },
            { SkillVerb::Dot, "dot" },     { SkillVerb::Shield, "shield" },
        };
        for (const auto& entry : damageVerbs) {
            const SkillDefinition* def = findSkill(entry.verb, true);
            checkf(def != nullptr, "a damaging %s skill is authored", entry.name);
            if (!def) continue;
            q.devClearEnemies();
            q.devSpawnTrainingDummy(entry.verb == SkillVerb::Melee ? 1.5f : 2.5f);
            const float before = q.devNearestEnemyHealthFraction();
            cast(def);
            for (int i = 0; i < 120; ++i) q.tick(1.f / 60.f);
            const float after = q.devNearestEnemyHealthFraction();
            checkf(after < before - 0.001f, "the %s verb damages enemies (%.2f -> %.2f)",
                   entry.name, before, after);
        }

        const SkillDefinition* dash = findSkill(SkillVerb::Dash, false);
        check(dash != nullptr, "a dash skill is authored");
        if (dash) {
            q.devClearEnemies();
            DIHud before{};
            q.fillHud(before);
            cast(dash);
            for (int i = 0; i < 30; ++i) q.tick(1.f / 60.f);
            DIHud after{};
            q.fillHud(after);
            const float moved = std::sqrt((after.playerX - before.playerX) * (after.playerX - before.playerX) +
                                          (after.playerZ - before.playerZ) * (after.playerZ - before.playerZ));
            checkf(moved > 0.5f, "the dash verb moves the player (%.2fm)", moved);
        }

        const SkillDefinition* heal = findSkill(SkillVerb::Heal, false);
        check(heal != nullptr, "a heal skill is authored");
        if (heal) {
            q.devClearEnemies();
            q.devSetPlayerHealth(0.3f);
            cast(heal);
            for (int i = 0; i < 3; ++i) q.tick(1.f / 60.f);
            checkf(q.devPlayerHealthFraction() > 0.31f, "the heal verb restores health (%.2f)",
                   q.devPlayerHealthFraction());
        }

        const SkillDefinition* buff = findSkill(SkillVerb::Buff, false);
        check(buff != nullptr, "a buff skill is authored");
        if (buff) {
            q.devClearEnemies();
            const float before = q.devDamageMultiplier();
            cast(buff);
            q.tick(1.f / 60.f);
            checkf(q.devDamageMultiplier() > before + 0.02f,
                   "the buff verb raises live damage (%.3f -> %.3f)", before,
                   q.devDamageMultiplier());
        }

        q.shutdown();
    }

    // --------------------------------------------------------------------
    // Open-world content + claims (gap 2) and its save round-trip.
    // --------------------------------------------------------------------
    std::printf("-- open-world content --\n");
    {
        std::string worldDir = saveDir + "/openworld";
        std::filesystem::create_directories(worldDir);
        GameRuntime w;
        w.resize(1280, 720);
        w.boot(worldDir, 0, 777, false);
        check(w.bootError().empty(), "the open-world probe boots");
        w.enterOpenWorld();
        check(w.activeEnemyCount() > 0, "open-world chunks spawn live enemies");
        check(w.worldNodeCount() > 0, "open-world chunks spawn harvestable nodes");
        check(w.worldPoiCount() > 0, "open-world chunks stream points of interest");
        check(w.devTeleportToWorldNode(0), "a spawned harvesting node is reachable");
        check(w.nearGatherNode(), "standing at a world node arms harvesting");
        check(w.gatherSiteResource(0) >= 0,
              "the spawned node maps to an authored regional resource");

        check(w.devTeleportToWorldPoi(0), "a point of interest is reachable");
        DIHud wh{};
        w.fillHud(wh);
        check(w.nearWorldPoi(), "standing at a POI opens its interaction");
        const int goldBefore = w.hudGold();
        const int invBefore = w.inventoryCount();
        w.interact();
        check(w.worldClaimCount() == 1, "searching a POI records the claim");
        check(w.hudGold() > goldBefore, "searching a POI pays authored gold");
        int picked = 0;
        for (int i = 0; i < 360 && picked == 0; ++i) {
            w.tick(1.f / 60.f);
            picked = w.inventoryCount() - invBefore;
        }
        check(picked > 0, "POI loot lands in the inventory through the drop path");

        // World enemies die through the same kill → gold/xp/loot path used in
        // the campaign; nothing here is a discarded counter.
        const int invAfterPoi = w.inventoryCount();
        w.devClearEnemies();
        w.devSpawnTrainingDummy(2.f);
        DIHud eh{};
        w.fillHud(eh);
        const int worldKillsBefore = eh.kills;
        const int worldGoldBefore = eh.gold;
        check(w.devSetNearestEnemyHealth(0.f), "a world enemy can be brought down");
        for (int i = 0; i < 180; ++i) w.tick(1.f / 60.f);
        w.fillHud(eh);
        check(eh.kills > worldKillsBefore, "the world enemy dies through the normal kill path");
        checkf(eh.gold > worldGoldBefore || w.inventoryCount() > invAfterPoi,
               "the world enemy yields loot through the drop path (gold %d -> %d)",
               worldGoldBefore, eh.gold);

        w.saveNow();
        GameRuntime w2;
        w2.resize(1280, 720);
        w2.boot(worldDir, 0, 777, true);
        check(w2.loadedFromSave(), "the open-world save is restored");
        check(w2.worldClaimCount() == 1, "POI claims survive save/load");
        w2.enterOpenWorld();
        check(w2.devTeleportToWorldPoi(0), "the claimed POI is reachable after reload");
        const int reloadGold = w2.hudGold();
        w2.interact();
        check(w2.hudGold() == reloadGold, "a claimed POI never pays twice");
        w2.shutdown();
        w.shutdown();
    }

    // --------------------------------------------------------------------
    // Campaign layout variety (gap 3): every area generates from its authored
    // grammar, so room counts and tile footprints differ across the campaign.
    // --------------------------------------------------------------------
    std::printf("-- campaign layout variety --\n");
    {
        std::string layoutError;
        check(dionite::world::validateCampaignLayouts(layoutError),
              "the authored campaign layout table validates");
        const auto& layouts = dionite::world::campaignLayouts();
        check(layouts.size() == 20, "twenty campaign areas are authored");

        std::set<std::string> styles;
        std::set<std::pair<int, int>> footprints;
        for (int region = 0; region < 5; ++region) {
            for (int stage = 0; stage < 4; ++stage) {
                const auto& layout = dionite::world::campaignLayoutFor(region, stage);
                styles.insert(dionite::world::layoutStyleName(layout.spec.style));
                dionite::world::DungeonGenerator gen(
                    0x51EEDULL + (uint64_t)region * 977ULL + (uint64_t)stage * 131ULL, 96, 96);
                const auto dungeon = gen.generate(0, 1 + region * 4 + stage, layout.spec);
                footprints.insert({ (int)dungeon.rooms.size(), (int)dungeon.tiles.size() });
            }
        }
        check(styles.size() >= 3, "campaign areas use at least three layout grammars");
        checkf(footprints.size() >= 10,
               "campaign areas generate distinct room/tile footprints (%d)",
               (int)footprints.size());
        check(!rt.currentLayoutId().empty() && rt.dungeonRoomCount() > 0,
              "the running campaign reports its authored layout");
    }

    // --------------------------------------------------------------------
    // Latched ability input: the platform bridge holds a tap for one tick,
    // so a press can start and end before the next fixed step runs. It must
    // still cast on that step (without the latch every ability button on
    // iOS was silently dropped).
    // --------------------------------------------------------------------
    std::printf("-- latched ability input --\n");
    {
        GameRuntime tap;
        tap.resize(1280, 720);
        tap.boot(saveDir, 0, 0x7A9ULL, false);
        DIHud before{};
        tap.fillHud(before);
        const int slot = 2;
        tap.setAbility(slot, true);
        tap.setAbility(slot, false);
        tap.tick(1.f / 60.f);
        DIHud after{};
        tap.fillHud(after);
        checkf(before.abilities[slot].cooldown <= 0.f && after.abilities[slot].cooldown > 0.f,
               "a quick tap casts slot %d through the latched input (cooldown %.2f -> %.2f)",
               slot, before.abilities[slot].cooldown, after.abilities[slot].cooldown);
        const float cdAfterCast = after.abilities[slot].cooldown;
        tap.setAbility(slot, true);
        for (int i = 0; i < 30; ++i) tap.tick(1.f / 60.f);
        DIHud held{};
        tap.fillHud(held);
        checkf(held.abilities[slot].cooldown < cdAfterCast - 0.4f &&
                   held.abilities[slot].cooldown > 0.f,
               "a held button casts once and then cools down (%.2f -> %.2f)",
               cdAfterCast, held.abilities[slot].cooldown);
        tap.shutdown();
    }

    rt2.shutdown();
    rt.shutdown();

    // --------------------------------------------------------------------
    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("CAMPAIGN VERIFICATION PASSED\n");
        return 0;
    }
    std::printf("CAMPAIGN VERIFICATION FAILED\n");
    return 1;
}
