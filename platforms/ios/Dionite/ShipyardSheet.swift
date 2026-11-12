// ============================================================================
// Dionite — Shipyard sheet.
//
// Two halves: the ship being built stage by stage out of gold and gathered
// resources, then the charted planets the finished ship can reach. Every name
// and every gate comes from the core through the ABI — Swift only lays it out.
// ============================================================================
import UIKit

final class ShipyardSheet: UIView {

    private let bridge: DioniteBridge

    private let card = UIView()
    private let titleLabel = UILabel()
    private let stashLabel = UILabel()
    private let statusLabel = UILabel()
    private let statusBar = UIView()
    private let statusFill = UIView()
    private let closeButton = UIButton(type: .system)
    private let scroll = UIScrollView()
    private var rows: [(UIView, CGFloat)] = []
    private var refreshTimer: Timer?

    init(bridge: DioniteBridge) {
        self.bridge = bridge
        super.init(frame: .zero)
        backgroundColor = UIColor(white: 0, alpha: 0.72)
        build()
        reload()
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    deinit { refreshTimer?.invalidate() }

    func present() {
        alpha = 0
        UIView.animate(withDuration: 0.18) { self.alpha = 1 }
        refreshTimer?.invalidate()
        refreshTimer = Timer.scheduledTimer(withTimeInterval: 0.4, repeats: true) { [weak self] _ in
            self?.refreshLive()
        }
    }

    private func build() {
        card.backgroundColor = Theme.panel
        card.layer.cornerRadius = 10
        card.layer.borderWidth = 1
        card.layer.borderColor = Theme.gold.withAlphaComponent(0.5).cgColor
        addSubview(card)

        titleLabel.text = "SHIPYARD"
        titleLabel.font = Theme.display(19)
        titleLabel.textColor = Theme.goldBright
        card.addSubview(titleLabel)

        closeButton.setTitle("✕", for: .normal)
        closeButton.titleLabel?.font = Theme.display(18)
        closeButton.setTitleColor(Theme.textSecondary, for: .normal)
        closeButton.addTarget(self, action: #selector(closeTapped), for: .touchUpInside)
        card.addSubview(closeButton)

        stashLabel.font = Theme.body(11)
        stashLabel.textColor = Theme.textSecondary
        card.addSubview(stashLabel)

        statusLabel.font = Theme.body(12)
        statusLabel.textColor = Theme.goldBright
        statusLabel.numberOfLines = 2
        card.addSubview(statusLabel)

        statusBar.backgroundColor = UIColor(white: 1, alpha: 0.12)
        statusBar.layer.cornerRadius = 3
        statusBar.clipsToBounds = true
        card.addSubview(statusBar)

        statusFill.backgroundColor = Theme.goldBright
        statusFill.layer.cornerRadius = 3
        statusBar.addSubview(statusFill)

        scroll.showsVerticalScrollIndicator = true
        scroll.alwaysBounceVertical = true
        card.addSubview(scroll)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let width = min(bounds.width - 24, 640)
        card.frame = CGRect(x: (bounds.width - width) / 2, y: 36,
                            width: width, height: bounds.height - 72)
        let pad: CGFloat = 16
        titleLabel.frame = CGRect(x: pad, y: 12, width: card.bounds.width - 90, height: 26)
        closeButton.frame = CGRect(x: card.bounds.width - 52, y: 8, width: 40, height: 36)
        stashLabel.frame = CGRect(x: pad, y: 40, width: card.bounds.width - pad * 2, height: 16)
        statusLabel.frame = CGRect(x: pad, y: 58, width: card.bounds.width - pad * 2, height: 32)
        statusBar.frame = CGRect(x: pad, y: 92, width: card.bounds.width - pad * 2, height: 6)
        statusFill.frame = CGRect(x: 0, y: 0,
                                  width: statusBar.bounds.width * CGFloat(bridge.shipProgress),
                                  height: 6)
        scroll.frame = CGRect(x: pad, y: 106,
                              width: card.bounds.width - pad * 2,
                              height: card.bounds.height - 106 - pad)
        layoutRows()
    }

    private func layoutRows() {
        let width = scroll.bounds.width
        var y: CGFloat = 0
        for (row, height) in rows {
            row.frame = CGRect(x: 0, y: y, width: width, height: height)
            y += height + 6
        }
        scroll.contentSize = CGSize(width: width, height: max(0, y))
    }

    private func reload() {
        for (row, _) in rows { row.removeFromSuperview() }
        rows.removeAll()

        addSection("CONSTRUCTION")
        for index in 0..<bridge.shipStageCount {
            guard let info = bridge.shipStageInfo(index) else { continue }
            add(row: makeStageRow(index: index, info: info), height: 76)
        }

        addSection("CHARTED PLANETS")
        for index in 0..<bridge.planetCount {
            guard let info = bridge.planetInfo(index) else { continue }
            add(row: makePlanetRow(index: index, info: info), height: 82)
        }

        for (row, _) in rows { scroll.addSubview(row) }
        refreshLive()
        setNeedsLayout()
    }

    private func addSection(_ title: String) {
        let label = UILabel()
        label.font = Theme.display(12)
        label.textColor = Theme.textMuted
        label.text = title
        rows.append((label, 18))
    }

    private func add(row: UIView, height: CGFloat) { rows.append((row, height)) }

    private func makeStageRow(index: Int32, info: DIShipStageInfo) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 7
        row.layer.borderWidth = 1
        row.layer.borderColor = (info.complete != 0 ? Theme.goldBright : Theme.gold)
            .withAlphaComponent(info.complete != 0 ? 0.8 : 0.25).cgColor

        let name = UILabel(frame: CGRect(x: 10, y: 6, width: 300, height: 18))
        name.font = Theme.display(14)
        name.textColor = info.complete != 0 ? Theme.goldBright : Theme.textPrimary
        name.text = "\(index + 1). \(cString(info.name, capacity: 32))"
        row.addSubview(name)

        let detail = UILabel(frame: CGRect(x: 10, y: 24, width: 400, height: 14))
        detail.font = Theme.body(10)
        detail.textColor = Theme.textMuted
        detail.text = "Lv \(info.levelReq) · \(info.buildSeconds)s install · "
            + cString(info.description, capacity: 112)
        row.addSubview(detail)

        let cost = UILabel(frame: CGRect(x: 10, y: 40, width: 420, height: 14))
        cost.font = Theme.body(10)
        cost.textColor = Theme.gold
        cost.text = cString(info.costText, capacity: 160)
        row.addSubview(cost)

        let state = UILabel(frame: CGRect(x: 10, y: 56, width: 300, height: 14))
        state.font = Theme.body(10)
        state.textColor = Theme.textMuted
        if info.complete != 0 {
            state.text = "installed"
        } else if info.building != 0 {
            state.text = "installing · \(Int(info.progress * 100))%"
        } else if info.isNext != 0 {
            state.text = info.canBuild != 0 ? "ready to install" : "not yet possible"
            state.textColor = info.canBuild != 0 ? Theme.goldBright : Theme.danger
        } else {
            state.text = "waiting on earlier stages"
        }
        row.addSubview(state)

        let action = UIButton(type: .system)
        action.setTitle("BUILD", for: .normal)
        action.titleLabel?.font = Theme.display(11)
        action.setTitleColor(Theme.void, for: .normal)
        action.backgroundColor = Theme.goldBright
        action.layer.cornerRadius = 4
        action.tag = Int(index)
        action.frame = CGRect(x: row.bounds.width - 96, y: 22, width: 88, height: 32)
        action.autoresizingMask = [.flexibleLeftMargin]
        let usable = info.isNext != 0 && info.canBuild != 0 && info.building == 0
        action.isEnabled = usable
        action.alpha = usable ? 1 : 0.35
        action.addTarget(self, action: #selector(buildTapped(_:)), for: .touchUpInside)
        row.addSubview(action)
        return row
    }

    private func makePlanetRow(index: Int32, info: DIPlanetInfo) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 7
        row.layer.borderWidth = 1
        row.layer.borderColor = (info.current != 0 ? Theme.goldBright : Theme.gold)
            .withAlphaComponent(info.current != 0 ? 0.8 : 0.25).cgColor

        let name = UILabel(frame: CGRect(x: 10, y: 6, width: 360, height: 18))
        name.font = Theme.display(14)
        name.textColor = Theme.textPrimary
        name.text = cString(info.name, capacity: 40)
        row.addSubview(name)

        let biome = UILabel(frame: CGRect(x: 10, y: 24, width: 420, height: 14))
        biome.font = Theme.body(10)
        biome.textColor = Theme.textMuted
        biome.text = "\(cString(info.biomeName, capacity: 24)) · danger \(info.difficulty)/10"
            + " · yield ×\(String(format: "%.2f", info.richness))"
            + " · \(cString(info.resourceName, capacity: 32))"
            + (info.hazard > 0 ? " · hazard \(String(format: "%.1f", info.hazard))/s" : " · safe air")
        row.addSubview(biome)

        let traits = UILabel(frame: CGRect(x: 10, y: 40, width: 460, height: 14))
        traits.font = Theme.body(10)
        traits.textColor = Theme.textSecondary
        traits.text = cString(info.traits, capacity: 112)
        row.addSubview(traits)

        let seed = UILabel(frame: CGRect(x: 10, y: 58, width: 260, height: 14))
        seed.font = Theme.body(9)
        seed.textColor = Theme.textMuted
        seed.text = "seed \(info.seed)"
        row.addSubview(seed)

        let action = UIButton(type: .system)
        action.titleLabel?.font = Theme.display(11)
        action.setTitleColor(Theme.void, for: .normal)
        action.layer.cornerRadius = 4
        action.tag = Int(index)
        action.frame = CGRect(x: row.bounds.width - 100, y: 24, width: 92, height: 32)
        action.autoresizingMask = [.flexibleLeftMargin]
        if info.current != 0 {
            action.setTitle("HERE", for: .normal)
            action.backgroundColor = Theme.stone
            action.isEnabled = false
            action.alpha = 0.7
        } else {
            action.setTitle("LAUNCH", for: .normal)
            action.backgroundColor = Theme.goldBright
            let canLaunch = info.reachable != 0 && bridge.travelPhase != 1
            action.isEnabled = canLaunch
            action.alpha = canLaunch ? 1 : 0.35
            action.addTarget(self, action: #selector(launchTapped(_:)), for: .touchUpInside)
        }
        row.addSubview(action)
        return row
    }

    private func refreshLive() {
        stashLabel.text = "gold \(bridge.hud.gold)  ·  stage \(bridge.shipStage)/"
            + "\(bridge.shipStageCount)  ·  stamina \(Int(bridge.travelStamina))/"
            + "\(Int(bridge.travelStaminaMax))"

        let status = bridge.shipStatusText
        statusLabel.text = status.isEmpty ? "The frame waits for parts" : status

        if bridge.shipBuilding {
            statusBar.isHidden = false
            statusFill.frame = CGRect(x: 0, y: 0,
                                      width: statusBar.bounds.width * CGFloat(bridge.shipProgress),
                                      height: 6)
        } else {
            statusBar.isHidden = bridge.shipReady
            statusFill.frame = CGRect(x: 0, y: 0,
                                      width: bridge.shipReady ? statusBar.bounds.width : 0,
                                      height: 6)
        }
    }

    @objc private func buildTapped(_ sender: UIButton) {
        bridge.shipBuild()
        reload()
    }

    @objc private func launchTapped(_ sender: UIButton) {
        bridge.spaceTravel(Int32(sender.tag))
        reload()
    }

    @objc private func closeTapped() {
        refreshTimer?.invalidate()
        UIView.animate(withDuration: 0.15, animations: { self.alpha = 0 }) { _ in
            self.removeFromSuperview()
        }
    }

    private func cString<T>(_ value: T, capacity: Int) -> String {
        var copy = value
        return withUnsafePointer(to: &copy) { pointer in
            pointer.withMemoryRebound(to: CChar.self, capacity: capacity) { chars in
                String(cString: chars)
            }
        }
    }
}
