// ============================================================================
// Dionite — Hunting journal.
//
// The quarry catalogue as the player sees it: habitat, behaviour, level gate,
// per-quarry attempts/defeats and the trophy/material it yields, with TRACK and
// AMBUSH actions. While a stalk is running the sheet shows its progress and a
// STRIKE button once the quarry is in range. Trophies and materials can be sold
// for gold from the footer.
// ============================================================================
import UIKit

final class HuntJournal: UIView {

    private let bridge: DioniteBridge

    private let card = UIView()
    private let titleLabel = UILabel()
    private let stashLabel = UILabel()
    private let statusLabel = UILabel()
    private let statusBar = UIView()
    private let statusFill = UIView()
    private let closeButton = UIButton(type: .system)
    private let sellTrophies = UIButton(type: .system)
    private let sellMaterials = UIButton(type: .system)
    private let scroll = UIScrollView()
    private var rows: [UIView] = []
    private var refreshTimer: Timer?

    private let rowHeight: CGFloat = 92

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
        refreshTimer = Timer.scheduledTimer(withTimeInterval: 0.35, repeats: true) { [weak self] _ in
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

        titleLabel.text = "HUNTING JOURNAL"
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

        for button in [sellTrophies, sellMaterials] {
            button.titleLabel?.font = Theme.display(11)
            button.setTitleColor(Theme.goldBright, for: .normal)
            button.layer.borderWidth = 1
            button.layer.borderColor = Theme.gold.withAlphaComponent(0.6).cgColor
            button.layer.cornerRadius = 4
            card.addSubview(button)
        }
        sellTrophies.setTitle("SELL TROPHIES", for: .normal)
        sellMaterials.setTitle("SELL MATERIALS", for: .normal)
        sellTrophies.addTarget(self, action: #selector(sellTrophiesTapped), for: .touchUpInside)
        sellMaterials.addTarget(self, action: #selector(sellMaterialsTapped), for: .touchUpInside)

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
        stashLabel.frame = CGRect(x: pad, y: 40, width: card.bounds.width - pad * 2 - 220, height: 16)
        sellTrophies.frame = CGRect(x: card.bounds.width - 208, y: 38, width: 96, height: 24)
        sellMaterials.frame = CGRect(x: card.bounds.width - 106, y: 38, width: 96, height: 24)
        statusLabel.frame = CGRect(x: pad, y: 58, width: card.bounds.width - pad * 2, height: 16)
        statusBar.frame = CGRect(x: pad, y: 78, width: card.bounds.width - pad * 2, height: 6)
        statusFill.frame = CGRect(x: 0, y: 0,
                                  width: statusBar.bounds.width * CGFloat(bridge.huntProgress),
                                  height: 6)
        scroll.frame = CGRect(x: pad, y: 92,
                              width: card.bounds.width - pad * 2,
                              height: card.bounds.height - 92 - pad)
        layoutRows()
    }

    private func layoutRows() {
        let width = scroll.bounds.width
        var y: CGFloat = 0
        for row in rows {
            row.frame = CGRect(x: 0, y: y, width: width, height: rowHeight)
            y += rowHeight + 6
        }
        scroll.contentSize = CGSize(width: width, height: max(0, y))
    }

    // MARK: Content

    private func reload() {
        for row in rows { row.removeFromSuperview() }
        rows.removeAll()

        let count = bridge.huntCount
        for index in 0..<count {
            guard let info = bridge.huntInfo(index) else { continue }
            rows.append(makeRow(index: index, info: info))
        }
        for row in rows { scroll.addSubview(row) }
        refreshLive()
        setNeedsLayout()
    }

    private func refreshLive() {
        let trophies = bridge.huntTrophyUnits
        let materials = bridge.huntMaterialUnits
        stashLabel.text = "Trophies \(trophies)  ·  Materials \(materials)  ·  gold \(bridge.hud.gold)"

        let phase = bridge.huntPhase
        let near = bridge.huntNearTracks
        switch phase {
        case 1, 2:
            statusLabel.text = "Stalking…  \(Int(bridge.huntProgress * 100))%"
            statusBar.isHidden = false
        case 3:
            statusLabel.text = "In range — strike now"
            statusBar.isHidden = false
        case 4:
            statusLabel.text = "Clean kill — trophy and materials collected"
            statusBar.isHidden = true
        case 5:
            statusLabel.text = "The quarry escaped"
            statusBar.isHidden = true
        case 6:
            statusLabel.text = "The quarry turned on you"
            statusBar.isHidden = true
        default:
            statusLabel.text = near ? "Fresh tracks nearby — begin a hunt"
                                   : "Find tracks in the world to begin a hunt"
            statusBar.isHidden = true
        }
        statusLabel.textColor = phase == 6 ? Theme.danger : Theme.goldBright
        setNeedsLayout()
    }

    private func makeRow(index: Int32, info: DIHuntInfo) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 7
        row.layer.borderWidth = 1
        row.layer.borderColor = Theme.rarity(info.rarity).withAlphaComponent(0.45).cgColor

        let name = UILabel(frame: CGRect(x: 12, y: 6, width: 260, height: 20))
        name.font = Theme.display(15)
        name.textColor = Theme.rarity(info.rarity)
        name.text = cString(info.name, capacity: 32)
        row.addSubview(name)

        let detail = UILabel(frame: CGRect(x: 12, y: 26, width: 300, height: 16))
        detail.font = Theme.body(11)
        detail.textColor = Theme.textSecondary
        detail.text = "\(cString(info.family, capacity: 20)) · \(cString(info.habitat, capacity: 24))"
            + " · \(cString(info.behaviour, capacity: 20)) · Lv \(info.levelReq)"
        row.addSubview(detail)

        let progress = UILabel(frame: CGRect(x: 12, y: 44, width: 300, height: 16))
        progress.font = Theme.body(10)
        progress.textColor = Theme.textMuted
        progress.text = "Seen \(info.discovered) · Attempts \(info.attempts) · Defeats \(info.defeats)"
            + "  —  \(cString(info.trophyName, capacity: 32)) (\(info.trophyValue)g)"
            + " · \(cString(info.materialName, capacity: 32)) x\(info.materialCount)"
        row.addSubview(progress)

        let held = UILabel(frame: CGRect(x: 12, y: 62, width: 300, height: 16))
        held.font = Theme.body(10)
        held.textColor = Theme.textSecondary
        held.text = "Held: \(info.trophiesHeld) trophy · \(info.materialsHeld) material"
        row.addSubview(held)

        let track = actionButton(title: "TRACK", colour: Theme.goldBright, index: index)
        track.frame = CGRect(x: row.bounds.width - 172, y: 14, width: 76, height: 28)
        track.addTarget(self, action: #selector(trackTapped(_:)), for: .touchUpInside)
        row.addSubview(track)

        let ambush = actionButton(title: "AMBUSH", colour: Theme.danger, index: index)
        ambush.frame = CGRect(x: row.bounds.width - 90, y: 14, width: 76, height: 28)
        ambush.addTarget(self, action: #selector(ambushTapped(_:)), for: .touchUpInside)
        row.addSubview(ambush)

        let busy = bridge.huntPhase != 0 && bridge.huntPhase != 4
            && bridge.huntPhase != 5 && bridge.huntPhase != 6
        track.isEnabled = !busy && info.levelReq <= Int(bridge.hud.level)
        ambush.isEnabled = track.isEnabled
        track.alpha = track.isEnabled ? 1 : 0.4
        ambush.alpha = ambush.isEnabled ? 1 : 0.4

        return row
    }

    private func actionButton(title: String, colour: UIColor, index: Int32) -> UIButton {
        let button = UIButton(type: .system)
        button.setTitle(title, for: .normal)
        button.titleLabel?.font = Theme.display(11)
        button.setTitleColor(Theme.void, for: .normal)
        button.backgroundColor = colour
        button.layer.cornerRadius = 4
        button.tag = Int(index)
        button.autoresizingMask = [.flexibleLeftMargin]
        return button
    }

    // MARK: Actions

    @objc private func trackTapped(_ sender: UIButton) {
        bridge.huntBegin(Int32(sender.tag), ambush: false)
        reload()
    }

    @objc private func ambushTapped(_ sender: UIButton) {
        bridge.huntBegin(Int32(sender.tag), ambush: true)
        reload()
    }

    @objc private func sellTrophiesTapped() {
        bridge.huntSellTrophies()
        reload()
    }

    @objc private func sellMaterialsTapped() {
        bridge.huntSellMaterials()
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
