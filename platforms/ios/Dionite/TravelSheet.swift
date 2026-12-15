// ============================================================================
// Dionite — Travel sheet.
//
// Owned rides and the catalogue, then the unlocked regions you can ride to.
// Travel spends stamina and takes time scaled by the selected vehicle; the
// sheet shows the trip in progress and the destination list reflects the same
// gates the core enforces.
// ============================================================================
import UIKit

final class TravelSheet: UIView {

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

        titleLabel.text = "TRAVEL"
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
        card.addSubview(statusLabel)

        statusBar.backgroundColor = UIColor(white: 1, alpha: 0.12)
        statusBar.layer.cornerRadius = 3
        statusBar.clipsToBounds = true
        statusBar.isHidden = true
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
        let width = min(bounds.width - 24, 620)
        card.frame = CGRect(x: (bounds.width - width) / 2, y: 40,
                            width: width, height: bounds.height - 80)
        let pad: CGFloat = 16
        titleLabel.frame = CGRect(x: pad, y: 12, width: card.bounds.width - 90, height: 26)
        closeButton.frame = CGRect(x: card.bounds.width - 52, y: 8, width: 40, height: 36)
        stashLabel.frame = CGRect(x: pad, y: 40, width: card.bounds.width - pad * 2, height: 16)
        statusLabel.frame = CGRect(x: pad, y: 58, width: card.bounds.width - pad * 2, height: 16)
        statusBar.frame = CGRect(x: pad, y: 80, width: card.bounds.width - pad * 2, height: 6)
        statusFill.frame = CGRect(x: 0, y: 0,
                                  width: statusBar.bounds.width * CGFloat(bridge.travelProgress),
                                  height: 6)
        scroll.frame = CGRect(x: pad, y: 94,
                              width: card.bounds.width - pad * 2,
                              height: card.bounds.height - 94 - pad)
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

        addSection("RIDES")
        for index in 0..<bridge.vehicleCount {
            guard let info = bridge.vehicleInfo(index) else { continue }
            add(row: makeVehicleRow(index: index, info: info), height: 74)
        }

        addSection("DESTINATIONS")
        for region in 0..<bridge.regionCount {
            add(row: makeDestinationRow(region: region), height: 44)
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

    private func add(row: UIView, height: CGFloat) {
        rows.append((row, height))
    }

    private func makeVehicleRow(index: Int32, info: DIVehicleInfo) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 7
        row.layer.borderWidth = 1
        row.layer.borderColor = (info.selected != 0 ? Theme.goldBright : Theme.gold)
            .withAlphaComponent(info.selected != 0 ? 0.8 : 0.25).cgColor

        let name = UILabel(frame: CGRect(x: 10, y: 6, width: 260, height: 18))
        name.font = Theme.display(14)
        name.textColor = info.owned != 0 ? Theme.goldBright : Theme.textPrimary
        name.text = cString(info.name, capacity: 32)
        row.addSubview(name)

        let detail = UILabel(frame: CGRect(x: 10, y: 24, width: 300, height: 14))
        detail.font = Theme.body(10)
        detail.textColor = Theme.textMuted
        detail.text = "\(cString(info.category, capacity: 16)) · Lv \(info.levelReq)"
            + (info.region >= 0 ? " · sold in region \(info.region)" : "")
        row.addSubview(detail)

        let effect = UILabel(frame: CGRect(x: 10, y: 38, width: 380, height: 14))
        effect.font = Theme.body(10)
        effect.textColor = Theme.textSecondary
        effect.text = cString(info.description, capacity: 112)
        row.addSubview(effect)

        let cost = UILabel(frame: CGRect(x: 10, y: 54, width: 200, height: 14))
        cost.font = Theme.body(10)
        cost.textColor = Theme.gold
        cost.text = info.owned != 0 ? "owned" : "\(info.goldCost) gold"
        row.addSubview(cost)

        let action = UIButton(type: .system)
        action.titleLabel?.font = Theme.display(11)
        action.layer.cornerRadius = 4
        action.tag = Int(index)
        action.frame = CGRect(x: row.bounds.width - 96, y: 20, width: 88, height: 32)
        action.autoresizingMask = [.flexibleLeftMargin]
        if info.owned != 0 {
            action.setTitle(info.selected != 0 ? "SELECTED" : "RIDE", for: .normal)
            action.setTitleColor(Theme.void, for: .normal)
            action.backgroundColor = info.selected != 0 ? Theme.stone : Theme.goldBright
            action.isEnabled = info.selected == 0
            action.alpha = info.selected != 0 ? 0.6 : 1
            action.addTarget(self, action: #selector(selectTapped(_:)), for: .touchUpInside)
        } else {
            action.setTitle("BUY", for: .normal)
            action.setTitleColor(Theme.void, for: .normal)
            action.backgroundColor = Theme.gold
            let can = bridge.vehicleCanBuy(index)
            action.isEnabled = can
            action.alpha = can ? 1 : 0.4
            action.addTarget(self, action: #selector(buyTapped(_:)), for: .touchUpInside)
        }
        row.addSubview(action)
        return row
    }

    private func makeDestinationRow(region: Int32) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 6

        let name = UILabel(frame: CGRect(x: 10, y: 12, width: 240, height: 18))
        name.font = Theme.display(13)
        let unlocked = region < bridge.unlockedRegions
        let current = region == bridge.hud.region
        name.textColor = unlocked ? Theme.textPrimary : Theme.textMuted
        let label = bridge.regionLabel(region)
        name.text = label.isEmpty ? "Region \(region + 1)" : label
        row.addSubview(name)

        let state = UILabel(frame: CGRect(x: 10, y: 28, width: 240, height: 12))
        state.font = Theme.body(9)
        state.textColor = Theme.textMuted
        state.text = current ? "you are here" : (unlocked ? "unlocked" : "sealed")
        row.addSubview(state)

        let action = UIButton(type: .system)
        action.setTitle("TRAVEL", for: .normal)
        action.titleLabel?.font = Theme.display(11)
        action.setTitleColor(Theme.void, for: .normal)
        action.backgroundColor = Theme.goldBright
        action.layer.cornerRadius = 4
        action.tag = Int(region)
        action.frame = CGRect(x: row.bounds.width - 96, y: 6, width: 88, height: 30)
        action.autoresizingMask = [.flexibleLeftMargin]
        let canTravel = unlocked && !current
            && bridge.vehicleSelected >= 0
            && bridge.travelPhase != 1
            && bridge.travelStamina >= 25
        action.isEnabled = canTravel
        action.alpha = canTravel ? 1 : 0.35
        action.addTarget(self, action: #selector(travelTapped(_:)), for: .touchUpInside)
        row.addSubview(action)
        return row
    }

    private func refreshLive() {
        let selected = bridge.vehicleSelected >= 0 ? bridge.vehicleInfo(bridge.vehicleSelected) : nil
        let ride = selected.map { cStringOptional($0.name) } ?? "none"
        stashLabel.text = "Riding: \(ride)  ·  stamina \(Int(bridge.travelStamina))/"
            + "\(Int(bridge.travelStaminaMax))  ·  gold \(bridge.hud.gold)"

        switch bridge.travelPhase {
        case 1:
            let destination = bridge.travelDestination
            let place = destination >= 0 ? bridge.regionLabel(destination) : "…"
            statusLabel.text = "Travelling to \(place)  ·  \(Int(bridge.travelProgress * 100))%"
            statusBar.isHidden = false
        case 2:
            statusLabel.text = "Arrived"
            statusBar.isHidden = true
        case 3:
            statusLabel.text = "That trip is not possible right now"
            statusBar.isHidden = true
        default:
            statusLabel.text = bridge.vehicleSelected >= 0
                ? "Choose a destination"
                : "Buy and select a ride to travel"
            statusBar.isHidden = true
        }
        setNeedsLayout()
    }

    private func cStringOptional<T>(_ value: T) -> String {
        cString(value, capacity: 32)
    }

    @objc private func buyTapped(_ sender: UIButton) {
        bridge.vehicleAcquire(Int32(sender.tag))
        reload()
    }

    @objc private func selectTapped(_ sender: UIButton) {
        bridge.vehicleSelect(Int32(sender.tag))
        reload()
    }

    @objc private func travelTapped(_ sender: UIButton) {
        bridge.travelBegin(Int32(sender.tag))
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
