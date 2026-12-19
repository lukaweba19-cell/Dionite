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
    private var gpuFrameInFlight = false
    private var booted = false
    private var saveDir = ""
    private var lastHud = DIHud()
    private var pendingFrame: FrameSnapshot?
    private var authView: AuthView?
    private var loadingView: UIView?
    private var lastUploadAt: CFTimeInterval = 0
    private var lastSpireBest: Int32 = -1
    private var lastLoggedBridgeError = ""
    private var previewMode = ""   // set by DIONITE_PREVIEW when launched by the evidence step
    private var loggedFirstTick = false
    private var loggedFirstAudio = false
    private var loggedFirstFrame = false
    private var loggedFirstDraw = false
    private var loggedFirstEncode = false
    private var loggedFirstHud = false
    // Keyboard + mouse state (parallel to the touch controls).
    private var stickMove: (x: Float, y: Float) = (0, 0)
    private var keyMove: (x: Float, y: Float) = (0, 0)
    private var heldKeys = Set<UIKeyboardHIDUsage>()
    private var lastPointerLocation: CGPoint?
    private var pointerDragging = false

    // MARK: - Lifecycle

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = Theme.void

        guard let device = MTLCreateSystemDefaultDevice() else {
            AppLog.shared.error("MTLCreateSystemDefaultDevice returned nil")
            return
        }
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
        AppLog.shared.info(renderer == nil ? "GameRenderer init failed" : "GameRenderer ready")

        setupControls()
        setupGestures()
        setupKeyboardMouse()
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

    override var canBecomeFirstResponder: Bool { true }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        // Hardware keyboard events (WASD, arrows, V) arrive while this controller
        // is first responder.
        becomeFirstResponder()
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
        AppLog.shared.info("beginSession signedIn=\(GameService.shared.isSignedIn) "
            + "offline=\(GameService.shared.isOfflineMode) saveDir=\(saveDir) "
            + "saveExists=\(DioniteBridge.saveExists(in: saveDir))")

        // Verification showcase: skip auth and class select, boot the crusader
        // in the opening camp and frame the hero / boar (static close-ups or
        // simulated mid-animation poses: walk, attack, cast, move, bite).
        let requestedPreview = ProcessInfo.processInfo.environment["DIONITE_PREVIEW"] ?? ""
        let previewNames: Set<String> = ["hero", "boar", "hero_walk", "hero_attack",
                                         "hero_cast", "boar_walk", "boar_bite"]
        if previewNames.contains(requestedPreview) {
            previewMode = requestedPreview
            AppLog.shared.info("Model preview requested: \(requestedPreview)")
            boot(classId: 0, hasSave: false)
            return
        }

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
        let hasSave = DioniteBridge.saveExists(in: saveDir)
        AppLog.shared.info("continueWithLocalSave hasSave=\(hasSave)")
        if hasSave {
            boot(classId: 0, hasSave: true)
        } else {
            AppLog.shared.info("Showing class select")
            let picker = ClassSelectView(frame: view.bounds)
            picker.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            picker.onSelect = { [weak self] chosen in
                AppLog.shared.info("Class selected: id=\(chosen)")
                self?.boot(classId: chosen, hasSave: false)
            }
            view.addSubview(picker)
            classSelect = picker
        }
    }

    private func showAuth() {
        AppLog.shared.info("Showing auth")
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
        let width = Int32(max(1, metalView.drawableSize.width))
        let height = Int32(max(1, metalView.drawableSize.height))
        AppLog.shared.info("Booting classId=\(classId) hasSave=\(hasSave) "
            + "drawable=\(width)x\(height)")
        let started = bridge.boot(saveDir: saveDir,
                                  classId: classId,
                                  seed: 0,
                                  hasSave: hasSave,
                                  width: width,
                                  height: height)
        guard started else {
            let message = bridge.lastError.isEmpty
                ? "The world failed to load."
                : bridge.lastError
            AppLog.shared.error("Boot failed: \(message)")
            showLoading(text: message)
            return
        }
        booted = true
        becomeFirstResponder()
        loggedFirstTick = false
        loggedFirstAudio = false
        loggedFirstFrame = false
        loggedFirstDraw = false
        loggedFirstEncode = false
        loggedFirstHud = false
        lastLoggedBridgeError = ""
        lastFrameTime = CACurrentMediaTime()
        if previewMode.isEmpty == false {
            let mode = bridge.modelPreview(previewMode)
            hud.isHidden = true
            moveStick.isHidden = true
            menu.isHidden = true
            AppLog.shared.info("Model preview active: \(previewMode) mode=\(mode)")
            let pose = bridge.modelPreviewPose()
            if pose.isEmpty == false {
                AppLog.shared.info("Model preview pose: \(previewMode) \(pose)")
            }
        }
        AppLog.shared.info("Boot OK; starting simulation")
    }

    // MARK: - Controls

    private func setupControls() {
        moveStick = VirtualJoystick(frame: CGRect(x: 16, y: 0, width: 140, height: 140))
        moveStick.onChange = { [weak self] dx, dy in
            guard let self = self else { return }
            self.stickMove = (Float(dx), Float(-dy))
            self.pushMove()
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
        hud.onDialogueUse = { [weak self] option in _ = self?.bridge.dialogueUse(option) }
        hud.onDialogueClose = { [weak self] in self?.bridge.dialogueClose() }
        hud.onRespawn = { [weak self] in self?.bridge.respawn() }
        hud.onMenu = { [weak self] in
            guard let self = self else { return }
            // The menu is a real pause: the fixed-step simulation stops while
            // it is open and resumes when the menu closes.
            self.bridge.setPaused(true)
            self.menu.present(hud: self.lastHud, spireBest: self.bridge.spireFloorBest)
        }
        hud.onBag = { [weak self] in
            guard let self = self else { return }
            // Open the pack directly: inventory, equipment and resources in one tap.
            self.bridge.setPaused(true)
            self.menu.present(hud: self.lastHud, spireBest: self.bridge.spireFloorBest, tab: 0)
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
        becomeFirstResponder()
    }

    private func setupGestures() {
        let tap = UITapGestureRecognizer(target: self, action: #selector(handleTap(_:)))
        metalView.addGestureRecognizer(tap)

        let doubleTap = UITapGestureRecognizer(target: self,
                                               action: #selector(handleDoubleTap))
        doubleTap.numberOfTapsRequired = 2
        metalView.addGestureRecognizer(doubleTap)
        tap.require(toFail: doubleTap)

        let pan = UIPanGestureRecognizer(target: self, action: #selector(handlePan(_:)))
        pan.minimumNumberOfTouches = 2
        pan.maximumNumberOfTouches = 2
        metalView.addGestureRecognizer(pan)
    }

    /// Mouse / trackpad look alongside the touch gestures: moving the pointer
    /// over the view orbits the camera, and a mouse drag orbits it too.
    private func setupKeyboardMouse() {
        let hover = UIHoverGestureRecognizer(target: self, action: #selector(handleHover(_:)))
        hover.allowedTouchTypes = [NSNumber(value: UITouch.TouchType.indirectPointer.rawValue)]
        metalView.addGestureRecognizer(hover)

        let mousePan = UIPanGestureRecognizer(target: self, action: #selector(handleMousePan(_:)))
        mousePan.minimumNumberOfTouches = 1
        mousePan.maximumNumberOfTouches = 1
        mousePan.allowedTouchTypes = [NSNumber(value: UITouch.TouchType.indirectPointer.rawValue)]
        metalView.addGestureRecognizer(mousePan)
    }

    /// Double tap switches between the third-person orbit and first-person view.
    @objc private func handleDoubleTap() {
        guard booted else { return }
        bridge.toggleCameraView()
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

    /// Two-finger drag orbits the 3D camera: horizontal = yaw, vertical = pitch.
    @objc private func handlePan(_ recognizer: UIPanGestureRecognizer) {
        guard recognizer.numberOfTouches >= 2 else { return }
        let translation = recognizer.translation(in: metalView)
        bridge.cameraLook(deltaYaw: Float(-translation.x) * 0.22,
                          deltaPitch: Float(translation.y) * 0.18)
        recognizer.setTranslation(.zero, in: metalView)
    }

    /// Pointer hover orbits the camera: right orbits right, down tilts down.
    @objc private func handleHover(_ recognizer: UIHoverGestureRecognizer) {
        let point = recognizer.location(in: metalView)
        let last = lastPointerLocation
        if recognizer.state == .ended || recognizer.state == .cancelled {
            lastPointerLocation = nil
            return
        }
        lastPointerLocation = point
        guard booted, !pointerDragging, recognizer.state == .changed, let last = last else {
            return
        }
        applyPointerLook(dx: Float(point.x - last.x), dy: Float(point.y - last.y))
    }

    /// Mouse button drag orbits the camera the same way a pointer hover does.
    @objc private func handleMousePan(_ recognizer: UIPanGestureRecognizer) {
        switch recognizer.state {
        case .began:
            pointerDragging = true
            recognizer.setTranslation(.zero, in: metalView)
        case .changed:
            let translation = recognizer.translation(in: metalView)
            applyPointerLook(dx: Float(translation.x), dy: Float(translation.y))
            recognizer.setTranslation(.zero, in: metalView)
        default:
            pointerDragging = false
        }
    }

    private func applyPointerLook(dx: Float, dy: Float) {
        guard booted, dx != 0 || dy != 0 else { return }
        bridge.cameraLook(deltaYaw: -dx * 0.22, deltaPitch: dy * 0.18)
    }

    // MARK: - Keyboard

    /// WASD moves relative to the camera (the core turns stick input by camera
    /// yaw), arrow keys orbit the camera while held, the V or F key switches
    /// third-person / first-person, Space dashes, E interacts.
    override func pressesBegan(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        guard booted else {
            super.pressesBegan(presses, with: event)
            return
        }
        var handled = false
        for press in presses {
            guard let key = press.key else { continue }
            handled = true
            let firstPress = heldKeys.insert(key.keyCode).inserted
            guard firstPress else { continue }
            switch key.keyCode {
            case .keyboardV, .keyboardF:
                bridge.toggleCameraView()
            case .keyboardSpacebar:
                bridge.dash()
            case .keyboardE:
                bridge.interact()
            default:
                break
            }
        }
        updateKeyMove()
        if !handled { super.pressesBegan(presses, with: event) }
    }

    override func pressesEnded(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        var handled = false
        for press in presses {
            guard let key = press.key else { continue }
            heldKeys.remove(key.keyCode)
            handled = true
        }
        updateKeyMove()
        if !handled { super.pressesEnded(presses, with: event) }
    }

    override func pressesCancelled(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
        for press in presses {
            if let key = press.key { heldKeys.remove(key.keyCode) }
        }
        updateKeyMove()
        super.pressesCancelled(presses, with: event)
    }

    private func updateKeyMove() {
        var x: Float = 0
        var y: Float = 0
        if heldKeys.contains(.keyboardW) { y += 1 }
        if heldKeys.contains(.keyboardS) { y -= 1 }
        if heldKeys.contains(.keyboardA) { x -= 1 }
        if heldKeys.contains(.keyboardD) { x += 1 }
        if x != 0 && y != 0 {
            x *= 0.70710678
            y *= 0.70710678
        }
        keyMove = (x, y)
        pushMove()
    }

    /// Sends the touch stick plus the WASD keys as one camera-relative move vector.
    private func pushMove() {
        guard booted else { return }
        let x = max(-1, min(1, stickMove.x + keyMove.x))
        let y = max(-1, min(1, stickMove.y + keyMove.y))
        bridge.move(x: x, y: y)
    }

    /// Arrow keys orbit the camera while held (Left/Right = yaw, Up/Down = pitch).
    private func applyKeyboardLook(delta: Float) {
        guard booted, !heldKeys.isEmpty else { return }
        var yaw: Float = 0
        var pitch: Float = 0
        if heldKeys.contains(.keyboardLeftArrow) { yaw += 1 }
        if heldKeys.contains(.keyboardRightArrow) { yaw -= 1 }
        if heldKeys.contains(.keyboardUpArrow) { pitch += 1 }
        if heldKeys.contains(.keyboardDownArrow) { pitch -= 1 }
        guard yaw != 0 || pitch != 0 else { return }
        bridge.cameraLook(deltaYaw: yaw * 100 * delta, deltaPitch: pitch * 65 * delta)
    }

    // MARK: - Frame

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {
        guard size.width > 0, size.height > 0 else { return }
        bridge.resize(width: Int32(size.width), height: Int32(size.height))
    }

    func draw(in view: MTKView) {
        // Keep at most one frame in flight: if the GPU is still working on the
        // previous frame (slow simulator or heavy scene), skip this tick instead
        // of blocking the main thread in currentDrawable, which would starve
        // touch, lifecycle and accessibility events.
        if gpuFrameInFlight { return }
        let now = CACurrentMediaTime()
        var delta = Float(now - lastFrameTime)
        lastFrameTime = now
        if delta <= 0 { delta = 1.0 / 60.0 }
        if delta > 0.1 { delta = 0.1 }

        if booted {
            applyKeyboardLook(delta: delta)
            GamepadBridge.shared.pumpToCore()
            bridge.tick(delta: delta)
            if !loggedFirstTick {
                loggedFirstTick = true
                AppLog.shared.info("First tick OK playSeconds=\(bridge.playSeconds) "
                    + "error=\(bridge.lastError)")
            }
            audio.pumpFromCore()
            if !loggedFirstAudio {
                loggedFirstAudio = true
                AppLog.shared.info("First audio pump OK")
            }
            pumpCloud(now: now)
            pendingFrame = bridge.frame()
            if !loggedFirstFrame, let frame = pendingFrame {
                loggedFirstFrame = true
                AppLog.shared.info("First frame snapshot OK opaque=\(frame.opaqueCount) "
                    + "translucent=\(frame.translucentCount) additive=\(frame.additiveCount)")
            }
            let bridgeError = bridge.lastError
            if !bridgeError.isEmpty, bridgeError != lastLoggedBridgeError {
                lastLoggedBridgeError = bridgeError
                AppLog.shared.error("Core reported: \(bridgeError)")
            }
        }

        if booted && !loggedFirstDraw {
            loggedFirstDraw = true
            AppLog.shared.info("First draw: requesting drawable (bounds "
                + "\(view.bounds.width)x\(view.bounds.height) drawable "
                + "\(view.drawableSize.width)x\(view.drawableSize.height))")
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
                if !loggedFirstEncode {
                    loggedFirstEncode = true
                    AppLog.shared.info("First Metal encode OK")
                }
            }
            encoder.endEncoding()
        }
        gpuFrameInFlight = true
        commandBuffer.addCompletedHandler { [weak self] _ in
            DispatchQueue.main.async { self?.gpuFrameInFlight = false }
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

    /// Builds the GPU scene block from the frame snapshot's camera.
    private func buildScene(_ frame: FrameSnapshot) -> SceneUniforms {
        var scene = SceneUniforms()
        scene.viewProj = frame.viewProjection
        scene.invViewProj = simd_inverse(frame.viewProjection)

        let camera = frame.camera
        scene.eye = SIMD4<Float>(camera.pos.0, camera.pos.1, camera.pos.2, camera.time)
        scene.sun = SIMD4<Float>(camera.sunDir.0, camera.sunDir.1, camera.sunDir.2,
                                 camera.sunIntensity)
        scene.sunColor = SIMD4<Float>(camera.sunColor.0, camera.sunColor.1,
                                      camera.sunColor.2, camera.ambient)
        scene.fog = SIMD4<Float>(camera.fogColor.0, camera.fogColor.1,
                                 camera.fogColor.2, camera.fogDensity)
        scene.post = SIMD4<Float>(camera.exposure, camera.shake,
                                  frame.hud.playerX, frame.hud.playerZ)
        return scene
    }

    private func refreshUI(frame: FrameSnapshot, viewProj: simd_float4x4) {
        let first = !loggedFirstHud
        lastHud = frame.hud
        hud.update(hud: frame.hud)
        if first { AppLog.shared.info("HUD update OK") }

        let events = bridge.popEvents(limit: 4)
        if first { AppLog.shared.info("Event pop OK count=\(events.count)") }
        for event in events {
            hud.show(event: event)
        }

        let size = CGSize(width: max(1, view.bounds.width),
                          height: max(1, view.bounds.height))
        hud.show(damage: frame.damageNumbers, viewProj: viewProj, size: size)
        if first {
            loggedFirstHud = true
            AppLog.shared.info("First HUD refresh complete")
        }
    }
}

// MARK: - Class select

/// UIScrollView whose default touch-cancellation rule still lets a drag scroll
/// when it starts on a UIControl (a class card). UIKit's default
/// `touchesShouldCancel(in:)` returns false for controls, which would leave the
/// grid pinned to the top because every card fills the grid.
private final class ClassScrollView: UIScrollView {
    override func touchesShouldCancel(in view: UIView) -> Bool {
        return view is UIControl || super.touchesShouldCancel(in: view)
    }
}

/// Shown on first launch so the player picks the hero the campaign is built
/// around. Choosing one boots the core with that class.
final class ClassSelectView: UIView, UIScrollViewDelegate {
    var onSelect: ((Int32) -> Void)?

    private struct Entry {
        let id: Int32
        let name: String
        let tagline: String
        let resource: String
        let tint: UIColor
    }

    private final class ClassCard: UIControl {
        private let accentBar = UIView()
        private let nameLabel = UILabel()
        private let taglineLabel = UILabel()
        private let resourceLabel = UILabel()

        init(entry: Entry) {
            super.init(frame: .zero)
            backgroundColor = Theme.panel
            layer.cornerRadius = 10
            layer.borderWidth = 1
            layer.borderColor = Theme.stone.cgColor
            clipsToBounds = true

            accentBar.backgroundColor = entry.tint
            accentBar.isUserInteractionEnabled = false
            addSubview(accentBar)

            nameLabel.text = entry.name.uppercased()
            nameLabel.font = Theme.display(17)
            nameLabel.textColor = Theme.textPrimary
            nameLabel.adjustsFontSizeToFitWidth = true
            nameLabel.minimumScaleFactor = 0.7
            nameLabel.isUserInteractionEnabled = false
            addSubview(nameLabel)

            taglineLabel.text = entry.tagline
            taglineLabel.font = Theme.body(12)
            taglineLabel.textColor = Theme.textSecondary
            taglineLabel.numberOfLines = 2
            taglineLabel.isUserInteractionEnabled = false
            addSubview(taglineLabel)

            resourceLabel.text = entry.resource.uppercased()
            resourceLabel.font = Theme.mono(10)
            resourceLabel.textColor = entry.tint
            resourceLabel.isUserInteractionEnabled = false
            addSubview(resourceLabel)

            isAccessibilityElement = true
            accessibilityTraits = .button
            accessibilityIdentifier = "class-card-\(entry.id)"
            accessibilityLabel = "\(entry.name), \(entry.tagline), \(entry.resource)"
        }

        required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

        override var isHighlighted: Bool {
            didSet {
                alpha = isHighlighted ? 0.65 : 1
                transform = isHighlighted
                    ? CGAffineTransform(scaleX: 0.97, y: 0.97)
                    : .identity
            }
        }

        override func layoutSubviews() {
            super.layoutSubviews()
            accentBar.frame = CGRect(x: 0, y: 0, width: 4, height: bounds.height)
            let left: CGFloat = 16
            let width = max(0, bounds.width - left - 10)
            nameLabel.frame = CGRect(x: left, y: 9, width: width, height: 22)
            taglineLabel.frame = CGRect(x: left, y: 31, width: width, height: 32)
            resourceLabel.frame = CGRect(x: left, y: bounds.height - 24,
                                         width: width, height: 14)
        }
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

    private let scrollView = ClassScrollView()
    private let titleLabel = UILabel()
    private let subtitleLabel = UILabel()
    private var cards: [ClassCard] = []
    private var lastLayoutKey = ""
    private var lastScrollLog: CGFloat = -1000

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = Theme.void

        scrollView.backgroundColor = .clear
        scrollView.alwaysBounceVertical = true
        scrollView.showsVerticalScrollIndicator = true
        scrollView.indicatorStyle = .white
        scrollView.contentInsetAdjustmentBehavior = .never
        scrollView.delaysContentTouches = false
        scrollView.canCancelContentTouches = true
        scrollView.accessibilityIdentifier = "class-select-scroll"
        scrollView.delegate = self
        addSubview(scrollView)

        titleLabel.text = "CHOOSE YOUR HERO"
        titleLabel.textColor = Theme.goldBright
        titleLabel.textAlignment = .center
        titleLabel.numberOfLines = 1
        titleLabel.adjustsFontSizeToFitWidth = true
        titleLabel.minimumScaleFactor = 0.7
        scrollView.addSubview(titleLabel)

        subtitleLabel.text = "Choose the hero who will walk the five realms · Scroll for all twelve"
        subtitleLabel.font = Theme.body(14)
        subtitleLabel.textColor = Theme.textSecondary
        subtitleLabel.textAlignment = .center
        subtitleLabel.numberOfLines = 2
        scrollView.addSubview(subtitleLabel)

        for entry in entries {
            let card = ClassCard(entry: entry)
            card.tag = Int(entry.id)
            card.addTarget(self, action: #selector(chosen(_:)), for: .touchUpInside)
            scrollView.addSubview(card)
            cards.append(card)
        }
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func safeAreaInsetsDidChange() {
        super.safeAreaInsetsDidChange()
        setNeedsLayout()
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        scrollView.frame = bounds

        let insets = safeAreaInsets
        let side = max(20, max(insets.left, insets.right) + 14)
        let compact = bounds.height < 460
        let top = compact ? max(8, insets.top + 6) : max(12, insets.top + 8)
        let bottom = compact ? max(10, insets.bottom + 8) : max(16, insets.bottom + 10)
        let usable = max(200, bounds.width - side * 2)

        let columns: Int
        if usable >= 680 {
            columns = 4
        } else if usable >= 460 {
            columns = 3
        } else {
            columns = 2
        }

        titleLabel.font = Theme.display(compact ? 24 : 31)
        subtitleLabel.font = Theme.body(compact ? 13 : 15)
        let titleHeight: CGFloat = compact ? 26 : 34
        let subtitleHeight: CGFloat = compact ? 16 : 20
        titleLabel.frame = CGRect(x: side, y: top, width: usable, height: titleHeight)
        subtitleLabel.frame = CGRect(x: side, y: titleLabel.frame.maxY + (compact ? 1 : 2),
                                     width: usable, height: subtitleHeight)

        let gap: CGFloat = compact ? 8 : 12
        let cardHeight: CGFloat = compact ? 92 : 110
        let cardWidth = floor((usable - CGFloat(columns - 1) * gap) / CGFloat(columns))
        let gridTop = subtitleLabel.frame.maxY + (compact ? 8 : 16)
        let rows = (cards.count + columns - 1) / columns

        for (index, card) in cards.enumerated() {
            let column = index % columns
            let row = index / columns
            let x = side + CGFloat(column) * (cardWidth + gap)
            let y = gridTop + CGFloat(row) * (cardHeight + gap)
            card.frame = CGRect(x: x, y: y, width: cardWidth, height: cardHeight)
        }

        let contentHeight = gridTop + CGFloat(rows) * cardHeight
            + CGFloat(max(0, rows - 1)) * gap + bottom
        scrollView.contentSize = CGSize(width: bounds.width,
                                        height: max(bounds.height, contentHeight))
        scrollView.verticalScrollIndicatorInsets = UIEdgeInsets(top: insets.top, left: 0,
                                                                 bottom: insets.bottom, right: 0)
        let key = "\(Int(bounds.width))x\(Int(bounds.height)) cols=\(columns) rows=\(rows) content=\(Int(contentHeight))"
        if key != lastLayoutKey {
            lastLayoutKey = key
            AppLog.shared.info("Class select layout \(key)")
        }
    }

    func scrollViewDidScroll(_ scrollView: UIScrollView) {
        let y = scrollView.contentOffset.y
        guard abs(y - lastScrollLog) >= 20 else { return }
        lastScrollLog = y
        AppLog.shared.info(String(format: "Class select scroll y=%.1f content=%.1f visible=%.1f",
                                  Double(y), Double(scrollView.contentSize.height), Double(bounds.height)))
    }

    @objc private func chosen(_ sender: UIControl) {
        AppLog.shared.info("Class card tapped: id=\(sender.tag)")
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
        titleLabel.adjustsFontSizeToFitWidth = true
        titleLabel.minimumScaleFactor = 0.6
        titleLabel.lineBreakMode = .byClipping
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
        offlineButton.setTitle("PLAY OFFLINE", for: .normal)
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
        let compact = bounds.height < 460

        titleLabel.font = Theme.display(compact ? 24 : 30)
        blurbLabel.font = Theme.body(compact ? 13.5 : 15)
        let fieldHeight: CGFloat = compact ? 40 : 46
        let fieldGap: CGFloat = compact ? 7 : 10
        let buttonGap: CGFloat = compact ? 8 : 10
        let primaryHeight: CGFloat = compact ? 42 : 48
        let switchHeight: CGFloat = compact ? 34 : 38
        let offlineHeight: CGFloat = compact ? 42 : 46
        let statusHeight: CGFloat = compact ? 34 : 40
        let serverHeight: CGFloat = compact ? 34 : 40
        let titleHeight: CGFloat = compact ? 32 : 46
        let blurbHeight: CGFloat = compact ? 82 : 90

        if usable >= 560 {
            // Landscape phones are short: title/lore left, form right.
            let columnGap: CGFloat = compact ? 24 : 28
            let leftWidth = floor(usable * (compact ? 0.42 : 0.36))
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
