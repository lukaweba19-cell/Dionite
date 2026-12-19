// ============================================================================
// Dionite — GameRuntime: the actual game loop. Owns the campaign — regions,
// procedural levels, enemies, bosses, loot, quests, progression, spire
// endgame, world events, save/load — and produces per-frame snapshots
// (instances / camera / HUD / events) consumed by the platform renderer.
//
// Mesh conventions for DIInstance (renderer must match):
//   QUAD      horizontal, centered at origin, spans ±0.5 in x/z (y=0)
//   BOX       x,z in [-0.5,0.5], y in [0,1]  (sits on the ground at pos.y)
//   CAPSULE   y in [0,1], radius 0.35        (feet at pos.y)
//   SPHERE    centered at origin, radius 0.5 (pos = center)
//   CONE      base at y=0, radius 0.5, height 1
//   CYLINDER  base at y=0, radius 0.5, height 1
// ============================================================================
#pragma once
#include "Game/Snapshot.h"

#include "Audio/AudioManager.h"
#include "Core/Content/ContentDb.h"
#include "Core/Math/Random.h"
#include "Player/Controller/PlayerController.h"
#include "Player/Camera/GameCamera.h"
#include "Player/Abilities/Abilities.h"
#include "World/DungeonGenerator/DungeonGenerator.h"
#include "World/DungeonGenerator/DungeonMeshBuilder.h"
#include "World/DungeonGenerator/NavGrid.h"
#include "World/DungeonGenerator/CampaignLayouts.h"
#include "World/OpenWorld/OpenWorld.h"
#include "Combat/Weapons/WeaponBase.h"
#include "Combat/Projectiles/Projectile.h"
#include "Combat/AI/EnemyAI.h"
#include "Combat/AI/BossAI.h"
#include "Combat/AI/BossEncounter.h"
#include "Combat/Effects/StatusEffect.h"
#include "Combat/Feedback/FeedbackSystem.h"
#include "Loot/Items/ItemBase.h"
#include "Loot/Chests/Chest.h"
#include "GameSystems/QuestSystem.h"
#include "GameSystems/InfinitySpire.h"
#include "Lifestyle/Fishing/FishingSystem.h"
#include "Lifestyle/Pets/PetSystem.h"
#include "Lifestyle/Hunting/HuntingSystem.h"
#include "Lifestyle/Animals/AnimalDatabase.h"
#include "Lifestyle/Gathering/GatheringSystem.h"
#include "Lifestyle/Building/BuildingSystem.h"
#include "Lifestyle/Vehicles/TravelSystem.h"
#include "Space/ShipSystem.h"
#include "Space/PlanetGenerator.h"
#include "Lifestyle/Factions/FactionSystem.h"
#include "Lifestyle/Bazaar/BazaarSystem.h"
#include "Lifestyle/Economy/CurrencySystem.h"
#include "Lifestyle/Economy/FateCardSystem.h"
#include "Lifestyle/Economy/PantheonSystem.h"
#include "Lifestyle/Economy/CompendiumSystem.h"
#include "UI/ActionCatalog.h"
#include "Rendering/AssetFactory.h"
#include "Rendering/ModelLibrary.h"
#include "Progression/Levels/LevelSystem.h"
#include "Progression/Classes/ClassRegistry.h"
#include "Progression/Skills/LoadoutManager.h"
#include "Progression/Paragon/ParagonSystem.h"
#include "Progression/Perks/PerkLibrary.h"
#include <set>
#include <unordered_map>
#include <utility>

#include <memory>
#include <string>
#include <vector>
#include <deque>

namespace dionite::game {

class GameRuntime {
public:
    GameRuntime() = default;

    // -- Lifecycle ----------------------------------------------------------
    void boot(const std::string& saveDir, int classId, uint64_t seed, bool hasSave,
              const std::string& contentDir = "assets/data", int slot = 0);
    void shutdown();
    bool ready() const { return bootDone_; }
    const std::string& bootError() const { return bootError_; }
    void tick(float dt);
    /// Fraction (0..1) through the next fixed step, for render interpolation.
    float interpolationAlpha() const { return interpolationAlpha_; }
    void resize(int width, int height);
    void setPaused(bool p) {
        // A model preview holds its simulated frame: an app-lifecycle resume
        // must not restart the simulation under the captured pose.
        if (previewMode_ != 0 && !p) return;
        paused_ = p;
    }
    bool paused() const { return paused_; }
    static constexpr int kVersion = 6;
    static constexpr int kSaveSlots = 6;

    // -- Input (called from the platform bridge) ----------------------------
    void setMove(float x, float y);
    void setAim(float x, float y);
    void setFire(bool pressed);
    void setDash(bool pressed);
    void setAbility(int slot, bool pressed);
    void clickToMove(const math::Vec3& world);
    void cameraPan(float deltaDeg);
    /// Verification showcase: freeze the simulation and frame either the hero
    /// ("hero") or the opening boar ("boar") in a close-up 3D view. Used by
    /// the simulator evidence step; normal play never calls it.
    void startModelPreview(const std::string& which);
    int modelPreviewMode() const { return previewMode_; }
    // Summary of the simulated animation pose held by the last preview.
    std::string modelPreviewPose() const;

    /// 3D orbit look: rotate the third-person camera (or first-person view).
    void cameraLook(float deltaYawDeg, float deltaPitchDeg);
    /// Switch between the third-person orbit camera and first-person view.
    void toggleCameraView();
    bool firstPersonCamera() const;
    void interact();
    void usePotion();
    void respawn();
    void travel(int region);
    void startSpire();
    void exitSpire();
    void equipItem(int index);
    void saveNow();

    // -- Itemisation: armour, trinkets, sockets, runes, enchanting ----------
    enum GearSlot : int {
        SlotWeapon = 0, SlotHead, SlotChest, SlotLegs, SlotFeet,
        SlotRing1, SlotRing2, SlotAmulet, GearSlotCount
    };
    /// Inventory index equipped in `slot`, or -1.
    int  equippedGearIndex(int slot) const;
    int  itemSocketCount(int itemIndex) const;
    std::string itemSocketId(int itemIndex, int socketIndex) const;
    /// Socket the gem/rune at `gemIndex` into `itemIndex`'s socket.
    bool socketGem(int itemIndex, int socketIndex, int gemIndex);
    bool unsocketGem(int itemIndex, int socketIndex);
    /// Apply (or upgrade) the enchantment at `enchantIndex` on an item.
    bool enchantItem(int itemIndex, int enchantIndex);
    /// Fuse three identical loose gems into one of the next tier.
    bool fuseGems(int gemIndex);
    /// Socket/enchant the currently equipped gathering tool or fishing rod.
    bool socketTool(int gemIndex, int socketIndex);
    bool unsocketTool(int socketIndex);
    bool enchantTool(int enchantIndex);
    int  toolSocketCount() const;
    std::string toolSocketId(int socketIndex) const;
    /// The same operations for the equipped fishing rod.
    bool socketRod(int gemIndex, int socketIndex);
    bool unsocketRod(int socketIndex);
    bool enchantRod(int enchantIndex);
    int  rodSocketCount() const;
    std::string rodSocketId(int socketIndex) const;
    /// Aggregate defence from worn armour (flat, before level scaling).
    float gearDefense() const { return gearDefense_; }
    float gearStatValue(const std::string& stat) const;

    // -- Fishing ------------------------------------------------------------
    // Hold to charge a cast, release to cast; hook during the bite window;
    // hold to reel; then keep the catch or sell it. Fishing suspends combat
    // and movement until the line is back.
    void fishingCast(bool held);
    void fishingHook();
    void fishingReel(bool held);
    bool fishingResolve(bool keep);
    void fishingCycleRod(int delta);
    void fishingCycleBait(int delta);
    fishing::FishingSystem& fishing() { return fishing_; }
    const fishing::FishingSystem& fishing() const { return fishing_; }
    bool nearFishingWater() const;

    // -- Pets ---------------------------------------------------------------
    bool petAdopt(int speciesIndex);
    bool petToggle(int speciesIndex);
    bool petFeed(int speciesIndex);
    void petCycleSlot(int slot, int delta);
    pets::PetSystem& pets() { return pets_; }
    const pets::PetSystem& pets() const { return pets_; }

    // -- Hunting ------------------------------------------------------------
    bool huntingBegin(int quarryIndex, int approach);
    bool huntingStrike();
    bool animalTame(int speciesIndex);
    int  tamedAnimalCount() const { return (int)tamedAnimals_.size(); }
    int  huntingSellTrophies();
    int  huntingSellMaterials();
    bool nearHuntingTracks() const;
    hunting::HuntingSystem& hunting() { return hunting_; }
    const hunting::HuntingSystem& hunting() const { return hunting_; }

    // -- Gathering ----------------------------------------------------------
    bool gatherCan(int nodeIndex) const;
    bool gatherBegin(int nodeIndex);
    bool gatherBuyTool(int toolIndex);
    bool gatherEquipTool(int toolIndex);
    int  gatherRepairTool(int toolIndex);
    int  gatherSellResources();
    int  gatherSiteResource(int site) const;
    int  gatheringSiteCount() const { return (int)gatherSiteIndices_.size(); }
    bool nearGatherNode() const;
    gathering::GatheringSystem& gathering() { return gathering_; }
    const gathering::GatheringSystem& gathering() const { return gathering_; }

    // -- Building -----------------------------------------------------------
    int  buildLevelKey() const;
    bool buildCan(int defIndex) const;
    bool buildPlace(int defIndex);
    int  buildIncome();
    building::BuildingSystem& building() { return building_; }
    const building::BuildingSystem& building() const { return building_; }

    // -- Vehicles / travel --------------------------------------------------
    bool vehicleAcquire(int vehicleIndex);
    bool vehicleSelect(int vehicleIndex);
    bool vehicleTravel(int region);
    // -- Streamed open world (WS2) ------------------------------------------
    world::OpenWorld& world() { return world_; }
    const world::OpenWorld& world() const { return world_; }
    /// Leave the dungeon instance and walk the streamed surface. The campaign
    /// remains available through the normal boot/travel paths.
    void enterOpenWorld();
    void exitOpenWorld();
    bool openWorldMode() const { return openWorldMode_; }

    // -- Opening slice: starting zone, tutorial, Oakhaven town, dialogue ----
    /// New-game entry: stream the open world and start the opening slice.
    /// A fresh session spawns at the camp with tutorial step 0; a save that
    /// finished the tutorial re-enters the same town with the path open.
    void enterOpening();
    bool openingActive() const { return openingActive_; }
    bool openingComplete() const { return openingComplete_; }
    int  tutorialStep() const { return tutorialStep_; }
    int  tutorialStepCount() const { return (int)openingSteps_.size(); }
    int  openingNpcCount() const { return (int)openingNpcs_.size(); }
    int  openingBuildingCount() const { return (int)openingBuildings_.size(); }
    int  openingPropCount() const { return (int)openingProps_.size(); }
    int  openingDigSiteCount() const { return (int)openingDigSites_.size(); }
    int  openingMarkerCount() const { return (int)openingMarkers_.size(); }
    int  openingMobCount() const { return (int)openingSpawns_.size(); }
    std::string openingNpcId(int index) const;
    std::string openingNpcName(int index) const;
    std::string openingNpcRole(int index) const;
    bool openingNpcTalked(int index) const;
    math::Vec3 openingNpcPos(int index) const;
    bool openingNpcReacting(int index) const;
    math::Vec3 openingSpawnPos() const { return openingSpawn_; }
    math::Vec3 openingTownGatePos() const { return openingGate_; }
    math::Vec3 openingTownCentre() const { return openingTown_; }
    math::Vec3 openingDigPos(int index) const;
    bool openingDigSiteDug(int index) const;
    math::Vec3 openingMarkerPos(int index) const;
    std::string openingTownName() const { return townName_; }
    std::string openingZoneName() const { return zoneName_; }
    bool devTeleportToOpening(float lx, float lz);
    bool devTeleportToOpeningNpc(int index);
    bool devTeleportToOpeningNpcAt(int index, float distance);
    bool devTeleportToDigSite(int index);
    bool devTeleportToOpeningGather(int index);
    bool devTeleportNearOpeningMob(float distance);
    int  openingLiveMobCount() const;
    bool devTeleportToMarker(int index);
    /// Walks to an authored opening prop and interacts (verifier seam).
    bool devOpenOpeningProp(const std::string& propId);
    math::Vec3 openingLocalToWorld(float lx, float lz) const;
    int  dialogueOptionCount() const;
    std::string dialogueOption(int index) const;
    bool dialogueIsOpen() const { return dialogueNpc_ != -1; }
    bool dialogueUse(int option);
    bool dialogueNext();
    void dialogueClose();
    int  openingQuestState() const { return openingQuestState_; }
    int  openingQuestKills() const { return openingQuestKills_; }
    int  openingQuestKillTarget() const { return openingQuestKillTarget_; }
    int  openingQuestDigs() const { return openingQuestDigs_; }
    int  openingQuestDigTarget() const { return openingQuestDigTarget_; }
    bool digActive() const { return digging_; }
    float digProgress() const;
    int  shovelTier() const { return shovelTier_; }
    bool shovelReinforced() const { return shovelTier_ >= 2; }
    int  worldMeshCount() const { return (int)worldGeom_.size(); }
    int  worldWaterCount() const { return (int)worldWater_.size(); }
    /// Open-world content actually present in the running simulation.
    int  worldPoiCount() const { return (int)worldPois_.size(); }
    int  worldClaimCount() const { return (int)openWorldClaims_.size(); }
    int  worldNodeCount() const { return (int)gatherSpots_.size(); }
    int  activeEnemyCount() const;
    int  livePlayerProjectiles() const { return playerProj_.activeCount(); }
    bool nearWorldPoi() const;
    /// Places the player at a spawned open-world POI (verifier seam).
    bool devTeleportToWorldPoi(int index);
    bool devTeleportToWorldNode(int site);
    /// Spawns one ordinary enemy at a distance from the player (verifier seam).
    void devSpawnTrainingDummy(float distance);
    /// Verifier seams for exercising each authored skill verb in isolation.
    bool  devAssignSkill(int slot, const std::string& id);
    void  devClearEnemies();
    void  devSetPlayerHealth(float fraction01);
    float devPlayerHealthFraction() const;
    float devDamageMultiplier() const { return playerDamageMult(); }
    /// Current per-shot weapon damage after gear, sockets and affixes.
    float devWeaponDamage() const { return weapon_.damage; }
    /// Put gathered resources straight into the pack (verifier seam).
    void devGrantResource(const std::string& id, int count) { gathering_.grantResource(id, count); }
    float devNearestEnemyHealthFraction() const;
    bool  devSetNearestEnemyHealth(float fraction01);
    int  currentWeather() const { return currentWeather_; }
    const std::vector<DIInstance>& worldWaterInstances() const { return worldWater_; }
    const std::vector<DIInstance>& worldSurfaceInstances() const { return worldGeom_; }
    /// Feet height in open-world mode (otherwise the dungeon floor).
    float playerY() const { return player_.position().y; }

    /// Authored layout backing the current area (stable id, never an index).
    const std::string& currentLayoutId() const { return currentLayoutId_; }
    int  dungeonRoomCount() const { return (int)dungeon_.rooms.size(); }
    int  dungeonTileCount() const { return (int)dungeon_.tiles.size(); }

    int  regionCount() const { return 5; }
    std::string regionName(int index) const;
    int  unlockedRegionCount() const { return unlockedRegions_; }
    int  hudLevel() const { return level_; }
    int  hudGold() const { return gold_; }
    int  hudRegion() const { return region_; }
    vehicles::TravelSystem& travel() { return travel_; }
    const vehicles::TravelSystem& travel() const { return travel_; }

    // -- Spaceship / planets ------------------------------------------------
    bool shipBuildNext();
    bool shipCanBuild() const;

    // -- Bazaar / factions ---------------------------------------------------
    bool bazaarBuy(int index);
    bool factionDonate(int factionIndex, int resourceIndex);
    factions::FactionSystem& factions() { return factions_; }
    const factions::FactionSystem& factions() const { return factions_; }
    bazaar::BazaarSystem& bazaar() { return bazaar_; }
    const bazaar::BazaarSystem& bazaar() const { return bazaar_; }
    int  bazaarHealthBonus() const { return bazaarHealthBonus_; }
    int  bazaarResourceBonus() const { return bazaarResourceBonus_; }

    // -- Parametric assets (WS9) ---------------------------------------------
    struct PropInstance {
        assets::PropKind kind = assets::PropKind::Boulder;
        uint32_t seed = 0;
        float x = 0.f, z = 0.f;
        float rotY = 0.f;
        float scale = 1.f;
        uint32_t rgba = 0xffffffffu;
        float emissive = 0.f;
    };
    uint32_t assetSeed() const { return assetSeed_; }
    void setAssetSeed(uint32_t seed);
    int propCount() const { return (int)props_.size(); }
    const std::vector<PropInstance>& propInstances() const { return props_; }

    // -- 3D model assets (assets/models) -------------------------------------
    const models::Registry* models() const { return models_.get(); }

    // -- Opening crafting recipes --------------------------------------------
    struct OpeningRecipe {
        std::string id, itemName, itemBase, kind, slot;
        std::vector<std::pair<std::string, int>> cost;
        int gold = 0;
        int rarity = 2;
        int sockets = 0;
        float damage = 0.f, defense = 0.f;
        std::vector<loot::Affix> affixes;
    };

    // -- Action catalogue (WS8 UI contract) ----------------------------------
    struct ActionState {
        bool enabled = false;
        std::string reason;
    };
    int  actionCount() const;
    void actionState(int index, int target, ActionState& out) const;
    bool invokeAction(int index, int target);

    // -- Currencies / fate cards / pantheon / compendium ---------------------
    bool fateDraw();
    bool pantheonOffer(int godIndex);
    int  compendiumSync();
    economy::CurrencySystem& currencies() { return currency_; }
    const economy::CurrencySystem& currencies() const { return currency_; }
    economy::FateCardSystem& fate() { return fate_; }
    const economy::FateCardSystem& fate() const { return fate_; }
    economy::PantheonSystem& pantheon() { return pantheon_; }
    const economy::PantheonSystem& pantheon() const { return pantheon_; }
    economy::CompendiumSystem& compendium() { return compendium_; }
    const economy::CompendiumSystem& compendium() const { return compendium_; }
    float fatePowerBonus() const;
    float fateFortuneBonus() const;
    float fateHealthBonus() const;
    float fateResourceBonus() const;
    float economyFortune() const;
    bool spaceTravel(int planetIndex);
    void enterPlanet(uint64_t seed);
    space::Planet planetAt(int index) const;
    int  planetCount() const;
    int  currentPlanetIndex() const;
    bool planetActive() const { return planetActive_; }
    const space::Planet& currentPlanet() const { return planet_; }
    space::ShipSystem& ship() { return ship_; }
    const space::ShipSystem& ship() const { return ship_; }

    // -- Audio (drained by the platform synthesizer each frame) ------------
    audio::AudioManager& audio() { return audio_; }
    const audio::AudioManager& audio() const { return audio_; }

    /// Live save state as compact JSON — the iOS host uploads this to the
    /// Dionite server so progress follows the player's account between
    /// devices. Empty when no session has booted.
    std::string saveJson() const;

    // -- Presence (player hubs) --------------------------------------------
    /// Feed a remote player snapshot received from the platform's presence
    /// channel (WebSocket). Presentation-only: remotes never affect combat,
    /// loot or quests. Positions glide toward the latest authoritative one
    /// and players expire a few seconds after their updates stop.
    void upsertRemotePlayer(uint64_t id, const char* name, int classId, int level,
                            const math::Vec3& pos);
    void removeRemotePlayer(uint64_t id);
    void clearRemotePlayers();
    int  fillRemotePlayers(DIRemotePlayer* out, int maxCount) const;

    // -- Read-only status (exposed through the platform bridge) ------------
    int   skillPoints() const { return skillPoints_; }
    int   spireFloorBest() const { return spireFloorBest_; }
    float playSeconds() const { return playSeconds_; }
    bool  campaignComplete() const { return campaignComplete_; }
    bool  loadedFromSave() const { return loadedSave_; }

    // -- Development seams --------------------------------------------------
    // Used by the headless CI verifier (and available to an in-game developer
    // console). They only *set a condition*: every reward, quest, loot roll,
    // portal and region transition still runs through the normal code path.
    void devUnlockAllRegions();
    void devGrantXp(int amount);
    void devAddGold(int amount);
    void devSetBossHealth(float fraction01);
    void devSetDuelOpponentHealth(float fraction01);
    void devDamageDuelPlayer(float amount);
    /// Put rolled gear (kind 0), gems (1) or runes (2) straight into the
    /// inventory through the live loot roller. Returns how many were granted.
    int  devGrantLoot(int kind, int count);
    /// Put `count` copies of an authored gem/rune id into the inventory.
    int  devGrantSocketable(const std::string& id, int count);
    math::Vec3 devPortalPosition() const { return portal_.pos; }

    // -- Duels --------------------------------------------------------------
    bool startDuel(int opponentIndex);
    void leaveDuel();
    bool duelActive() const { return duelMode_; }
    int  duelPlayerWins() const { return duelPlayerWins_; }
    int  duelOpponentWins() const { return duelOpponentWins_; }
    int  duelRound() const { return duelRound_; }
    int  duelOpponentCount() const;

    // -- Snapshots ----------------------------------------------------------
    bool fillCamera(DICamera& out) const;
    /// Projects an NDC point (-1..1, y up) onto the y=0 ground plane.
    bool screenToWorld(float ndcX, float ndcY, math::Vec3& out) const;
    bool fillHud(DIHud& out) const;
    const DIInstance* instanceData(int32_t& opaque, int32_t& translucent, int32_t& additive);
    int fillDamageNumbers(DIDamageNumber* out, int maxCount) const;
    bool popEvent(DIEvent& out);
    int inventoryCount() const;
    bool inventoryItem(int index, DIItem& out) const;

private:
    // -- Content ------------------------------------------------------------
    struct Enemy {
        combat::EnemyInstance e;
        int   arch = 0;             // 0 grunt, 1 brute, 2 ranged, 3 stalker
        float xp = 10.f;
        float goldMin = 2.f, goldMax = 8.f;
        bool elite = false;
        bool boss = false;
        float corpseTimer = 0.f;   // >0 while fading out after death
        float hitFlash = 0.f;
        float resist[7] = {};
        // Visual-only 3D animation state (never saved, never read by combat).
        float animPhase = 0.f;
        float walkBlend = 0.f;
        float attackAnim = 0.f;
        float animLastX = 0.f, animLastZ = 0.f;
        bool  animInit = false;
        // Opening tutorial mob: dedicated model id ("mob:<id>") and flag.
        std::string modelId;
        bool openingMob = false;
        int   openingSpawn = -1;   // index into openingSpawns_, -1 for previews
        float modelScale = 1.f;    // authored opening mob size multiplier
    };
    struct OpeningStep {
        std::string id, title, objective, hint;
    };
    struct OpeningNpc {
        std::string id, name, title, role, model;
        std::vector<std::string> lines;
        float lx = 0.f, lz = 0.f;
        math::Vec3 pos;
        float rotY = 0.f;
        bool talked = false;
        bool read = false;
        float react = 0.f;         // 3D reaction pulse after an interaction
        int page = 0;
        float potionPrice = 15.f;
        std::string woodId, clayId, itemName, itemBase;
        int woodCount = 2, clayCount = 1;
        float reinforceGold = 20.f, repairGold = 5.f;
        int reinforceTier = 2;
        std::vector<OpeningRecipe> recipes;
    };
    struct OpeningBuilding {
        std::string id, name;
        float lx = 0.f, lz = 0.f;
        math::Vec3 pos;
        float rotY = 0.f, scale = 1.f;
    };
    struct OpeningProp {
        std::string id, model, label;
        float lx = 0.f, lz = 0.f;
        math::Vec3 pos;
        float rotY = 0.f, scale = 1.f;
        bool chest = false;   // lootable supply chest
        bool stash = false;   // Oakhaven town stash
        bool opened = false;
        int  gold = 0;
        std::string resourceId;
        int  resourceCount = 0;
        std::string socketableId;  // gem/rune id granted once on open
    };
    struct OpeningDigSite {
        std::string id, yieldId;
        int amount = 1;
        float lx = 0.f, lz = 0.f;
        math::Vec3 pos;
        bool dug = false;
    };
    struct OpeningMarker {
        std::string id;
        float lx = 0.f, lz = 0.f;
        math::Vec3 pos;
    };
    struct OpeningMobDef {
        std::string id, name, model, family, color;
        float hp = 26.f, dmg = 4.f, speed = 3.4f, xp = 12.f;
        float goldMin = 1.f, goldMax = 4.f, size = 1.f;
    };
    struct OpeningSpawn {
        std::string spawnId, mobId;
        float lx = 0.f, lz = 0.f;
        math::Vec3 pos;
        bool spawned = false;
        bool wild = false;      // streamed-chunk mob, not authored in opening.json
        int mobDef = -1;        // resolved index into openingMobDefs_
        float respawn = 0.f;    // >0 while waiting to respawn after a kill
    };
    struct OpeningGatherSite {
        std::string id, nodeId;
        float lx = 0.f, lz = 0.f;
    };
    struct Pickup {
        math::Vec3 pos;
        int kind = 0;              // 0 = gold, 1 = item
        int gold = 0;
        loot::Item item;
        float age = 0.f;
        bool alive = true;
    };
    struct ChestProp {
        math::Vec3 pos;
        loot::Chest chest;
        bool alive = true;
    };
    struct Effect {
        math::Vec3 pos;
        float age = 0.f, dur = 0.6f;
        float size0 = 1.f, size1 = 3.f;
        uint32_t rgba = 0xffffffffu;
        uint32_t mesh = DI_MESH_SPHERE;
        uint32_t flags = DI_FLAG_UNLIT;
        bool additive = true;
        // Scheduled ground hazard (telegraphed boss mechanics):
        float triggerAt = -1.f;   // fire when age >= triggerAt
        float radius = 0.f;
        float damage = 0.f;
        bool  hitsPlayer = false;
        bool  hitsEnemies = false;
        combat::DamageType damageType = combat::DamageType::Physical;
        bool  fired = false;
    };
    struct Portal {
        math::Vec3 pos;
        int kind = 0;              // 0 = exit/next stage, 1 = spire exit
        bool alive = false;
    };
    struct WorldPoiState {
        math::Vec3 pos;
        std::string name;
        std::string key;
        int cx = 0, cy = 0, index = 0;
        bool claimed = false;
    };
    std::vector<WorldPoiState> worldPois_;
    std::set<std::string> openWorldClaims_;
    std::set<std::pair<int, int>> worldSpawnedChunks_;
    std::string currentLayoutId_;
    float skillBuffTimer_ = 0.f;
    float skillBuffPct_ = 0.f;

    void stepFixed(float dt);
    void generateLevel(int region, int stage, bool spire);
    void spawnEnemies(const world::Dungeon& d, int region, int floorNo);
    void buildLevelGeometry(const world::Dungeon& d, const std::string& biomeMat);
    void setupBoss(const world::Dungeon& d, int region, int floorNo);
    void setupQuests(int region);
    void buildLoadout();
    void applySavedLoadout();
    bool rankSkill(int slot);
    void respecSkills();
    bool paragonSpend(int nodeIndex);
    void paragonRespec();
    bool paragonSocket(int nodeIndex);
    void refreshParagonStats();
    int perkSlots() const;
    bool choosePerk(int index);
    void rebuildInstances();
    void followCamera(float dt, bool snap = false);
    void rebuildWorldGeometry();

    // -- Gameplay helpers ---------------------------------------------------
    void updateMovement(float dt);
    void updateCombat(float dt);
    void updateEnemies(float dtGame);
    void updateBoss(float dtGame);
    void beginDuel(int opponentIndex, bool resumed);
    void spawnDuelOpponent();
    void resetDuelRound();
    void resolveDuelRound(bool playerWon);
    void endDuel(bool won);
    bool restoreDuelFromSave();
    void updateProjectiles(float dtGame);
    void updatePickups(float dt);
    void updateEffects(float dt);
    void updateInteraction();
    void updateWorldEvents(float dt);
    void updateAudioState(float dt);
    void updateQuests(const std::string& what, int delta = 1);
    void updateFishing(float dt);
    void rebuildFishingSpots();
    void rebuildHuntingTracks();
    void rebuildGatherSites();
    void applyPermanentBonuses();
    void refreshGearBonuses();
    void applyGearStatsToWeapon();
    void populateOpenWorld();
    void populateOpeningWilds();
    void spawnWorldEnemy(const math::Vec3& pos, int arch, bool elite);

    // -- Opening slice internals ---------------------------------------------
    bool loadOpeningContent(std::string& error);
    void resetOpeningState();
    void placeOpeningZone();
    bool openingCanPlace(float ox, float oz, float yaw) const;
    math::Vec3 localToWorld(float lx, float lz, float ox, float oz, float yaw) const;
    math::Vec3 snapStandable(float x, float z) const;
    void populateOpeningEntities();
    void spawnOpeningMob(const OpeningMobDef& def, const math::Vec3& pos, const std::string& spawnId);
    void updateOpening(float dt);
    void beginTutorialStep();
    void advanceTutorialStep();
    void onOpeningMobKilled(const Enemy& en);
    void startDig(int siteIndex);
    void finishDig();
    void openDialogue(int npcIndex);
    std::string dialogueTextLine() const;
    std::vector<std::string> dialogueOptionsFor(int npcIndex) const;
    int  openingQuestStateForSave() const { return openingQuestState_; }
    int  resourceCount(const std::string& id) const;
    bool consumeResource(const std::string& id, int count);
    float digDuration() const;
    std::string openingObjectiveText() const;
    void removeInventoryItem(int index);
    bool socketLifestyle(const std::string& key, const char* kind, int gemIndex,
                         int socketIndex, const char* label);
    bool unsocketLifestyle(const std::string& key, const char* label, int socketIndex);
    bool enchantLifestyle(const std::string& key, int enchantIndex, const char* label);
    std::string equippedToolKey() const;
    struct ToolMod {
        std::vector<std::string> sockets;
        std::string enchantId;
        int enchantTier = 0;
    };
    ToolMod& toolModFor(const std::string& key);
    int  regionFaction() const;
    gathering::Context gatheringContext() const;
    hunting::Context huntingContext() const;
    fishing::Context fishingContext() const;
    /// Posts a sound at a world position: distance fades it, camera yaw pans it.
    void postSound(audio::Sound id, const math::Vec3& at,
                   float gain = 1.f, float pitch = 1.f);
    void damagePlayer(float amount, const math::Vec3& from);
    float damageEnemy(Enemy& en, float amount, bool crit,
                      combat::DamageType type = combat::DamageType::Physical,
                      const std::string& charmId = std::string());
    void killEnemy(size_t idx);
    void killBoss();
    void dropLoot(const math::Vec3& pos, int count, float luck, float goldMult);
    void awardXp(int amount);
    void toast(int type, const char* fmt, ...);
    bool tryAbility(int slot);
    float playerDamageMult() const;
    math::Vec3 aimOrigin() const;

    bool walkableWorld(const math::Vec3& p) const;
    math::Vec3 snapWalkable(const math::Vec3& p) const;
    void queuePath(const math::Vec3& goal);

    // -- Persistence --------------------------------------------------------
    std::string savePath() const;
    bool loadSave();
    void writeSave();
    std::string buildSaveJson(bool pretty) const;

    // -- Presence -----------------------------------------------------------
    struct RemotePlayer {
        uint64_t id = 0;
        std::string name;
        int classId = 0;
        int level = 1;
        math::Vec3 pos;        // latest authoritative position
        math::Vec3 renderPos;  // smoothed position used for drawing
        float yaw = 0.f;
        float stale = 0.f;     // seconds since the last update
    };
    std::vector<RemotePlayer> remotes_;
    void updateRemotes(float dt);

    // -- Campaign / meta state ---------------------------------------------
    std::string saveDir_;
    int   saveSlot_ = 0;
    std::string bootError_;
    core::ContentDb content_;
    world::OpenWorld world_;
    bool openWorldMode_ = false;
    int worldRevision_ = -1;
    int currentWeather_ = 0;
    int   classId_ = 0;
    uint64_t campaignSeed_ = 1;
    int   region_ = 0;             // current biome 0..4
    int   stage_ = 0;              // current dungeon within biome 0..3
    int   unlockedRegions_ = 1;    // biomes available for fast travel
    int   level_ = 1;
    int   xp_ = 0;
    int   gold_ = 0;
    int   skillPoints_ = 0;
    int   kills_ = 0;
    int   potions_ = 3;
    int   spireFloorBest_ = 0;
    float playSeconds_ = 0.f;
    float autosaveTimer_ = 0.f;
    bool  paused_ = false;
    bool  dead_ = false;
    bool  bootDone_ = false;
    bool  loadedSave_ = false;
    float saveDirtyTimer_ = 0.f;

    // spire / endgame
    bool spireMode_ = false;
    int  spireFloor_ = 0;
    int  prevRegion_ = 0, prevStage_ = 0;
    SpireRun spireRun_;
    InfinitySpire spire_{0x591E2EULL};

    // world events
    float eventTimer_ = 120.f;
    float bloodMoonTimer_ = 0.f;

    // -- Runtime objects ----------------------------------------------------
    player::PlayerController player_;
    player::GameCamera camera_;
    int previewMode_ = 0;          // 0 off, 1 hero, 2 boar, 3 hero_walk, 4 hero_attack,
                                   // 5 hero_cast, 6 boar_walk, 7 boar_bite
    math::Vec3 previewFocus_{};    // boar / combat focus point for preview modes 2, 6, 7
    std::string previewPose_;      // simulated pose summary logged by the evidence step
    player::AbilityRegistry soulAbilities_;
    progression::PlayerLoadout loadout_{progression::ClassId::Crusader};
    progression::LoadoutManager loadoutMgr_;
    std::array<std::string, 6> savedSkillIds_{};
    std::array<int, 6> savedSkillRanks_ = {-1, -1, -1, -1, -1, -1};
    bool hasSavedLoadout_ = false;
    int paragonLevel_ = 0;
    int paragonPoints_ = 0;
    std::unordered_map<std::string, int> paragonSpent_;
    std::unordered_map<std::string, std::string> paragonSockets_;
    std::unordered_map<std::string, float> paragonStats_;
    std::vector<std::string> tamedAnimals_;
    std::vector<std::string> chosenPerks_;
    progression::ResourceState resource_;
    progression::LevelSystem levelSys_;
    const progression::ClassDefinition* classDef_ = nullptr;

    std::shared_ptr<const models::Registry> models_;

    combat::WeaponBase weapon_;
    combat::WeaponSystem weaponSys_;
    combat::ProjectilePool playerProj_;
    combat::ProjectilePool enemyProj_;
    combat::EnemyAI enemyAI_;
    combat::BossAI bossAI_;
    combat::FeedbackSystem feedback_;
    combat::StatusManager playerStatus_;

    loot::LootRoller roller_{0x1234};
    loot::ChestSystem chestSys_{0xABCDEF};
    audio::AudioManager audio_;

    std::unique_ptr<world::DungeonGenerator> dgen_;
    world::Dungeon dungeon_;
    world::DungeonMesh mesh_;
    std::unique_ptr<world::NavGrid> nav_;

    std::vector<Enemy> enemies_;
    int bossIndex_ = -1;           // index into enemies_
    std::vector<Pickup> pickups_;
    std::vector<ChestProp> chestProps_;
    std::vector<Effect> effects_;
    Portal portal_;               // main exit/advance portal (boss pad)
    Portal spireExit_;            // spire return portal (spawn room)
    std::unique_ptr<combat::BossInstance> boss_;
    const combat::BossEncounter* bossEncounter_ = nullptr;
    combat::BossEncounterDriver bossEncounterDriver_;
    math::Random rng_{0xBEEF};

    // Duel to the death: a best-of-three against an authored duelist. The
    // normal level is snapshotted and restored afterwards, so a duel never
    // consumes campaign enemies, boss state or rewards.
    bool  duelMode_ = false;
    int   duelOpponentIndex_ = -1;
    int   duelEnemyIndex_ = -1;
    int   duelPlayerWins_ = 0;
    int   duelOpponentWins_ = 0;
    int   duelRound_ = 1;
    std::string duelOpponentId_;
    std::vector<Enemy> duelSavedEnemies_;
    std::unique_ptr<combat::BossInstance> duelSavedBoss_;
    int   duelSavedBossIndex_ = -1;
    math::Vec3 duelStartPos_;
    math::Vec3 duelOpponentStartPos_;
    float duelSavedHealth_ = 0.f;
    bool  duelResumePending_ = false;
    std::string duelResumeOpponent_;
    int   duelResumePlayerWins_ = 0;
    int   duelResumeOpponentWins_ = 0;
    int   duelResumeRound_ = 1;
    float duelResumePlayerHealth_ = 0.f;
    float duelResumeOpponentHealth_ = 0.f;

    // inventory / equipment
    std::vector<loot::Item> inventory_;
    int equippedIdx_ = -1;                 // weapon slot (legacy save key)
    std::array<int, GearSlotCount> gearEquipped_ = {
        -1, -1, -1, -1, -1, -1, -1, -1
    };
    std::unordered_map<std::string, ToolMod> toolMods_;
    loot::StatMap gearStats_;
    float gearDefense_ = 0.f;
    std::string gearRuneword_;

    // timers / transient state
    float potionCd_ = 0.f;
    float ultBuffTimer_ = 0.f;
    float shakeAmount_ = 0.f;
    float bossContactCd_ = 0.f;
    float abilityCd_[DI_MAX_ABILITIES] = {0, 0, 0, 0, 0, 0};
    float abilityCdMax_[DI_MAX_ABILITIES] = {0.f, 1.f, 18.f, 6.f, 14.f, 90.f};
    bool  prevAbility_[DI_MAX_ABILITIES] = {false, false, false, false, false, false};
    // Latched edge presses. A tap can arrive and release between two fixed
    // steps (the platform bridge holds a button for one tick), so each press
    // waits here until the next fixed step actually casts / dashes.
    bool  abilityQueued_[DI_MAX_ABILITIES] = {false, false, false, false, false, false};
    bool  dashQueued_ = false;
    bool  prevFire_ = false;
    bool  prevDash_ = false;
    bool  prevReloading_ = false;
    float combatTimer_ = 0.f;      // hysteresis for music transitions
    bool  pendingClick_ = false;
    math::Vec3 pendingClickPos_;
    int   questRegion_ = -1;
    bool  bossIntroShown_ = false;
    bool  campaignComplete_ = false;
    math::Vec3 spawnWorld_;
    std::string prompt_;

    // held / edge-detected input latched by the platform bridge
    math::Vec2 inputMove_{0.f, 0.f};
    math::Vec2 inputAim_{0.f, 0.f};
    bool  inputFire_ = false;
    bool  inputDash_ = false;
    bool  inputAbility_[DI_MAX_ABILITIES] = {false, false, false, false, false, false};

    // camera pan + click-to-move navigation
    // 3D presentation animation state (visual only, never saved).
    bool  heroAnimInit_ = false;
    math::Vec3 heroAnimLast_{};
    float heroWalkPhase_ = 0.f;
    float heroWalkBlend_ = 0.f;
    float attackAnim_ = 0.f;
    float castAnim_ = 0.f;
    float lastAnimTime_ = 0.f;
    bool  hasNavGoal_ = false;

    // boss presentation / cadence
    int   bossPhaseShown_ = -1;
    float bossAtkTimer_ = 3.f;

    // feedback timers
    float playerHurtFlash_ = 0.f;
    float noHitTimer_ = 0.f;

    // dungeon sigil affix multipliers for the current level
    float affixDmg_ = 1.f, affixHp_ = 1.f, affixLoot_ = 1.f, affixSpeed_ = 1.f;

    std::vector<math::Vec3> navPath_;
    float pathRepathTimer_ = 0.f;

    // fishing: water spots for the current level + the active session
    fishing::FishingSystem fishing_;

    // companions: owned pets, bond and the three summon slots
    pets::PetSystem pets_;

    // hunting: track markers for the level + the active stalk
    hunting::HuntingSystem hunting_;
    std::vector<math::Vec3> huntingSpots_;
    int   huntingSpotKey_ = -1;

    // gathering: three resource sites per level + the active harvest
    gathering::GatheringSystem gathering_;
    std::vector<math::Vec3> gatherSpots_;
    std::vector<int> gatherSiteIndices_;
    int   gatherSiteKey_ = -1;

    // building: placed structures + construction progress for this save
    building::BuildingSystem building_;

    // vehicles: owned rides, travel stamina and any trip in progress
    vehicles::TravelSystem travel_;

    // bazaar stock, soft reputation and permanent purchases
    economy::CurrencySystem currency_;
    economy::FateCardSystem fate_;
    economy::PantheonSystem pantheon_;
    economy::CompendiumSystem compendium_;
    float compendiumTimer_ = 0.f;

    factions::FactionSystem factions_;
    bazaar::BazaarSystem bazaar_;
    int bazaarHealthBonus_ = 0;
    int bazaarResourceBonus_ = 0;

    // spaceship construction + the planet currently underfoot
    space::ShipSystem ship_;
    bool planetActive_ = false;
    uint64_t planetSeed_ = 0;
    space::Planet planet_;
    float hazardTimer_ = 0.f;
    std::vector<math::Vec3> fishingSpots_;
    int   fishingSpotKey_ = -1;
    int   fishingLastPhase_ = 0;

    // -- Opening slice: camp, path, Oakhaven town, tutorial and dialogue -----
    bool openingLoaded_ = false;
    bool openingActive_ = false;
    bool openingComplete_ = false;
    bool openingStateInit_ = false;
    bool openingRestored_ = false;
    int  tutorialStep_ = 0;
    int  tutorialKills_ = 0;
    int  tutorialMarkers_ = 0;
    int  tutorialGatherBase_ = 0;
    int  tutorialDugBase_ = 0;
    float tutorialMoveStartX_ = 0.f, tutorialMoveStartZ_ = 0.f;
    float openingMoveDistance_ = 5.f;
    float openingYaw_ = 0.f;
    float openingOriginX_ = 0.f, openingOriginZ_ = 0.f;
    math::Vec3 openingSpawn_;
    math::Vec3 openingGate_;
    math::Vec3 openingTown_;
    float openingGateRadius_ = 5.5f;
    float openingGateLx_ = 0.f, openingGateLz_ = 46.f;
    float openingTownLx_ = 0.f, openingTownLz_ = 64.f;
    float openingPathRadius_ = 3.2f;
    float openingTownRadius_ = 34.f;
    float openingNpcRadius_ = 34.f;
    std::string zoneName_ = "Emberwatch Camp";
    std::string townName_ = "Oakhaven";
    std::string tutorialGatherId_ = "res_0_0";
    std::vector<OpeningStep> openingSteps_;
    std::vector<OpeningNpc> openingNpcs_;
    std::vector<OpeningBuilding> openingBuildings_;
    std::vector<OpeningProp> openingProps_;
    std::vector<OpeningDigSite> openingDigSites_;
    std::vector<OpeningMarker> openingMarkers_;
    std::vector<OpeningMobDef> openingMobDefs_;
    std::vector<OpeningSpawn> openingSpawns_;
    size_t openingAuthoredSpawns_ = 0;
    std::set<std::pair<int, int>> openingWildChunks_;
    std::vector<OpeningGatherSite> openingGatherSites_;
    // Materials parked in the Oakhaven stash (id -> count).
    std::vector<std::pair<std::string, int>> stashResources_;
    // dialogue
    int  dialogueNpc_ = -1;
    std::string dialogueFeedback_;
    // opening quest "Trouble on the Strand"
    std::string openingQuestTitle_ = "Trouble on the Strand";
    std::string openingQuestAccept_;
    std::string openingQuestDone_;
    int  openingQuestState_ = 0;
    int  openingQuestKills_ = 0;
    int  openingQuestKillTarget_ = 2;
    int  openingQuestDigs_ = 0;
    int  openingQuestDigTarget_ = 2;
    float openingQuestRewardGold_ = 40.f;
    int  openingQuestRewardXp_ = 60;
    // shovel digging
    int  shovelTier_ = 1;
    float shovelDurability_ = 100.f;
    float shovelMaxDurability_ = 100.f;
    bool digging_ = false;
    float digTimer_ = 0.f;
    float digDurationBase_ = 1.5f;
    int  digSite_ = -1;
    int  openingMobsKilled_ = 0;
    float openingMarkerPhase_ = 0.f;

    // quest state (kept simple + serializable)
    struct QuestTrack {
        std::string id, title, objective;
        int progress = 0, target = 1;
        int rewardGold = 0, rewardXp = 0;
        bool done = false;
        bool bossQuest = false;
    };
    std::vector<QuestTrack> quests_;

    // -- Snapshots ----------------------------------------------------------
    std::vector<DIInstance> instOpaque_, instTrans_, instAdd_, instAll_;
    std::deque<DIEvent> events_;
    float time_ = 0.f;
    float levelAspect_ = 16.f / 9.f;
    static constexpr float kFixedDt = 1.f / 60.f;
    static constexpr int   kMaxFixedSteps = 8;
    float accumulator_ = 0.f;
    float interpolationAlpha_ = 0.f;

    // level static geometry cache (split by blend pass)
    uint32_t assetSeed_ = 0;             // per-save prop variation seed
    std::vector<PropInstance> props_;    // scattered props for the current level
    std::vector<DIInstance> levelGeom_;
    std::vector<DIInstance> levelGeomTrans_;
    std::vector<DIInstance> levelGeomAdd_;
    std::vector<DIInstance> worldGeom_;
    std::vector<DIInstance> worldSoil_;   // solid soil columns under ground cells
    std::vector<DIInstance> worldDressing_; // scattered foliage, trees, rocks, fences
    std::vector<DIInstance> worldWater_;
};

} // namespace dionite::game
