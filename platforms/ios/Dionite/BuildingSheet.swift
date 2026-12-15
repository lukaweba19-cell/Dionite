// ============================================================================
// Dionite — Construction sheet.
//
// What already stands on this level, then the catalogue with real costs drawn
// from the gathering pack plus gold. PLACE is gated by the core (level, region,
// per-level limit and affordability), so a disabled button always has a reason
// the toast will name if tapped through another path.
// ============================================================================
import UIKit

final class BuildingSheet: UIView {

    private let bridge: DioniteBridge

    private let card = UIView()
    private let titleLabel = UILabel()
    private let stashLabel = UILabel()
    private let statusLabel = UILabel()
    private let statusBar = UIView()
    private let statusFill = UIView()
    private let closeButton = UIButton(type: .system)
    private let collectButton = UIButton(type: .system)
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
        refreshTimer = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: true) { [weak self] _ in
            self?.refreshLive()
        }
    }

    // MARK: Build

    private func build() {
        card.backgroundColor = Theme.panel
        card.layer.cornerRadius = 10
        card.layer.borderWidth = 1
        card.layer.borderColor = Theme.gold.withAlphaComponent(0.5).cgColor
        addSubview(card)

        titleLabel.text = "CONSTRUCTION"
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

        collectButton.setTitle("COLLECT", for: .normal)
        collectButton.titleLabel?.font = Theme.display(11)
        collectButton.setTitleColor(Theme.goldBright, for: .normal)
        collectButton.layer.borderWidth = 1
        collectButton.layer.borderColor = Theme.gold.withAlphaComponent(0.6).cgColor
        collectButton.layer.cornerRadius = 4
        collectButton.addTarget(self, action: #selector(collectTapped), for: .touchUpInside)
        card.addSubview(collectButton)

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
        stashLabel.frame = CGRect(x: pad, y: 40, width: card.bounds.width - pad * 2 - 100, height: 16)
        collectButton.frame = CGRect(x: card.bounds.width - 100, y: 38, width: 84, height: 24)
        statusLabel.frame = CGRect(x: pad, y: 58, width: card.bounds.width - pad * 2, height: 16)
        statusBar.frame = CGRect(x: pad, y: 78, width: card.bounds.width - pad * 2, height: 6)
        statusFill.frame = CGRect(x: 0, y: 0,
                                  width: statusBar.bounds.width * CGFloat(bridge.buildProgress),
                                  height: 6)
        scroll.frame = CGRect(x: pad, y: 92,
                              width: card.bounds.width - pad * 2,
                              height: card.bounds.height - 92 - pad)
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

    // MARK: Content

    private func reload() {
        for (row, _) in rows { row.removeFromSuperview() }
        rows.removeAll()

        addSection("STANDING ON THIS LEVEL")
        var standing = 0
        for index in 0..<bridge.buildCount {
            guard let info = bridge.buildInfo(index), info.placedHere > 0 else { continue }
            add(row: makePlacedRow(info: info), height: 44)
            standing += 1
        }
        if standing == 0 { addNote("Nothing built here yet.") }

        addSection("CATALOGUE")
        for index in 0..<bridge.buildCount {
            guard let info = bridge.buildInfo(index) else { continue }
            add(row: makeCatalogueRow(index: index, info: info), height: 78)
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
        add(row: label, height: 18)
    }

    private func addNote(_ text: String) {
        let label = UILabel()
        label.font = Theme.body(11)
        label.textColor = Theme.textMuted
        label.text = text
        add(row: label, height: 20)
    }

    private func add(row: UIView, height: CGFloat) {
        rows.append((row, height))
    }

    private func makePlacedRow(info: DIStructureInfo) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 6
        row.layer.borderWidth = 1
        row.layer.borderColor = Theme.gold.withAlphaComponent(0.3).cgColor

        let name = UILabel(frame: CGRect(x: 10, y: 6, width: 240, height: 18))
        name.font = Theme.display(13)
        name.textColor = Theme.textPrimary
        name.text = cString(info.name, capacity: 32)
        row.addSubview(name)

        let detail = UILabel(frame: CGRect(x: 10, y: 24, width: 320, height: 16))
        detail.font = Theme.body(10)
        detail.textColor = Theme.textSecondary
        var text = "\(info.completeHere) complete"
        if info.buildingHere > 0 { text += " · \(info.buildingHere) raising" }
        if info.maxPerLevel > 1 { text += " · limit \(info.maxPerLevel)" }
        detail.text = text
        row.addSubview(detail)
        return row
    }

    private func makeCatalogueRow(index: Int32, info: DIStructureInfo) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 7
        row.layer.borderWidth = 1
        row.layer.borderColor = Theme.gold.withAlphaComponent(0.25).cgColor

        let name = UILabel(frame: CGRect(x: 10, y: 6, width: 260, height: 18))
        name.font = Theme.display(14)
        name.textColor = Theme.goldBright
        name.text = cString(info.name, capacity: 32)
        row.addSubview(name)

        let category = UILabel(frame: CGRect(x: 10, y: 25, width: 300, height: 14))
        category.font = Theme.body(10)
        category.textColor = Theme.textMuted
        let buildSeconds = max(1, info.buildMs / 1000)
        category.text = "\(cString(info.category, capacity: 16)) · Lv \(info.levelReq)"
            + " · \(buildSeconds)s build"
            + (info.region >= 0 ? " · region \(info.region)" : "")
            + " · \(info.placedHere)/\(info.maxPerLevel) here"
        row.addSubview(category)

        let perk = UILabel(frame: CGRect(x: 10, y: 40, width: 340, height: 14))
        perk.font = Theme.body(10)
        perk.textColor = Theme.textSecondary
        perk.text = cString(info.perk, capacity: 96)
        row.addSubview(perk)

        let cost = UILabel(frame: CGRect(x: 10, y: 56, width: 380, height: 14))
        cost.font = Theme.body(10)
        cost.textColor = Theme.gold.withAlphaComponent(0.9)
        cost.text = cString(info.costText, capacity: 128)
        row.addSubview(cost)

        let place = UIButton(type: .system)
        place.setTitle("PLACE", for: .normal)
        place.titleLabel?.font = Theme.display(11)
        place.setTitleColor(Theme.void, for: .normal)
        place.backgroundColor = Theme.goldBright
        place.layer.cornerRadius = 4
        place.tag = Int(index)
        place.frame = CGRect(x: row.bounds.width - 92, y: 22, width: 84, height: 32)
        place.autoresizingMask = [.flexibleLeftMargin]
        place.addTarget(self, action: #selector(placeTapped(_:)), for: .touchUpInside)
        let can = bridge.buildCan(index)
        place.isEnabled = can
        place.alpha = can ? 1 : 0.4
        row.addSubview(place)
        return row
    }

    private func refreshLive() {
        stashLabel.text = "gold \(bridge.hud.gold)  ·  \(bridge.gatherResourceUnits) resources"
            + "  ·  \(bridge.buildPlaced) built"
        let phase = bridge.buildPhase
        switch phase {
        case 1:
            statusLabel.text = "Raising…  \(Int(bridge.buildProgress * 100))%"
            statusBar.isHidden = false
        case 2:
            statusLabel.text = "Construction complete"
            statusBar.isHidden = true
        case 3:
            statusLabel.text = "Cannot build that yet"
            statusBar.isHidden = true
        default:
            statusLabel.text = "Pay with gathered resources and gold"
            statusBar.isHidden = true
        }
        statusLabel.textColor = phase == 3 ? Theme.danger : Theme.goldBright
        collectButton.isEnabled = true
        setNeedsLayout()
    }

    // MARK: Actions

    @objc private func placeTapped(_ sender: UIButton) {
        bridge.buildPlace(Int32(sender.tag))
        reload()
    }

    @objc private func collectTapped() {
        bridge.buildCollectIncome()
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
