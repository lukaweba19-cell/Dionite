#include "UI/ActionCatalog.h"

namespace dionite::ui {
namespace {

const std::vector<ActionDef> kActions = {
    { ActionKind::Respawn, "respawn", "Respawn", "Meta",
      "Return to the level after dying.", false },
    { ActionKind::UsePotion, "use_potion", "Drink Potion", "Meta",
      "Spend one potion to heal.", false },
    { ActionKind::SaveGame, "save", "Save", "Meta",
      "Write the current run to the save slot.", false },
    { ActionKind::SpireEnter, "spire_enter", "Enter Infinity Spire", "Progression",
      "Start an endless spire run.", false },
    { ActionKind::SpireExit, "spire_exit", "Leave the Spire", "Progression",
      "Abandon the current spire run.", false },
    { ActionKind::EquipItem, "equip_item", "Equip Item", "Progression",
      "Equip an inventory item by index.", true },
    { ActionKind::TravelRegion, "travel_region", "Travel to Region", "Travel",
      "Fast travel to an unlocked region index.", true },
    { ActionKind::FishCast, "fish_cast", "Cast Line", "Fishing",
      "Charge and cast the rod at nearby water.", false },
    { ActionKind::FishHook, "fish_hook", "Hook", "Fishing",
      "Set the hook during a bite.", false },
    { ActionKind::FishKeep, "fish_keep", "Keep Catch", "Fishing",
      "Keep the landed fish.", false },
    { ActionKind::FishSell, "fish_sell", "Sell Catch", "Fishing",
      "Sell the landed fish for gold.", false },
    { ActionKind::FishRodNext, "fish_rod_next", "Next Rod", "Fishing",
      "Cycle to the next owned rod.", false },
    { ActionKind::FishBaitNext, "fish_bait_next", "Next Bait", "Fishing",
      "Cycle to the next owned bait.", false },
    { ActionKind::PetAdopt, "pet_adopt", "Adopt Pet", "Pets",
      "Adopt a species by index with gold.", true },
    { ActionKind::PetSummon, "pet_summon", "Summon Pet", "Pets",
      "Summon or dismiss an owned pet by index.", true },
    { ActionKind::PetFeed, "pet_feed", "Feed Pet", "Pets",
      "Spend gold feeding an owned pet by index.", true },
    { ActionKind::HuntTrack, "hunt_track", "Track Quarry", "Hunting",
      "Start tracking a quarry by index.", true },
    { ActionKind::HuntAmbush, "hunt_ambush", "Ambush Quarry", "Hunting",
      "Start an ambush on a quarry by index.", true },
    { ActionKind::HuntStrike, "hunt_strike", "Strike", "Hunting",
      "Resolve the current hunting encounter.", false },
    { ActionKind::HuntSellTrophies, "hunt_sell_trophies", "Sell Trophies", "Hunting",
      "Sell every held trophy.", false },
    { ActionKind::HuntSellMaterials, "hunt_sell_materials", "Sell Materials", "Hunting",
      "Sell every held hunt material.", false },
    { ActionKind::GatherBegin, "gather_begin", "Gather Node", "Gathering",
      "Gather a resource node by catalogue index.", true },
    { ActionKind::GatherBuyTool, "gather_buy_tool", "Buy Tool", "Gathering",
      "Buy a tool by catalogue index.", true },
    { ActionKind::GatherEquipTool, "gather_equip_tool", "Equip Tool", "Gathering",
      "Equip an owned tool by index (-1 unequips).", true },
    { ActionKind::GatherRepairTool, "gather_repair_tool", "Repair Tool", "Gathering",
      "Repair a worn tool by index.", true },
    { ActionKind::GatherSell, "gather_sell", "Sell Resources", "Gathering",
      "Sell the whole gathered resource pack.", false },
    { ActionKind::BuildPlace, "build_place", "Place Structure", "Building",
      "Place a structure by catalogue index.", true },
    { ActionKind::BuildCollect, "build_collect", "Collect Income", "Building",
      "Collect banked structure production.", false },
    { ActionKind::VehicleBuy, "vehicle_buy", "Buy Vehicle", "Travel",
      "Buy a vehicle by index.", true },
    { ActionKind::VehicleSelect, "vehicle_select", "Select Vehicle", "Travel",
      "Select an owned vehicle by index.", true },
    { ActionKind::TravelBegin, "travel_begin", "Ride to Region", "Travel",
      "Begin a vehicle trip to a region index.", true },
    { ActionKind::ShipBuild, "ship_build", "Install Ship Stage", "Ship",
      "Install the next ship stage.", false },
    { ActionKind::ShipLaunch, "ship_launch", "Launch to Planet", "Ship",
      "Launch to a charted planet by index.", true },
    { ActionKind::BazaarBuy, "bazaar_buy", "Buy Bazaar Lot", "Bazaar",
      "Buy a bazaar lot by index.", true },
    { ActionKind::FactionDonate, "faction_donate", "Donate to Faction", "Bazaar",
      "Donate five units of the first held resource to a faction.", true },
    { ActionKind::FateDraw, "fate_draw", "Draw Fate Card", "Economy",
      "Spend Soul Fragments to draw the next fate card.", false },
    { ActionKind::GodOffer, "god_offer", "Offer to God", "Economy",
      "Spend the god's currency for favour.", true },
};

} // namespace

const std::vector<ActionDef>& actions() { return kActions; }

int actionIndexOf(const std::string& id) {
    for (size_t i = 0; i < kActions.size(); ++i) {
        if (kActions[i].id == id) return (int)i;
    }
    return -1;
}

} // namespace dionite::ui
