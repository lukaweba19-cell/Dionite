// ============================================================================
// Dionite — Snapshot: pure-C data contract between the C++ game runtime and
// the platform renderer / HUD (Swift on iOS, anything else elsewhere).
//
// This header MUST remain valid C99 and valid C++ — it is included from
// Swift through the Objective-C bridging header, from the C++ runtime, and
// from the extern "C" bridge implementation. Keep it POD-only.
// ============================================================================
#ifndef DIONITE_SNAPSHOT_H
#define DIONITE_SNAPSHOT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DI_MAX_ABILITIES 6
#define DI_MAX_INVENTORY 60
#define DI_MAX_DAMAGE_NUMBERS 64

// -- Mesh ids the platform renderer must provide ----------------------------
// Local-space conventions (the runtime and the renderer must agree):
//   QUAD      y = 0 plane, x/z in [-0.5, 0.5]      scale = (w, 1, h)
//   BOX       x/z in [-0.5, 0.5], y in [0, 1]      scale = (w, h, d), sits on pos.y
//   CAPSULE   y in [0, 1], radius 0.35 * sx         scale = (w, h, d), feet at pos.y
//   SPHERE    centered at origin, radius 0.5        pos = center
//   CONE      y in [0, 1], base radius 0.5          scale = (w, h, d), base at pos.y
//   CYLINDER  y in [0, 1], radius 0.5               scale = (w, h, d), base at pos.y
//   SPRITE    legacy billboard id kept so the enum stays ABI-stable; the 3D
//             runtime never emits it (no billboard/sprite world instances).
typedef enum DIMesh {
    DI_MESH_QUAD = 0,
    DI_MESH_BOX = 1,
    DI_MESH_CAPSULE = 2,
    DI_MESH_SPHERE = 3,
    DI_MESH_CONE = 4,
    DI_MESH_CYLINDER = 5,
    DI_MESH_SPRITE = 6,
    DI_MESH_COUNT = 7
} DIMesh;

// Model part meshes use ids from DI_MODEL_MESH_BASE upward: meshId = base +
// global part index over assets/models in manifest order (see
// docs/MODEL-PIPELINE.md). Ids 6..63 are reserved and not drawable.

// -- Instance flags ---------------------------------------------------------
// BILLBOARD and SPRITE are legacy ids kept ABI-stable; the 3D world path never
// emits them. Every visible object is a 3D mesh (box/capsule/sphere/cone/
// cylinder) placed and lit in world space.
#define DI_FLAG_BILLBOARD 0x1u // legacy, never emitted by the 3D runtime
#define DI_FLAG_UNLIT     0x2u // skip lighting, output color * emissive boost
#define DI_FLAG_TEXTURED  0x4u // sample pad0's texture index from assets/art (surfaces)
#define DI_FLAG_GROUND_UV 0x8u // textured quad uses mirrored world-space XZ UVs
#define DI_FLAG_SOFT_DISC 0x10u // radial alpha falloff (ground shadows / rings)
#define DI_FLAG_SPRITE    0x20u // legacy, never emitted by the 3D runtime
#define DI_FLAG_GROUND_SLOPE 0x40u // quad corners follow pad1..pad3 bilinear slope terms

// -- One drawable instance --------------------------------------------------
typedef struct DIInstance {
    float    x, y, z;    // world position
    float    rotY;       // yaw rotation (radians)
    float    sx, sy, sz; // scale
    float    emissive;   // 0 = matte, >0 self-illumination strength
    uint32_t rgba;       // color, byte order R,G,B,A in memory (little-endian 0xAABBGGRR)
    uint32_t mesh;       // DIMesh
    uint32_t flags;      // DI_FLAG_*
    float    phase;      // animation phase (seconds), shader/UI may use
    uint32_t pad0;       // texture index into the renderer's art atlas when TEXTURED
    float    pad1, pad2, pad3;
} DIInstance; // exactly 64 bytes

// -- Camera + lighting ------------------------------------------------------
typedef struct DICamera {
    float view[16];        // column-major (matches Metal float4x4)
    float proj[16];        // column-major
    float pos[3];
    float time;            // seconds since boot
    float sunDir[3];       // points TOWARD the sun
    float sunIntensity;
    float sunColor[3];
    float ambient;         // hemisphere ambient strength
    float fogColor[3];
    float fogDensity;
    float exposure;
    float shake;           // current screen-shake amount (0..1)
    float pad0, pad1;
} DICamera;

// -- HUD --------------------------------------------------------------------
typedef struct DIHudAbility {
    char   name[24];
    float  cooldown;    // remaining seconds
    float  cooldownMax;
    uint32_t ready;     // 1 if castable now
    float  resourceCost;
} DIHudAbility;

typedef struct DIHud {
    float    health, healthMax;
    float    resource, resourceMax;
    float    xpFrac;         // 0..1 progress toward next level
    int32_t  level;
    int32_t  gold;
    int32_t  skillPoints;
    int32_t  paragonLevel;
    int32_t  paragonPoints;
    int32_t  region;         // 0..4 biome index
    int32_t  unlockedRegions;
    int32_t  kills;
    int32_t  spireFloor;     // 0 = not in spire
    int32_t  dead;           // 1 when player is dead
    int32_t  bossActive;
    int32_t  abilityCount;
    int32_t  potions;
    float    bossFrac;
    char     className[24];
    char     resourceName[16];
    char     regionName[40];
    char     questTitle[64];
    char     questObjective[112];
    char     bossName[40];
    char     prompt[96];     // contextual interaction prompt ("" if none)
    float    playerX, playerZ;
    float    bossX, bossZ;
    DIHudAbility abilities[DI_MAX_ABILITIES];

    // -- Fishing ------------------------------------------------------------
    // phase: 0 idle, 1 charging, 2 waiting, 3 bite, 4 reeling, 5 landed, 6 escaped
    int32_t  fishingPhase;
    int32_t  fishingNearWater;
    int32_t  fishingLogCount;
    int32_t  fishingRarity;
    int32_t  fishingLevel;
    int32_t  fishingRod;
    int32_t  fishingBait;
    float    fishingCastPower;
    float    fishingTension;
    float    fishingStamina;
    float    fishingProgress;
    float    fishingWeight;
    float    fishingXpFrac;
    char     fishingName[40];
    char     fishingStatus[64];

    // -- Pets ---------------------------------------------------------------
    int32_t  petCount;       // summoned companions
    int32_t  petSlots;       // slots unlocked by player level
    int32_t  petLevel;       // level of the companion in slot 0 (0 = none)
    char     petName[24];

    // -- Hunting ------------------------------------------------------------
    int32_t  huntNearTracks;     // 1 when standing on fresh tracks
    int32_t  huntPhase;          // hunting::Phase
    int32_t  huntTrophyCount;    // total trophy units held
    int32_t  huntMaterialCount;  // total material units held

    // -- Gathering ----------------------------------------------------------
    int32_t  gatherNearNode;     // 1 when standing at a resource node
    int32_t  gatherPhase;        // gathering::Phase
    int32_t  gatherResourceUnits;
    int32_t  gatherToolTier;     // equipped tool tier (0 = no tool)

    // -- Vehicles / travel --------------------------------------------------
    int32_t  travelPhase;        // vehicles::Phase
    int32_t  travelDestination;  // -1 when not travelling
    float    travelStamina;
    float    travelStaminaMax;
    char     travelVehicle[24];

    // -- Spaceship / planets ------------------------------------------------
    int32_t  shipStage;       // installed stages
    int32_t  shipStageCount;  // total stages
    int32_t  shipReady;       // 1 when the ship can launch
    int32_t  shipBuilding;    // 1 while a stage is being installed
    int32_t  planetActive;    // 1 while standing on a generated planet
    float    shipProgress;    // current stage install progress 0..1
    uint64_t planetSeed;      // seed of the planet underfoot (0 = none)
    char     planetName[40];

    // -- Bazaar / factions --------------------------------------------------
    int32_t  bazaarRank;         // Night Market standing (0..3)
    int32_t  bazaarDiscountPct;  // percent off Night Market lots
    char     bazaarFaction[32];

    // -- Currencies / fate / pantheon / compendium --------------------------
    int32_t  actionsEnabled; // actions the UI can offer right now
    int32_t  actionsTotal;
    int32_t  soulFragments;
    int32_t  fateDrawn;
    int32_t  fateTotal;
    int32_t  godsBlessed;
    int32_t  compendiumPct;
    int32_t  propCount;    // parametric props instanced in the current level
    int32_t  assetSeed;    // per-save prop variation seed (low 31 bits)

    // -- Opening slice: starting zone, tutorial, town and dialogue --------
    int32_t  openingActive;       // 1 while the opening zone/town is live
    int32_t  openingComplete;     // 1 when every tutorial step is done
    int32_t  tutorialStep;        // 0-based current step (== tutorialTotal when done)
    int32_t  tutorialTotal;
    int32_t  tutorialNpcTalked;   // townsfolk spoken to in the opening town
    int32_t  tutorialNpcTotal;
    int32_t  dialogueOpen;        // 1 while an NPC dialogue is open
    int32_t  dialogueOptionCount;
    int32_t  digActive;           // 1 while the shovel is digging a soil site
    float    digProgress;         // 0..1 through the current dig
    int32_t  openingQuestState;   // 0 not accepted, 1 active, 2 turned in
    int32_t  openingQuestKills;
    int32_t  openingQuestKillTarget;
    int32_t  openingQuestDigs;
    int32_t  openingQuestDigTarget;
    char     tutorialTitle[48];
    char     tutorialObjective[128];
    char     tutorialHint[160];
    char     dialogueSpeaker[40];
    char     dialogueRole[40];
    char     dialogueText[280];
    char     dialogueOptions[4][72];
} DIHud;

// Identifiers for the string fields of DIHud, consumed through the
// dionite_hud_text() accessor (see DioniteAPI.h).
typedef enum DIHudTextField {
    DI_HUD_TEXT_CLASS = 0,
    DI_HUD_TEXT_RESOURCE,
    DI_HUD_TEXT_REGION,
    DI_HUD_TEXT_QUEST_TITLE,
    DI_HUD_TEXT_QUEST_OBJECTIVE,
    DI_HUD_TEXT_BOSS,
    DI_HUD_TEXT_PROMPT,
    DI_HUD_TEXT_TUTORIAL_TITLE,
    DI_HUD_TEXT_TUTORIAL_OBJECTIVE,
    DI_HUD_TEXT_TUTORIAL_HINT,
    DI_HUD_TEXT_DIALOGUE_SPEAKER,
    DI_HUD_TEXT_DIALOGUE_ROLE,
    DI_HUD_TEXT_DIALOGUE_TEXT,
    DI_HUD_TEXT_COUNT
} DIHudTextField;

// -- Floating damage numbers ------------------------------------------------
typedef struct DIDamageNumber {
    float    x, y, z;
    float    value;
    float    age, maxAge;
    uint32_t rgba;
    uint32_t crit;
} DIDamageNumber;

// -- Toast / narrative events ----------------------------------------------
typedef enum DIEventType {
    DI_EVENT_NONE = 0,
    DI_EVENT_INFO,
    DI_EVENT_LOOT,
    DI_EVENT_LEVELUP,
    DI_EVENT_QUEST,
    DI_EVENT_BOSS,
    DI_EVENT_DANGER
} DIEventType;

typedef struct DIEvent {
    int32_t type;   // DIEventType
    char    text[160];
} DIEvent;

// -- Inventory rows ---------------------------------------------------------
typedef struct DIItem {
    char    name[48];
    char    baseId[32];
    char    detail[112]; // rolled affix summary
    int32_t rarity;      // 0..5 (Common..Mythic)
    int32_t ilvl;
    float   damage;
    int32_t equipped;    // 1 when equipped
    int32_t sockets;     // total socket count
    int32_t kind;        // 0 weapon, 1 armour, 2 trinket, 3 gem, 4 rune
    int32_t slot;        // GameRuntime::GearSlot, -1 for loose socketables
    int32_t socketFilled;
    char    enchant[32];
    char    socketed[4][24]; // gem/rune id per socket, empty when unfilled
} DIItem;

// -- Companion catalogue row (bazaar / pet panel) ---------------------------
typedef struct DIPetInfo {
    char    name[32];
    char    family[20];
    char    role[16];
    char    trait[96];
    int32_t rarity;       // 1..5
    int32_t unlockLevel;
    int32_t goldCost;
    int32_t owned;
    int32_t summoned;
    int32_t bond;         // 0..100
    int32_t petLevel;     // 0 when not owned
    float   damage;
    float   armor;
    float   speed;
    float   goldFind;
    float   luck;
} DIPetInfo;

// -- Quarry catalogue row (hunting journal) --------------------------------
typedef struct DIHuntInfo {
    char    name[32];
    char    family[20];
    char    habitat[24];
    char    behaviour[20];
    char    materialName[32];
    char    trophyName[32];
    int32_t rarity;        // 1..5
    int32_t levelReq;
    int32_t region;        // 0..4
    int32_t trophyValue;   // gold per trophy
    int32_t materialCount; // units per clean kill
    int32_t discovered;
    int32_t defeats;
    int32_t attempts;
    int32_t trophiesHeld;
    int32_t materialsHeld;
} DIHuntInfo;

// -- Gathering catalogue row (gathering sheet) ------------------------------
typedef struct DIGatherInfo {
    char    name[32];
    char    category[16];
    char    terrain[20];
    char    toolFamily[16];
    char    rareName[32];
    int32_t rarity;        // 1..5
    int32_t levelReq;
    int32_t region;
    int32_t requiredTier;
    int32_t maxCharges;
    int32_t baseYield;
    int32_t value;
    int32_t gatherMs;      // base gather time in milliseconds
    int32_t regrowSeconds;
    int32_t charges;       // current charges
    int32_t gathered;
    int32_t depleted;
    int32_t isSite;        // 1 when this node is one of the level's sites
    int32_t held;          // units of this resource in the pack
} DIGatherInfo;

typedef struct DIToolInfo {
    char    name[32];
    char    family[20];
    int32_t tier;
    int32_t price;
    int32_t levelReq;
    int32_t durability;
    int32_t maxDurability;
    int32_t owned;
    int32_t equipped;
} DIToolInfo;

// -- Buildable structure row (building sheet) -------------------------------
typedef struct DIStructureInfo {
    char    name[32];
    char    category[16];
    char    perk[96];
    char    costText[128];
    int32_t levelReq;
    int32_t buildMs;
    int32_t goldCost;
    int32_t maxPerLevel;
    int32_t region;       // -1 = any region
    int32_t placedHere;
    int32_t completeHere;
    int32_t buildingHere;
    int32_t canPlace;
} DIStructureInfo;

// -- Vehicle row (travel sheet) ---------------------------------------------
typedef struct DIVehicleInfo {
    char    name[32];
    char    category[16];
    char    description[112];
    int32_t levelReq;
    int32_t region;       // -1 = purchasable anywhere
    int32_t goldCost;
    int32_t owned;
    int32_t selected;
    int32_t canBuy;
    float   speedBonus;
    float   staminaBonus;
    float   travelSpeed;
    float   fishingLuck;
    float   sellBonus;
} DIVehicleInfo;

// -- Ship construction row (shipyard sheet) ---------------------------------
typedef struct DIShipStageInfo {
    char    name[32];
    char    description[112];
    char    costText[160];
    int32_t index;
    int32_t levelReq;
    int32_t goldCost;
    int32_t buildSeconds;
    int32_t complete;
    int32_t building;
    int32_t isNext;       // 1 for the stage the shipyard is working on
    int32_t canBuild;     // gates checked in core
    float   progress;     // 0..1 for the stage being installed
} DIShipStageInfo;

// -- Planet row (shipyard destination chart) --------------------------------
typedef struct DIPlanetInfo {
    char     name[40];        // generated from the seed
    char     traits[112];     // generated feature line
    char     biomeName[24];   // palette / biome family
    char     resourceName[32];// dominant resource
    uint64_t seed;
    int32_t  index;
    int32_t  biome;
    int32_t  difficulty;      // 1..10
    int32_t  size;
    int32_t  weather;
    int32_t  current;         // 1 when this is the planet underfoot
    int32_t  reachable;       // 1 when the ship is space-worthy
    float    richness;
    float    hazard;
} DIPlanetInfo;

// -- Faction row (bazaar sheet) ---------------------------------------------
typedef struct DIFactionInfo {
    char    name[32];
    char    favors[24];       // which loop earns reputation
    char    description[128];
    char    rankName[16];
    int32_t index;
    int32_t rep;
    int32_t nextRep;          // reputation needed for the next rank (-1 at top)
    int32_t rank;             // 0..3
    int32_t maxRank;
    float   gatherYield;      // perk granted at this standing
    float   goldFind;
    float   saleBonus;
} DIFactionInfo;

// -- Bazaar lot row (bazaar sheet) ------------------------------------------
typedef struct DIBazaarItem {
    char    name[36];
    char    category[20];
    char    description[128];
    char    factionName[32];
    int32_t index;
    int32_t kind;             // bazaar::StockKind
    int32_t amount;
    int32_t price;            // after the vendor's reputation discount
    int32_t basePrice;
    int32_t levelReq;
    int32_t minRep;
    int32_t stock;
    int32_t maxStock;
    int32_t restockLeft;      // seconds until the lot refills
    int32_t canBuy;
    int32_t region;
} DIBazaarItem;

// -- Wallet row (fate/pantheon sheet) ---------------------------------------
typedef struct DICurrencyInfo {
    char    name[24];
    int32_t index;
    int32_t amount;
} DICurrencyInfo;

// -- Fate card row -----------------------------------------------------------
typedef struct DIFateCardInfo {
    char    name[36];
    char    lore[112];
    char    effectName[16];
    int32_t index;
    int32_t effect;      // economy::FateEffect
    int32_t cost;        // soul fragments
    int32_t rarity;      // 1..5
    int32_t owned;
    int32_t affordable;  // enough soul fragments to draw right now
    float   value;
} DIFateCardInfo;

// -- Pantheon god row --------------------------------------------------------
typedef struct DIGodInfo {
    char    name[36];
    char    domain[16];
    char    description[112];
    char    offeringName[24];
    int32_t index;
    int32_t favor;
    int32_t nextTierFavor;   // favour needed for the next tier (-1 at the top)
    int32_t tier;            // blessing tier 0..3
    int32_t offerings;
    int32_t offeringUnits;
    int32_t canOffer;
} DIGodInfo;

// -- Compendium collection row ----------------------------------------------
typedef struct DICompendiumEntry {
    char    name[24];
    int32_t index;
    int32_t observed;
    int32_t target;
    int32_t percent;      // 0..100
    int32_t tiers;        // tiers already rewarded (0..4)
} DICompendiumEntry;

// -- Action row (every UI action, reachable through the ABI) ----------------
typedef struct DIActionInfo {
    char    id[32];
    char    name[40];
    char    category[20];
    char    description[128];
    int32_t index;
    int32_t needsTarget;   // 1 when the action takes a target index
    int32_t enabled;       // 1 when it can run right now
    char    reason[96];    // why not, when disabled ("" when enabled)
} DIActionInfo;

// -- Parametric assets (WS9) -------------------------------------------------
// A prop the runtime instanced from the asset factory this level.
typedef struct DIPropInfo {
    int32_t  kind;
    char     id[24];
    char     name[32];
    uint32_t seed;
    float    x, z, rotY, scale, emissive;
    uint32_t rgba;
} DIPropInfo;

// Generated geometry + material for one (kind, seed, lod) recipe.
typedef struct DIAssetInfo {
    char    id[24];
    char    name[32];
    char    category[16];
    int32_t proxy;        // DIMesh stand-in used by the renderer
    int32_t vertexCount;
    int32_t triangleCount;
    float   albedo[3];
    float   roughness, metallic, emissive;
} DIAssetInfo;

typedef struct DIAssetVertex {
    float px, py, pz;
    float nx, ny, nz;
    float tx, ty, tz;
    float u, v;
} DIAssetVertex;

// Procedural synth recipe for one sound id (see Audio/SoundRecipes.h).
typedef struct DIRecipe {
    int32_t wave;        // 0 sine, 1 square, 2 saw, 3 triangle, 4 noise
    float   freqStart, freqEnd;
    float   duration, attack, decay;
    float   noiseMix, gain;
    int32_t harmonic;
} DIRecipe;

// -- Remote players (player hubs / presence) -------------------------------
#define DI_MAX_REMOTE_PLAYERS 16

typedef struct DIRemotePlayer {
    uint64_t id;        // account-stable player id
    char     name[24];
    int32_t  classId;   // 0..5
    int32_t  level;
    float    x, y, z;   // interpolated render position (world space)
    float    yaw;
} DIRemotePlayer;

// -- 3D model assets (assets/models/*.dmesh) -------------------------------
// Model meshes are registered from assets/models in manifest order. The host
// renders them with the same instancing path as the primitives: mesh id
// DI_MODEL_MESH_BASE + global part index. Every content entry resolves to a
// model at boot; a missing model fails boot with a named error.
#define DI_MODEL_MESH_BASE 64

typedef struct DIModelVertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
    float r, g, b, a;
    float emissive;
    float material; // material id 0..11 (albedo + normal texture slot in renderer)
} DIModelVertex; // 56 bytes, matches the renderer's vertex layout

typedef struct DIModelPartInfo {
    int32_t meshId;
    char    name[24];
    char    role[16];
    int32_t vertexCount;
    int32_t indexCount;
    int32_t triangleCount;
    float   minX, minY, minZ;
    float   maxX, maxY, maxZ;
    int32_t pad0;
} DIModelPartInfo;

typedef struct DIModelInfo {
    char    id[64];
    char    category[24];
    char    file[64];
    int32_t index;
    int32_t firstMeshId;
    int32_t partCount;
    int32_t vertexCount;
    int32_t triangleCount;
    float   minX, minY, minZ;
    float   maxX, maxY, maxZ;
} DIModelInfo;

#ifdef __cplusplus
} // extern "C"
#endif

#endif // DIONITE_SNAPSHOT_H
