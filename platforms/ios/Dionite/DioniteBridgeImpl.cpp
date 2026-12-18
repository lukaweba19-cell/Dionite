// ============================================================================
// Dionite — C ABI implementation (version 2).
//
// All state below is owned by the runtime and touched only from the main
// thread. No function allocates in the per-frame path: strings are read from
// the cached DIHud, instances point into the runtime's own buffer, and damage
// numbers are copied into a fixed array.
// ============================================================================
#include "DioniteAPI.h"

#include "Game/GameRuntime.h"
#include "Audio/SoundRecipes.h"
#include "Core/Content/CatalogData.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <new>
#include <string>

using dionite::game::GameRuntime;

namespace {

std::unique_ptr<GameRuntime> g_rt;
std::string g_lastError;
std::string g_saveJson;

DICamera g_camera{};
DIHud g_hud{};
bool g_hudValid = false;

DIDamageNumber g_damage[DI_MAX_DAMAGE_NUMBERS]{};
int32_t g_damageCount = 0;

const DIInstance* g_instances = nullptr;
int32_t g_opaque = 0;
int32_t g_translucent = 0;
int32_t g_additive = 0;

float g_viewProj[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

DIFrame g_frame{};

uint32_t g_textRevision = 1;

// Cached copies of the strings, used only to detect changes so the host can
// avoid rebuilding Foundation strings every frame.
char g_lastClass[24] = {0};
char g_lastResource[16] = {0};
char g_lastRegion[40] = {0};
char g_lastQuestTitle[64] = {0};
char g_lastQuestObjective[112] = {0};
char g_lastBoss[40] = {0};
char g_lastPrompt[96] = {0};
char g_lastAbility[DI_MAX_ABILITIES][24] = {{0}};

// One-frame button releases: the simulation consumes rising edges, so a press
// is held for exactly one tick and then cleared.
bool g_releaseAbility[DI_MAX_ABILITIES] = {false};
bool g_releaseDash = false;

void setError(const char* what) {
    g_lastError = what ? what : "unknown error";
}

template <typename T>
bool changed(char* cached, size_t capacity, const T* current) {
    if (std::strncmp(cached, current, capacity) == 0) return false;
    std::snprintf(cached, capacity, "%s", current);
    return true;
}

void refreshHud() {
    if (!g_rt) {
        g_hudValid = false;
        return;
    }
    g_hudValid = g_rt->fillHud(g_hud);
}

// Rebuilds the combined view-projection matrix and the derived camera vectors.
void refreshCamera() {
    float* vp = g_viewProj;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float acc = 0.f;
            for (int k = 0; k < 4; ++k) {
                acc += g_camera.proj[k * 4 + row] * g_camera.view[col * 4 + k];
            }
            vp[col * 4 + row] = acc;
        }
    }
}

void refreshTextRevision() {
    if (!g_hudValid) return;
    bool dirty = false;
    dirty |= changed(g_lastClass, sizeof(g_lastClass), g_hud.className);
    dirty |= changed(g_lastResource, sizeof(g_lastResource), g_hud.resourceName);
    dirty |= changed(g_lastRegion, sizeof(g_lastRegion), g_hud.regionName);
    dirty |= changed(g_lastQuestTitle, sizeof(g_lastQuestTitle), g_hud.questTitle);
    dirty |= changed(g_lastQuestObjective, sizeof(g_lastQuestObjective), g_hud.questObjective);
    dirty |= changed(g_lastBoss, sizeof(g_lastBoss), g_hud.bossName);
    dirty |= changed(g_lastPrompt, sizeof(g_lastPrompt), g_hud.prompt);
    for (int i = 0; i < DI_MAX_ABILITIES; ++i) {
        dirty |= changed(g_lastAbility[i], sizeof(g_lastAbility[i]), g_hud.abilities[i].name);
    }
    if (dirty) ++g_textRevision;
}

void refreshFrame() {
    if (!g_rt) {
        g_frame.camera = nullptr;
        g_frame.hud = nullptr;
        g_frame.instances = nullptr;
        g_frame.opaqueCount = 0;
        g_frame.translucentCount = 0;
        g_frame.additiveCount = 0;
        g_frame.damageNumbers = nullptr;
        g_frame.damageNumberCount = 0;
        g_frame.viewProjection = g_viewProj;
        return;
    }

    if (!g_rt->fillCamera(g_camera)) {
        std::memset(&g_camera, 0, sizeof(g_camera));
        std::memcpy(g_camera.view, g_viewProj, sizeof(g_camera.view));
    }
    refreshCamera();
    refreshHud();
    refreshTextRevision();

    g_instances = g_rt->instanceData(g_opaque, g_translucent, g_additive);
    g_damageCount = g_rt->fillDamageNumbers(g_damage, DI_MAX_DAMAGE_NUMBERS);

    g_frame.camera = &g_camera;
    g_frame.hud = g_hudValid ? &g_hud : nullptr;
    g_frame.instances = g_instances;
    g_frame.opaqueCount = g_opaque;
    g_frame.translucentCount = g_translucent;
    g_frame.additiveCount = g_additive;
    g_frame.damageNumbers = g_damageCount > 0 ? g_damage : nullptr;
    g_frame.damageNumberCount = g_damageCount;
    g_frame.viewProjection = g_viewProj;
}

void releaseOneFrameButtons() {
    if (!g_rt) return;
    for (int i = 0; i < DI_MAX_ABILITIES; ++i) {
        if (g_releaseAbility[i]) {
            g_rt->setAbility(i, false);
            g_releaseAbility[i] = false;
        }
    }
    if (g_releaseDash) {
        g_rt->setDash(false);
        g_releaseDash = false;
    }
}

} // namespace

// Compile-time ABI checks: the host indexes these arrays directly.
static_assert(sizeof(DIInstance) == 64, "DIInstance must stay 64 bytes");
static_assert(sizeof(DIModelVertex) == 56, "DIModelVertex must stay 56 bytes");
static_assert(sizeof(DIHudAbility) == 40, "DIHudAbility layout changed");
static_assert(DI_MAX_ABILITIES == 6, "ability bar is six slots");
static_assert(offsetof(DIInstance, rgba) == 32, "DIInstance::rgba offset changed");
static_assert(offsetof(DIInstance, mesh) == 36, "DIInstance::mesh offset changed");
static_assert(offsetof(DIInstance, flags) == 40, "DIInstance::flags offset changed");
static_assert(sizeof(DIDamageNumber) == 32, "DIDamageNumber layout changed");
static_assert(sizeof(DICamera) == 208, "DICamera layout changed");

extern "C" {

// -- Lifecycle --------------------------------------------------------------

int32_t dionite_boot(const DIBootParams* params) noexcept {
    try {
        if (!params) {
            setError("dionite_boot: null params");
            return 0;
        }
        g_rt.reset();
        g_hud = DIHud{};
        g_hudValid = false;
        g_damageCount = 0;
        g_instances = nullptr;
        g_opaque = g_translucent = g_additive = 0;
        g_lastError.clear();

        const char* contentDir = params->contentDir ? params->contentDir : "assets/data";
        // Point the catalogue readers at this boot's content before the runtime
        // constructor builds its member systems, which read the tables.
        dionite::core::setContentRoot(contentDir);
        g_rt = std::make_unique<GameRuntime>();
        g_rt->boot(params->saveDir ? params->saveDir : "", (int)params->classId,
                   (uint64_t)params->seed, params->hasSave != 0, contentDir,
                   (int)params->slot);
        if (!g_rt->ready()) {
            setError(g_rt->bootError().empty() ? "dionite_boot: runtime did not become ready"
                                               : g_rt->bootError().c_str());
            g_rt.reset();
            return 0;
        }
        if (params->width > 0 && params->height > 0) {
            g_rt->resize((int)params->width, (int)params->height);
        }
        // The game opens in the streamed 3D world at the Dawnshore camp, with
        // the opening tutorial and Oakhaven town live. The old dungeon
        // campaign is no longer the starting experience.
        g_rt->enterOpening();
        refreshFrame();
        return 1;
    } catch (const std::exception& e) {
        setError(e.what());
        g_rt.reset();
        return 0;
    } catch (...) {
        setError("dionite_boot: unknown failure");
        g_rt.reset();
        return 0;
    }
}

void dionite_shutdown(void) noexcept {
    try {
        if (g_rt) {
            g_rt->shutdown();
            g_rt.reset();
        }
    } catch (...) {
        g_rt.reset();
    }
    g_hudValid = false;
    g_instances = nullptr;
    g_opaque = g_translucent = g_additive = 0;
    g_damageCount = 0;
    g_frame = DIFrame{};
}

int32_t dionite_is_running(void) noexcept { return g_rt ? 1 : 0; }

int32_t dionite_abi_version(void) noexcept { return DIONITE_ABI_VERSION; }

int32_t dionite_save_version(void) noexcept {
    return (int32_t)GameRuntime::kVersion;
}

const char* dionite_last_error(void) noexcept {
    return g_lastError.empty() ? "" : g_lastError.c_str();
}

void dionite_tick(float dt) noexcept {
    if (!g_rt) return;
    try {
        g_rt->tick(dt);
        releaseOneFrameButtons();
    } catch (const std::exception& e) {
        setError(e.what());
    } catch (...) {
        setError("dionite_tick: unknown failure");
    }
}

void dionite_resize(int32_t width, int32_t height) noexcept {
    if (g_rt) g_rt->resize((int)width, (int)height);
}

void dionite_set_paused(int32_t paused) noexcept {
    if (g_rt) g_rt->setPaused(paused != 0);
}

// -- Input ------------------------------------------------------------------

void dionite_move(float x, float y) noexcept { if (g_rt) g_rt->setMove(x, y); }
void dionite_aim(float x, float y) noexcept { if (g_rt) g_rt->setAim(x, y); }
void dionite_fire(int32_t held) noexcept { if (g_rt) g_rt->setFire(held != 0); }

void dionite_dash(void) noexcept {
    if (!g_rt) return;
    g_rt->setDash(true);
    g_releaseDash = true;
}

void dionite_ability(int32_t slot) noexcept {
    if (!g_rt || slot < 0 || slot >= DI_MAX_ABILITIES) return;
    g_rt->setAbility((int)slot, true);
    g_releaseAbility[slot] = true;
}

void dionite_move_to(float x, float y, float z) noexcept {
    if (g_rt) g_rt->clickToMove(dionite::math::Vec3(x, y, z));
}

void dionite_camera_pan(float deltaDeg) noexcept {
    if (g_rt) g_rt->cameraPan(deltaDeg);
}

void dionite_camera_look(float deltaYawDeg, float deltaPitchDeg) noexcept {
    if (g_rt) g_rt->cameraLook(deltaYawDeg, deltaPitchDeg);
}

void dionite_camera_toggle(void) noexcept {
    if (g_rt) g_rt->toggleCameraView();
}

int32_t dionite_camera_first_person(void) noexcept {
    return (g_rt && g_rt->firstPersonCamera()) ? 1 : 0;
}

int32_t dionite_model_preview(const char* which) noexcept {
    if (g_rt && which) g_rt->startModelPreview(std::string(which));
    return g_rt ? g_rt->modelPreviewMode() : 0;
}

const char* dionite_model_preview_pose(void) noexcept {
    static std::string cache;
    cache = g_rt ? g_rt->modelPreviewPose() : std::string();
    return cache.c_str();
}

void dionite_interact(void) noexcept { if (g_rt) g_rt->interact(); }
void dionite_use_potion(void) noexcept { if (g_rt) g_rt->usePotion(); }

// -- Opening slice: NPC dialogue ---------------------------------------------

int32_t dionite_dialogue_option_count(void) noexcept {
    return g_rt ? g_rt->dialogueOptionCount() : 0;
}
const char* dionite_dialogue_option(int32_t index) noexcept {
    static std::string cache;
    cache.clear();
    if (!g_rt) return "";
    cache = g_rt->dialogueOption((int)index);
    return cache.c_str();
}
int32_t dionite_dialogue_use(int32_t option) noexcept {
    if (!g_rt) return 0;
    const bool ok = g_rt->dialogueUse((int)option);
    g_hudValid = false;
    return ok ? 1 : 0;
}
int32_t dionite_dialogue_next(void) noexcept {
    if (!g_rt) return 0;
    const bool ok = g_rt->dialogueNext();
    g_hudValid = false;
    return ok ? 1 : 0;
}
void dionite_dialogue_close(void) noexcept {
    if (!g_rt) return;
    g_rt->dialogueClose();
    g_hudValid = false;
}

// -- Meta / flow -------------------------------------------------------------

void dionite_respawn(void) noexcept { if (g_rt) g_rt->respawn(); }
void dionite_travel(int32_t region) noexcept { if (g_rt) g_rt->travel((int)region); }

void dionite_spire(int32_t enter) noexcept {
    if (!g_rt) return;
    if (enter) {
        g_rt->startSpire();
    } else {
        g_rt->exitSpire();
    }
}

void dionite_equip(int32_t index) noexcept { if (g_rt) g_rt->equipItem((int)index); }

void dionite_save(void) noexcept {
    try {
        if (g_rt) g_rt->saveNow();
    } catch (...) {
        setError("dionite_save: unknown failure");
    }
}

// -- Frame -------------------------------------------------------------------

const DIFrame* dionite_frame(void) noexcept {
    try {
        refreshFrame();
    } catch (...) {
        setError("dionite_frame: unknown failure");
        g_frame.hud = nullptr;
    }
    return &g_frame;
}

const char* dionite_hud_text(int32_t field) noexcept {
    if (g_rt && !g_hudValid) refreshHud();
    if (!g_hudValid) return "";
    switch (field) {
        case DI_HUD_TEXT_CLASS:           return g_hud.className;
        case DI_HUD_TEXT_RESOURCE:        return g_hud.resourceName;
        case DI_HUD_TEXT_REGION:          return g_hud.regionName;
        case DI_HUD_TEXT_QUEST_TITLE:     return g_hud.questTitle;
        case DI_HUD_TEXT_QUEST_OBJECTIVE: return g_hud.questObjective;
        case DI_HUD_TEXT_BOSS:            return g_hud.bossName;
        case DI_HUD_TEXT_PROMPT:          return g_hud.prompt;
        case DI_HUD_TEXT_TUTORIAL_TITLE:  return g_hud.tutorialTitle;
        case DI_HUD_TEXT_TUTORIAL_OBJECTIVE: return g_hud.tutorialObjective;
        case DI_HUD_TEXT_TUTORIAL_HINT:   return g_hud.tutorialHint;
        case DI_HUD_TEXT_DIALOGUE_SPEAKER: return g_hud.dialogueSpeaker;
        case DI_HUD_TEXT_DIALOGUE_ROLE:   return g_hud.dialogueRole;
        case DI_HUD_TEXT_DIALOGUE_TEXT:   return g_hud.dialogueText;
        default:                          return "";
    }
}

const char* dionite_ability_name(int32_t slot) noexcept {
    if (slot < 0 || slot >= DI_MAX_ABILITIES) return "";
    if (g_rt && !g_hudValid) refreshHud();
    return g_hud.abilities[slot].name;
}

uint32_t dionite_text_revision(void) noexcept { return g_textRevision; }

int32_t dionite_pop_events(DIEvent* out, int32_t maxCount) noexcept {
    if (!g_rt || !out || maxCount <= 0) return 0;
    int32_t written = 0;
    try {
        DIEvent event{};
        while (written < maxCount && g_rt->popEvent(event)) {
            out[written++] = event;
            event = DIEvent{};
        }
    } catch (...) {
        setError("dionite_pop_events: unknown failure");
    }
    return written;
}

int32_t dionite_screen_to_world(float ndcX, float ndcY, float* outWorld3) noexcept {
    if (!g_rt || !outWorld3) return 0;
    dionite::math::Vec3 world;
    if (!g_rt->screenToWorld(ndcX, ndcY, world)) return 0;
    outWorld3[0] = world.x;
    outWorld3[1] = world.y;
    outWorld3[2] = world.z;
    return 1;
}

// -- Fishing -----------------------------------------------------------------

void dionite_fish_cast(int32_t held) noexcept {
    if (g_rt) g_rt->fishingCast(held != 0);
}

void dionite_fish_hook(void) noexcept {
    if (g_rt) g_rt->fishingHook();
}

void dionite_fish_reel(int32_t held) noexcept {
    if (g_rt) g_rt->fishingReel(held != 0);
}

void dionite_fish_resolve(int32_t keep) noexcept {
    if (g_rt) g_rt->fishingResolve(keep != 0);
}

void dionite_fish_rod(int32_t delta) noexcept {
    if (g_rt) g_rt->fishingCycleRod((int)delta);
}

void dionite_fish_bait(int32_t delta) noexcept {
    if (g_rt) g_rt->fishingCycleBait((int)delta);
}

int32_t dionite_fish_log_count(void) noexcept {
    return g_rt ? (int32_t)g_rt->fishing().logCount() : 0;
}

int32_t dionite_pet_species_count(void) noexcept {
    return (int32_t)dionite::pets::species().size();
}

int32_t dionite_pet_adopt(int32_t species) noexcept {
    return g_rt && g_rt->petAdopt(species) ? 1 : 0;
}

int32_t dionite_pet_toggle(int32_t species) noexcept {
    return g_rt && g_rt->petToggle(species) ? 1 : 0;
}

int32_t dionite_pet_feed(int32_t species) noexcept {
    return g_rt && g_rt->petFeed(species) ? 1 : 0;
}

void dionite_pet_cycle(int32_t slot, int32_t delta) noexcept {
    if (g_rt) g_rt->petCycleSlot(slot, delta);
}

int32_t dionite_pet_owned_count(void) noexcept {
    return g_rt ? (int32_t)g_rt->pets().ownedCount() : 0;
}

int32_t dionite_pet_summoned(void) noexcept {
    return g_rt ? (int32_t)g_rt->pets().summonedCount() : 0;
}

int32_t dionite_hunt_count(void) noexcept {
    return (int32_t)dionite::hunting::quarries().size();
}

int32_t dionite_hunt_info(int32_t index, DIHuntInfo* out) noexcept {
    if (!out || index < 0) return 0;
    const auto& all = dionite::hunting::quarries();
    if (index >= (int32_t)all.size()) return 0;
    const auto& quarry = all[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", quarry.name.c_str());
    std::snprintf(out->family, sizeof(out->family), "%s", quarry.family.c_str());
    std::snprintf(out->habitat, sizeof(out->habitat), "%s", quarry.habitat.c_str());
    std::snprintf(out->behaviour, sizeof(out->behaviour), "%s",
                  dionite::hunting::behaviourName(quarry.behaviour));
    std::snprintf(out->materialName, sizeof(out->materialName), "%s",
                  quarry.materialName.c_str());
    std::snprintf(out->trophyName, sizeof(out->trophyName), "%s",
                  quarry.trophyName.c_str());
    out->rarity = quarry.rarity;
    out->levelReq = quarry.levelReq;
    out->region = quarry.region;
    out->trophyValue = quarry.trophyValue;
    out->materialCount = quarry.materialCount;
    if (g_rt) {
        const auto* progress = g_rt->hunting().progressFor(index);
        if (progress) {
            out->discovered = progress->discovered;
            out->defeats = progress->defeats;
            out->attempts = progress->attempts;
        }
        out->trophiesHeld = g_rt->hunting().trophyUnits(quarry.trophyName);
        out->materialsHeld = g_rt->hunting().materialUnits(quarry.materialId);
    }
    return 1;
}

int32_t dionite_hunt_begin(int32_t index, int32_t approach) noexcept {
    return g_rt && g_rt->huntingBegin(index, approach) ? 1 : 0;
}

int32_t dionite_hunt_strike(void) noexcept {
    return g_rt && g_rt->huntingStrike() ? 1 : 0;
}

int32_t dionite_hunt_phase(void) noexcept {
    return g_rt ? (int32_t)g_rt->hunting().phase() : 0;
}

float dionite_hunt_progress(void) noexcept {
    return g_rt ? g_rt->hunting().stalkProgress() : 0.f;
}

int32_t dionite_hunt_near_tracks(void) noexcept {
    return g_rt && g_rt->hunting().nearTracks() ? 1 : 0;
}

int32_t dionite_hunt_sell_trophies(void) noexcept {
    return g_rt ? g_rt->huntingSellTrophies() : 0;
}

int32_t dionite_hunt_sell_materials(void) noexcept {
    return g_rt ? g_rt->huntingSellMaterials() : 0;
}

int32_t dionite_vehicle_count(void) noexcept {
    return (int32_t)dionite::vehicles::vehicles().size();
}

int32_t dionite_vehicle_info(int32_t index, DIVehicleInfo* out) noexcept {
    if (!out || index < 0) return 0;
    const auto& all = dionite::vehicles::vehicles();
    if (index >= (int32_t)all.size()) return 0;
    const auto& def = all[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", def.name.c_str());
    std::snprintf(out->category, sizeof(out->category), "%s",
                  dionite::vehicles::categoryName(def.category));
    std::snprintf(out->description, sizeof(out->description), "%s", def.description.c_str());
    out->levelReq = def.levelReq;
    out->region = def.region;
    out->goldCost = def.goldCost;
    out->speedBonus = def.speedBonus;
    out->staminaBonus = def.staminaBonus;
    out->travelSpeed = def.travelSpeed;
    out->fishingLuck = def.fishingLuck;
    out->sellBonus = def.sellBonus;
    if (g_rt) {
        out->owned = g_rt->travel().owned(index) ? 1 : 0;
        out->selected = g_rt->travel().selected() == index ? 1 : 0;
        out->canBuy = (!out->owned && g_rt->hudLevel() >= def.levelReq &&
                       (def.region < 0 || def.region == g_rt->hudRegion()) &&
                       g_rt->hudGold() >= def.goldCost) ? 1 : 0;
    }
    return 1;
}

int32_t dionite_vehicle_can_buy(int32_t index) noexcept {
    if (!g_rt) return 0;
    DIVehicleInfo info{};
    if (!dionite_vehicle_info(index, &info)) return 0;
    return info.canBuy;
}

int32_t dionite_vehicle_acquire(int32_t index) noexcept {
    return g_rt && g_rt->vehicleAcquire(index) ? 1 : 0;
}

int32_t dionite_vehicle_select(int32_t index) noexcept {
    return g_rt && g_rt->vehicleSelect(index) ? 1 : 0;
}

int32_t dionite_vehicle_selected(void) noexcept {
    return g_rt ? g_rt->travel().selected() : -1;
}

int32_t dionite_vehicle_owned(void) noexcept {
    return g_rt ? g_rt->travel().ownedCount() : 0;
}

int32_t dionite_travel_begin(int32_t region) noexcept {
    return g_rt && g_rt->vehicleTravel(region) ? 1 : 0;
}

int32_t dionite_travel_phase(void) noexcept {
    return g_rt ? (int32_t)g_rt->travel().phase() : 0;
}

float dionite_travel_progress(void) noexcept {
    return g_rt ? g_rt->travel().progress() : 0.f;
}

int32_t dionite_travel_destination(void) noexcept {
    return g_rt ? g_rt->travel().destination() : -1;
}

float dionite_travel_stamina(void) noexcept {
    return g_rt ? g_rt->travel().stamina() : 0.f;
}

float dionite_travel_stamina_max(void) noexcept {
    return g_rt ? g_rt->travel().staminaMax() : 0.f;
}

uint32_t dionite_asset_seed(void) noexcept {
    return g_rt ? g_rt->assetSeed() : 0u;
}

void dionite_asset_set_seed(uint32_t seed) noexcept {
    if (g_rt) g_rt->setAssetSeed(seed);
}

int32_t dionite_prop_count(void) noexcept {
    return g_rt ? (int32_t)g_rt->propCount() : 0;
}

int32_t dionite_prop_info(int32_t index, DIPropInfo* out) noexcept {
    if (!out || !g_rt || index < 0 || index >= g_rt->propCount()) return 0;
    const auto& props = g_rt->propInstances();
    const auto& p = props[(size_t)index];
    const auto& defs = dionite::assets::propDefs();
    std::memset(out, 0, sizeof(*out));
    out->kind = (int32_t)p.kind;
    std::snprintf(out->id, sizeof(out->id), "%s", defs[(int)p.kind].id.c_str());
    std::snprintf(out->name, sizeof(out->name), "%s", defs[(int)p.kind].name.c_str());
    out->seed = p.seed;
    out->x = p.x;
    out->z = p.z;
    out->rotY = p.rotY;
    out->scale = p.scale;
    out->emissive = p.emissive;
    out->rgba = p.rgba;
    return 1;
}

int32_t dionite_asset_count(void) noexcept {
    return (int32_t)dionite::assets::propDefs().size();
}

int32_t dionite_asset_info(int32_t index, uint32_t seed, int32_t lod,
                           DIAssetInfo* out) noexcept {
    const auto& defs = dionite::assets::propDefs();
    if (!out || index < 0 || index >= (int32_t)defs.size()) return 0;
    const auto& def = defs[(size_t)index];
    const auto built = dionite::assets::buildMesh((dionite::assets::PropKind)index, seed, lod);
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->id, sizeof(out->id), "%s", def.id.c_str());
    std::snprintf(out->name, sizeof(out->name), "%s", def.name.c_str());
    std::snprintf(out->category, sizeof(out->category), "%s", def.category.c_str());
    out->proxy = (int32_t)def.proxy;
    out->vertexCount = (int32_t)built.mesh.vertices.size();
    out->triangleCount = built.triangles;
    out->albedo[0] = built.material.albedo.x;
    out->albedo[1] = built.material.albedo.y;
    out->albedo[2] = built.material.albedo.z;
    out->roughness = built.material.roughness;
    out->metallic = built.material.metallic;
    out->emissive = built.material.emissive;
    return 1;
}

int32_t dionite_asset_mesh(int32_t index, uint32_t seed, int32_t lod,
                           DIAssetVertex* outVertices, int32_t maxVertices,
                           uint32_t* outIndices, int32_t maxIndices) noexcept {
    const auto& defs = dionite::assets::propDefs();
    if (index < 0 || index >= (int32_t)defs.size()) return 0;
    if (!outVertices || !outIndices || maxVertices <= 0 || maxIndices <= 0) return 0;
    const auto built = dionite::assets::buildMesh((dionite::assets::PropKind)index, seed, lod);
    const int32_t verts = (int32_t)built.mesh.vertices.size();
    const int32_t idx = (int32_t)built.mesh.indices.size();
    if (verts > maxVertices || idx > maxIndices) return -1;  // caller grows buffers
    for (int32_t i = 0; i < verts; ++i) {
        const auto& v = built.mesh.vertices[(size_t)i];
        DIAssetVertex& o = outVertices[i];
        o.px = v.position.x; o.py = v.position.y; o.pz = v.position.z;
        o.nx = v.normal.x;   o.ny = v.normal.y;   o.nz = v.normal.z;
        o.tx = v.tangent.x;  o.ty = v.tangent.y;  o.tz = v.tangent.z;
        o.u = v.u;           o.v = v.v;
    }
    for (int32_t i = 0; i < idx; ++i) outIndices[i] = built.mesh.indices[(size_t)i];
    return 1;
}

int32_t dionite_model_count(void) noexcept {
    const auto* reg = g_rt ? g_rt->models() : nullptr;
    return reg ? (int32_t)reg->models.size() : 0;
}

int32_t dionite_model_info(int32_t index, DIModelInfo* out) noexcept {
    const auto* reg = g_rt ? g_rt->models() : nullptr;
    if (!reg || !out || index < 0 || index >= (int32_t)reg->models.size()) return 0;
    const auto& m = reg->models[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->id, sizeof(out->id), "%s", m.id.c_str());
    std::snprintf(out->category, sizeof(out->category), "%s", m.category.c_str());
    std::snprintf(out->file, sizeof(out->file), "%s", m.file.c_str());
    out->index = index;
    out->firstMeshId = m.firstMeshId;
    out->partCount = (int32_t)m.parts.size();
    out->vertexCount = m.vertexCount;
    out->triangleCount = m.triangleCount;
    out->minX = m.minX; out->minY = m.minY; out->minZ = m.minZ;
    out->maxX = m.maxX; out->maxY = m.maxY; out->maxZ = m.maxZ;
    return 1;
}

int32_t dionite_model_find(const char* id) noexcept {
    const auto* reg = g_rt ? g_rt->models() : nullptr;
    if (!reg || !id) return -1;
    auto it = reg->byId.find(id);
    return it == reg->byId.end() ? -1 : it->second;
}

int32_t dionite_model_part_count(void) noexcept {
    const auto* reg = g_rt ? g_rt->models() : nullptr;
    return reg ? reg->partCount : 0;
}

int32_t dionite_model_part_info(int32_t meshId, DIModelPartInfo* out) noexcept {
    const auto* reg = g_rt ? g_rt->models() : nullptr;
    if (!reg || !out || meshId < dionite::models::kMeshBase) return 0;
    const auto* part = reg->partForMesh(meshId);
    if (!part) return 0;
    std::memset(out, 0, sizeof(*out));
    out->meshId = meshId;
    std::snprintf(out->name, sizeof(out->name), "%s", part->name.c_str());
    std::snprintf(out->role, sizeof(out->role), "%s", part->role.c_str());
    out->vertexCount = (int32_t)part->vertices.size();
    out->indexCount = (int32_t)part->indices.size();
    out->triangleCount = (int32_t)(part->indices.size() / 3u);
    out->minX = part->minX; out->minY = part->minY; out->minZ = part->minZ;
    out->maxX = part->maxX; out->maxY = part->maxY; out->maxZ = part->maxZ;
    return 1;
}

int32_t dionite_model_part_mesh(int32_t meshId, DIModelVertex* outVertices,
                                int32_t maxVertices, uint32_t* outIndices,
                                int32_t maxIndices) noexcept {
    const auto* reg = g_rt ? g_rt->models() : nullptr;
    if (!reg || meshId < dionite::models::kMeshBase) return 0;
    const auto* part = reg->partForMesh(meshId);
    if (!part || !outVertices || !outIndices || maxVertices <= 0 || maxIndices <= 0) return 0;
    const int32_t verts = (int32_t)part->vertices.size();
    const int32_t idx = (int32_t)part->indices.size();
    if (verts > maxVertices || idx > maxIndices) return -1;  // caller grows buffers
    for (int32_t i = 0; i < verts; ++i) {
        const auto& v = part->vertices[(size_t)i];
        DIModelVertex& o = outVertices[i];
        o.px = v.px; o.py = v.py; o.pz = v.pz;
        o.nx = v.nx; o.ny = v.ny; o.nz = v.nz;
        o.u = v.u;   o.v = v.v;
        o.r = v.r;   o.g = v.g;   o.b = v.b;   o.a = v.a;
        o.emissive = v.emissive;
        o.material = v.material;
    }
    for (int32_t i = 0; i < idx; ++i) outIndices[i] = part->indices[(size_t)i];
    return 1;
}

int32_t dionite_audio_recipe_count(void) noexcept {
    return (int32_t)dionite::audio::soundIds().size();
}

int32_t dionite_audio_recipe(int32_t soundId, DIRecipe* out) noexcept {
    if (!out || soundId <= 0 || soundId >= (int32_t)dionite::audio::Sound::Count) return 0;
    const auto recipe = dionite::audio::recipeFor((dionite::audio::Sound)soundId);
    out->wave = (int32_t)recipe.wave;
    out->freqStart = recipe.freqStart;
    out->freqEnd = recipe.freqEnd;
    out->duration = recipe.duration;
    out->attack = recipe.attack;
    out->decay = recipe.decay;
    out->noiseMix = recipe.noiseMix;
    out->gain = recipe.gain;
    out->harmonic = recipe.harmonic;
    return 1;
}

int32_t dionite_action_count(void) noexcept {
    return (int32_t)dionite::ui::kActionCount;
}

int32_t dionite_action_info(int32_t index, int32_t target, DIActionInfo* out) noexcept {
    if (!out || index < 0) return 0;
    const auto& defs = dionite::ui::actions();
    if (index >= (int32_t)defs.size()) return 0;
    const auto& def = defs[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->id, sizeof(out->id), "%s", def.id.c_str());
    std::snprintf(out->name, sizeof(out->name), "%s", def.name.c_str());
    std::snprintf(out->category, sizeof(out->category), "%s", def.category.c_str());
    std::snprintf(out->description, sizeof(out->description), "%s", def.description.c_str());
    out->index = index;
    out->needsTarget = def.needsTarget ? 1 : 0;
    if (g_rt) {
        GameRuntime::ActionState state;
        g_rt->actionState(index, target, state);
        out->enabled = state.enabled ? 1 : 0;
        std::snprintf(out->reason, sizeof(out->reason), "%s", state.reason.c_str());
    } else {
        out->enabled = 0;
        std::snprintf(out->reason, sizeof(out->reason), "%s", "No run in progress");
    }
    return 1;
}

int32_t dionite_action_invoke(int32_t index, int32_t target) noexcept {
    return g_rt && g_rt->invokeAction(index, target) ? 1 : 0;
}

int32_t dionite_currency_count(void) noexcept {
    return (int32_t)dionite::economy::kCurrencyCount;
}

int32_t dionite_currency_info(int32_t index, DICurrencyInfo* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    if (index >= (int32_t)dionite::economy::kCurrencyCount) return 0;
    const auto currency = (dionite::economy::Currency)index;
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s",
                  dionite::economy::currencyName(currency));
    out->index = index;
    out->amount = g_rt->currencies().count(currency);
    return 1;
}

int32_t dionite_fate_count(void) noexcept {
    return (int32_t)dionite::economy::fateCards().size();
}

int32_t dionite_fate_info(int32_t index, DIFateCardInfo* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    const auto& cards = dionite::economy::fateCards();
    if (index >= (int32_t)cards.size()) return 0;
    const auto& card = cards[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", card.name.c_str());
    std::snprintf(out->lore, sizeof(out->lore), "%s", card.lore.c_str());
    std::snprintf(out->effectName, sizeof(out->effectName), "%s",
                  dionite::economy::fateEffectName(card.effect));
    out->index = index;
    out->effect = (int32_t)card.effect;
    out->cost = card.cost;
    out->rarity = card.rarity;
    out->value = card.value;
    out->owned = g_rt->fate().owns(index) ? 1 : 0;
    out->affordable = g_rt->currencies().count(dionite::economy::Currency::SoulFragment) >=
                      card.cost ? 1 : 0;
    return 1;
}

int32_t dionite_fate_draw(void) noexcept {
    return g_rt && g_rt->fateDraw() ? 1 : 0;
}

int32_t dionite_god_count(void) noexcept {
    return (int32_t)dionite::economy::gods().size();
}

int32_t dionite_god_info(int32_t index, DIGodInfo* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    const auto& list = dionite::economy::gods();
    if (index >= (int32_t)list.size()) return 0;
    const auto& god = list[(size_t)index];
    const int tier = g_rt->pantheon().tier(index);
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", god.name.c_str());
    std::snprintf(out->domain, sizeof(out->domain), "%s",
                  dionite::economy::godDomainName(god.godDomain));
    std::snprintf(out->description, sizeof(out->description), "%s", god.description.c_str());
    std::snprintf(out->offeringName, sizeof(out->offeringName), "%s",
                  dionite::economy::currencyName(god.offering));
    out->index = index;
    out->favor = g_rt->pantheon().favor(index);
    out->nextTierFavor = tier < dionite::economy::kGodTierCount
                       ? dionite::economy::kGodTierFavor[tier] : -1;
    out->tier = tier;
    out->offerings = g_rt->pantheon().offerings(index);
    out->offeringUnits = god.offeringUnits;
    out->canOffer = g_rt->currencies().count(god.offering) >= god.offeringUnits ? 1 : 0;
    return 1;
}

int32_t dionite_god_offer(int32_t index) noexcept {
    return g_rt && g_rt->pantheonOffer(index) ? 1 : 0;
}

int32_t dionite_compendium_count(void) noexcept {
    return (int32_t)dionite::economy::kCompendiumCategoryCount;
}

int32_t dionite_compendium_info(int32_t index, DICompendiumEntry* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    if (index >= (int32_t)dionite::economy::kCompendiumCategoryCount) return 0;
    const auto category = (dionite::economy::CompendiumCategory)index;
    const int target = g_rt->compendium().target(category);
    const int observed = g_rt->compendium().observed(category);
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s",
                  dionite::economy::compendiumName(category));
    out->index = index;
    out->observed = observed;
    out->target = target;
    out->percent = target > 0 ? observed * 100 / target : 0;
    out->tiers = g_rt->compendium().tiersAwarded(category);
    return 1;
}

int32_t dionite_faction_count(void) noexcept {
    return (int32_t)dionite::factions::factions().size();
}

int32_t dionite_faction_info(int32_t index, DIFactionInfo* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    const auto& all = dionite::factions::factions();
    if (index >= (int32_t)all.size()) return 0;
    const auto& def = all[(size_t)index];
    const auto& sys = g_rt->factions();
    const dionite::factions::Rank rank = sys.rank(index);
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", def.name.c_str());
    std::snprintf(out->favors, sizeof(out->favors), "%s",
                  dionite::factions::favorName(def.favors));
    std::snprintf(out->description, sizeof(out->description), "%s", def.description.c_str());
    std::snprintf(out->rankName, sizeof(out->rankName), "%s",
                  dionite::factions::rankName(rank));
    out->index = index;
    out->rep = sys.rep(index);
    out->nextRep = dionite::factions::nextRankRep((int)rank);
    out->rank = (int32_t)rank;
    out->maxRank = dionite::factions::kRankCount - 1;
    out->gatherYield = sys.bonus().gatherYield;
    out->goldFind = sys.bonus().goldFind;
    out->saleBonus = sys.bonus().saleBonus;
    return 1;
}

int32_t dionite_faction_donate(int32_t factionIndex, int32_t resourceIndex) noexcept {
    return g_rt && g_rt->factionDonate(factionIndex, resourceIndex) ? 1 : 0;
}

int32_t dionite_bazaar_count(void) noexcept {
    return (int32_t)dionite::bazaar::stock().size();
}

int32_t dionite_bazaar_info(int32_t index, DIBazaarItem* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    const auto& all = dionite::bazaar::stock();
    if (index >= (int32_t)all.size()) return 0;
    const auto& def = all[(size_t)index];
    const auto& sys = g_rt->bazaar();
    const float discount = def.faction >= 0 ? g_rt->factions().priceMultiplier(def.faction) : 1.f;
    const int vendorRep = def.faction >= 0 ? g_rt->factions().rep(def.faction) : 0;
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", def.name.c_str());
    std::snprintf(out->category, sizeof(out->category), "%s", def.category.c_str());
    std::snprintf(out->description, sizeof(out->description), "%s", def.description.c_str());
    std::snprintf(out->factionName, sizeof(out->factionName), "%s",
                  def.faction >= 0
                      ? dionite::factions::factions()[(size_t)def.faction].name.c_str()
                      : "");
    out->index = index;
    out->kind = (int32_t)def.kind;
    out->amount = def.amount;
    out->price = sys.price(index, discount);
    out->basePrice = def.basePrice;
    out->levelReq = def.levelReq;
    out->minRep = def.minRep;
    out->stock = sys.stockLeft(index);
    out->maxStock = def.maxStock;
    out->restockLeft = sys.restockLeft(index);
    out->region = def.region;
    out->canBuy = sys.canBuy(index, g_rt->hudLevel(), vendorRep, g_rt->hudGold(),
                             discount) ? 1 : 0;
    return 1;
}

int32_t dionite_bazaar_buy(int32_t index) noexcept {
    return g_rt && g_rt->bazaarBuy(index) ? 1 : 0;
}

int32_t dionite_ship_stage_count(void) noexcept {
    return (int32_t)dionite::space::shipStages().size();
}

int32_t dionite_ship_stage_info(int32_t index, DIShipStageInfo* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    const auto& stages = dionite::space::shipStages();
    if (index >= (int32_t)stages.size()) return 0;
    const auto& def = stages[(size_t)index];
    const auto& ship = g_rt->ship();
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", def.name.c_str());
    std::snprintf(out->description, sizeof(out->description), "%s", def.description.c_str());
    std::snprintf(out->costText, sizeof(out->costText), "%s", ship.costText(index).c_str());
    const bool isNext = ship.stage() == index;
    out->index = index;
    out->levelReq = def.levelReq;
    out->goldCost = def.goldCost;
    out->buildSeconds = def.buildSeconds;
    out->complete = ship.complete(index) ? 1 : 0;
    out->building = (isNext && ship.building()) ? 1 : 0;
    out->isNext = isNext ? 1 : 0;
    out->canBuild = (isNext && g_rt->shipCanBuild()) ? 1 : 0;
    out->progress = isNext ? ship.progress() : 0.f;
    return 1;
}

int32_t dionite_ship_build(void) noexcept {
    return g_rt && g_rt->shipBuildNext() ? 1 : 0;
}

int32_t dionite_ship_can_build(void) noexcept {
    return g_rt && g_rt->shipCanBuild() ? 1 : 0;
}

int32_t dionite_ship_ready(void) noexcept {
    return g_rt && g_rt->ship().ready() ? 1 : 0;
}

int32_t dionite_ship_stage(void) noexcept { return g_rt ? g_rt->ship().stage() : 0; }

int32_t dionite_ship_building(void) noexcept {
    return g_rt && g_rt->ship().building() ? 1 : 0;
}

float dionite_ship_progress(void) noexcept { return g_rt ? g_rt->ship().progress() : 0.f; }

int32_t dionite_ship_status(char* out, int32_t cap) noexcept {
    if (!out || cap <= 0) return 0;
    out[0] = '\0';
    if (!g_rt) return 0;
    const std::string status = g_rt->ship().status();
    std::snprintf(out, (size_t)cap, "%s",
                  status.empty() ? "The frame is laid out but nothing is built"
                                 : status.c_str());
    return out[0] ? 1 : 0;
}

int32_t dionite_planet_count(void) noexcept {
    return g_rt ? g_rt->planetCount() : 0;
}

int32_t dionite_planet_info(int32_t index, DIPlanetInfo* out) noexcept {
    if (!out || index < 0 || !g_rt) return 0;
    if (index >= g_rt->planetCount()) return 0;
    const dionite::space::Planet planet = g_rt->planetAt(index);
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", planet.name.c_str());
    std::snprintf(out->traits, sizeof(out->traits), "%s", planet.traits.c_str());
    std::snprintf(out->biomeName, sizeof(out->biomeName), "%s",
                  g_rt->regionName(planet.biome).c_str());
    std::snprintf(out->resourceName, sizeof(out->resourceName), "%s",
                  planet.dominantResourceName.c_str());
    out->seed = planet.seed;
    out->index = index;
    out->biome = planet.biome;
    out->difficulty = planet.difficulty;
    out->size = planet.size;
    out->weather = planet.weather;
    out->current = (g_rt->planetActive() && g_rt->currentPlanet().seed == planet.seed) ? 1 : 0;
    out->reachable = g_rt->ship().ready() ? 1 : 0;
    out->richness = planet.richness;
    out->hazard = planet.hazard;
    return 1;
}

int32_t dionite_planet_current(void) noexcept {
    return g_rt ? g_rt->currentPlanetIndex() : -1;
}

int32_t dionite_planet_active(void) noexcept {
    return g_rt && g_rt->planetActive() ? 1 : 0;
}

uint64_t dionite_planet_seed(void) noexcept {
    return g_rt ? g_rt->currentPlanet().seed : 0;
}

int32_t dionite_space_travel(int32_t planetIndex) noexcept {
    return g_rt && g_rt->spaceTravel(planetIndex) ? 1 : 0;
}

int32_t dionite_region_count(void) noexcept {
    return 5;
}

int32_t dionite_region_label(int32_t index, char* out, int32_t cap) noexcept {
    if (!out || cap <= 0) return 0;
    out[0] = '\0';
    if (!g_rt) return 0;
    std::snprintf(out, (size_t)cap, "%s", g_rt->regionName(index).c_str());
    return out[0] ? 1 : 0;
}

int32_t dionite_unlocked_regions(void) noexcept {
    return g_rt ? g_rt->unlockedRegionCount() : 1;
}

int32_t dionite_build_count(void) noexcept {
    return (int32_t)dionite::building::structures().size();
}

int32_t dionite_build_info(int32_t index, DIStructureInfo* out) noexcept {
    if (!out || index < 0) return 0;
    const auto& all = dionite::building::structures();
    if (index >= (int32_t)all.size()) return 0;
    const auto& def = all[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", def.name.c_str());
    std::snprintf(out->category, sizeof(out->category), "%s",
                  dionite::building::categoryName(def.category));
    std::snprintf(out->perk, sizeof(out->perk), "%s", def.perk.c_str());
    out->levelReq = def.levelReq;
    out->buildMs = def.buildSeconds * 1000;
    out->goldCost = def.goldCost;
    out->maxPerLevel = def.maxPerLevel;
    out->region = def.region;
    if (g_rt) {
        std::snprintf(out->costText, sizeof(out->costText), "%s",
                      g_rt->building().costText(index).c_str());
        const int levelKey = g_rt->buildLevelKey();
        out->placedHere = g_rt->building().countFor(index, levelKey);
        for (const auto& placed : g_rt->building().placed()) {
            if (placed.def != index || placed.levelKey != levelKey) continue;
            if (placed.complete) ++out->completeHere;
            else ++out->buildingHere;
        }
        out->canPlace = g_rt->buildCan(index) ? 1 : 0;
    }
    return 1;
}

int32_t dionite_build_can(int32_t index) noexcept {
    return g_rt && g_rt->buildCan(index) ? 1 : 0;
}

int32_t dionite_build_place(int32_t index) noexcept {
    return g_rt && g_rt->buildPlace(index) ? 1 : 0;
}

int32_t dionite_build_phase(void) noexcept {
    return g_rt ? (int32_t)g_rt->building().phase() : 0;
}

float dionite_build_progress(void) noexcept {
    return g_rt ? g_rt->building().lastProgress() : 0.f;
}

int32_t dionite_build_placed(void) noexcept {
    return g_rt ? (int32_t)g_rt->building().placedCount() : 0;
}

int32_t dionite_build_income(void) noexcept {
    return g_rt ? g_rt->buildIncome() : 0;
}

int32_t dionite_gather_count(void) noexcept {
    return (int32_t)dionite::gathering::nodes().size();
}

int32_t dionite_gather_info(int32_t index, DIGatherInfo* out) noexcept {
    if (!out || index < 0) return 0;
    const auto& all = dionite::gathering::nodes();
    if (index >= (int32_t)all.size()) return 0;
    const auto& node = all[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", node.name.c_str());
    std::snprintf(out->category, sizeof(out->category), "%s",
                  dionite::gathering::categoryName(node.category));
    std::snprintf(out->terrain, sizeof(out->terrain), "%s", node.terrain.c_str());
    std::snprintf(out->toolFamily, sizeof(out->toolFamily), "%s",
                  dionite::gathering::toolFamilyName(node.toolFamily));
    if (!node.rareId.empty()) {
        if (const auto* rare = dionite::gathering::findNode(node.rareId)) {
            std::snprintf(out->rareName, sizeof(out->rareName), "%s", rare->name.c_str());
        }
    }
    out->rarity = node.rarity;
    out->levelReq = node.levelReq;
    out->region = node.region;
    out->requiredTier = node.requiredTier;
    out->maxCharges = node.maxCharges;
    out->baseYield = node.baseYield;
    out->value = node.value;
    out->gatherMs = (int32_t)(node.gatherTime * 1000.f);
    out->regrowSeconds = (int32_t)(node.regrowSeconds + 0.5f);
    out->charges = node.maxCharges;
    if (g_rt) {
        if (const auto* state = g_rt->gathering().nodeState(index)) {
            out->charges = state->charges;
            out->gathered = state->gathered;
            out->depleted = state->depleted;
        }
        out->held = g_rt->gathering().resourceCount(node.id);
        for (int site = 0; site < g_rt->gatheringSiteCount(); ++site) {
            if (g_rt->gatherSiteResource(site) == index) { out->isSite = 1; break; }
        }
    }
    return 1;
}

int32_t dionite_gather_site_count(void) noexcept {
    if (g_rt) {
        int count = 0;
        while (g_rt->gatherSiteResource(count) >= 0) ++count;
        return count;
    }
    return 0;
}

int32_t dionite_gather_site_resource(int32_t site) noexcept {
    return g_rt ? g_rt->gatherSiteResource(site) : -1;
}

int32_t dionite_gather_can(int32_t index) noexcept {
    return g_rt && g_rt->gatherCan(index) ? 1 : 0;
}

int32_t dionite_gather_begin(int32_t index) noexcept {
    return g_rt && g_rt->gatherBegin(index) ? 1 : 0;
}

int32_t dionite_gather_tool_count(void) noexcept {
    return (int32_t)dionite::gathering::toolDefs().size();
}

int32_t dionite_gather_tool_info(int32_t index, DIToolInfo* out) noexcept {
    if (!out || index < 0) return 0;
    const auto& all = dionite::gathering::toolDefs();
    if (index >= (int32_t)all.size()) return 0;
    const auto& tool = all[(size_t)index];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", tool.name.c_str());
    std::snprintf(out->family, sizeof(out->family), "%s",
                  dionite::gathering::toolFamilyName(tool.family));
    out->tier = tool.tier;
    out->price = tool.price;
    out->levelReq = tool.levelReq;
    out->maxDurability = tool.durability;
    out->durability = tool.durability;
    if (g_rt) {
        out->owned = g_rt->gathering().toolOwned(index) ? 1 : 0;
        out->equipped = g_rt->gathering().equippedTool() == index ? 1 : 0;
        if (out->owned) out->durability = g_rt->gathering().toolDurability(index);
    }
    return 1;
}

int32_t dionite_gather_buy_tool(int32_t index) noexcept {
    return g_rt && g_rt->gatherBuyTool(index) ? 1 : 0;
}

int32_t dionite_gather_equip_tool(int32_t index) noexcept {
    return g_rt && g_rt->gatherEquipTool(index) ? 1 : 0;
}

int32_t dionite_gather_repair_tool(int32_t index) noexcept {
    return g_rt ? g_rt->gatherRepairTool(index) : 0;
}

int32_t dionite_gather_sell(void) noexcept {
    return g_rt ? g_rt->gatherSellResources() : 0;
}

int32_t dionite_gather_phase(void) noexcept {
    return g_rt ? (int32_t)g_rt->gathering().phase() : 0;
}

float dionite_gather_progress(void) noexcept {
    return g_rt ? g_rt->gathering().progress() : 0.f;
}

int32_t dionite_gather_near(void) noexcept {
    return g_rt && g_rt->gathering().nearNode() ? 1 : 0;
}

int32_t dionite_gather_resource_units(void) noexcept {
    return g_rt ? g_rt->gathering().totalResourceUnits() : 0;
}

int32_t dionite_gather_equipped(void) noexcept {
    return g_rt ? g_rt->gathering().equippedTool() : -1;
}

int32_t dionite_hunt_trophy_units(void) noexcept {
    return g_rt ? g_rt->hunting().totalTrophyUnits() : 0;
}

int32_t dionite_hunt_material_units(void) noexcept {
    return g_rt ? g_rt->hunting().totalMaterialUnits() : 0;
}

int32_t dionite_pet_info(int32_t species, DIPetInfo* out) noexcept {
    if (!out || !g_rt) return 0;
    const auto& all = dionite::pets::species();
    if (species < 0 || species >= (int32_t)all.size()) return 0;
    const auto& pet = all[(size_t)species];
    std::memset(out, 0, sizeof(*out));
    std::snprintf(out->name, sizeof(out->name), "%s", pet.name.c_str());
    std::snprintf(out->family, sizeof(out->family), "%s", pet.family.c_str());
    std::snprintf(out->role, sizeof(out->role), "%s",
                  pet.role == dionite::pets::Role::Combat ? "Combat"
                  : pet.role == dionite::pets::Role::Utility ? "Utility"
                  : pet.role == dionite::pets::Role::Mount ? "Mount" : "Spirit");
    std::snprintf(out->trait, sizeof(out->trait), "%s", pet.trait.c_str());
    out->rarity = pet.rarity;
    out->unlockLevel = pet.unlockLevel;
    out->goldCost = pet.goldCost;
    out->owned = g_rt->pets().owned(species) ? 1 : 0;
    out->summoned = 0;
    for (int slot = 0; slot < dionite::pets::PetSystem::kSlots; ++slot) {
        if (g_rt->pets().slotSpecies(slot) == species) out->summoned = 1;
    }
    out->bond = g_rt->pets().bond(species);
    out->petLevel = g_rt->pets().petLevel(species);
    out->damage = pet.damage;
    out->armor = pet.armor;
    out->speed = pet.speed;
    out->goldFind = pet.goldFind;
    out->luck = pet.luck;
    return 1;
}

// -- Inventory ---------------------------------------------------------------

int32_t dionite_inventory_count(void) noexcept {
    return g_rt ? g_rt->inventoryCount() : 0;
}

int32_t dionite_inventory_item(int32_t index, DIItem* out) noexcept {
    if (!g_rt || !out) return 0;
    return g_rt->inventoryItem((int)index, *out) ? 1 : 0;
}

// -- Sockets, gems, runes and enchanting -------------------------------------

int32_t dionite_socket_gem(int32_t itemIndex, int32_t socketIndex, int32_t gemIndex) noexcept {
    return (g_rt && g_rt->socketGem((int)itemIndex, (int)socketIndex, (int)gemIndex)) ? 1 : 0;
}

int32_t dionite_unsocket_gem(int32_t itemIndex, int32_t socketIndex) noexcept {
    return (g_rt && g_rt->unsocketGem((int)itemIndex, (int)socketIndex)) ? 1 : 0;
}

int32_t dionite_enchant_item(int32_t itemIndex, int32_t enchantIndex) noexcept {
    return (g_rt && g_rt->enchantItem((int)itemIndex, (int)enchantIndex)) ? 1 : 0;
}

int32_t dionite_fuse_gems(int32_t gemIndex) noexcept {
    return (g_rt && g_rt->fuseGems((int)gemIndex)) ? 1 : 0;
}

int32_t dionite_enchant_count(void) noexcept {
    return (int32_t)dionite::loot::enchantDefs().size();
}

int32_t dionite_tool_socket_count(void) noexcept {
    return g_rt ? g_rt->toolSocketCount() : 0;
}

int32_t dionite_tool_socket(int32_t socketIndex, int32_t gemIndex) noexcept {
    return (g_rt && g_rt->socketTool((int)gemIndex, (int)socketIndex)) ? 1 : 0;
}

int32_t dionite_tool_unsocket(int32_t socketIndex) noexcept {
    return (g_rt && g_rt->unsocketTool((int)socketIndex)) ? 1 : 0;
}

int32_t dionite_tool_enchant(int32_t enchantIndex) noexcept {
    return (g_rt && g_rt->enchantTool((int)enchantIndex)) ? 1 : 0;
}

int32_t dionite_rod_socket_count(void) noexcept {
    return g_rt ? g_rt->rodSocketCount() : 0;
}

int32_t dionite_rod_socket(int32_t socketIndex, int32_t gemIndex) noexcept {
    return (g_rt && g_rt->socketRod((int)gemIndex, (int)socketIndex)) ? 1 : 0;
}

int32_t dionite_rod_unsocket(int32_t socketIndex) noexcept {
    return (g_rt && g_rt->unsocketRod((int)socketIndex)) ? 1 : 0;
}

int32_t dionite_rod_enchant(int32_t enchantIndex) noexcept {
    return (g_rt && g_rt->enchantRod((int)enchantIndex)) ? 1 : 0;
}

// -- Status ------------------------------------------------------------------

int32_t dionite_skill_points(void) noexcept { return g_rt ? g_rt->skillPoints() : 0; }
int32_t dionite_spire_best(void) noexcept { return g_rt ? g_rt->spireFloorBest() : 0; }
float dionite_play_seconds(void) noexcept { return g_rt ? g_rt->playSeconds() : 0.f; }

int32_t dionite_campaign_complete(void) noexcept {
    return (g_rt && g_rt->campaignComplete()) ? 1 : 0;
}

int32_t dionite_resumed_save(void) noexcept {
    return (g_rt && g_rt->loadedFromSave()) ? 1 : 0;
}

int32_t dionite_save_exists(const char* saveDir) noexcept {
    if (!saveDir || !*saveDir) return 0;
    std::string base(saveDir);
    if (base.back() != '/') base += '/';
    for (int slot = 0; slot < GameRuntime::kSaveSlots; ++slot) {
        const std::string path = base + "dionite_save_slot_" + std::to_string(slot) + ".json";
        std::ifstream in(path, std::ios::binary);
        if (in.good()) return 1;
    }
    std::ifstream legacy(base + "dionite_save.json", std::ios::binary);
    return legacy.good() ? 1 : 0;
}

int32_t dionite_save_json(char* out, int32_t capacity) noexcept {
    if (out && capacity > 0) out[0] = '\0';
    if (!g_rt) return 0;
    try {
        g_saveJson = g_rt->saveJson();
    } catch (...) {
        setError("dionite_save_json: serialisation failed");
        return 0;
    }
    const size_t length = g_saveJson.size();
    if (out && capacity > 0) {
        const size_t copy = std::min(length, (size_t)capacity - 1);
        std::memcpy(out, g_saveJson.data(), copy);
        out[copy] = '\0';
    }
    return (int32_t)length;
}

// -- Audio -------------------------------------------------------------------

int32_t dionite_audio_drain(int32_t* outIds, float* outGains, float* outPitches,
                            float* outPans, int32_t maxEvents) noexcept {
    if (!g_rt || !outIds || !outGains || !outPitches || !outPans || maxEvents <= 0) {
        return 0;
    }
    int32_t written = 0;
    dionite::audio::AudioEvent event;
    while (written < maxEvents && g_rt->audio().poll(event)) {
        outIds[written] = (int32_t)event.id;
        outGains[written] = event.gain;
        outPitches[written] = event.pitch;
        outPans[written] = event.pan;
        ++written;
    }
    return written;
}

int32_t dionite_audio_pending(void) noexcept {
    return g_rt ? (int32_t)g_rt->audio().pending() : 0;
}

int32_t dionite_audio_music(void) noexcept {
    return g_rt ? (int32_t)g_rt->audio().music() : 0;
}

int32_t dionite_audio_ambient(void) noexcept {
    return g_rt ? (int32_t)g_rt->audio().ambient() : 0;
}

int32_t dionite_audio_in_combat(void) noexcept {
    return (g_rt && g_rt->audio().inCombat()) ? 1 : 0;
}

float dionite_audio_sfx_gain(void) noexcept {
    return g_rt ? g_rt->audio().sfxGain() : 0.f;
}

float dionite_audio_music_gain(void) noexcept {
    return g_rt ? g_rt->audio().musicGain() : 0.f;
}

void dionite_audio_set_master(float value) noexcept {
    if (g_rt) g_rt->audio().setMaster(value);
}

void dionite_audio_set_music_volume(float value) noexcept {
    if (g_rt) g_rt->audio().setMusicVolume(value);
}

void dionite_audio_set_sfx_volume(float value) noexcept {
    if (g_rt) g_rt->audio().setSfxVolume(value);
}

void dionite_audio_set_muted(int32_t muted) noexcept {
    if (g_rt) g_rt->audio().setMuted(muted != 0);
}

float dionite_audio_master(void) noexcept {
    return g_rt ? g_rt->audio().master() : 0.9f;
}

float dionite_audio_music_volume(void) noexcept {
    return g_rt ? g_rt->audio().musicVolume() : 0.7f;
}

float dionite_audio_sfx_volume(void) noexcept {
    return g_rt ? g_rt->audio().sfxVolume() : 1.f;
}

int32_t dionite_audio_is_muted(void) noexcept {
    return (g_rt && g_rt->audio().muted()) ? 1 : 0;
}

// -- Development seams -------------------------------------------------------

void dionite_dev_unlock_all(void) noexcept {
    if (g_rt) g_rt->devUnlockAllRegions();
}

void dionite_dev_set_boss_health(float fraction01) noexcept {
    if (g_rt) g_rt->devSetBossHealth(fraction01);
}

} // extern "C"
