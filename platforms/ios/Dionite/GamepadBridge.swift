// ============================================================================
// Dionite — GamepadBridge: GameController framework → core.
// Supports Xbox / PlayStation / MFi controllers via GCController.
//
// Mapping
//   Right trigger / A   fire
//   B                   dash
//   X, Y, LB, RB        ability slots 0-3
//   D-pad left / right  ability slots 4-5
//   D-pad up            interact (open chest / take portal)
//   D-pad down          potion
//   Left stick          move      Right stick  aim
//   Right trigger held  camera yaw with the right stick pressed
// ============================================================================
import Foundation
import GameController

final class GamepadBridge: NSObject {
    static let shared = GamepadBridge()
    private override init() {
        super.init()
    }

    private var controller: GCController?

    func start() {
        NotificationCenter.default.addObserver(self,
                                               selector: #selector(controllerConnected),
                                               name: .GCControllerDidConnect,
                                               object: nil)
        NotificationCenter.default.addObserver(self,
                                               selector: #selector(controllerDisconnected),
                                               name: .GCControllerDidDisconnect,
                                               object: nil)
        GCController.startWirelessControllerDiscovery {}
        if let first = GCController.controllers().first { attach(first) }
    }

    @objc private func controllerConnected(_ note: Notification) {
        if let connected = note.object as? GCController { attach(connected) }
    }

    @objc private func controllerDisconnected(_ note: Notification) {
        controller = nil
    }

    private func attach(_ controller: GCController) {
        self.controller = controller
        guard let pad = controller.extendedGamepad else { return }

        pad.buttonA.valueChangedHandler = { [weak self] _, _, pressed in
            self?.bridge.fire(pressed)
        }
        pad.buttonB.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.dash() }
        }
        pad.buttonX.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.ability(0) }
        }
        pad.buttonY.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.ability(1) }
        }
        pad.leftShoulder.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.ability(2) }
        }
        pad.rightShoulder.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.ability(3) }
        }
        pad.dpad.left.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.ability(4) }
        }
        pad.dpad.right.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.ability(5) }
        }
        pad.dpad.up.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.interact() }
        }
        pad.dpad.down.valueChangedHandler = { [weak self] _, _, pressed in
            if pressed { self?.bridge.usePotion() }
        }
    }

    private var bridge: DioniteBridge { return DioniteBridge.shared }

    func pumpToCore() {
        guard let pad = controller?.extendedGamepad else { return }
        bridge.move(x: pad.leftThumbstick.xAxis.value,
                    y: -pad.leftThumbstick.yAxis.value)
        bridge.aim(x: pad.rightThumbstick.xAxis.value,
                   y: -pad.rightThumbstick.yAxis.value)
        bridge.fire(pad.rightTrigger.isPressed || pad.buttonA.isPressed)
    }
}
