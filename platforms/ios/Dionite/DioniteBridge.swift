// ============================================================================
// Dionite — Swift ↔ C++ bridge (ABI 3).
//
// The only place Swift touches the game core. Per frame the host makes exactly
// two crossings: `dionite_tick()` and `dionite_frame()`. Everything in the frame
// snapshot is a pointer into runtime-owned storage, so reading it allocates
// nothing. Strings are pulled through stable `const char *` accessors and cached
// against `dionite_text_revision()` instead of being rebuilt every frame.
// ============================================================================
import Foundation
import simd

// MARK: - Models surfaced to the UI

struct AbilityState {
    var name: String = ""
    var cooldown: Float = 0
    var cooldownMax: Float = 0
    var ready: Bool = false
    var cost: Float = 0
}

struct ItemRow {
    var name: String
    var detail: String
    var rarity: Int32
    var ilvl: Int32
    var damage: Float
    var equipped: Bool
    var sockets: Int32
    var baseId: String = ""
    var kind: Int32 = 0
    var slot: Int32 = -1
    var socketFilled: Int32 = 0
    var enchant: String = ""
    var socketed: [String] = []
}

struct WorldEvent {
    var kind: Int32
    var text: String
}

/// One rendered frame. The pointers are valid until the next tick/frame call,
/// so this value must not be stored across frames.
struct FrameSnapshot {
    var camera: DICamera
    var hud: DIHud
    var instances: UnsafePointer<DIInstance>?
    var opaqueCount: Int32
    var translucentCount: Int32
    var additiveCount: Int32
    var damageNumbers: UnsafeBufferPointer<DIDamageNumber>
    var viewProjection: simd_float4x4
}

// MARK: - Bridge

final class DioniteBridge {
    static let shared = DioniteBridge()

    /// Latest HUD block, kept for the menu and cloud upload paths.
    private(set) var hud = DIHud()

    private var textRevision: UInt32 = .max
    private var textByField: [Int32: String] = [:]
    private var abilityNames: [String] = []
    private var abilityStates: [AbilityState] = []
    private var eventBuffer = [DIEvent](repeating: DIEvent(), count: 8)

    private init() {
        abilityNames = [String](repeating: "", count: Int(DI_MAX_ABILITIES))
        abilityStates = [AbilityState](repeating: AbilityState(),
                                       count: Int(DI_MAX_ABILITIES))
    }

    // MARK: Lifecycle

    @discardableResult
    func boot(saveDir: String, classId: Int32, seed: UInt64, hasSave: Bool,
              width: Int32, height: Int32, slot: Int32 = 0) -> Bool {
        var params = DIBootParams()
        params.slot = slot
        params.seed = seed
        params.classId = classId
        params.hasSave = hasSave ? 1 : 0
        params.width = max(1, width)
        params.height = max(1, height)
        let contentDir = (Bundle.main.resourcePath ?? "") + "/assets/data"
        AppLog.shared.info("dionite_boot class=\(classId) hasSave=\(hasSave) seed=\(seed) "
            + "slot=\(slot) size=\(params.width)x\(params.height) saveDir=\(saveDir) "
            + "contentDir=\(contentDir)")
        let started = saveDir.withCString { directory -> Int32 in
            params.saveDir = directory
            return contentDir.withCString { content -> Int32 in
                params.contentDir = content
                return dionite_boot(&params)
            }
        }
        if started != 0 {
            textRevision = .max
            AppLog.shared.info("dionite_boot OK")
        } else {
            AppLog.shared.error("dionite_boot FAILED: \(lastError)")
        }
        return started != 0
    }

    func shutdown() { dionite_shutdown() }
    func tick(delta: Float) { dionite_tick(delta) }
    func resize(width: Int32, height: Int32) { dionite_resize(width, height) }
    func setPaused(_ paused: Bool) { dionite_set_paused(paused ? 1 : 0) }
    /// App-lifecycle pause/resume used when the app leaves or returns to the foreground.
    func pause() { setPaused(true) }
    func resume() { setPaused(false) }
    func saveNow() { dionite_save() }

    var isRunning: Bool { dionite_is_running() != 0 }
    var abiVersion: Int32 { dionite_abi_version() }
    var saveVersion: Int32 { dionite_save_version() }
    var lastError: String {
        guard let pointer = dionite_last_error() else { return "" }
        return String(cString: pointer)
    }

    static func saveExists(in directory: String) -> Bool {
        return directory.withCString { dionite_save_exists($0) != 0 }
    }

    // MARK: Input

    func move(x: Float, y: Float) { dionite_move(x, y) }
    func aim(x: Float, y: Float) { dionite_aim(x, y) }
    func fire(_ held: Bool) { dionite_fire(held ? 1 : 0) }
    func dash() { dionite_dash() }
    func ability(_ slot: Int) { dionite_ability(Int32(slot)) }
    func moveTo(_ world: SIMD3<Float>) { dionite_move_to(world.x, world.y, world.z) }
    func cameraPan(deltaDeg: Float) { dionite_camera_pan(deltaDeg) }
    func cameraLook(deltaYaw: Float, deltaPitch: Float) {
        dionite_camera_look(deltaYaw, deltaPitch)
    }
    func toggleCameraView() { dionite_camera_toggle() }
    var firstPersonCamera: Bool { dionite_camera_first_person() != 0 }
    @discardableResult
    func modelPreview(_ which: String) -> Int32 {
        which.withCString { dionite_model_preview($0) }
    }

    func modelPreviewPose() -> String {
        String(cString: dionite_model_preview_pose())
    }
    func interact() { dionite_interact() }
    func usePotion() { dionite_use_potion() }

    // Opening-slice NPC dialogue: open with interact(), then choose options.
    func dialogueOptionCount() -> Int { Int(dionite_dialogue_option_count()) }
    func dialogueOption(_ index: Int) -> String {
        guard let pointer = dionite_dialogue_option(Int32(index)) else { return "" }
        return String(cString: pointer)
    }
    @discardableResult
    func dialogueUse(_ option: Int) -> Bool { dionite_dialogue_use(Int32(option)) != 0 }
    @discardableResult
    func dialogueNext() -> Bool { dionite_dialogue_next() != 0 }
    func dialogueClose() { dionite_dialogue_close() }

    /// Projects a screen tap (NDC, y up) onto the ground plane.
    func screenToWorld(ndcX: Float, ndcY: Float) -> SIMD3<Float>? {
        var world = SIMD3<Float>.zero
        let ok = withUnsafeMutablePointer(to: &world) { pointer -> Int32 in
            pointer.withMemoryRebound(to: Float.self, capacity: 3) { floats in
                dionite_screen_to_world(ndcX, ndcY, floats)
            }
        }
        return ok != 0 ? world : nil
    }

    // MARK: Fishing

    /// Hold to charge a cast; release to cast.
    func fishingCast(held: Bool) { dionite_fish_cast(held ? 1 : 0) }
    func fishingHook() { dionite_fish_hook() }
    func fishingReel(held: Bool) { dionite_fish_reel(held ? 1 : 0) }
    func fishingResolve(keep: Bool) { dionite_fish_resolve(keep ? 1 : 0) }
    func fishingCycleRod(_ delta: Int32) { dionite_fish_rod(delta) }
    func fishingCycleBait(_ delta: Int32) { dionite_fish_bait(delta) }
    var fishLogCount: Int32 { dionite_fish_log_count() }

    // MARK: Pets

    var petSpeciesCount: Int32 { dionite_pet_species_count() }
    var petOwnedCount: Int32 { dionite_pet_owned_count() }
    var petSummoned: Int32 { dionite_pet_summoned() }

    @discardableResult
    func petAdopt(_ species: Int32) -> Bool { dionite_pet_adopt(species) != 0 }
    @discardableResult
    func petToggle(_ species: Int32) -> Bool { dionite_pet_toggle(species) != 0 }
    @discardableResult
    func petFeed(_ species: Int32) -> Bool { dionite_pet_feed(species) != 0 }
    func petCycle(slot: Int32, delta: Int32) { dionite_pet_cycle(slot, delta) }

    /// One catalogue row; nil for an invalid index.
    func petInfo(_ species: Int32) -> DIPetInfo? {
        var info = DIPetInfo()
        guard dionite_pet_info(species, &info) != 0 else { return nil }
        return info
    }

    // MARK: Hunting

    var huntCount: Int32 { dionite_hunt_count() }
    var huntPhase: Int32 { dionite_hunt_phase() }
    var huntProgress: Float { dionite_hunt_progress() }
    var huntNearTracks: Bool { dionite_hunt_near_tracks() != 0 }
    var huntTrophyUnits: Int32 { dionite_hunt_trophy_units() }
    var huntMaterialUnits: Int32 { dionite_hunt_material_units() }

    func huntInfo(_ index: Int32) -> DIHuntInfo? {
        var info = DIHuntInfo()
        guard dionite_hunt_info(index, &info) != 0 else { return nil }
        return info
    }

    @discardableResult
    func huntBegin(_ index: Int32, ambush: Bool) -> Bool {
        dionite_hunt_begin(index, ambush ? 1 : 0) != 0
    }
    @discardableResult
    func huntStrike() -> Bool { dionite_hunt_strike() != 0 }
    @discardableResult
    func huntSellTrophies() -> Int32 { dionite_hunt_sell_trophies() }
    @discardableResult
    func huntSellMaterials() -> Int32 { dionite_hunt_sell_materials() }

    // MARK: Gathering

    var gatherCount: Int32 { dionite_gather_count() }
    var gatherToolCount: Int32 { dionite_gather_tool_count() }
    var gatherSiteCount: Int32 { dionite_gather_site_count() }
    var gatherPhase: Int32 { dionite_gather_phase() }
    var gatherProgress: Float { dionite_gather_progress() }
    var gatherNearNode: Bool { dionite_gather_near() != 0 }
    var gatherResourceUnits: Int32 { dionite_gather_resource_units() }
    var gatherEquipped: Int32 { dionite_gather_equipped() }

    func gatherInfo(_ index: Int32) -> DIGatherInfo? {
        var info = DIGatherInfo()
        guard dionite_gather_info(index, &info) != 0 else { return nil }
        return info
    }

    func gatherToolInfo(_ index: Int32) -> DIToolInfo? {
        var info = DIToolInfo()
        guard dionite_gather_tool_info(index, &info) != 0 else { return nil }
        return info
    }

    func gatherSiteResource(_ site: Int32) -> Int32 { dionite_gather_site_resource(site) }

    func gatherCan(_ index: Int32) -> Bool { dionite_gather_can(index) != 0 }

    @discardableResult
    func gatherBegin(_ index: Int32) -> Bool { dionite_gather_begin(index) != 0 }
    @discardableResult
    func gatherBuyTool(_ index: Int32) -> Bool { dionite_gather_buy_tool(index) != 0 }
    @discardableResult
    func gatherEquipTool(_ index: Int32) -> Bool { dionite_gather_equip_tool(index) != 0 }
    @discardableResult
    func gatherRepairTool(_ index: Int32) -> Int32 { dionite_gather_repair_tool(index) }
    @discardableResult
    func gatherSell() -> Int32 { dionite_gather_sell() }

    // MARK: Building

    var buildCount: Int32 { dionite_build_count() }
    var buildPlaced: Int32 { dionite_build_placed() }
    var buildPhase: Int32 { dionite_build_phase() }
    var buildProgress: Float { dionite_build_progress() }

    func buildInfo(_ index: Int32) -> DIStructureInfo? {
        var info = DIStructureInfo()
        guard dionite_build_info(index, &info) != 0 else { return nil }
        return info
    }

    func buildCan(_ index: Int32) -> Bool { dionite_build_can(index) != 0 }
    @discardableResult
    func buildPlace(_ index: Int32) -> Bool { dionite_build_place(index) != 0 }
    @discardableResult
    func buildCollectIncome() -> Int32 { dionite_build_income() }

    // MARK: Vehicles & travel

    var vehicleCount: Int32 { dionite_vehicle_count() }
    var vehicleOwned: Int32 { dionite_vehicle_owned() }
    var vehicleSelected: Int32 { dionite_vehicle_selected() }

    var travelPhase: Int32 { dionite_travel_phase() }
    var travelProgress: Float { dionite_travel_progress() }
    var travelDestination: Int32 { dionite_travel_destination() }
    var travelStamina: Float { dionite_travel_stamina() }
    var travelStaminaMax: Float { dionite_travel_stamina_max() }
    var travelVehicleText: String {
        var value = hud.travelVehicle
        return string(from: &value, capacity: 24)
    }

    var regionCount: Int32 { dionite_region_count() }
    var unlockedRegions: Int32 { dionite_unlocked_regions() }

    func vehicleInfo(_ index: Int32) -> DIVehicleInfo? {
        var info = DIVehicleInfo()
        guard dionite_vehicle_info(index, &info) != 0 else { return nil }
        return info
    }

    func vehicleCanBuy(_ index: Int32) -> Bool { dionite_vehicle_can_buy(index) != 0 }
    @discardableResult
    func vehicleAcquire(_ index: Int32) -> Bool { dionite_vehicle_acquire(index) != 0 }
    @discardableResult
    func vehicleSelect(_ index: Int32) -> Bool { dionite_vehicle_select(index) != 0 }
    @discardableResult
    func travelBegin(_ region: Int32) -> Bool { dionite_travel_begin(region) != 0 }

    func regionLabel(_ index: Int32) -> String {
        var buffer = [CChar](repeating: 0, count: 48)
        guard dionite_region_label(index, &buffer, 48) != 0 else { return "" }
        return String(cString: buffer)
    }

    // MARK: Spaceship & planets

    var shipStageCount: Int32 { dionite_ship_stage_count() }
    var shipStage: Int32 { dionite_ship_stage() }
    var shipReady: Bool { dionite_ship_ready() != 0 }
    var shipBuilding: Bool { dionite_ship_building() != 0 }
    var shipProgress: Float { dionite_ship_progress() }
    var shipCanBuild: Bool { dionite_ship_can_build() != 0 }
    var planetCount: Int32 { dionite_planet_count() }
    var planetActive: Bool { dionite_planet_active() != 0 }
    var planetSeed: UInt64 { dionite_planet_seed() }
    var planetCurrent: Int32 { dionite_planet_current() }

    var planetNameText: String {
        var value = hud.planetName
        return string(from: &value, capacity: 40)
    }

    var shipStatusText: String {
        var buffer = [CChar](repeating: 0, count: 128)
        guard dionite_ship_status(&buffer, 128) != 0 else { return "" }
        return String(cString: buffer)
    }

    func shipStageInfo(_ index: Int32) -> DIShipStageInfo? {
        var info = DIShipStageInfo()
        guard dionite_ship_stage_info(index, &info) != 0 else { return nil }
        return info
    }

    func planetInfo(_ index: Int32) -> DIPlanetInfo? {
        var info = DIPlanetInfo()
        guard dionite_planet_info(index, &info) != 0 else { return nil }
        return info
    }

    @discardableResult
    func shipBuild() -> Bool { dionite_ship_build() != 0 }
    @discardableResult
    func spaceTravel(_ planetIndex: Int32) -> Bool { dionite_space_travel(planetIndex) != 0 }

    // MARK: Action catalogue

    var actionCount: Int32 { dionite_action_count() }

    func actionInfo(_ index: Int32, target: Int32 = 0) -> DIActionInfo? {
        var info = DIActionInfo()
        guard dionite_action_info(index, target, &info) != 0 else { return nil }
        return info
    }

    func actionEnabled(_ index: Int32, target: Int32 = 0) -> Bool {
        dionite_action_info(index, target, nil) != 0 && actionInfo(index, target: target)?.enabled != 0
    }

    @discardableResult
    func actionInvoke(_ index: Int32, target: Int32 = 0) -> Bool {
        dionite_action_invoke(index, target) != 0
    }

    // MARK: Parametric assets

    var assetSeed: UInt32 { dionite_asset_seed() }

    func setAssetSeed(_ seed: UInt32) { dionite_asset_set_seed(seed) }

    var propCount: Int32 { dionite_prop_count() }

    func propInfo(_ index: Int32) -> DIPropInfo? {
        var info = DIPropInfo()
        guard dionite_prop_info(index, &info) != 0 else { return nil }
        return info
    }

    var assetCount: Int32 { dionite_asset_count() }

    func assetInfo(_ index: Int32, seed: UInt32, lod: Int32 = 0) -> DIAssetInfo? {
        var info = DIAssetInfo()
        guard dionite_asset_info(index, seed, lod, &info) != 0 else { return nil }
        return info
    }

    /// Generated geometry for one recipe; nil when the buffers are too small.
    func assetMesh(_ index: Int32, seed: UInt32, lod: Int32 = 0) -> (verts: [DIAssetVertex], indices: [UInt32])? {
        guard let info = assetInfo(index, seed: seed, lod: lod) else { return nil }
        var verts = [DIAssetVertex](repeating: DIAssetVertex(), count: Int(info.vertexCount))
        var indices = [UInt32](repeating: 0, count: Int(info.triangleCount) * 3)
        let ok = verts.withUnsafeMutableBufferPointer { vb in
            indices.withUnsafeMutableBufferPointer { ib in
                dionite_asset_mesh(index, seed, lod, vb.baseAddress, Int32(vb.count),
                                   ib.baseAddress, Int32(ib.count))
            }
        }
        return ok == 1 ? (verts, indices) : nil
    }

    // MARK: Procedural audio

    var audioRecipeCount: Int32 { dionite_audio_recipe_count() }

    func audioRecipe(_ soundId: Int32) -> DIRecipe? {
        var recipe = DIRecipe()
        guard dionite_audio_recipe(soundId, &recipe) != 0 else { return nil }
        return recipe
    }

    // MARK: Game flow

    func respawn() { dionite_respawn() }
    func travel(to region: Int32) { dionite_travel(region) }
    func spire(enter: Bool) { dionite_spire(enter ? 1 : 0) }
    func equipItem(at index: Int32) { dionite_equip(index) }

    // MARK: Frame

    /// Pulls the per-frame snapshot. This is the only place the HUD, camera,
    /// instance list and damage numbers are read.
    func frame() -> FrameSnapshot? {
        guard let raw = dionite_frame() else { return nil }
        let snapshot = raw.pointee
        guard let cameraPointer = snapshot.camera,
              let hudPointer = snapshot.hud else {
            return nil
        }

        refreshTextCache()

        hud = hudPointer.pointee
        refreshAbilityStates()

        var projection = matrix_identity_float4x4
        if let floats = snapshot.viewProjection {
            projection = simd_float4x4(columns: (
                SIMD4<Float>(floats[0], floats[1], floats[2], floats[3]),
                SIMD4<Float>(floats[4], floats[5], floats[6], floats[7]),
                SIMD4<Float>(floats[8], floats[9], floats[10], floats[11]),
                SIMD4<Float>(floats[12], floats[13], floats[14], floats[15])
            ))
        }

        var damage = UnsafeBufferPointer<DIDamageNumber>(start: nil, count: 0)
        if let numbers = snapshot.damageNumbers, snapshot.damageNumberCount > 0 {
            damage = UnsafeBufferPointer(start: numbers,
                                         count: Int(snapshot.damageNumberCount))
        }

        return FrameSnapshot(camera: cameraPointer.pointee,
                             hud: hudPointer.pointee,
                             instances: snapshot.instances,
                             opaqueCount: snapshot.opaqueCount,
                             translucentCount: snapshot.translucentCount,
                             additiveCount: snapshot.additiveCount,
                             damageNumbers: damage,
                             viewProjection: projection)
    }

    // MARK: Strings (cached by revision)

    func hudText(_ field: Int32) -> String {
        refreshTextCache()
        return textByField[field] ?? ""
    }

    func abilityState(_ slot: Int) -> AbilityState {
        guard slot >= 0, slot < abilityStates.count else { return AbilityState() }
        return abilityStates[slot]
    }

    private func refreshTextCache() {
        let revision = dionite_text_revision()
        guard revision != textRevision else { return }
        textRevision = revision

        var fields: [Int32: String] = [:]
        for field in Int32(0)..<13 {
            if let pointer = dionite_hud_text(field) {
                fields[field] = String(cString: pointer)
            }
        }
        textByField = fields

        var names: [String] = []
        names.reserveCapacity(Int(DI_MAX_ABILITIES))
        for slot in 0..<Int(DI_MAX_ABILITIES) {
            if let pointer = dionite_ability_name(Int32(slot)) {
                names.append(String(cString: pointer))
            } else {
                names.append("")
            }
        }
        abilityNames = names
    }

    private func refreshAbilityStates() {
        var source = hud
        var states: [AbilityState] = []
        states.reserveCapacity(Int(DI_MAX_ABILITIES))
        withUnsafeBytes(of: &source.abilities) { raw in
            let abilities = raw.bindMemory(to: DIHudAbility.self)
            for slot in 0..<Int(DI_MAX_ABILITIES) {
                let ability = abilities[slot]
                states.append(AbilityState(name: abilityNames[slot],
                                           cooldown: ability.cooldown,
                                           cooldownMax: ability.cooldownMax,
                                           ready: ability.ready != 0,
                                           cost: ability.resourceCost))
            }
        }
        abilityStates = states
    }

    // MARK: Events

    func popEvents(limit: Int = 4) -> [WorldEvent] {
        let capacity = min(limit, eventBuffer.count)
        guard capacity > 0 else { return [] }
        let count = eventBuffer.withUnsafeMutableBufferPointer { buffer -> Int32 in
            dionite_pop_events(buffer.baseAddress, Int32(capacity))
        }
        guard count > 0 else { return [] }

        var events: [WorldEvent] = []
        events.reserveCapacity(Int(count))
        for index in 0..<Int(count) {
            var event = eventBuffer[index]
            let text = string(from: &event.text, capacity: 160)
            if !text.isEmpty {
                events.append(WorldEvent(kind: event.type, text: text))
            }
        }
        return events
    }

    // MARK: Inventory

    var inventoryCount: Int32 { dionite_inventory_count() }

    func inventoryRow(_ index: Int32) -> ItemRow? {
        var item = DIItem()
        guard dionite_inventory_item(index, &item) != 0 else { return nil }
        let name = string(from: &item.name, capacity: 48)
        let baseId = string(from: &item.baseId, capacity: 32)
        let detail = string(from: &item.detail, capacity: 112)
        let enchant = string(from: &item.enchant, capacity: 32)
        let socketed: [String] = withUnsafePointer(to: &item.socketed) { pointer in
            pointer.withMemoryRebound(to: CChar.self, capacity: 4 * 24) { chars in
                (0..<4).map { i in String(cString: chars.advanced(by: i * 24)) }
            }
        }
        return ItemRow(name: name,
                       detail: detail,
                       rarity: item.rarity,
                       ilvl: item.ilvl,
                       damage: item.damage,
                       equipped: item.equipped != 0,
                       sockets: item.sockets,
                       baseId: baseId,
                       kind: item.kind,
                       slot: item.slot,
                       socketFilled: item.socketFilled,
                       enchant: enchant,
                       socketed: socketed)
    }

    // MARK: Sockets, gems and enchanting

    @discardableResult
    func socketGem(item: Int32, socket: Int32, gem: Int32) -> Bool {
        dionite_socket_gem(item, socket, gem) != 0
    }

    @discardableResult
    func unsocketGem(item: Int32, socket: Int32) -> Bool {
        dionite_unsocket_gem(item, socket) != 0
    }

    @discardableResult
    func fuseGem(_ gem: Int32) -> Bool {
        dionite_fuse_gems(gem) != 0
    }

    var enchantCount: Int32 { dionite_enchant_count() }

    @discardableResult
    func enchantItem(_ item: Int32, enchant: Int32) -> Bool {
        dionite_enchant_item(item, enchant) != 0
    }

    /// Player-facing fishing line, read from the latest HUD snapshot.
    var petStatusText: String {
        var value = hud.petName
        return string(from: &value, capacity: 24)
    }

    var fishingStatusText: String {
        var value = hud.fishingStatus
        return string(from: &value, capacity: 64)
    }

    // MARK: Status

    var skillPoints: Int32 { dionite_skill_points() }
    var spireFloorBest: Int32 { dionite_spire_best() }
    var playSeconds: Float { dionite_play_seconds() }
    var campaignComplete: Bool { dionite_campaign_complete() != 0 }
    var resumedSave: Bool { dionite_resumed_save() != 0 }

    /// Serialised live save, copied out of the runtime.
    func saveJSON() -> Data? {
        let needed = dionite_save_json(nil, 0)
        guard needed > 0 else { return nil }
        var buffer = [CChar](repeating: 0, count: Int(needed) + 1)
        let written = buffer.withUnsafeMutableBufferPointer { pointer -> Int32 in
            dionite_save_json(pointer.baseAddress, Int32(pointer.count))
        }
        guard written > 0 else { return nil }
        return buffer.withUnsafeBytes { raw in
            Data(raw.prefix(Int(written)))
        }
    }

    // MARK: Helpers

    private func string<T>(from value: inout T, capacity: Int) -> String {
        return withUnsafePointer(to: &value) { pointer in
            pointer.withMemoryRebound(to: CChar.self, capacity: capacity) { characters in
                String(cString: characters)
            }
        }
    }
}
