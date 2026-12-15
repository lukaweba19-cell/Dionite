// ============================================================================
// Dionite — GameViewController.
//
// Owns the MTKView render loop, the touch/gamepad input plumbing and the HUD
// overlay. All simulation lives in the C++ core; this class only forwards
// input, pulls the per-frame snapshot and draws it.
// ============================================================================
import UIKit
import MetalKit
import simd

final class GameViewController: UIViewController, MTKViewDelegate {

    private var metalView: MTKView!
    private var commandQueue: MTLCommandQueue!
    private var renderer: GameRenderer?

    private let bridge = DioniteBridge.shared
    private let audio = AudioEngine.shared
    private let hud = HUDView(frame: .zero)
    private let menu = GameMenuView(frame: .zero)
    private var moveStick: VirtualJoystick!
    private var classSelect: ClassSelectView?

    private var lastFrameTime: CFTimeInterval = 0
    private var booted = false
    private var saveDir = ""
    private var lastHud = DIHud()
    private var pendingFrame: FrameSnapshot?
    private var authView: AuthView?
    private var loadingView: UIView?
    private var lastUploadAt: CFTimeInterval = 0
    private var lastSpireBest: Int32 = -1

    // MARK: - Lifecycle

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = Theme.void

        guard let device = MTLCreateSystemDefaultDevice() else { return }
        metalView = MTKView(frame: view.bounds, device: device)
        metalView.colorPixelFormat = .bgra8Unorm
        metalView.depthStencilPixelFormat = .depth32Float
        metalView.clearColor = MTLClearColor(red: 0.02, green: 0.02, blue: 0.03, alpha: 1)
        metalView.preferredFramesPerSecond = 60
        metalView.isMultipleTouchEnabled = true
        metalView.delegate = self
        metalView.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(metalView)

        commandQueue = device.makeCommandQueue()
        renderer = GameRenderer(device: device,
                                pixelFormat: metalView.colorPixelFormat,
                                depthFormat: metalView.depthStencilPixelFormat)

        setupControls()
        setupGestures()
        GamepadBridge.shared.start()
        audio.start()

        NotificationCenter.default.addObserver(self,
                                               selector: #selector(enterBackground),
                                               name: UIApplication.didEnterBackgroundNotification,
                                               object: nil)
        NotificationCenter.default.addObserver(self,
                                               selector: #selector(enterForeground),
                                               name: UIApplication.willEnterForegroundNotification,
                                               object: nil)

        lastFrameTime = CACurrentMediaTime()
        beginSession()
    }

    deinit {
        audio.stopEngine()
    }

    @objc private func enterBackground() {
        audio.pauseEngine()
    }

    @objc private func enterForeground() {
        audio.resumeEngine()
    }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        moveStick.frame = CGRect(x: 16, y: view.bounds.height - 154, width: 140, height: 140)
        hud.frame = view.bounds
        menu.frame = view.bounds
        classSelect?.frame = view.bounds
    }

    // MARK: - Session

    private func beginSession() {
        let documents = FileManager.default.urls(for: .documentDirectory,
                                                 in: .userDomainMask).first
        saveDir = documents?.path ?? NSTemporaryDirectory()
        if saveDir.hasSuffix("/") == false { saveDir += "/" }

        if GameService.shared.isSignedIn {
            showLoading(text: "Restoring your save…")
            Task { [weak self] in
                await self?.restoreCloudThenContinue()
            }
        } else if GameService.shared.isOfflineMode {
            continueWithLocalSave()
        } else {
            showAuth()
        }
    }

    /// Signed-in launch: refresh the token, pull the cloud save and adopt it
    /// only when it is further along than the device copy, then fall through
    /// to the normal local-save / class-select flow. Any network failure
    /// just means offline play — sync resumes on the next launch.
    private func restoreCloudThenContinue() async {
        do {
            _ = try await GameService.shared.refreshSession()
            if let cloud = try? await GameService.shared.fetchSave() {
                let local = readLocalSave()
                if GameService.shared.shouldAdoptCloudSave(cloud: cloud, local: local) {
                    writeLocalSave(cloud)
                }
            }
        } catch {
            // Offline — the local save carries the session.
        }
        hideLoading()
        continueWithLocalSave()
    }

    private func continueWithLocalSave() {
        if DioniteBridge.saveExists(in: saveDir) {
            boot(classId: 0, hasSave: true)
        } else {
            let picker = ClassSelectView(frame: view.bounds)
            picker.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            picker.onSelect = { [weak self] chosen in
                self?.boot(classId: chosen, hasSave: false)
            }
            view.addSubview(picker)
            classSelect = picker
        }
    }

    private func showAuth() {
        let auth = AuthView(frame: view.bounds)
        auth.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        auth.onDone = { [weak self] signedIn in
            guard let self = self else { return }
            self.authView?.removeFromSuperview()
            self.authView = nil
            if signedIn {
                if self.booted {
                    // Signed in from the in-game menu. Keep this run alive and
                    // start syncing the live local save to the new account.
                    self.bridge.saveNow()
                    GameService.shared.pushCurrentSave()
                    self.closeMenu()
                } else {
                    self.showLoading(text: "Restoring your save…")
                    Task { [weak self] in
                        await self?.restoreCloudThenContinue()
                    }
                }
            } else if self.booted {
                self.closeMenu()
            } else {
                self.continueWithLocalSave()
            }
        }
        view.addSubview(auth)
        authView = auth
    }

    private func showLoading(text: String) {
        guard loadingView == nil else { return }
        let overlay = UIView(frame: view.bounds)
        overlay.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        overlay.backgroundColor = Theme.void
        let label = UILabel(frame: overlay.bounds)
        label.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        label.text = text
        label.textAlignment = .center
        label.font = Theme.body(17)
        label.textColor = Theme.textSecondary
        overlay.addSubview(label)
        view.addSubview(overlay)
        loadingView = overlay
    }

    private func hideLoading() {
        loadingView?.removeFromSuperview()
        loadingView = nil
    }

    private var saveFileURL: URL {
        return URL(fileURLWithPath: saveDir + "dionite_save_slot_0.json")
    }

    private func readLocalSave() -> Data? {
        return try? Data(contentsOf: saveFileURL)
    }

    private func writeLocalSave(_ data: Data) {
        try? data.write(to: saveFileURL, options: .atomic)
    }

    private func boot(classId: Int32, hasSave: Bool) {
        classSelect?.removeFromSuperview()
        classSelect = nil
        let started = bridge.boot(saveDir: saveDir,
                                  classId: classId,
                                  seed: 0,
                                  hasSave: hasSave,
                                  width: Int32(max(1, metalView.drawableSize.width)),
                                  height: Int32(max(1, metalView.drawableSize.height)))
        guard started else {
            showLoading(text: bridge.lastError.isEmpty
                        ? "The world failed to load."
                        : bridge.lastError)
            return
        }
        booted = true
        lastFrameTime = CACurrentMediaTime()
    }

    // MARK: - Controls

    private func setupControls() {
        moveStick = VirtualJoystick(frame: CGRect(x: 16, y: 0, width: 140, height: 140))
        moveStick.onChange = { [weak self] dx, dy in
            self?.bridge.move(x: Float(dx), y: Float(-dy))
        }
        view.addSubview(moveStick)
        view.addSubview(hud)
        view.addSubview(menu)

        hud.onAbility = { [weak self] slot, _ in
            self?.bridge.ability(slot)
        }
        hud.onFire = { [weak self] pressed in self?.bridge.fire(pressed) }
        hud.onDash = { [weak self] pressed in
            if pressed { self?.bridge.dash() }
        }
        hud.onPotion = { [weak self] in self?.bridge.usePotion() }
        hud.onInteract = { [weak self] in self?.bridge.interact() }
        hud.onRespawn = { [weak self] in self?.bridge.respawn() }
        hud.onMenu = { [weak self] in
            guard let self = self else { return }
            // The menu is a real pause: the fixed-step simulation stops while
            // it is open and resumes when the menu closes.
            self.bridge.setPaused(true)
            self.menu.present(hud: self.lastHud, spireBest: self.bridge.spireFloorBest)
        }
        hud.onActions = { [weak self] in
            guard let self = self else { return }
            let browser = ActionBrowser(bridge: self.bridge)
            browser.frame = self.view.bounds
            browser.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            self.view.addSubview(browser)
            browser.present()
        }
        hud.onFishCast = { [weak self] held in self?.bridge.fishingCast(held: held) }
        hud.onFishHook = { [weak self] in self?.bridge.fishingHook() }
        hud.onFishReel = { [weak self] held in self?.bridge.fishingReel(held: held) }
        hud.onFishResolve = { [weak self] keep in self?.bridge.fishingResolve(keep: keep) }
        hud.onFishRod = { [weak self] in self?.bridge.fishingCycleRod(1) }
        hud.onFishBait = { [weak self] in self?.bridge.fishingCycleBait(1) }
        hud.onHunt = { [weak self] in
            guard let self = self else { return }
            let journal = HuntJournal(bridge: self.bridge)
            journal.frame = self.view.bounds
            journal.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            self.view.addSubview(journal)
            journal.present()
        }
        hud.onHuntStrike = { [weak self] in self?.bridge.huntStrike() }
        hud.onTravel = { [weak self] in
            guard let self = self else { return }
            let sheet = TravelSheet(bridge: self.bridge)
            sheet.frame = self.view.bounds
            sheet.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            self.view.addSubview(sheet)
            sheet.present()
        }
        hud.onBuild = { [weak self] in
            guard let self = self else { return }
            let sheet = BuildingSheet(bridge: self.bridge)
            sheet.frame = self.view.bounds
            sheet.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            self.view.addSubview(sheet)
            sheet.present()
        }
        hud.onShip = { [weak self] in
            guard let self = self else { return }
            let sheet = ShipyardSheet(bridge: self.bridge)
            sheet.frame = self.view.bounds
            sheet.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            self.view.addSubview(sheet)
            sheet.present()
        }
        hud.onGather = { [weak self] in
            guard let self = self else { return }
            let sheet = GatheringSheet(bridge: self.bridge)
            sheet.frame = self.view.bounds
            sheet.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            self.view.addSubview(sheet)
            sheet.present()
        }
        hud.onPets = { [weak self] in
            guard let self = self else { return }
            let panel = PetsPanel(bridge: self.bridge)
            panel.frame = self.view.bounds
            panel.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            self.view.addSubview(panel)
            panel.present()
        }

        menu.onClose = { [weak self] in
            self?.closeMenu()
        }
        menu.onEquip = { [weak self] index in
            self?.bridge.equipItem(at: index)
            self?.closeMenu()
        }
        menu.onTravel = { [weak self] region in
            self?.bridge.travel(to: region)
            self?.closeMenu()
        }
        menu.onStartSpire = { [weak self] in
            self?.bridge.spire(enter: true)
            self?.closeMenu()
        }
        menu.onExitSpire = { [weak self] in
            self?.bridge.spire(enter: false)
            self?.closeMenu()
        }
        menu.onSave = { [weak self] in self?.bridge.saveNow() }
        menu.onSignIn = { [weak self] in
            guard let self = self else { return }
            self.menu.isHidden = true
            self.bridge.setPaused(true)
            self.showAuth()
        }
    }

    private func closeMenu() {
        menu.isHidden = true
        bridge.setPaused(false)
    }

    private func setupGestures() {
        let tap = UITapGestureRecognizer(target: self, action: #selector(handleTap(_:)))
        metalView.addGestureRecognizer(tap)

        let pan = UIPanGestureRecognizer(target: self, action: #selector(handlePan(_:)))
        pan.minimumNumberOfTouches = 2
        pan.maximumNumberOfTouches = 2
        metalView.addGestureRecognizer(pan)
    }

    /// A world tap becomes a click-to-move destination.
    @objc private func handleTap(_ recognizer: UITapGestureRecognizer) {
        guard booted else { return }
        let point = recognizer.location(in: metalView)
        let width = max(1.0, metalView.bounds.width)
        let height = max(1.0, metalView.bounds.height)
        let ndcX = Float(point.x / width * 2 - 1)
        let ndcY = Float(1 - point.y / height * 2)
        if let world = bridge.screenToWorld(ndcX: ndcX, ndcY: ndcY) {
            bridge.moveTo(world)
        }
    }

    /// Two-finger drag rotates the camera the way Diablo IV does.
    @objc private func handlePan(_ recognizer: UIPanGestureRecognizer) {
        guard recognizer.numberOfTouches >= 2 else { return }
        let translation = recognizer.translation(in: metalView)
        bridge.cameraPan(deltaDeg: Float(translation.x) * 0.09)
        recognizer.setTranslation(.zero, in: metalView)
    }

    // MARK: - Frame

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {
        guard size.width > 0, size.height > 0 else { return }
        bridge.resize(width: Int32(size.width), height: Int32(size.height))
    }

    func draw(in view: MTKView) {
        let now = CACurrentMediaTime()
        var delta = Float(now - lastFrameTime)
        lastFrameTime = now
        if delta <= 0 { delta = 1.0 / 60.0 }
        if delta > 0.1 { delta = 0.1 }

        if booted {
            GamepadBridge.shared.pumpToCore()
            bridge.tick(delta: delta)
            audio.pumpFromCore()
            pumpCloud(now: now)
            pendingFrame = bridge.frame()
        }

        guard let drawable = view.currentDrawable,
              let passDescriptor = view.currentRenderPassDescriptor,
              let commandBuffer = commandQueue.makeCommandBuffer() else {
            return
        }

        var scene = SceneUniforms()
        if let frame = pendingFrame {
            scene = buildScene(frame)
        }

        passDescriptor.colorAttachments[0].loadAction = .clear
        passDescriptor.colorAttachments[0].clearColor =
            MTLClearColor(red: Double(scene.fog.x) * 0.45,
                          green: Double(scene.fog.y) * 0.45,
                          blue: Double(scene.fog.z) * 0.55,
                          alpha: 1)
        passDescriptor.depthAttachment.loadAction = .clear
        passDescriptor.depthAttachment.clearDepth = 1.0

        if let encoder = commandBuffer.makeRenderCommandEncoder(descriptor: passDescriptor) {
            if let renderer = renderer, let frame = pendingFrame {
                renderer.encode(encoder,
                                scene: &scene,
                                instances: frame.instances,
                                opaque: frame.opaqueCount,
                                translucent: frame.translucentCount,
                                additive: frame.additiveCount)
            }
            encoder.endEncoding()
        }
        commandBuffer.present(drawable)
        commandBuffer.commit()

        if let frame = pendingFrame {
            refreshUI(frame: frame, viewProj: scene.viewProj)
            pendingFrame = nil
        }
    }

    // MARK: - Cloud sync

    private static let biomeIds = ["verdant_wilds", "ashen_wastes", "sunken_crypts",
                                   "frozen_spire", "sky_citadel"]

    /// Periodic cloud upload + spire best-run reporting. Runs on the frame
    /// thread; the network itself always happens inside a Task.
    private func pumpCloud(now: CFTimeInterval) {
        guard booted, GameService.shared.isSignedIn else {
            lastSpireBest = -1
            return
        }

        let best = bridge.spireFloorBest
        if lastSpireBest < 0 {
            lastSpireBest = best
        } else if best > lastSpireBest {
            lastSpireBest = best
            let floor = Int(best)
            let seconds = Double(bridge.playSeconds)
            let region = Int(lastHud.region)
            let biome = GameViewController.biomeIds[min(4, max(0, region))]
            Task {
                _ = try? await GameService.shared.submitSpireRun(floor: floor,
                                                                 score: floor * 100,
                                                                 biome: biome,
                                                                 seconds: seconds)
            }
        }

        if now - lastUploadAt >= 30 {
            lastUploadAt = now
            GameService.shared.pushCurrentSave()
        }
    }

    /// Builds the GPU scene block from the frame snapshot's camera. The view
    /// matrix rows are the camera right/up axes used to orient billboards.
    private func buildScene(_ frame: FrameSnapshot) -> SceneUniforms {
        var scene = SceneUniforms()
        scene.viewProj = frame.viewProjection

        var view = frame.camera.view
        let basis: (right: SIMD3<Float>, up: SIMD3<Float>) =
            withUnsafePointer(to: &view) { pointer in
                pointer.withMemoryRebound(to: Float.self, capacity: 16) { floats in
                    (SIMD3<Float>(floats[0], floats[4], floats[8]),
                     SIMD3<Float>(floats[1], floats[5], floats[9]))
                }
            }

        let camera = frame.camera
        scene.eye = SIMD4<Float>(camera.pos.0, camera.pos.1, camera.pos.2, camera.time)
        scene.sun = SIMD4<Float>(camera.sunDir.0, camera.sunDir.1, camera.sunDir.2,
                                 camera.sunIntensity)
        scene.sunColor = SIMD4<Float>(camera.sunColor.0, camera.sunColor.1,
                                      camera.sunColor.2, camera.ambient)
        scene.fog = SIMD4<Float>(camera.fogColor.0, camera.fogColor.1,
                                 camera.fogColor.2, camera.fogDensity)
        scene.post = SIMD4<Float>(camera.exposure, camera.shake, 0, 0)
        scene.camRight = SIMD4<Float>(basis.right.x, basis.right.y, basis.right.z, 0)
        scene.camUp = SIMD4<Float>(basis.up.x, basis.up.y, basis.up.z, 0)
        return scene
    }

    private func refreshUI(frame: FrameSnapshot, viewProj: simd_float4x4) {
        lastHud = frame.hud
        hud.update(hud: frame.hud)

        for event in bridge.popEvents(limit: 4) {
            hud.show(event: event)
        }

        let size = CGSize(width: max(1, view.bounds.width),
                          height: max(1, view.bounds.height))
        hud.show(damage: frame.damageNumbers, viewProj: viewProj, size: size)
    }
}

// MARK: - Class select

/// Shown on first launch so the player picks the hero the campaign is built
/// around. Choosing one boots the core with that class.
final class ClassSelectView: UIView {
    var onSelect: ((Int32) -> Void)?

    private struct Entry {
        let id: Int32
        let name: String
        let tagline: String
        let resource: String
        let tint: UIColor
    }

    private let entries: [Entry] = [
        Entry(id: 0, name: "Crusader", tagline: "Bulwark of the Forgotten Light",
              resource: "Wrath", tint: UIColor(red: 0.98, green: 0.45, blue: 0.09, alpha: 1)),
        Entry(id: 1, name: "Necromancer", tagline: "Shepherd of the Pale Court",
              resource: "Essence", tint: UIColor(red: 0.66, green: 0.33, blue: 0.97, alpha: 1)),
        Entry(id: 2, name: "Sorcerer", tagline: "Storm-touched Heretic",
              resource: "Mana", tint: UIColor(red: 0.23, green: 0.51, blue: 0.96, alpha: 1)),
        Entry(id: 3, name: "Ranger", tagline: "Whisper of the Verdant",
              resource: "Discipline", tint: UIColor(red: 0.09, green: 0.64, blue: 0.29, alpha: 1)),
        Entry(id: 4, name: "Monk", tagline: "Wanderer of the Frozen Spire",
              resource: "Spirit", tint: UIColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 1)),
        Entry(id: 5, name: "Barbarian", tagline: "Storm of the Broken Steppe",
              resource: "Rage", tint: UIColor(red: 0.84, green: 0.24, blue: 0.20, alpha: 1)),
        Entry(id: 6, name: "Artificer", tagline: "Forgewright of the Wrecked Sky",
              resource: "Ingenuity", tint: UIColor(red: 0.96, green: 0.62, blue: 0.04, alpha: 1)),
        Entry(id: 7, name: "Warden", tagline: "Rootbound Sentinel",
              resource: "Verdance", tint: UIColor(red: 0.13, green: 0.77, blue: 0.37, alpha: 1)),
        Entry(id: 8, name: "Corsair", tagline: "Tidewreck Duelist",
              resource: "Swagger", tint: UIColor(red: 0.02, green: 0.71, blue: 0.83, alpha: 1)),
        Entry(id: 9, name: "Voidwalker", tagline: "Walker Between Stars",
              resource: "Void", tint: UIColor(red: 0.55, green: 0.36, blue: 0.96, alpha: 1)),
        Entry(id: 10, name: "Echo Knight", tagline: "The Repeated Blade",
              resource: "Echo", tint: UIColor(red: 0.91, green: 0.47, blue: 0.98, alpha: 1)),
        Entry(id: 11, name: "Alchemist", tagline: "Bottled Catastrophe",
              resource: "Toxins", tint: UIColor(red: 0.52, green: 0.80, blue: 0.09, alpha: 1))
    ]

    private let titleLabel = UILabel()
    private let subtitleLabel = UILabel()
    private var buttons: [UIButton] = []

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = Theme.void

        titleLabel.text = "SHATTERED WILDS"
        titleLabel.font = Theme.display(34)
        titleLabel.textColor = Theme.goldBright
        titleLabel.textAlignment = .center
        addSubview(titleLabel)

        subtitleLabel.text = "Choose the hero who will walk the five realms"
        subtitleLabel.font = Theme.body(17)
        subtitleLabel.textColor = Theme.textSecondary
        subtitleLabel.textAlignment = .center
        addSubview(subtitleLabel)

        for entry in entries {
            let button = UIButton(type: .system)
            button.tag = Int(entry.id)
            button.setTitle(entry.name.uppercased(), for: .normal)
            button.titleLabel?.font = Theme.display(20)
            button.setTitleColor(Theme.textPrimary, for: .normal)
            button.backgroundColor = Theme.panel
            button.layer.borderColor = entry.tint.cgColor
            button.layer.borderWidth = 1.5
            button.layer.cornerRadius = 8
            button.addTarget(self, action: #selector(chosen(_:)), for: .touchUpInside)
            addSubview(button)
            buttons.append(button)

            let detail = UILabel()
            detail.text = "\(entry.tagline)  ·  \(entry.resource)"
            detail.font = Theme.body(13)
            detail.textColor = Theme.textSecondary
            detail.textAlignment = .center
            detail.tag = 1000 + Int(entry.id)
            addSubview(detail)
        }
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func layoutSubviews() {
        super.layoutSubviews()
        let width = min(760, bounds.width - 40)
        let originX = (bounds.width - width) / 2
        titleLabel.frame = CGRect(x: originX, y: bounds.height * 0.12,
                                  width: width, height: 46)
        subtitleLabel.frame = CGRect(x: originX, y: bounds.height * 0.12 + 48,
                                     width: width, height: 26)

        let cardHeight: CGFloat = 58
        let gap: CGFloat = 10
        let cardWidth = (width - gap) / 2
        let startY = bounds.height * 0.29
        for (index, button) in buttons.enumerated() {
            let column = index % 2
            let row = index / 2
            let x = originX + CGFloat(column) * (cardWidth + gap)
            let y = startY + CGFloat(row) * (cardHeight + gap + 22)
            button.frame = CGRect(x: x, y: y, width: cardWidth, height: cardHeight)
            if let detail = viewWithTag(1000 + index) {
                detail.frame = CGRect(x: x, y: y + cardHeight + 2,
                                      width: cardWidth, height: 18)
            }
        }
    }

    @objc private func chosen(_ sender: UIButton) {
        onSelect?(Int32(sender.tag))
    }
}

// MARK: - Auth view

/// Sign-in / registration gate shown when no session exists yet. Choosing
/// Play Offline skips the account, persists that choice and boots straight
/// into the local save; an account is only needed for cloud sync and world
/// rankings. The server URL is editable here so the build can point at
/// localhost, a LAN box or a deployed host without recompiling.
final class AuthView: UIView, UITextFieldDelegate {
    var onDone: ((Bool) -> Void)?

    private let titleLabel = UILabel()
    private let blurbLabel = UILabel()
    private let emailField = UITextField()
    private let passwordField = UITextField()
    private let nameField = UITextField()
    private let serverField = UITextField()
    private let serverLabel = UILabel()
    private let scrollView = UIScrollView()
    private let primaryButton = UIButton(type: .system)
    private let switchButton = UIButton(type: .system)
    private let offlineButton = UIButton(type: .system)
    private let statusLabel = UILabel()
    private var registerMode = false
    private var busy = false

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = Theme.void

        scrollView.showsVerticalScrollIndicator = false
        scrollView.alwaysBounceVertical = false
        scrollView.keyboardDismissMode = .interactive
        scrollView.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        addSubview(scrollView)

        titleLabel.text = "SHATTERED WILDS"
        titleLabel.font = Theme.display(30)
        titleLabel.textColor = Theme.goldBright
        titleLabel.textAlignment = .center
        scrollView.addSubview(titleLabel)

        blurbLabel.text = "Sign in to sync your heroes, saves and rankings across devices. "
            + "Or play offline with no account — your progress stays on this device."
        blurbLabel.font = Theme.body(15)
        blurbLabel.textColor = Theme.textSecondary
        blurbLabel.textAlignment = .center
        blurbLabel.numberOfLines = 0
        scrollView.addSubview(blurbLabel)

        configure(field: emailField, placeholder: "email@address")
        emailField.keyboardType = .emailAddress
        emailField.autocapitalizationType = .none
        emailField.autocorrectionType = .no
        emailField.textContentType = .username

        configure(field: passwordField, placeholder: "password (6+ characters)")
        passwordField.isSecureTextEntry = true
        passwordField.textContentType = .password

        configure(field: nameField, placeholder: "hero name")
        nameField.isHidden = true

        configure(field: serverField, placeholder: "server url")
        serverField.text = GameService.shared.serverURL.absoluteString
        serverField.keyboardType = .URL
        serverField.autocapitalizationType = .none
        serverField.autocorrectionType = .no
        serverField.returnKeyType = .done

        serverLabel.text = "SERVER URL (ONLINE PLAY)"
        serverLabel.font = Theme.display(11)
        serverLabel.textColor = Theme.textMuted
        serverLabel.textAlignment = .left

        emailField.delegate = self
        passwordField.delegate = self
        nameField.delegate = self
        serverField.delegate = self

        style(button: primaryButton, color: Theme.goldBright)
        primaryButton.setTitle("SIGN IN", for: .normal)
        primaryButton.addTarget(self, action: #selector(primaryTapped), for: .touchUpInside)

        style(button: switchButton, color: Theme.stone)
        switchButton.setTitleColor(Theme.textPrimary, for: .normal)
        switchButton.setTitle("NEW HERE?  CREATE AN ACCOUNT", for: .normal)
        switchButton.addTarget(self, action: #selector(switchTapped), for: .touchUpInside)

        style(button: offlineButton, color: Theme.stone)
        offlineButton.setTitleColor(Theme.goldBright, for: .normal)
        offlineButton.setTitle("PLAY OFFLINE — NO ACCOUNT NEEDED", for: .normal)
        offlineButton.addTarget(self, action: #selector(offlineTapped), for: .touchUpInside)

        statusLabel.font = Theme.body(14)
        statusLabel.textColor = Theme.danger
        statusLabel.textAlignment = .center
        statusLabel.numberOfLines = 0
        scrollView.addSubview(statusLabel)

        let controls: [UIView] = [emailField, passwordField, nameField, serverField,
                                  serverLabel, primaryButton, switchButton, offlineButton]
        for control in controls {
            control.autoresizingMask = []
            scrollView.addSubview(control)
        }

        let tap = UITapGestureRecognizer(target: self, action: #selector(dismissKeyboard))
        tap.cancelsTouchesInView = false
        addGestureRecognizer(tap)

        NotificationCenter.default.addObserver(self,
                                               selector: #selector(keyboardChanged(_:)),
                                               name: UIResponder.keyboardWillChangeFrameNotification,
                                               object: nil)
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    deinit {
        NotificationCenter.default.removeObserver(self)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        scrollView.frame = bounds

        let insets = safeAreaInsets
        let left = max(24, insets.left + 16)
        let right = max(24, insets.right + 16)
        let top = max(12, insets.top + 8)
        let bottom = max(12, insets.bottom + 8)
        let usable = max(280, bounds.width - left - right)
        let compact = bounds.height < 440

        let fieldHeight: CGFloat = compact ? 40 : 46
        let fieldGap: CGFloat = compact ? 7 : 10
        let buttonGap: CGFloat = compact ? 8 : 10
        let primaryHeight: CGFloat = compact ? 42 : 48
        let switchHeight: CGFloat = compact ? 34 : 38
        let offlineHeight: CGFloat = compact ? 42 : 46
        let statusHeight: CGFloat = compact ? 34 : 40
        let serverHeight: CGFloat = compact ? 34 : 40
        let titleHeight: CGFloat = compact ? 34 : 46
        let blurbHeight: CGFloat = compact ? 72 : 90

        if usable >= 560 {
            // Landscape phones are short: title/lore left, form right.
            let columnGap: CGFloat = 28
            let leftWidth = floor(usable * 0.36)
            let rightAvailable = usable - leftWidth - columnGap
            let formWidth = min(420, rightAvailable)
            let formX = left + leftWidth + columnGap + (rightAvailable - formWidth) / 2

            var leftY = top + (compact ? 0 : 14)
            titleLabel.frame = CGRect(x: left, y: leftY, width: leftWidth, height: titleHeight)
            leftY += titleHeight + 4
            blurbLabel.frame = CGRect(x: left, y: leftY, width: leftWidth, height: blurbHeight)
            leftY += blurbHeight

            let serverY = max(leftY + 16, bounds.height - bottom - serverHeight)
            serverLabel.frame = CGRect(x: left, y: serverY - 16, width: leftWidth, height: 14)
            serverField.frame = CGRect(x: left, y: serverY, width: leftWidth, height: serverHeight)

            var y = top
            emailField.frame = CGRect(x: formX, y: y, width: formWidth, height: fieldHeight)
            y += fieldHeight + fieldGap
            passwordField.frame = CGRect(x: formX, y: y, width: formWidth, height: fieldHeight)
            y += fieldHeight + fieldGap
            if nameField.isHidden {
                nameField.frame = .zero
            } else {
                nameField.frame = CGRect(x: formX, y: y, width: formWidth, height: fieldHeight)
                y += fieldHeight + fieldGap
            }
            primaryButton.frame = CGRect(x: formX, y: y, width: formWidth, height: primaryHeight)
            y += primaryHeight + buttonGap
            switchButton.frame = CGRect(x: formX, y: y, width: formWidth, height: switchHeight)
            y += switchHeight + buttonGap
            offlineButton.frame = CGRect(x: formX, y: y, width: formWidth, height: offlineHeight)
            y += offlineHeight + 6
            statusLabel.frame = CGRect(x: formX, y: y, width: formWidth, height: statusHeight)
            y += statusHeight + bottom

            let contentHeight = max(bounds.height, max(y, serverY + serverHeight + bottom))
            scrollView.contentSize = CGSize(width: bounds.width, height: contentHeight)
        } else {
            let formWidth = min(420, usable)
            let formX = (bounds.width - formWidth) / 2
            var y = top
            titleLabel.frame = CGRect(x: formX, y: y, width: formWidth, height: titleHeight)
            y += titleHeight + 2
            blurbLabel.frame = CGRect(x: formX, y: y, width: formWidth, height: blurbHeight)
            y += blurbHeight + 8
            emailField.frame = CGRect(x: formX, y: y, width: formWidth, height: fieldHeight)
            y += fieldHeight + fieldGap
            passwordField.frame = CGRect(x: formX, y: y, width: formWidth, height: fieldHeight)
            y += fieldHeight + fieldGap
            if nameField.isHidden {
                nameField.frame = .zero
            } else {
                nameField.frame = CGRect(x: formX, y: y, width: formWidth, height: fieldHeight)
                y += fieldHeight + fieldGap
            }
            primaryButton.frame = CGRect(x: formX, y: y, width: formWidth, height: primaryHeight)
            y += primaryHeight + buttonGap
            switchButton.frame = CGRect(x: formX, y: y, width: formWidth, height: switchHeight)
            y += switchHeight + buttonGap
            offlineButton.frame = CGRect(x: formX, y: y, width: formWidth, height: offlineHeight)
            y += offlineHeight + 6
            statusLabel.frame = CGRect(x: formX, y: y, width: formWidth, height: statusHeight)
            y += statusHeight + 10
            serverLabel.frame = CGRect(x: formX, y: y, width: formWidth, height: 14)
            y += 16
            serverField.frame = CGRect(x: formX, y: y, width: formWidth, height: serverHeight)
            y += serverHeight + bottom
            scrollView.contentSize = CGSize(width: bounds.width, height: max(bounds.height, y))
        }
    }

    // MARK: Styling

    private func configure(field: UITextField, placeholder: String) {
        field.placeholder = placeholder
        field.backgroundColor = UIColor.black.withAlphaComponent(0.55)
        field.layer.borderColor = Theme.stone.cgColor
        field.layer.borderWidth = 1
        field.layer.cornerRadius = 6
        field.textColor = Theme.textPrimary
        field.font = Theme.body(16)
        let pad = UIView(frame: CGRect(x: 0, y: 0, width: 12, height: 12))
        field.leftView = pad
        field.leftViewMode = .always
    }

    private func style(button: UIButton, color: UIColor) {
        button.titleLabel?.font = Theme.display(16)
        button.setTitleColor(Theme.void, for: .normal)
        button.backgroundColor = color
        Theme.decorate(button, cornerRadius: 6)
    }

    // MARK: Actions

    @objc private func primaryTapped() {
        guard !busy else { return }
        let email = (emailField.text ?? "").trimmingCharacters(in: .whitespaces)
        let password = passwordField.text ?? ""
        let name = (nameField.text ?? "").trimmingCharacters(in: .whitespaces)
        guard email.contains("@"), email.count >= 5 else {
            statusLabel.text = "Enter a valid email address."
            return
        }
        guard password.count >= 6 else {
            statusLabel.text = "Password needs at least 6 characters."
            return
        }
        if registerMode && name.count < 2 {
            statusLabel.text = "Give your hero a name."
            return
        }
        GameService.shared.setServerURL(serverField.text ?? "")
        endEditing(true)

        busy = true
        primaryButton.isEnabled = false
        statusLabel.textColor = Theme.textSecondary
        statusLabel.text = registerMode ? "Creating your account…" : "Signing in…"

        Task { [weak self] in
            guard let self = self else { return }
            do {
                if self.registerMode {
                    _ = try await GameService.shared.register(email: email,
                                                              password: password,
                                                              name: name)
                } else {
                    _ = try await GameService.shared.login(email: email,
                                                           password: password)
                }
                self.onDone?(true)
            } catch {
                self.busy = false
                self.primaryButton.isEnabled = true
                self.statusLabel.textColor = Theme.danger
                self.statusLabel.text = error.playerMessage
            }
        }
    }

    @objc private func switchTapped() {
        registerMode.toggle()
        nameField.isHidden = !registerMode
        primaryButton.setTitle(registerMode ? "CREATE ACCOUNT" : "SIGN IN", for: .normal)
        switchButton.setTitle(registerMode ? "HAVE AN ACCOUNT?  SIGN IN"
                                           : "NEW HERE?  CREATE AN ACCOUNT",
                              for: .normal)
        statusLabel.text = ""
        setNeedsLayout()
    }

    @objc private func offlineTapped() {
        GameService.shared.setServerURL(serverField.text ?? "")
        GameService.shared.enterOfflineMode()
        endEditing(true)
        onDone?(false)
    }

    @objc private func dismissKeyboard() {
        endEditing(true)
    }

    @objc private func keyboardChanged(_ note: Notification) {
        guard let frame = note.userInfo?[UIResponder.keyboardFrameEndUserInfoKey] as? CGRect
        else { return }
        let overlap = max(0, bounds.maxY - convert(frame, from: nil).minY)
        scrollView.contentInset.bottom = overlap
        scrollView.verticalScrollIndicatorInsets.bottom = overlap
        guard overlap > 0 else { return }
        let fields = [emailField, passwordField, nameField, serverField]
        if let active = fields.first(where: { $0.isFirstResponder }) {
            let rect = active.convert(active.bounds, to: scrollView).insetBy(dx: 0, dy: -14)
            scrollView.scrollRectToVisible(rect, animated: true)
        }
    }

    func textFieldShouldReturn(_ textField: UITextField) -> Bool {
        if textField === emailField {
            passwordField.becomeFirstResponder()
        } else if textField === passwordField && registerMode {
            nameField.becomeFirstResponder()
        } else {
            textField.resignFirstResponder()
        }
        return true
    }
}
