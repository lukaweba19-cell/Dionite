// ============================================================================
// Dionite — Gathering sheet.
//
// Three sections over one scroll: the level's resource sites (with charges and
// regrowth), the tool catalogue (buy / equip / repair), and everything already
// in the pack with a sell-all action. Node rows carry rarity styling consistent
// with the hunting journal.
// ============================================================================
import UIKit

final class GatheringSheet: UIView {

    private let bridge: DioniteBridge

    private let card = UIView()
    private let titleLabel = UILabel()
    private let stashLabel = UILabel()
    private let statusLabel = UILabel()
    private let statusBar = UIView()
    private let statusFill = UIView()
    private let closeButton = UIButton(type: .system)
    private let sellButton = UIButton(type: .system)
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

    // MARK: Build

    private func build() {
        card.backgroundColor = Theme.panel
        card.layer.cornerRadius = 10
        card.layer.borderWidth = 1
        card.layer.borderColor = Theme.gold.withAlphaComponent(0.5).cgColor
        addSubview(card)

        titleLabel.text = "GATHERING"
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

        sellButton.setTitle("SELL ALL", for: .normal)
        sellButton.titleLabel?.font = Theme.display(11)
        sellButton.setTitleColor(Theme.goldBright, for: .normal)
        sellButton.layer.borderWidth = 1
        sellButton.layer.borderColor = Theme.gold.withAlphaComponent(0.6).cgColor
        sellButton.layer.cornerRadius = 4
        sellButton.addTarget(self, action: #selector(sellTapped), for: .touchUpInside)
        card.addSubview(sellButton)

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
        sellButton.frame = CGRect(x: card.bounds.width - 100, y: 38, width: 84, height: 24)
        statusLabel.frame = CGRect(x: pad, y: 58, width: card.bounds.width - pad * 2, height: 16)
        statusBar.frame = CGRect(x: pad, y: 78, width: card.bounds.width - pad * 2, height: 6)
        statusFill.frame = CGRect(x: 0, y: 0,
                                  width: statusBar.bounds.width * CGFloat(bridge.gatherProgress),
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

        addSection("RESOURCE SITES HERE")
        let siteCount = bridge.gatherSiteCount
        if siteCount == 0 {
            addNote("No sites on this level — explore further.")
        } else {
            for site in 0..<siteCount {
                let index = bridge.gatherSiteResource(site)
                guard index >= 0, let info = bridge.gatherInfo(index) else { continue }
                add(row: makeSiteRow(index: index, info: info), height: 56)
            }
        }

        addSection("TOOLS")
        for index in 0..<bridge.gatherToolCount {
            guard let tool = bridge.gatherToolInfo(index) else { continue }
            add(row: makeToolRow(index: index, tool: tool), height: 52)
        }

        addSection("IN YOUR PACK")
        var held = 0
        for index in 0..<bridge.gatherCount {
            guard let info = bridge.gatherInfo(index), info.held > 0 else { continue }
            add(row: makeResourceRow(info: info), height: 34)
            held += 1
        }
        if held == 0 { addNote("Nothing gathered yet.") }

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

    private func makeSiteRow(index: Int32, info: DIGatherInfo) -> UIView {
        let row = panelRow(rarity: info.rarity)

        let name = UILabel(frame: CGRect(x: 10, y: 6, width: 260, height: 18))
        name.font = Theme.display(14)
        name.textColor = Theme.rarity(info.rarity)
        name.text = cString(info.name, capacity: 32)
        row.addSubview(name)

        let detail = UILabel(frame: CGRect(x: 10, y: 26, width: 300, height: 16))
        detail.font = Theme.body(10)
        detail.textColor = Theme.textSecondary
        var text = "\(cString(info.category, capacity: 16)) · needs \(cString(info.toolFamily, capacity: 16)) T\(info.requiredTier)"
        if info.charges > 0 {
            text += " · \(info.charges)/\(info.maxCharges) charges"
        } else {
            text += " · regrowing"
        }
        if info.rareName.0 != 0 { text += " · rare: \(cString(info.rareName, capacity: 32))" }
        detail.text = text
        row.addSubview(detail)

        let button = gatherButton(title: "GATHER", colour: Theme.goldBright, index: index,
                                  action: #selector(gatherTapped(_:)))
        button.frame = CGRect(x: row.bounds.width - 92, y: 13, width: 84, height: 30)
        let canGather = bridge.gatherCan(index)
        button.isEnabled = canGather
        button.alpha = canGather ? 1 : 0.4
        row.addSubview(button)
        return row
    }

    private func makeToolRow(index: Int32, tool: DIToolInfo) -> UIView {
        let row = panelRow(rarity: tool.tier)

        let name = UILabel(frame: CGRect(x: 10, y: 6, width: 220, height: 18))
        name.font = Theme.display(13)
        name.textColor = tool.equipped != 0 ? Theme.goldBright : Theme.textPrimary
        name.text = cString(tool.name, capacity: 32)
        row.addSubview(name)

        let detail = UILabel(frame: CGRect(x: 10, y: 26, width: 260, height: 16))
        detail.font = Theme.body(10)
        detail.textColor = Theme.textSecondary
        detail.text = "\(cString(tool.family, capacity: 20)) · T\(tool.tier) · Lv \(tool.levelReq)"
            + (tool.owned != 0 ? " · \(tool.durability)/\(tool.maxDurability)" : " · \(tool.price)g")
        row.addSubview(detail)

        if tool.owned == 0 {
            let buy = gatherButton(title: "BUY", colour: Theme.gold, index: index,
                                   action: #selector(buyTapped(_:)))
            buy.frame = CGRect(x: row.bounds.width - 92, y: 11, width: 84, height: 30)
            buy.isEnabled = tool.levelReq <= Int(bridge.hud.level) && bridge.hud.gold >= Int32(tool.price)
            buy.alpha = buy.isEnabled ? 1 : 0.4
            row.addSubview(buy)
        } else {
            let equip = gatherButton(title: tool.equipped != 0 ? "EQUIPPED" : "EQUIP",
                                     colour: Theme.goldBright, index: index,
                                     action: #selector(equipTapped(_:)))
            equip.frame = CGRect(x: row.bounds.width - 184, y: 11, width: 84, height: 30)
            equip.isEnabled = tool.equipped == 0
            equip.alpha = tool.equipped == 0 ? 1 : 0.5
            row.addSubview(equip)

            let repair = gatherButton(title: "REPAIR", colour: Theme.stone, index: index,
                                      action: #selector(repairTapped(_:)))
            repair.frame = CGRect(x: row.bounds.width - 92, y: 11, width: 84, height: 30)
            repair.setTitleColor(Theme.goldBright, for: .normal)
            repair.isEnabled = tool.durability < tool.maxDurability
            repair.alpha = repair.isEnabled ? 1 : 0.35
            row.addSubview(repair)
        }
        return row
    }

    private func makeResourceRow(info: DIGatherInfo) -> UIView {
        let row = UIView()
        let name = UILabel(frame: CGRect(x: 8, y: 8, width: 260, height: 18))
        name.font = Theme.body(12)
        name.textColor = Theme.rarity(info.rarity)
        name.text = cString(info.name, capacity: 32)
        row.addSubview(name)

        let count = UILabel(frame: CGRect(x: 280, y: 8, width: 120, height: 18))
        count.font = Theme.body(12)
        count.textColor = Theme.textSecondary
        count.text = "x\(info.held)  ·  \(info.value)g"
        row.addSubview(count)
        return row
    }

    private func panelRow(rarity: Int32) -> UIView {
        let row = UIView()
        row.backgroundColor = Theme.void.withAlphaComponent(0.55)
        row.layer.cornerRadius = 7
        row.layer.borderWidth = 1
        row.layer.borderColor = Theme.rarity(rarity).withAlphaComponent(0.45).cgColor
        return row
    }

    private func gatherButton(title: String, colour: UIColor, index: Int32,
                              action: Selector) -> UIButton {
        let button = UIButton(type: .system)
        button.setTitle(title, for: .normal)
        button.titleLabel?.font = Theme.display(11)
        button.setTitleColor(Theme.void, for: .normal)
        button.backgroundColor = colour
        button.layer.cornerRadius = 4
        button.tag = Int(index)
        button.autoresizingMask = [.flexibleLeftMargin]
        button.addTarget(self, action: action, for: .touchUpInside)
        return button
    }

    private var isBusy: Bool {
        let phase = bridge.gatherPhase
        return phase == 1
    }

    private func refreshLive() {
        stashLabel.text = "\(bridge.gatherResourceUnits) resources  ·  gold \(bridge.hud.gold)"
        let phase = bridge.gatherPhase
        let tool = bridge.gatherEquipped >= 0 ? bridge.gatherToolInfo(bridge.gatherEquipped) : nil
        switch phase {
        case 1:
            statusLabel.text = "Gathering…  \(Int(bridge.gatherProgress * 100))%"
            statusBar.isHidden = false
        case 2:
            statusLabel.text = "Harvested"
            statusBar.isHidden = true
        case 3:
            statusLabel.text = "Bonus haul!"
            statusBar.isHidden = true
        case 4:
            statusLabel.text = "Failed — check your tool"
            statusBar.isHidden = true
        default:
            if bridge.gatherNearNode {
                if let tool = tool {
                    statusLabel.text = "At a resource site — gather what your \(cString(tool.family, capacity: 20)) allows"
                } else {
                    statusLabel.text = "You need a gathering tool"
                }
            } else {
                statusLabel.text = "Find a resource site in the world"
            }
            statusBar.isHidden = true
        }
        statusLabel.textColor = phase == 4 ? Theme.danger : Theme.goldBright
        setNeedsLayout()
    }

    // MARK: Actions

    @objc private func gatherTapped(_ sender: UIButton) {
        bridge.gatherBegin(Int32(sender.tag))
        reload()
    }

    @objc private func buyTapped(_ sender: UIButton) {
        bridge.gatherBuyTool(Int32(sender.tag))
        reload()
    }

    @objc private func equipTapped(_ sender: UIButton) {
        bridge.gatherEquipTool(Int32(sender.tag))
        reload()
    }

    @objc private func repairTapped(_ sender: UIButton) {
        bridge.gatherRepairTool(Int32(sender.tag))
        reload()
    }

    @objc private func sellTapped() {
        bridge.gatherSell()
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
