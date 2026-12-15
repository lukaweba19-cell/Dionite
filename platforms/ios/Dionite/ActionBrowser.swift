// ============================================================================
// Dionite — Action browser.
//
// A live view over the runtime action contract. Every action the core exposes
// is reachable here, including the ones without a bespoke sheet yet: duels,
// skill ranks/respec, paragon allocation/glyphs, animal taming and perks.
// Target-bearing actions get a target stepper; disabled rows show the runtime
// rejection reason instead of hiding the action.
// ============================================================================
import UIKit

final class ActionBrowser: UIView {

    private let bridge: DioniteBridge
    private let card = UIView()
    private let titleLabel = UILabel()
    private let summary = UILabel()
    private let closeButton = UIButton(type: .system)
    private let scroll = UIScrollView()
    private var rows: [ActionRow] = []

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

    private func build() {
        card.backgroundColor = Theme.panel
        card.layer.cornerRadius = 10
        card.layer.borderWidth = 1
        card.layer.borderColor = Theme.gold.withAlphaComponent(0.5).cgColor
        addSubview(card)

        titleLabel.text = "ACTIONS"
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
        let width = min(bounds.width - 24, 620)
        card.frame = CGRect(x: (bounds.width - width) / 2, y: inset * 2,
                            width: width, height: bounds.height - inset * 4)
        let pad: CGFloat = 16
        titleLabel.frame = CGRect(x: pad, y: 12, width: card.bounds.width - 90, height: 28)
        closeButton.frame = CGRect(x: card.bounds.width - 52, y: 8, width: 40, height: 36)
        summary.frame = CGRect(x: pad, y: 42, width: card.bounds.width - pad * 2, height: 18)
        scroll.frame = CGRect(x: pad, y: 66,
                              width: card.bounds.width - pad * 2,
                              height: card.bounds.height - 66 - pad)
        layoutRows()
    }

    private func layoutRows() {
        let width = scroll.bounds.width
        var y: CGFloat = 0
        for row in rows {
            row.frame = CGRect(x: 0, y: y, width: width, height: row.rowHeight)
            y += row.rowHeight + 6
        }
        scroll.contentSize = CGSize(width: width, height: max(0, y))
    }

    private func reload() {
        for row in rows { row.removeFromSuperview() }
        rows.removeAll()
        summary.text = "gold \(bridge.hud.gold)  ·  skill \(bridge.hud.skillPoints)  ·  "
            + "paragon \(bridge.hud.paragonPoints)"
        let count = bridge.actionCount
        for index in 0..<count {
            guard let info = bridge.actionInfo(index) else { continue }
            let row = ActionRow(info: info, target: 0)
            row.onInvoke = { [weak self] index, target in
                guard let self = self else { return }
                _ = self.bridge.actionInvoke(index, target: target)
                self.reload()
            }
            rows.append(row)
            scroll.addSubview(row)
        }
        setNeedsLayout()
    }

    @objc private func closeTapped() {
        UIView.animate(withDuration: 0.15, animations: { self.alpha = 0 }) { _ in
            self.removeFromSuperview()
        }
    }
}

private final class ActionRow: UIView {
    let rowHeight: CGFloat = 104
    var onInvoke: ((Int32, Int32) -> Void)?

    private var info: DIActionInfo
    private var target: Int32
    private let nameLabel = UILabel()
    private let categoryLabel = UILabel()
    private let descriptionLabel = UILabel()
    private let reasonLabel = UILabel()
    private let targetLabel = UILabel()
    private let minusButton = UIButton(type: .system)
    private let plusButton = UIButton(type: .system)
    private let invokeButton = UIButton(type: .system)

    init(info: DIActionInfo, target: Int32) {
        self.info = info
        self.target = target
        super.init(frame: .zero)
        backgroundColor = Theme.void.withAlphaComponent(0.6)
        layer.cornerRadius = 7
        layer.borderWidth = 1
        layer.borderColor = Theme.gold.withAlphaComponent(0.22).cgColor

        nameLabel.font = Theme.display(14)
        nameLabel.textColor = info.enabled != 0 ? Theme.textPrimary : Theme.textMuted
        nameLabel.text = cString(self.info.name, capacity: 40)
        addSubview(nameLabel)

        categoryLabel.font = Theme.mono(10)
        categoryLabel.textColor = Theme.gold
        categoryLabel.text = cString(self.info.category, capacity: 20).uppercased()
        addSubview(categoryLabel)

        descriptionLabel.font = Theme.body(11)
        descriptionLabel.textColor = Theme.textSecondary
        descriptionLabel.numberOfLines = 2
        descriptionLabel.text = cString(self.info.description, capacity: 128)
        addSubview(descriptionLabel)

        reasonLabel.font = Theme.body(10)
        reasonLabel.textColor = Theme.danger
        reasonLabel.text = cString(self.info.reason, capacity: 96)
        addSubview(reasonLabel)

        invokeButton.setTitle("RUN", for: .normal)
        invokeButton.titleLabel?.font = Theme.display(12)
        invokeButton.setTitleColor(Theme.void, for: .normal)
        invokeButton.backgroundColor = info.enabled != 0 ? Theme.gold : Theme.stone
        invokeButton.layer.cornerRadius = 5
        invokeButton.addTarget(self, action: #selector(invokeTapped), for: .touchUpInside)
        addSubview(invokeButton)

        if info.needsTarget != 0 {
            targetLabel.font = Theme.mono(11)
            targetLabel.textColor = Theme.textSecondary
            targetLabel.textAlignment = .center
            targetLabel.text = "TARGET \(target)"
            addSubview(targetLabel)

            minusButton.setTitle("−", for: .normal)
            minusButton.titleLabel?.font = Theme.display(14)
            minusButton.setTitleColor(Theme.goldBright, for: .normal)
            minusButton.addTarget(self, action: #selector(minusTapped), for: .touchUpInside)
            addSubview(minusButton)

            plusButton.setTitle("+", for: .normal)
            plusButton.titleLabel?.font = Theme.display(14)
            plusButton.setTitleColor(Theme.goldBright, for: .normal)
            plusButton.addTarget(self, action: #selector(plusTapped), for: .touchUpInside)
            addSubview(plusButton)
        }
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func layoutSubviews() {
        super.layoutSubviews()
        let width = bounds.width
        nameLabel.frame = CGRect(x: 12, y: 8, width: width - 110, height: 20)
        categoryLabel.frame = CGRect(x: 12, y: 28, width: 120, height: 14)
        descriptionLabel.frame = CGRect(x: 12, y: 44, width: width - 130, height: 30)
        reasonLabel.frame = CGRect(x: 12, y: 76, width: width - 130, height: 16)
        invokeButton.frame = CGRect(x: width - 92, y: 10, width: 78, height: 34)
        if info.needsTarget != 0 {
            targetLabel.frame = CGRect(x: width - 110, y: 50, width: 96, height: 18)
            minusButton.frame = CGRect(x: width - 146, y: 46, width: 30, height: 26)
            plusButton.frame = CGRect(x: width - 112, y: 46, width: 30, height: 26)
        }
    }

    @objc private func invokeTapped() { onInvoke?(info.index, target) }
    @objc private func minusTapped() {
        target = max(0, target - 1)
        targetLabel.text = "TARGET \(target)"
    }
    @objc private func plusTapped() {
        target = min(999, target + 1)
        targetLabel.text = "TARGET \(target)"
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
