// ============================================================================
// Dionite — C ABI (version 2).
//
// The complete surface between the Metal/UIKit host and the portable C++ game
// core. Rules:
//
//   * POD-only. No C++ types cross this header.
//   * Every symbol is `extern "C"`, main-thread only, and never throws.
//   * Per-frame reads go through `dionite_frame()` and the stable string
//     accessors. None of them allocate; all pointers are owned by the runtime
//     and stay valid until the next tick/frame/shutdown.
//   * Buttons that the simulation consumes on a rising edge (`dionite_dash`,
//     `dionite_ability`) are one-shot calls, not held state.
//
// The header is valid C11 and C++17 so it can be included from the Obj-C
// bridging header and from the C++ implementation.
// ============================================================================
#ifndef DIONITE_API_H
#define DIONITE_API_H

#include <stdint.h>

#include "Game/Snapshot.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DIONITE_ABI_VERSION 5

#ifdef __cplusplus
#define DI_NOEXCEPT noexcept
#else
#define DI_NOEXCEPT
#endif

// -- Lifecycle --------------------------------------------------------------

typedef struct DIBootParams {
    const char* saveDir;  // UTF-8 writable directory; copied before return
    uint64_t    seed;     // 0 = the deterministic default world seed
    int32_t     classId;  // 0..4 (see ClassRegistry)
    int32_t     hasSave;  // 1 = resume the save found in saveDir
    int32_t     width;    // drawable width in pixels
    int32_t     height;   // drawable height in pixels
    const char* contentDir; // UTF-8 assets/data directory; NULL = "assets/data"
    int32_t     slot;       // save slot 0..5
} DIBootParams;

// Returns 1 when the runtime is ready, 0 on failure (`dionite_last_error`).
// Safe to call again: a previous runtime is shut down first.
int32_t     dionite_boot(const DIBootParams* params) DI_NOEXCEPT;
void        dionite_shutdown(void) DI_NOEXCEPT;
int32_t     dionite_is_running(void) DI_NOEXCEPT;
int32_t     dionite_abi_version(void) DI_NOEXCEPT;
int32_t     dionite_save_version(void) DI_NOEXCEPT;
const char* dionite_last_error(void) DI_NOEXCEPT;  // "" when none

void dionite_tick(float dt) DI_NOEXCEPT;
void dionite_resize(int32_t width, int32_t height) DI_NOEXCEPT;
void dionite_set_paused(int32_t paused) DI_NOEXCEPT;

// -- Input ------------------------------------------------------------------

void dionite_move(float x, float y) DI_NOEXCEPT;   // -1..1
void dionite_aim(float x, float y) DI_NOEXCEPT;    // -1..1
void dionite_fire(int32_t held) DI_NOEXCEPT;
void dionite_dash(void) DI_NOEXCEPT;               // edge-triggered
void dionite_ability(int32_t slot) DI_NOEXCEPT;    // edge-triggered, 0..5
void dionite_move_to(float x, float y, float z) DI_NOEXCEPT;
void dionite_camera_pan(float deltaDeg) DI_NOEXCEPT;
// 3D orbit look: rotate the third-person camera (yaw/pitch, degrees).
void dionite_camera_look(float deltaYawDeg, float deltaPitchDeg) DI_NOEXCEPT;
// Toggle between the third-person orbit camera and first-person view.
void dionite_camera_toggle(void) DI_NOEXCEPT;
// 1 when the first-person camera is active.
int32_t dionite_camera_first_person(void) DI_NOEXCEPT;
// Verification showcase: frame the hero ("hero") or the opening boar ("boar")
// close up with the simulation paused. Returns 1 (hero), 2 (boar) or 0 (off).
int32_t dionite_model_preview(const char* which) DI_NOEXCEPT;
const char* dionite_model_preview_pose(void) DI_NOEXCEPT;
void dionite_interact(void) DI_NOEXCEPT;
void dionite_use_potion(void) DI_NOEXCEPT;

// -- Opening slice: NPC dialogue ---------------------------------------------
// Opening a dialogue happens through dionite_interact() next to a villager;
// the host reads speaker/text/options from DIHud and chooses with _use().
int32_t     dionite_dialogue_option_count(void) DI_NOEXCEPT;
const char* dionite_dialogue_option(int32_t index) DI_NOEXCEPT;
int32_t     dionite_dialogue_use(int32_t option) DI_NOEXCEPT;
int32_t     dionite_dialogue_next(void) DI_NOEXCEPT;
void        dionite_dialogue_close(void) DI_NOEXCEPT;

// -- Meta / flow -------------------------------------------------------------

void dionite_respawn(void) DI_NOEXCEPT;
void dionite_travel(int32_t region) DI_NOEXCEPT;
void dionite_spire(int32_t enter) DI_NOEXCEPT;
void dionite_equip(int32_t inventoryIndex) DI_NOEXCEPT;
void dionite_save(void) DI_NOEXCEPT;

// -- Frame snapshot ----------------------------------------------------------

typedef struct DIFrame {
    const DICamera*        camera;
    const DIHud*           hud;
    const DIInstance*      instances;        // opaque, then translucent, then additive
    int32_t                opaqueCount;
    int32_t                translucentCount;
    int32_t                additiveCount;
    const DIDamageNumber*  damageNumbers;
    int32_t                damageNumberCount;
    const float*           viewProjection;   // 16 column-major floats, proj * view
} DIFrame;

// Refreshes and returns the frame snapshot. One call per rendered frame.
const DIFrame* dionite_frame(void) DI_NOEXCEPT;

// Stable, NUL-terminated strings. No allocation; pointers live in the runtime.
const char* dionite_hud_text(int32_t field) DI_NOEXCEPT;        // DIHudTextField
const char* dionite_ability_name(int32_t slot) DI_NOEXCEPT;     // "" when absent

// Increments whenever any HUD or ability string changes, so the host can cache
// Foundation strings instead of rebuilding them every frame.
uint32_t dionite_text_revision(void) DI_NOEXCEPT;

// Copies up to `maxCount` queued events, oldest first. Returns the count.
int32_t dionite_pop_events(DIEvent* out, int32_t maxCount) DI_NOEXCEPT;

// Projects a screen point (NDC, y up) onto the ground plane.
int32_t dionite_screen_to_world(float ndcX, float ndcY, float* outWorld3) DI_NOEXCEPT;

// -- Fishing -----------------------------------------------------------------
// Hold to charge a cast, release to cast. Hook only lands during the bite
// window. Reel while the fish fights. Resolve a landed fish by keeping it for
// the collection or selling it for gold.
void dionite_fish_cast(int32_t held) DI_NOEXCEPT;
void dionite_fish_hook(void) DI_NOEXCEPT;
void dionite_fish_reel(int32_t held) DI_NOEXCEPT;
void dionite_fish_resolve(int32_t keep) DI_NOEXCEPT;
void dionite_fish_rod(int32_t delta) DI_NOEXCEPT;
void dionite_fish_bait(int32_t delta) DI_NOEXCEPT;
int32_t dionite_fish_log_count(void) DI_NOEXCEPT;

// -- Pets ---------------------------------------------------------------------
// Companions are adopted with gold at the bazaar, bonded by fighting beside
// them or feeding them, and grant passives while summoned (three slots,
// unlocked at player levels 1/10/25).
int32_t dionite_pet_species_count(void) DI_NOEXCEPT;
int32_t dionite_pet_adopt(int32_t species) DI_NOEXCEPT;
int32_t dionite_pet_toggle(int32_t species) DI_NOEXCEPT;
int32_t dionite_pet_feed(int32_t species) DI_NOEXCEPT;
void    dionite_pet_cycle(int32_t slot, int32_t delta) DI_NOEXCEPT;
int32_t dionite_pet_owned_count(void) DI_NOEXCEPT;
int32_t dionite_pet_summoned(void) DI_NOEXCEPT;

/// Fill `out` with one catalogue row. Returns 0 when the index is invalid.
int32_t dionite_pet_info(int32_t species, DIPetInfo* out) DI_NOEXCEPT;

// -- Hunting ------------------------------------------------------------------
// Track or ambush a quarry found at the tracks. A clean kill yields a trophy
// and materials, both sellable from the journal for gold.
int32_t dionite_hunt_count(void) DI_NOEXCEPT;
int32_t dionite_hunt_info(int32_t index, DIHuntInfo* out) DI_NOEXCEPT;
int32_t dionite_hunt_begin(int32_t index, int32_t approach) DI_NOEXCEPT;
int32_t dionite_hunt_strike(void) DI_NOEXCEPT;
int32_t dionite_hunt_phase(void) DI_NOEXCEPT;
float   dionite_hunt_progress(void) DI_NOEXCEPT;
int32_t dionite_hunt_near_tracks(void) DI_NOEXCEPT;
int32_t dionite_hunt_sell_trophies(void) DI_NOEXCEPT;
int32_t dionite_hunt_sell_materials(void) DI_NOEXCEPT;
int32_t dionite_hunt_trophy_units(void) DI_NOEXCEPT;
int32_t dionite_hunt_material_units(void) DI_NOEXCEPT;

// -- Gathering ----------------------------------------------------------------
// Stand at one of the level's resource sites and gather with an equipped tool.
// Nodes hold charges and regrow; tools wear down and can be repaired.
int32_t dionite_gather_count(void) DI_NOEXCEPT;
int32_t dionite_gather_info(int32_t index, DIGatherInfo* out) DI_NOEXCEPT;
int32_t dionite_gather_site_count(void) DI_NOEXCEPT;
int32_t dionite_gather_site_resource(int32_t site) DI_NOEXCEPT;
int32_t dionite_gather_can(int32_t index) DI_NOEXCEPT;
int32_t dionite_gather_begin(int32_t index) DI_NOEXCEPT;
int32_t dionite_gather_tool_count(void) DI_NOEXCEPT;
int32_t dionite_gather_tool_info(int32_t index, DIToolInfo* out) DI_NOEXCEPT;
int32_t dionite_gather_buy_tool(int32_t index) DI_NOEXCEPT;
int32_t dionite_gather_equip_tool(int32_t index) DI_NOEXCEPT;
int32_t dionite_gather_repair_tool(int32_t index) DI_NOEXCEPT;
int32_t dionite_gather_sell(void) DI_NOEXCEPT;
int32_t dionite_gather_phase(void) DI_NOEXCEPT;
float   dionite_gather_progress(void) DI_NOEXCEPT;
int32_t dionite_gather_near(void) DI_NOEXCEPT;
int32_t dionite_gather_resource_units(void) DI_NOEXCEPT;
int32_t dionite_gather_equipped(void) DI_NOEXCEPT;

// -- Building -----------------------------------------------------------------
// Pay real gathered resources plus gold to raise a structure next to the
// player. Construction takes time; completed structures feed existing systems.
int32_t dionite_build_count(void) DI_NOEXCEPT;
int32_t dionite_build_info(int32_t index, DIStructureInfo* out) DI_NOEXCEPT;
int32_t dionite_build_can(int32_t index) DI_NOEXCEPT;
int32_t dionite_build_place(int32_t index) DI_NOEXCEPT;
int32_t dionite_build_phase(void) DI_NOEXCEPT;
float   dionite_build_progress(void) DI_NOEXCEPT;
int32_t dionite_build_placed(void) DI_NOEXCEPT;
int32_t dionite_build_income(void) DI_NOEXCEPT;

// -- Vehicles & travel --------------------------------------------------------
// Buy a vehicle with gold at its level/region gate, select one, then ride it to
// an unlocked region. Travel spends stamina and takes time; stamina regenerates.
int32_t dionite_vehicle_count(void) DI_NOEXCEPT;
int32_t dionite_vehicle_info(int32_t index, DIVehicleInfo* out) DI_NOEXCEPT;
int32_t dionite_vehicle_can_buy(int32_t index) DI_NOEXCEPT;
int32_t dionite_vehicle_acquire(int32_t index) DI_NOEXCEPT;
int32_t dionite_vehicle_select(int32_t index) DI_NOEXCEPT;
int32_t dionite_vehicle_selected(void) DI_NOEXCEPT;
int32_t dionite_vehicle_owned(void) DI_NOEXCEPT;
int32_t dionite_travel_begin(int32_t region) DI_NOEXCEPT;
int32_t dionite_travel_phase(void) DI_NOEXCEPT;
float   dionite_travel_progress(void) DI_NOEXCEPT;
int32_t dionite_travel_destination(void) DI_NOEXCEPT;
float   dionite_travel_stamina(void) DI_NOEXCEPT;
float   dionite_travel_stamina_max(void) DI_NOEXCEPT;
int32_t dionite_region_count(void) DI_NOEXCEPT;
int32_t dionite_region_label(int32_t index, char* out, int32_t cap) DI_NOEXCEPT;
int32_t dionite_unlocked_regions(void) DI_NOEXCEPT;

// -- Spaceship & planets ------------------------------------------------------
// Install the ship stage by stage with gold + gathered resources, then launch
// through the normal travel machinery to a seed-generated planet.
int32_t  dionite_ship_stage_count(void) DI_NOEXCEPT;
int32_t  dionite_ship_stage_info(int32_t index, DIShipStageInfo* out) DI_NOEXCEPT;
int32_t  dionite_ship_build(void) DI_NOEXCEPT;
int32_t  dionite_ship_can_build(void) DI_NOEXCEPT;
int32_t  dionite_ship_ready(void) DI_NOEXCEPT;
int32_t  dionite_ship_stage(void) DI_NOEXCEPT;
int32_t  dionite_ship_building(void) DI_NOEXCEPT;
float    dionite_ship_progress(void) DI_NOEXCEPT;
int32_t  dionite_ship_status(char* out, int32_t cap) DI_NOEXCEPT;
int32_t  dionite_planet_count(void) DI_NOEXCEPT;
int32_t  dionite_planet_info(int32_t index, DIPlanetInfo* out) DI_NOEXCEPT;
int32_t  dionite_planet_current(void) DI_NOEXCEPT;   // index, -1 when dirtside
int32_t  dionite_planet_active(void) DI_NOEXCEPT;
uint64_t dionite_planet_seed(void) DI_NOEXCEPT;
int32_t  dionite_space_travel(int32_t planetIndex) DI_NOEXCEPT;

// -- Bazaar & factions ---------------------------------------------------
// Faction standing comes from playing the related loop and from donating
// gathered resources; the bazaar spends gold on finite lots behind level and
// reputation gates, and each vendor faction discounts its own stock.
int32_t dionite_faction_count(void) DI_NOEXCEPT;
int32_t dionite_faction_info(int32_t index, DIFactionInfo* out) DI_NOEXCEPT;
int32_t dionite_faction_donate(int32_t factionIndex, int32_t resourceIndex) DI_NOEXCEPT;
int32_t dionite_bazaar_count(void) DI_NOEXCEPT;
int32_t dionite_bazaar_info(int32_t index, DIBazaarItem* out) DI_NOEXCEPT;
int32_t dionite_bazaar_buy(int32_t index) DI_NOEXCEPT;

// -- Currencies, fate cards, pantheon & compendium -----------------------
// Secondary currencies come from the lifestyle loops and from compendium
// tiers; fate cards and god offerings are their sinks. Both grant permanent
// bonuses the runtime applies on load.
int32_t dionite_currency_count(void) DI_NOEXCEPT;
int32_t dionite_currency_info(int32_t index, DICurrencyInfo* out) DI_NOEXCEPT;
int32_t dionite_fate_count(void) DI_NOEXCEPT;
int32_t dionite_fate_info(int32_t index, DIFateCardInfo* out) DI_NOEXCEPT;
int32_t dionite_fate_draw(void) DI_NOEXCEPT;
int32_t dionite_god_count(void) DI_NOEXCEPT;
int32_t dionite_god_info(int32_t index, DIGodInfo* out) DI_NOEXCEPT;
int32_t dionite_god_offer(int32_t index) DI_NOEXCEPT;
int32_t dionite_compendium_count(void) DI_NOEXCEPT;
int32_t dionite_compendium_info(int32_t index, DICompendiumEntry* out) DI_NOEXCEPT;

// -- Action catalogue (every screen is built from this) ------------------
// Each row is a real action the runtime already performs; Swift renders the
// rows, passes the target index and shows `reason` when disabled.
int32_t dionite_action_count(void) DI_NOEXCEPT;
int32_t dionite_action_info(int32_t index, int32_t target, DIActionInfo* out) DI_NOEXCEPT;
int32_t dionite_action_invoke(int32_t index, int32_t target) DI_NOEXCEPT;

// -- Parametric assets (WS9) ---------------------------------------------
// The factory owns the geometry; the host pulls it here instead of loading
// meshes from disk. `lod` is clamped to 0..2.
uint32_t dionite_asset_seed(void) DI_NOEXCEPT;
void     dionite_asset_set_seed(uint32_t seed) DI_NOEXCEPT;
int32_t  dionite_prop_count(void) DI_NOEXCEPT;
int32_t  dionite_prop_info(int32_t index, DIPropInfo* out) DI_NOEXCEPT;
int32_t  dionite_asset_count(void) DI_NOEXCEPT;
int32_t  dionite_asset_info(int32_t index, uint32_t seed, int32_t lod,
                            DIAssetInfo* out) DI_NOEXCEPT;
int32_t  dionite_asset_mesh(int32_t index, uint32_t seed, int32_t lod,
                            DIAssetVertex* outVertices, int32_t maxVertices,
                            uint32_t* outIndices, int32_t maxIndices) DI_NOEXCEPT;

// -- 3D model assets (assets/models/*.dmesh) -------------------------------
// Every content entry resolves to a model file at boot; a missing or broken
// model fails boot with a named error. Each model owns one or more part meshes
// with global ids DI_MODEL_MESH_BASE + part index; the host pulls their
// geometry here and draws them through the normal instance stream.
int32_t  dionite_model_count(void) DI_NOEXCEPT;
int32_t  dionite_model_info(int32_t index, DIModelInfo* out) DI_NOEXCEPT;
int32_t  dionite_model_find(const char* id) DI_NOEXCEPT;   // -1 when absent
int32_t  dionite_model_part_count(void) DI_NOEXCEPT;
int32_t  dionite_model_part_info(int32_t meshId, DIModelPartInfo* out) DI_NOEXCEPT;
int32_t  dionite_model_part_mesh(int32_t meshId, DIModelVertex* outVertices,
                                 int32_t maxVertices, uint32_t* outIndices,
                                 int32_t maxIndices) DI_NOEXCEPT;

// -- Procedural audio (WS9) ------------------------------------------------
int32_t  dionite_audio_recipe_count(void) DI_NOEXCEPT;
int32_t  dionite_audio_recipe(int32_t soundId, DIRecipe* out) DI_NOEXCEPT;

// -- Inventory ---------------------------------------------------------------

int32_t dionite_inventory_count(void) DI_NOEXCEPT;
int32_t dionite_inventory_item(int32_t index, DIItem* out) DI_NOEXCEPT;

// -- Sockets, gems, runes and enchanting -------------------------------------
// Every call returns 1 on success. The item index always refers to the
// inventory row reported by dionite_inventory_item.
int32_t dionite_socket_gem(int32_t itemIndex, int32_t socketIndex, int32_t gemIndex) DI_NOEXCEPT;
int32_t dionite_unsocket_gem(int32_t itemIndex, int32_t socketIndex) DI_NOEXCEPT;
int32_t dionite_enchant_item(int32_t itemIndex, int32_t enchantIndex) DI_NOEXCEPT;
int32_t dionite_fuse_gems(int32_t gemIndex) DI_NOEXCEPT;
int32_t dionite_enchant_count(void) DI_NOEXCEPT;
// Equipped gathering tool.
int32_t dionite_tool_socket_count(void) DI_NOEXCEPT;
int32_t dionite_tool_socket(int32_t socketIndex, int32_t gemIndex) DI_NOEXCEPT;
int32_t dionite_tool_unsocket(int32_t socketIndex) DI_NOEXCEPT;
int32_t dionite_tool_enchant(int32_t enchantIndex) DI_NOEXCEPT;
// Equipped fishing rod.
int32_t dionite_rod_socket_count(void) DI_NOEXCEPT;
int32_t dionite_rod_socket(int32_t socketIndex, int32_t gemIndex) DI_NOEXCEPT;
int32_t dionite_rod_unsocket(int32_t socketIndex) DI_NOEXCEPT;
int32_t dionite_rod_enchant(int32_t enchantIndex) DI_NOEXCEPT;

// -- Status ------------------------------------------------------------------

int32_t dionite_skill_points(void) DI_NOEXCEPT;
int32_t dionite_spire_best(void) DI_NOEXCEPT;
float   dionite_play_seconds(void) DI_NOEXCEPT;
int32_t dionite_campaign_complete(void) DI_NOEXCEPT;
int32_t dionite_resumed_save(void) DI_NOEXCEPT;
int32_t dionite_save_exists(const char* saveDir) DI_NOEXCEPT;

// Copies the live save JSON into `out`, always NUL-terminated. Returns the full
// byte length (so `dionite_save_json(NULL, 0)` reports the required capacity).
int32_t dionite_save_json(char* out, int32_t capacity) DI_NOEXCEPT;

// -- Audio -------------------------------------------------------------------

// Drains up to `maxEvents` queued cues into the four parallel arrays. Each array
// must hold `maxEvents` elements. Returns the number of cues written.
int32_t dionite_audio_drain(int32_t* outIds, float* outGains, float* outPitches,
                            float* outPans, int32_t maxEvents) DI_NOEXCEPT;
int32_t dionite_audio_pending(void) DI_NOEXCEPT;
int32_t dionite_audio_music(void) DI_NOEXCEPT;
int32_t dionite_audio_ambient(void) DI_NOEXCEPT;
int32_t dionite_audio_in_combat(void) DI_NOEXCEPT;
float   dionite_audio_sfx_gain(void) DI_NOEXCEPT;
float   dionite_audio_music_gain(void) DI_NOEXCEPT;
void    dionite_audio_set_master(float value) DI_NOEXCEPT;
void    dionite_audio_set_music_volume(float value) DI_NOEXCEPT;
void    dionite_audio_set_sfx_volume(float value) DI_NOEXCEPT;
void    dionite_audio_set_muted(int32_t muted) DI_NOEXCEPT;
float   dionite_audio_master(void) DI_NOEXCEPT;
float   dionite_audio_music_volume(void) DI_NOEXCEPT;
float   dionite_audio_sfx_volume(void) DI_NOEXCEPT;
int32_t dionite_audio_is_muted(void) DI_NOEXCEPT;

// -- Development seams -------------------------------------------------------
// Compiled in every build; used by the automated verification harness.
void dionite_dev_unlock_all(void) DI_NOEXCEPT;
void dionite_dev_set_boss_health(float fraction01) DI_NOEXCEPT;

#ifdef __cplusplus
} // extern "C"
#endif

#endif // DIONITE_API_H
