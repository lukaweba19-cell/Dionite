// ============================================================================
// Dionite — Action catalogue: every player action behind one ABI.
//
// The UI layer must not hardcode game rules. This catalogue names every action
// the player can take — combat flow, fishing, pets, hunting, gathering,
// building, travel, ship, bazaar, factions and the economy — with the target
// index the action takes. The runtime reports whether each action is currently
// possible and why not, and dispatches it through the same methods the game
// loop already uses, so a screen built from this data is guaranteed to reach
// real gameplay.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dionite::ui {

enum class ActionKind : int32_t {
    Respawn = 0,
    UsePotion,
    SaveGame,
    SpireEnter,
    SpireExit,
    EquipItem,
    TravelRegion,
    FishCast,
    FishHook,
    FishKeep,
    FishSell,
    FishRodNext,
    FishBaitNext,
    PetAdopt,
    PetSummon,
    PetFeed,
    HuntTrack,
    HuntAmbush,
    HuntStrike,
    HuntSellTrophies,
    HuntSellMaterials,
    GatherBegin,
    GatherBuyTool,
    GatherEquipTool,
    GatherRepairTool,
    GatherSell,
    BuildPlace,
    BuildCollect,
    VehicleBuy,
    VehicleSelect,
    TravelBegin,
    ShipBuild,
    ShipLaunch,
    BazaarBuy,
    FactionDonate,
    FateDraw,
    GodOffer,
    DuelStart,
    DuelExit,
    SkillRank,
    SkillRespec,
    ParagonSpend,
    ParagonRespec,
    ParagonSocket,
    TameAnimal,
    ChoosePerk,
    ExploreWilds,
    ReturnCampaign,
    SocketGem,
    UnsocketGem,
    EnchantItem,
    FuseGem,
    SocketTool,
    EnchantTool,
    Count
};
constexpr int kActionCount = (int)ActionKind::Count;

struct ActionDef {
    ActionKind kind = ActionKind::Respawn;
    std::string id;
    std::string name;
    std::string category;
    std::string description;
    bool needsTarget = false;
};

const std::vector<ActionDef>& actions();
int actionIndexOf(const std::string& id);

} // namespace dionite::ui
