#!/usr/bin/env sh
# ============================================================================
# Dionite — host-side core verification gate.
#
# Compiles the headless verification harness against the portable game core and
# runs it. This is CI tooling, not a platform target: it proves the simulation,
# save/load, campaign loop and snapshot ABI behave before the iOS build runs.
# ============================================================================
set -eu
cd "$(dirname "$0")/.."

CXX=${CXX:-g++}
OUT=build/dionite_verify
mkdir -p build

$CXX -std=c++17 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -Isrc -Isrc/external \
    tests/core_verify.cpp \
    src/Game/GameRuntime.cpp \
    src/UI/ActionCatalog.cpp \
    src/Rendering/AssetFactory.cpp \
    src/Audio/SoundRecipes.cpp \
    src/Lifestyle/Fishing/FishDatabase.cpp \
    src/Lifestyle/Fishing/FishingSystem.cpp \
    src/Lifestyle/Pets/PetDatabase.cpp \
    src/Lifestyle/Pets/PetSystem.cpp \
    src/Lifestyle/Hunting/HuntDatabase.cpp \
    src/Lifestyle/Hunting/HuntingSystem.cpp \
    src/Lifestyle/Gathering/GatherDatabase.cpp \
    src/Lifestyle/Gathering/GatheringSystem.cpp \
    src/Lifestyle/Building/BuildingDatabase.cpp \
    src/Lifestyle/Building/BuildingSystem.cpp \
    src/Lifestyle/Vehicles/VehicleDatabase.cpp \
    src/Lifestyle/Vehicles/TravelSystem.cpp \
    src/Lifestyle/Factions/FactionSystem.cpp \
    src/Lifestyle/Bazaar/BazaarSystem.cpp \
    src/Lifestyle/Economy/CurrencySystem.cpp \
    src/Lifestyle/Economy/FateCardSystem.cpp \
    src/Lifestyle/Economy/PantheonSystem.cpp \
    src/Lifestyle/Economy/CompendiumSystem.cpp \
    src/Space/PlanetGenerator.cpp \
    src/Space/ShipSystem.cpp \
    src/Combat/Weapons/WeaponBase.cpp \
    src/Loot/Items/ItemBase.cpp \
    src/Audio/AudioManager.cpp \
    src/Progression/Skills/SkillLibrary.Crusader.cpp \
    src/Progression/Skills/SkillLibrary.Necromancer.cpp \
    src/Progression/Skills/SkillLibrary.Sorcerer.cpp \
    src/Progression/Skills/SkillLibrary.Ranger.cpp \
    src/Progression/Skills/SkillLibrary.Monk.cpp \
    -o "$OUT"

"$OUT"
