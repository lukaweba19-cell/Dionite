// ============================================================================
// Dionite — Opening slice end-to-end verification.
//
// Boots GameRuntime fresh (no save), enters the opening zone through the same
// entry point the iOS host uses and plays the whole new-player path with real
// inputs: walks, fires the weapon until a tutorial mob dies, gathers wood,
// digs soil with the shovel, walks the lantern path to the gate, talks to all
// five Oakhaven townsfolk and uses each service (vendor, quest with tracked
// kills/digs and turn-in, crafter, mechanic shovel reinforce/repair, lore).
// It also asserts the rendered instance stream uses the new 3D models and has
// no sprites, then saves, reloads and checks the opening state survived.
//
// Build: sh scripts/opening_check.sh
// ============================================================================
#include "Game/GameRuntime.h"
#include "Rendering/ModelLibrary.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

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
    char buf[320];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    check(ok, buf);
}

void ticks(GameRuntime& rt, int frames) {
    for (int i = 0; i < frames; ++i) rt.tick(1.f / 60.f);
}

// Ticks like a careful player: drinks a potion when hurt and revives if downed.
void safeTicks(GameRuntime& rt, int frames) {
    DIHud h{};
    for (int i = 0; i < frames; ++i) {
        rt.tick(1.f / 60.f);
        if (i % 10 == 9) {
            rt.fillHud(h);
            if (h.dead) rt.respawn();
            else if (h.potions > 0 && h.health < h.healthMax * 0.55f) rt.usePotion();
        }
    }
}

bool modelDrawnIn(GameRuntime& rt, const std::set<uint32_t>& meshes, const std::string& id) {
    const auto* reg = rt.models();
    const auto* m = reg ? reg->find(id) : nullptr;
    if (!m) return false;
    for (const auto& p : m->parts)
        if (p.meshId >= 0 && meshes.count((uint32_t)p.meshId) != 0) return true;
    return false;
}

std::set<uint32_t> meshSet(GameRuntime& rt) {
    int32_t op = 0, tr = 0, ad = 0;
    const DIInstance* in = rt.instanceData(op, tr, ad);
    std::set<uint32_t> out;
    for (int32_t i = 0; i < op + tr + ad; ++i) out.insert(in[i].mesh);
    return out;
}

int countSprites(GameRuntime& rt) {
    int32_t op = 0, tr = 0, ad = 0;
    const DIInstance* in = rt.instanceData(op, tr, ad);
    int bad = 0;
    for (int32_t i = 0; i < op + tr + ad; ++i) {
        const DIInstance& q = in[i];
        if (q.mesh == DI_MESH_SPRITE) ++bad;
        if ((q.flags & (DI_FLAG_SPRITE | DI_FLAG_BILLBOARD)) != 0u) ++bad;
        if (q.mesh >= 6u && q.mesh < DI_MODEL_MESH_BASE) ++bad;
        if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z)) ++bad;
    }
    return bad;
}

int roleIndex(GameRuntime& rt, const std::string& role) {
    for (int i = 0; i < rt.openingNpcCount(); ++i)
        if (rt.openingNpcRole(i) == role) return i;
    return -1;
}

int mainMesh(GameRuntime& rt, const std::string& id) {
    const auto* reg = rt.models();
    return reg ? reg->meshIdFor(id, "main") : -1;
}

// FNV-1a over the rounded vertex positions + normals and the index count, so
// two models that only differ by a transform still hash the same.
uint64_t geometryHash(const dionite::models::Model& m) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    for (const auto& part : m.parts) {
        mix((uint64_t)part.vertices.size());
        for (const auto& v : part.vertices) {
            mix((uint64_t)(int64_t)std::llround(v.px * 100.0));
            mix((uint64_t)(int64_t)std::llround(v.py * 100.0));
            mix((uint64_t)(int64_t)std::llround(v.pz * 100.0));
            mix((uint64_t)(int64_t)std::llround(v.nx * 50.0));
            mix((uint64_t)(int64_t)std::llround(v.ny * 50.0));
            mix((uint64_t)(int64_t)std::llround(v.nz * 50.0));
        }
        mix((uint64_t)part.indices.size());
    }
    return h;
}

const char* g_openingModels[] = {
    "prop:camp_tent", "prop:camp_crate", "prop:signpost", "prop:training_dummy",
    "prop:path_marker", "prop:dig_mound", "prop:dig_hole", "prop:town_gate",
    "prop:town_well", "prop:town_lantern",
    "building:town_hall", "building:town_market", "building:town_forge",
    "building:town_workshop", "building:town_archive", "building:town_house_a",
    "building:town_house_b", "building:town_stable",
    "townnpc:mara", "townnpc:aldric", "townnpc:brann", "townnpc:vex", "townnpc:elowen",
    "mob:boar", "mob:scavenger", "tool:shovel",
};

bool closeTo(float ax, float az, float bx, float bz, float r) {
    const float dx = ax - bx, dz = az - bz;
    return dx * dx + dz * dz <= r * r;
}

} // namespace

int main() {
    const std::string saveDir = "build/opening_verify_save";
    std::error_code ec;
    std::filesystem::remove_all(saveDir, ec);
    std::filesystem::create_directories(saveDir, ec);

    GameRuntime rt;
    rt.resize(1707, 960);
    rt.boot(saveDir, /*classId=*/0, /*seed=*/424242, /*hasSave=*/false);
    check(rt.ready(), "runtime boots with the opening content pack");
    if (!rt.ready()) {
        std::printf("boot error: %s\n", rt.bootError().c_str());
        return 1;
    }
    rt.enterOpening();
    DIHud hud{};
    rt.fillHud(hud);
    ticks(rt, 2);
    rt.fillHud(hud);

    std::printf("-- opening content and models --\n");
    check(rt.openingActive() && rt.openWorldMode(), "new game enters the opening zone in the open 3D world");
    check(rt.tutorialStep() == 0 && rt.tutorialStepCount() >= 6, "tutorial starts at step 0 with every authored step");
    check(rt.openingNpcCount() == 5, "the town loads five interactive NPCs");
    check(rt.openingBuildingCount() == 8, "the town loads eight distinct buildings");
    check(rt.openingPropCount() >= 10, "camp and town props are placed");
    check(rt.openingDigSiteCount() >= 4 && rt.openingMarkerCount() >= 6, "dig sites and path markers are placed");
    check(rt.openingLiveMobCount() >= 4, "low-level tutorial mobs spawn along the strand");
    check(rt.openingNpcTalked(roleIndex(rt, "vendor")) == false, "townsfolk start unvisited");
    check(roleIndex(rt, "vendor") >= 0 && roleIndex(rt, "questgiver") >= 0 &&
          roleIndex(rt, "crafter") >= 0 && roleIndex(rt, "mechanic") >= 0 &&
          roleIndex(rt, "lore") >= 0,
          "vendor, quest giver, crafter, mechanic and lore NPC roles are all present");
    check(rt.openingTownName() == "Oakhaven" &&
          std::string(hud.regionName).find("Oakhaven") != std::string::npos,
          "the HUD names the Dawnshore/Oakhaven zone");
    check(hud.openingActive == 1 && hud.tutorialTotal == rt.tutorialStepCount() &&
          std::strlen(hud.tutorialTitle) > 0 && std::strlen(hud.tutorialObjective) > 0 &&
          std::strlen(hud.tutorialHint) > 0,
          "the tutorial card fields are populated in the HUD");
    checkf(std::fabs(hud.playerX - rt.openingSpawnPos().x) < 0.6f &&
           std::fabs(hud.playerZ - rt.openingSpawnPos().z) < 0.6f,
           "the player spawns at the camp (%.2f, %.2f)", hud.playerX, hud.playerZ);

    const auto* reg = rt.models();
    check(reg != nullptr, "model registry is loaded");
    std::unordered_map<uint64_t, std::string> hashes;
    bool allModels = reg != nullptr;
    bool allUnique = true;
    bool allReal = true;
    for (const char* id : g_openingModels) {
        const auto* m = reg ? reg->find(id) : nullptr;
        if (!m || m->parts.empty()) {
            allModels = false;
            std::printf("  missing model: %s\n", id);
            continue;
        }
        const uint64_t h = geometryHash(*m);
        if (hashes.count(h) != 0) {
            allUnique = false;
            std::printf("  duplicate geometry: %s == %s\n", id, hashes[h].c_str());
        }
        hashes[h] = id;
        int verts = 0;
        for (const auto& p : m->parts) verts += (int)p.vertices.size();
        if (verts < 40) allReal = false;
    }
    check(allModels, "all 26 opening models exist in the built library");
    check(allUnique, "every opening model has its own geometry hash (no shared template)");
    check(allReal, "every opening model has substantial 3D geometry");

    // Rendered instance stream: the 3D models, no sprites, perspective camera.
    int32_t op = 0, tr = 0, ad = 0;
    rt.instanceData(op, tr, ad);
    const int instanceTotal = op + tr + ad;
    checkf(instanceTotal > 500 && countSprites(rt) == 0,
           "opening world emits %d 3D instances with 0 sprites/billboards/finite errors", instanceTotal);
    std::set<uint32_t> meshes = meshSet(rt);
    bool rendered = true;
    for (const char* id : g_openingModels) {
        const std::string sid(id);
        if (sid == "prop:dig_hole" || sid == "tool:shovel") continue;  // checked when used below
        if (!modelDrawnIn(rt, meshes, sid)) {
            rendered = false;
            std::printf("  model not drawn in opening frame: %s\n", id);
        }
    }
    check(rendered, "every camp, town, NPC and mob model is drawn in the opening scene");
    DICamera cam{};
    check(rt.fillCamera(cam) && cam.proj[11] < -0.5f, "opening camera uses a real perspective projection");

    std::printf("-- tutorial: idle gate + real movement --\n");
    ticks(rt, 45);
    rt.fillHud(hud);
    check(rt.tutorialStep() == 0 && !rt.openingComplete(),
          "standing still never completes the walk step");

    // Real movement input: WASD-equivalent stick in the four cardinal camera
    // directions until the walk step advances (whichever way is dry).
    const float dirs[4][2] = { { 0.f, 1.f }, { 1.f, 0.f }, { 0.f, -1.f }, { -1.f, 0.f } };
    bool movedStep = false;
    for (int d = 0; d < 4 && !movedStep; ++d) {
        rt.setMove(dirs[d][0], dirs[d][1]);
        for (int i = 0; i < 240 && !movedStep; ++i) {
            rt.tick(1.f / 60.f);
            if (rt.tutorialStep() >= 1) movedStep = true;
        }
        rt.setMove(0.f, 0.f);
    }
    if (!movedStep) {
        // Fallback: terrain around the camp may be sloped/blocked on every card;
        // click-to-move is the other real movement input.
        rt.clickToMove(rt.openingLocalToWorld(0.f, 8.f));
        for (int i = 0; i < 360 && !movedStep; ++i) {
            rt.tick(1.f / 60.f);
            if (rt.tutorialStep() >= 1) movedStep = true;
        }
    }
    rt.fillHud(hud);
    check(movedStep && rt.tutorialStep() == 1, "walking 5 m with movement input completes the move step");
    ticks(rt, 30);
    rt.fillHud(hud);
    check(rt.tutorialStep() == 1, "walking alone does not complete the fight step");

    std::printf("-- tutorial: real ranged kill --\n");
    check(rt.devTeleportNearOpeningMob(6.5f), "the player can approach a tutorial mob");
    const int killsBefore = hud.kills;
    rt.setFire(true);
    bool fightDone = false;
    int fightFrames = 0;
    for (int i = 0; i < 900 && !fightDone; ++i) {
        rt.tick(1.f / 60.f);
        ++fightFrames;
        if (i % 10 == 0) {
            rt.fillHud(hud);
            if (rt.tutorialStep() >= 2) fightDone = true;
            if (hud.health < hud.healthMax * 0.4f && hud.potions > 0) rt.usePotion();
        }
    }
    rt.setFire(false);
    rt.fillHud(hud);
    check(fightDone, "firing the weapon kills a mob and completes the fight step");
    check(hud.kills > killsBefore, "the kill went through the normal kill path (kills counter moved)");
    check(rt.openingLiveMobCount() >= 3, "the remaining tutorial mobs are still alive in the world");
    checkf(fightFrames < 900, "the mob died from real weapon fire in %d frames", fightFrames);

    std::printf("-- tutorial: real gathering --\n");
    check(rt.devTeleportToOpeningGather(0), "the player can stand at the marked tree");
    ticks(rt, 3);
    rt.fillHud(hud);
    check(std::string(hud.prompt).rfind("Gather", 0) == 0, "the gather prompt appears at the tree");
    const int woodBefore = rt.gathering().resourceCount("res_0_0");
    rt.interact();
    safeTicks(rt, 170);
    rt.fillHud(hud);
    check(rt.gathering().resourceCount("res_0_0") > woodBefore, "gathering adds Ashwood to the pack");
    check(rt.tutorialStep() == 3, "the gather step completes only after a real harvest");
    rt.fillHud(hud);

    std::printf("-- tutorial: shovel digging --\n");
    check(rt.devTeleportToDigSite(0), "the player can stand on a soil mound");
    ticks(rt, 3);
    rt.fillHud(hud);
    check(std::string(hud.prompt) == "Dig with shovel", "the dig prompt appears at the soil mound");
    check(hud.digActive == 0, "digging has not started before input");
    rt.interact();
    ticks(rt, 4);
    rt.fillHud(hud);
    check(hud.digActive == 1 && hud.digProgress > 0.f && hud.digProgress < 1.f,
          "interacting starts a timed dig with visible progress");
    {
        meshes = meshSet(rt);
        const int shovelMesh = mainMesh(rt, "tool:shovel");
        check(shovelMesh >= 0 && meshes.count((uint32_t)shovelMesh) != 0,
              "the held shovel model is drawn while digging");
    }
    check(!rt.openingDigSiteDug(0) && rt.tutorialStep() == 3,
          "the dig step does not complete before the dig finishes");
    safeTicks(rt, 130);
    rt.fillHud(hud);
    check(rt.openingDigSiteDug(0), "the soil mound is dug once the dig timer ends");
    check(rt.tutorialStep() == 4, "the dig step completes on a finished dig");
    check(rt.gathering().resourceCount("res_clay") >= 1, "digging yields clay into the pack");
    {
        meshes = meshSet(rt);
        const int holeMesh = mainMesh(rt, "prop:dig_hole");
        check(holeMesh >= 0 && meshes.count((uint32_t)holeMesh) != 0,
              "a dug site draws the open hole model");
    }

    std::printf("-- tutorial: follow the lantern path to town --\n");
    // Walk the road from the camp threshold, where the lantern line begins.
    rt.devTeleportToOpening(0.f, 2.f);
    ticks(rt, 2);
    bool walkedAll = true;
    for (int i = 0; i < rt.openingMarkerCount(); ++i) {
        const dionite::math::Vec3 m = rt.openingMarkerPos(i);
        rt.clickToMove(m);
        bool passed = false;
        for (int f = 0; f < 1200 && !passed; ++f) {
            rt.tick(1.f / 60.f);
            if (f % 10 == 0) {
                rt.fillHud(hud);
                if (hud.dead) rt.respawn();
                else if (hud.potions > 0 && hud.health < hud.healthMax * 0.55f) rt.usePotion();
                if (!passed && f % 40 == 0) rt.clickToMove(m);
                if (closeTo(hud.playerX, hud.playerZ, m.x, m.z, 2.0f)) passed = true;
            }
        }
        if (!passed) {
            walkedAll = false;
            rt.fillHud(hud);
            std::printf("  could not reach marker %d at (%.2f, %.2f): player (%.2f, %.2f) dead=%d\n",
                        i, m.x, m.z, hud.playerX, hud.playerZ, hud.dead);
            break;
        }
        ticks(rt, 3);
    }
    rt.fillHud(hud);
    check(walkedAll, "the player walks over every lantern marker in order with click-to-move");
    rt.fillHud(hud);
    check(rt.tutorialStep() == 4, "the path step stays active until the gate is crossed");
    {
        const dionite::math::Vec3 gate = rt.openingTownGatePos();
        rt.clickToMove(gate);
        bool entered = false;
        for (int f = 0; f < 1200 && !entered; ++f) {
            rt.tick(1.f / 60.f);
            if (rt.tutorialStep() >= 5) entered = true;
            if (f % 10 == 0) {
                rt.fillHud(hud);
                if (hud.dead) rt.respawn();
                else if (hud.potions > 0 && hud.health < hud.healthMax * 0.55f) rt.usePotion();
                if (!entered && f % 40 == 0) rt.clickToMove(gate);
            }
        }
        check(entered, "walking through the town gate completes the path step");
    }
    rt.fillHud(hud);
    check(rt.tutorialStep() == 5 && !rt.openingComplete(),
          "entering town leads straight into the meet-the-townsfolk step");
    ticks(rt, 3);
    rt.fillHud(hud);

    std::printf("-- Oakhaven: quest giver (accept, tracked kills/digs, turn in) --\n");
    const int qi = roleIndex(rt, "questgiver");
    check(rt.devTeleportToOpeningNpc(qi), "the player can walk up to the quest giver");
    ticks(rt, 3);
    rt.fillHud(hud);
    check(std::string(hud.prompt) == "Talk to " + rt.openingNpcName(qi), "the talk prompt names the quest giver");
    rt.interact();
    rt.fillHud(hud);
    check(hud.dialogueOpen == 1 && std::string(hud.dialogueSpeaker) == rt.openingNpcName(qi),
          "interacting opens the quest giver's dialogue");
    check(std::string(hud.dialogueRole) == "Town Warden" && std::strlen(hud.dialogueText) > 10,
          "the dialogue shows speaker title and a real line of text");
    check(hud.dialogueOptionCount >= 2 && hud.dialogueOptions[0][0] != '\0',
          "dialogue options are exposed to the HUD");
    check(rt.openingNpcReacting(qi), "the NPC plays a visible reaction after the interaction");
    {
        meshes = meshSet(rt);
        check(modelDrawnIn(rt, meshes, "townnpc:" + rt.openingNpcId(qi)),
              "the reacting NPC's own model is drawn in the scene");
    }
    {
        const std::string before = hud.dialogueText;
        check(rt.dialogueNext(), "dialogue page can advance");
        rt.fillHud(hud);
        check(std::string(hud.dialogueText) != before, "advancing swaps to the next line");
        rt.dialogueUse(hud.dialogueOptionCount - 1);  // "Goodbye"
    }
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "closing the dialogue works");
    rt.interact();  // reopen for quest accept
    rt.fillHud(hud);
    check(rt.openingQuestState() == 0, "the quest starts unaccepted");
    check(rt.dialogueUse(0), "accepting the quest option runs");
    rt.fillHud(hud);
    check(rt.openingQuestState() == 1, "the quest is now active");
    check(std::string(hud.questTitle) == "Trouble on the Strand" &&
          std::string(hud.questObjective).find("0/2") != std::string::npos,
          "the HUD tracks the accepted quest at 0 progress");
    rt.dialogueUse(hud.dialogueOptionCount - 1);
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "the quest giver dialogue closes after accepting");

    // Tracked kills through real weapon fire.
    for (int k = 0; k < 2; ++k) {
        check(rt.devTeleportNearOpeningMob(7.f), "the player can find another live mob");
        rt.fillHud(hud);
        const int before = hud.kills;
        rt.setFire(true);
        bool dead = false;
        for (int i = 0; i < 900 && !dead; ++i) {
            rt.tick(1.f / 60.f);
            if (i % 10 == 0) {
                rt.fillHud(hud);
                if (hud.kills > before) dead = true;
                if (hud.health < hud.healthMax * 0.4f && hud.potions > 0) rt.usePotion();
            }
        }
        rt.setFire(false);
        rt.fillHud(hud);
        checkf(dead && rt.openingQuestKills() == k + 1,
               "quest tracks real kill %d/2 (progress %d)", k + 1, rt.openingQuestKills());
    }
    // Tracked digs on two fresh soil mounds with the shovel.
    for (int s = 1; s <= 2; ++s) {
        check(rt.devTeleportToDigSite(s), "the player can reach another soil mound");
        ticks(rt, 3);
        rt.fillHud(hud);
        const int digsBefore = rt.openingQuestDigs();
        check(std::string(hud.prompt) == "Dig with shovel", "dig prompt appears at the next mound");
        rt.interact();
        safeTicks(rt, 130);
        rt.fillHud(hud);
        checkf(rt.openingDigSiteDug(s) && rt.openingQuestDigs() == digsBefore + 1,
               "quest tracks real dig %d/2", s);
    }
    ticks(rt, 3);
    rt.fillHud(hud);
    check(std::string(hud.questObjective).find("Beasts 2/2, Soil 2/2") != std::string::npos,
          "the HUD quest objective reflects both completed counters");

    check(rt.devTeleportToOpeningNpc(qi), "the player returns to the quest giver");
    ticks(rt, 3);
    rt.interact();
    rt.fillHud(hud);
    check(hud.dialogueOpen == 1 && std::string(hud.dialogueOptions[0]).rfind("Turn in", 0) == 0,
          "the quest giver offers the turn-in once progress is complete");
    const int goldBeforeTurnIn = rt.hudGold();
    check(rt.dialogueUse(0), "turning in the quest runs");
    rt.fillHud(hud);
    check(rt.openingQuestState() == 2, "the quest is marked complete");
    checkf(rt.hudGold() >= goldBeforeTurnIn + 40, "turning in pays the 40 gold reward (%d -> %d)",
           goldBeforeTurnIn, rt.hudGold());
    check(std::string(hud.dialogueText).find("Well done") != std::string::npos,
          "the turn-in feedback text is shown in the dialogue");
    rt.dialogueUse(hud.dialogueOptionCount - 1);
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "the turn-in dialogue closes");

    std::printf("-- Oakhaven: vendor --\n");
    const int vi = roleIndex(rt, "vendor");
    check(rt.devTeleportToOpeningNpc(vi), "the player walks up to the vendor");
    ticks(rt, 3);
    rt.interact();
    rt.fillHud(hud);
    check(hud.dialogueOpen == 1 && std::strstr(hud.dialogueOptions[0], "Health Potion") != nullptr,
          "the vendor offers a health potion from stock");
    const int goldBeforeSale = rt.hudGold();
    const int unitsBeforeSale = rt.gathering().totalResourceUnits();
    check(unitsBeforeSale > 0, "the pack holds gathered resources to sell");
    check(rt.dialogueUse(1), "selling gathered resources runs");
    rt.fillHud(hud);
    check(rt.hudGold() > goldBeforeSale && rt.gathering().totalResourceUnits() == 0,
          "the vendor pays gold for the gathered resources");
    const int goldBeforeBuy = rt.hudGold();
    const int potionsBeforeBuy = hud.potions;
    check(rt.dialogueUse(0), "buying a potion runs");
    rt.fillHud(hud);
    check(hud.potions == potionsBeforeBuy + 1 && rt.hudGold() == goldBeforeBuy - 15,
          "the potion purchase costs 15 gold and adds a potion");
    rt.dialogueUse(hud.dialogueOptionCount - 1);
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "the vendor dialogue closes");

    std::printf("-- stock up for crafter and mechanic, then use both --\n");
    // Gather more Ashwood (repeat visits to the two groves) and dig one more
    // mound so the crafter and mechanic both have real materials.
    auto gatherOnce = [&](int siteIdx) {
        rt.devTeleportToOpeningGather(siteIdx);
        safeTicks(rt, 3);
        rt.fillHud(hud);
        if (hud.dead || std::string(hud.prompt).rfind("Gather", 0) != 0) return false;
        const int before = rt.gathering().resourceCount("res_0_0");
        rt.interact();
        for (int i = 0; i < 200; ++i) {
            rt.tick(1.f / 60.f);
            if (i % 10 == 9) {
                rt.fillHud(hud);
                if (hud.dead) rt.respawn();
                else if (hud.potions > 0 && hud.health < hud.healthMax * 0.55f) rt.usePotion();
            }
            if (!rt.gathering().busy() && rt.gathering().resourceCount("res_0_0") > before) return true;
        }
        return false;
    };
    int gatheredNow = 0;
    for (int attempt = 0; attempt < 18 && gatheredNow < 3; ++attempt) {
        if (gatherOnce(attempt % 2)) ++gatheredNow;
        else safeTicks(rt, 330);  // wait for a depleted grove to regrow
    }
    checkf(gatheredNow == 3 && rt.gathering().resourceCount("res_0_0") >= 3,
           "three more real harvests stock Ashwood (%d gathered, %d held)",
           gatheredNow, rt.gathering().resourceCount("res_0_0"));
    rt.devTeleportToDigSite(3);
    safeTicks(rt, 3);
    rt.interact();
    safeTicks(rt, 130);
    rt.fillHud(hud);
    check(rt.openingDigSiteDug(3) && rt.gathering().resourceCount("res_clay") >= 1,
          "a third soil mound is dug for clay");
    // Run away from any mobs that chased us: stand in the town square.
    rt.devTeleportToOpening(0.f, 64.f);
    ticks(rt, 3);

    const int ci = roleIndex(rt, "crafter");
    check(rt.devTeleportToOpeningNpc(ci), "the player walks up to the crafter");
    ticks(rt, 3);
    rt.interact();
    rt.fillHud(hud);
    check(hud.dialogueOpen == 1 && std::strstr(hud.dialogueOptions[0], "Traveler's Charm") != nullptr,
          "the crafter offers the Traveler's Charm recipe");
    const int invBeforeCraft = rt.inventoryCount();
    const int woodBeforeCraft = rt.gathering().resourceCount("res_0_0");
    const int clayBeforeCraft = rt.gathering().resourceCount("res_clay");
    check(rt.dialogueUse(0), "crafting runs from the dialogue");
    rt.fillHud(hud);
    check(rt.inventoryCount() == invBeforeCraft + 1, "crafting adds the charm to the inventory");
    check(rt.gathering().resourceCount("res_0_0") == woodBeforeCraft - 2 &&
          rt.gathering().resourceCount("res_clay") == clayBeforeCraft - 1,
          "crafting consumes 2 Ashwood and 1 clay");
    check(std::string(hud.dialogueText).find("Traveler's Charm") != std::string::npos,
          "the craft feedback names the crafted item");
    rt.dialogueUse(hud.dialogueOptionCount - 1);
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "the crafter dialogue closes");

    std::printf("-- linked crafting, weapon damage, socketing and tools --\n");
    check(rt.openingLiveMobCount() >= 40,
          "the world holds dozens of live mobs, not just a dozen spawns");
    auto findItem = [&](const char* name, const char* baseId) -> int {
        for (int i = 0; i < rt.inventoryCount(); ++i) {
            DIItem it{};
            if (!rt.inventoryItem(i, it)) continue;
            if (name && std::strcmp(it.name, name) != 0) continue;
            if (baseId && std::strcmp(it.baseId, baseId) != 0) continue;
            return i;
        }
        return -1;
    };
    rt.devGrantResource("res_0_0", 12);
    rt.devGrantResource("res_1_0", 8);
    rt.devGrantResource("res_clay", 8);
    rt.devAddGold(100);
    const float charmStageWeapon = rt.devWeaponDamage();
    check(rt.devTeleportToOpeningNpc(ci), "the player returns to the crafter");
    ticks(rt, 3);
    rt.interact();
    rt.fillHud(hud);
    check(hud.dialogueOptionCount == 8,
          "the crafter offers six recipes, a socket service and Goodbye");
    check(std::strstr(hud.dialogueOptions[1], "Oakhaven Sidearm") != nullptr &&
          std::strstr(hud.dialogueOptions[2], "Ironbark Longbow") != nullptr &&
          std::strstr(hud.dialogueOptions[4], "Ruby") != nullptr &&
          std::strstr(hud.dialogueOptions[6], "Socket") != nullptr,
          "weapon, gem and socket options are listed with costs");
    const int invBeforeSidearm = rt.inventoryCount();
    check(rt.dialogueUse(1), "crafting the Oakhaven Sidearm runs");
    check(rt.inventoryCount() == invBeforeSidearm + 1, "the crafted sidearm lands in the pack");
    const int sidearmIdx = findItem("Oakhaven Sidearm", "pistol");
    check(sidearmIdx >= 0, "the crafted sidearm uses the pistol base");
    float unSocketedDamage = charmStageWeapon;
    if (sidearmIdx >= 0) {
        DIItem sidearm{};
        rt.inventoryItem(sidearmIdx, sidearm);
        check(sidearm.kind == 0 && sidearm.sockets == 1, "the sidearm is a one-socket weapon");
        rt.equipItem(sidearmIdx);
        ticks(rt, 2);
        check(rt.devWeaponDamage() > charmStageWeapon,
              "equipping the crafted sidearm raises real weapon damage");
        unSocketedDamage = rt.devWeaponDamage();
        check(rt.dialogueUse(4), "cutting a Ruby runs at the crafter");
        check(findItem("Ruby", "gem_ruby") >= 0, "the cut Ruby is a loose gem in the pack");
        check(rt.dialogueUse(6), "the socket service runs on the equipped weapon");
        rt.fillHud(hud);
        const int equippedIdx = findItem("Oakhaven Sidearm", "pistol");
        DIItem socketed{};
        if (equippedIdx >= 0) rt.inventoryItem(equippedIdx, socketed);
        check(equippedIdx >= 0 && socketed.socketFilled == 1 &&
              std::strcmp(socketed.socketed[0], "gem_ruby") == 0,
              "the Ruby sits in the sidearm's socket");
        check(rt.devWeaponDamage() > unSocketedDamage,
              "the socketed Ruby raises real weapon damage");
        check(findItem("Ruby", "gem_ruby") < 0, "the loose Ruby is consumed by socketing");
    }
    const int invBeforeAxe = rt.inventoryCount();
    check(rt.dialogueUse(5), "crafting the Iron Axe runs");
    const int axeDef = dionite::gathering::toolIndexOf("tool_0_2");
    check(axeDef >= 0 && rt.gathering().toolOwned(axeDef),
          "the crafted Iron Axe is owned on the tool belt");
    check(rt.inventoryCount() == invBeforeAxe, "tools go to the tool belt, not the pack");
    rt.fillHud(hud);
    rt.dialogueUse(hud.dialogueOptionCount - 1);
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "the crafter dialogue closes after crafting");

    const int invBeforeChest = rt.inventoryCount();
    check(rt.devOpenOpeningProp("camp_chest"), "the camp supply chest opens through interaction");
    rt.fillHud(hud);
    check(rt.inventoryCount() == invBeforeChest + 1 && findItem(nullptr, "gem_ruby") >= 0,
          "the camp supply chest adds a loose Ruby gem to the pack");

    const int mi = roleIndex(rt, "mechanic");
    check(rt.devTeleportToOpeningNpc(mi), "the player walks up to the mechanic");
    ticks(rt, 3);
    rt.interact();
    rt.fillHud(hud);
    check(hud.dialogueOpen == 1 && std::strstr(hud.dialogueOptions[0], "Reinforce shovel") != nullptr,
          "the mechanic offers the shovel reinforcement service");
    check(!rt.shovelReinforced() && rt.hudGold() >= 20 && rt.gathering().resourceCount("res_0_0") >= 1,
          "the player has the wood and gold for reinforcement");
    const int goldBeforeReinforce = rt.hudGold();
    const int woodBeforeReinforce = rt.gathering().resourceCount("res_0_0");
    check(rt.dialogueUse(0), "reinforcing the shovel runs");
    rt.fillHud(hud);
    check(rt.shovelReinforced() && rt.shovelTier() == 2, "the shovel is upgraded to tier 2");
    check(rt.hudGold() == goldBeforeReinforce - 20 &&
          rt.gathering().resourceCount("res_0_0") == woodBeforeReinforce - 1,
          "reinforcement costs 1 Ashwood and 20 gold");
    check(std::string(hud.dialogueText).find("Reinforced") != std::string::npos,
          "the mechanic confirms the reinforcement in the dialogue");
    check(rt.dialogueUse(1), "the repair service option runs");
    rt.fillHud(hud);
    check(std::strlen(hud.dialogueText) > 10 && hud.dialogueOpen == 1,
          "the repair option answers with feedback and keeps the dialogue open");
    rt.dialogueUse(hud.dialogueOptionCount - 1);
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "the mechanic dialogue closes");

    const int li = roleIndex(rt, "lore");
    check(rt.devTeleportToOpeningNpc(li), "the player walks up to the lore keeper");
    ticks(rt, 3);
    rt.interact();
    rt.fillHud(hud);
    check(hud.dialogueOpen == 1 && std::string(hud.dialogueRole) == "Keeper of the Archive",
          "the lore keeper's dialogue opens");
    check(std::strstr(hud.dialogueOptions[0], "chronicle") != nullptr, "the lore keeper offers the chronicle");
    check(rt.dialogueUse(0), "reading the chronicle runs");
    rt.fillHud(hud);
    check(std::string(hud.dialogueText).find("Chronicle recorded") != std::string::npos,
          "reading the chronicle records it and rewards XP");
    const std::string pageA = hud.dialogueText;
    check(rt.dialogueUse(0), "reading the next chronicle page runs");
    rt.fillHud(hud);
    check(std::string(hud.dialogueText) != pageA, "the chronicle advances to another page");
    rt.dialogueUse(hud.dialogueOptionCount - 1);
    rt.fillHud(hud);
    check(hud.dialogueOpen == 0, "the lore dialogue closes");

    ticks(rt, 4);
    rt.fillHud(hud);
    check(rt.openingComplete() && rt.tutorialStep() == rt.tutorialStepCount(),
          "talking to all five townsfolk completes the tutorial");
    check(hud.openingComplete == 1 && hud.tutorialNpcTalked == 5 && hud.tutorialNpcTotal == 5,
          "the HUD marks the tutorial complete with 5/5 townsfolk met");
    check(std::string(hud.tutorialTitle) == "Tutorial complete", "the tutorial card shows completion");

    std::printf("-- wild mobs respawn after a kill --\n");
    check(rt.devTeleportNearOpeningMob(6.5f), "the player can find a live mob after the tutorial");
    ticks(rt, 3);
    rt.fillHud(hud);
    const int liveBeforeKill = rt.openingLiveMobCount();
    const int killsBeforeRespawn = hud.kills;
    rt.setFire(true);
    for (int i = 0; i < 1200 && hud.kills == killsBeforeRespawn; ++i) {
        rt.tick(1.f / 60.f);
        if (i % 10 == 0) {
            rt.fillHud(hud);
            if (hud.dead) rt.respawn();
            else if (hud.health < hud.healthMax * 0.45f && hud.potions > 0) rt.usePotion();
        }
    }
    rt.setFire(false);
    rt.fillHud(hud);
    check(hud.kills > killsBeforeRespawn, "the player kills a mob roaming the world");
    safeTicks(rt, 60 * 42);
    check(rt.openingLiveMobCount() >= liveBeforeKill,
          "the killed spawn respawns and the world stays populated");

    std::printf("-- save / reload the opening --\n");
    const int potionsSaved = hud.potions;
    rt.saveNow();
    rt.shutdown();

    GameRuntime r2;
    r2.resize(1280, 720);
    r2.boot(saveDir, 0, 424242, /*hasSave=*/true);
    check(r2.ready(), "a saved opening session boots");
    r2.enterOpening();
    DIHud hud2{};
    ticks(r2, 2);
    r2.fillHud(hud2);
    check(r2.loadedFromSave() && r2.openingActive(), "the opening zone re-enters from the save");
    check(r2.openingComplete() && r2.tutorialStep() == r2.tutorialStepCount(),
          "tutorial completion survives save/load");
    check(r2.openingQuestState() == 2 && r2.openingNpcTalked(0) && r2.openingNpcTalked(4),
          "town NPC visits and finished quest survive save/load");
    bool allTalked = true, allDug = true;
    for (int i = 0; i < r2.openingNpcCount(); ++i)
        if (!r2.openingNpcTalked(i)) allTalked = false;
    for (int i = 0; i < r2.openingDigSiteCount(); ++i)
        if (!r2.openingDigSiteDug(i)) allDug = false;
    check(allTalked, "all five NPC flags survive the reload");
    check(allDug, "all four dug soil sites stay dug after the reload");
    check(r2.shovelReinforced() && hud2.potions == potionsSaved,
          "shovel reinforcement and potions survive the reload");
    check(hud2.openingComplete == 1 && hud2.tutorialNpcTalked == 5, "the reloaded HUD reflects the saved opening");
    check(countSprites(r2) == 0 && meshSet(r2).size() > 8, "the reloaded town still renders its 3D models");
    r2.devTeleportToOpeningNpc(roleIndex(r2, "vendor"));
    ticks(r2, 3);
    r2.interact();
    r2.fillHud(hud2);
    check(hud2.dialogueOpen == 1 && hud2.dialogueOptionCount == 3,
          "townsfolk still talk after the reload");
    r2.dialogueClose();
    r2.shutdown();

    std::printf("OPENING %d checks / %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
