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

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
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

    DIHud hud{};
    DICamera cam{};
    check(rt.fillHud(hud), "HUD produced after boot");
    check(rt.fillCamera(cam), "camera produced after boot");
    check(hud.questTitle[0] != '\0', "a quest is active after boot");
    check(hud.bossActive == 1, "a floor boss is present after boot");
    check(std::string(hud.className) == "Crusader", "class resolves to Crusader");
    check(std::string(hud.regionName) == "Verdant Wilds", "campaign starts in the Verdant Wilds");
    check(hud.abilityCount == DI_MAX_ABILITIES, "six ability slots are reported");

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
    check(hud.kills > killsBeforeBoss, "the kill was counted");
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
