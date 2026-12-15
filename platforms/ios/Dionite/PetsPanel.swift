// ============================================================================
// Dionite — Companions panel.
//
// The pet catalogue as the player sees it: name, family, role, rarity, bond and
// the three passives, with adopt / summon / feed actions. Adopting spends gold
// and respects the level gate, so failures are reported by re-reading state
// (the row simply looks unchanged) rather than by a dismissible alert.
// ============================================================================
import UIKit

final class PetsPanel: UIView {

    private let bridge: DioniteBridge

    private let card = UIView()
    private let titleLabel = UILabel()
    private let summary = UILabel()
    private let closeButton = UIButton(type: .system)
    private let scroll = UIScrollView()
    private var rows: [UIView] = []

    private let rowHeight: CGFloat = 74

    init(bridge: DioniteBridge) {
        self.bridge = bridge
        super.init(frame: .zero)
        backgroundColor = UIColor(white: 0, alpha: 0.72)
        build()
        reload()
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    func present() {
        alpha = 0
        UIView.animate(withDuration: 0.18) { self.alpha = 1 }
    }

    // MARK: Build

    private func build() {
        card.backgroundColor = Theme.panel
        card.layer.cornerRadius = 10
        card.layer.borderWidth = 1
        card.layer.borderColor = Theme.gold.withAlphaComponent(0.5).cgColor
        addSubview(card)

        titleLabel.text = "COMPANIONS"
        titleLabel.font = Theme.display(20)
        titleLabel.textColor = Theme.goldBright
        card.addSubview(titleLabel)

        closeButton.setTitle("✕", for: .normal)
        closeButton.titleLabel?.font = Theme.display(18)
        closeButton.setTitleColor(Theme.textSecondary, for: .normal)
        closeButton.addTarget(self, action: #selector(closeTapped), for: .touchUpInside)
        card.addSubview(closeButton)

        summary.font = Theme.body(12)
        summary.textColor = Theme.textSecondary
        card.addSubview(summary)

        scroll.showsVerticalScrollIndicator = true
        scroll.alwaysBounceVertical = true
        card.addSubview(scroll)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let inset: CGFloat = 12
        let width = min(bounds.width - 24, 560)
        card.frame = CGRect(x: (bounds.width - width) / 2, y: inset * 4,
                            width: width, height: bounds.height - inset * 8)
        let pad: CGFloat = 16
        titleLabel.frame = CGRect(x: pad, y: 14, width: card.bounds.width - 90, height: 28)
        closeButton.frame = CGRect(x: card.bounds.width - 52, y: 10, width: 40, height: 36)
        summary.frame = CGRect(x: pad, y: 44, width: card.bounds.width - pad * 2, height: 18)
        scroll.frame = CGRect(x: pad, y: 70,
                              width: card.bounds.width - pad * 2,
                              height: card.bounds.height - 70 - pad)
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

        summary.text = "\(bridge.petSummoned)/3 summoned  ·  \(bridge.petOwnedCount) owned  ·  "
            + "gold \(bridge.hud.gold)"

        let count = bridge.petSpeciesCount
        for index in 0..<count {
            guard let info = bridge.petInfo(index) else { continue }
            rows.append(makeRow(species: index, info: info))
        }
        for row in rows { scroll.addSubview(row) }
        setNeedsLayout()
    }

    private func makeRow(species: Int32, info: DIPetInfo) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 7
        row.layer.borderWidth = 1
        row.layer.borderColor = Theme.rarity(info.rarity).withAlphaComponent(0.45).cgColor

        let name = UILabel(frame: CGRect(x: 12, y: 7, width: row.bounds.width - 220, height: 20))
        name.font = Theme.display(15)
        name.textColor = Theme.rarity(info.rarity)
        name.text = cString(info.name, capacity: 32)
        name.autoresizingMask = [.flexibleWidth]
        row.addSubview(name)

        let detail = UILabel(frame: CGRect(x: 12, y: 26, width: 320, height: 16))
        detail.font = Theme.body(11)
        detail.textColor = Theme.textSecondary
        detail.autoresizingMask = [.flexibleWidth]
        let family = cString(info.family, capacity: 20)
        let role = cString(info.role, capacity: 16)
        if info.owned != 0 {
            detail.text = "\(family) · \(role) · Lv \(info.petLevel) · bond \(info.bond)%"
        } else {
            detail.text = "\(family) · \(role) · requires Lv \(info.unlockLevel)"
        }
        row.addSubview(detail)

        let trait = UILabel(frame: CGRect(x: 12, y: 44, width: 340, height: 16))
        trait.font = Theme.body(10)
        trait.textColor = Theme.textMuted
        trait.text = cString(info.trait, capacity: 96)
        trait.autoresizingMask = [.flexibleWidth]
        row.addSubview(trait)

        let action = UIButton(type: .system)
        action.frame = CGRect(x: row.bounds.width - 132, y: 12, width: 120, height: 32)
        action.autoresizingMask = [.flexibleLeftMargin]
        action.titleLabel?.font = Theme.display(12)
        action.layer.cornerRadius = 5
        action.tag = Int(species)

        if info.owned != 0 {
            action.setTitle(info.summoned != 0 ? "DISMISS" : "SUMMON", for: .normal)
            action.setTitleColor(Theme.void, for: .normal)
            action.backgroundColor = info.summoned != 0 ? Theme.stone : Theme.goldBright
            action.addTarget(self, action: #selector(summonTapped(_:)), for: .touchUpInside)

            let feed = UIButton(type: .system)
            feed.frame = CGRect(x: row.bounds.width - 132, y: 46, width: 120, height: 22)
            feed.autoresizingMask = [.flexibleLeftMargin]
            feed.titleLabel?.font = Theme.display(11)
            feed.setTitle("FEED  ·  40g", for: .normal)
            feed.setTitleColor(Theme.goldBright, for: .normal)
            feed.layer.borderWidth = 1
            feed.layer.borderColor = Theme.gold.withAlphaComponent(0.6).cgColor
            feed.layer.cornerRadius = 4
            feed.tag = Int(species)
            feed.addTarget(self, action: #selector(feedTapped(_:)), for: .touchUpInside)
            row.addSubview(feed)
        } else {
            action.setTitle("ADOPT  ·  \(info.goldCost)g", for: .normal)
            action.setTitleColor(Theme.void, for: .normal)
            action.backgroundColor = Theme.gold
            action.addTarget(self, action: #selector(adoptTapped(_:)), for: .touchUpInside)
        }
        row.addSubview(action)
        return row
    }

    // MARK: Actions

    @objc private func adoptTapped(_ sender: UIButton) { bridge.petAdopt(Int32(sender.tag)); reload() }
    @objc private func summonTapped(_ sender: UIButton) { bridge.petToggle(Int32(sender.tag)); reload() }
    @objc private func feedTapped(_ sender: UIButton) { bridge.petFeed(Int32(sender.tag)); reload() }

    @objc private func closeTapped() {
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
