// ============================================================================
// Dionite — In-game menu overlay (Pack / Realms / Spire / Audio / Account).
//
// Presenting the "there is more to do here" surfaces in one place keeps
// the touch HUD uncluttered while still exposing inventory management, fast
// travel across unlocked biomes, the Infinity Spire endgame with world
// rankings, the audio mixer, and the offline/online account state.
// ============================================================================
import UIKit

final class GameMenuView: UIView {
    var onClose: (() -> Void)?
    var onEquip: ((Int32) -> Void)?
    var onTravel: ((Int32) -> Void)?
    var onStartSpire: (() -> Void)?
    var onExitSpire: (() -> Void)?
    var onSave: (() -> Void)?
    var onSignIn: (() -> Void)?

    private let dim = UIView()
    private let panel = UIView()
    private let titleLabel = UILabel()
    private let closeButton = UIButton(type: .system)
    private let tabBar = UIStackView()
    private let tabButtons: [UIButton] = (0..<5).map { _ in UIButton(type: .system) }
    private let scrollView = UIScrollView()
    private let content = UIStackView()
    private var activeTab = 0

    private let tabTitles = ["PACK", "REALMS", "SPIRE", "AUDIO", "ACCOUNT"]

    override init(frame: CGRect) {
        super.init(frame: frame)
        isHidden = true

        dim.backgroundColor = UIColor.black.withAlphaComponent(0.78)
        dim.frame = bounds
        dim.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        let dismiss = UITapGestureRecognizer(target: self, action: #selector(closeTapped))
        dim.addGestureRecognizer(dismiss)
        addSubview(dim)

        panel.backgroundColor = Theme.panel
        Theme.decorate(panel, cornerRadius: 10)
        panel.layer.borderColor = Theme.gold.cgColor
        addSubview(panel)

        titleLabel.text = "DIONITE"
        titleLabel.font = Theme.display(24)
        titleLabel.textColor = Theme.goldBright
        titleLabel.textAlignment = .center
        panel.addSubview(titleLabel)

        closeButton.setTitle("✕", for: .normal)
        closeButton.titleLabel?.font = Theme.display(20)
        closeButton.setTitleColor(Theme.textSecondary, for: .normal)
        closeButton.addTarget(self, action: #selector(closeTapped), for: .touchUpInside)
        panel.addSubview(closeButton)

        tabBar.axis = .horizontal
        tabBar.distribution = .fillEqually
        tabBar.spacing = 8
        panel.addSubview(tabBar)
        for (index, button) in tabButtons.enumerated() {
            button.setTitle(tabTitles[index], for: .normal)
            button.titleLabel?.font = Theme.display(15)
            button.layer.cornerRadius = 5
            button.layer.borderWidth = 1
            button.addTarget(self, action: #selector(tabTapped(_:)), for: .touchUpInside)
            button.tag = index
            tabBar.addArrangedSubview(button)
        }

        scrollView.showsVerticalScrollIndicator = true
        scrollView.alwaysBounceVertical = true
        panel.addSubview(scrollView)

        content.axis = .vertical
        content.spacing = 8
        content.alignment = .fill
        content.translatesAutoresizingMaskIntoConstraints = false
        scrollView.addSubview(content)
        NSLayoutConstraint.activate([
            content.leadingAnchor.constraint(equalTo: scrollView.contentLayoutGuide.leadingAnchor),
            content.trailingAnchor.constraint(equalTo: scrollView.contentLayoutGuide.trailingAnchor),
            content.topAnchor.constraint(equalTo: scrollView.contentLayoutGuide.topAnchor),
            content.bottomAnchor.constraint(equalTo: scrollView.contentLayoutGuide.bottomAnchor),
            content.widthAnchor.constraint(equalTo: scrollView.frameLayoutGuide.widthAnchor)
        ])
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func layoutSubviews() {
        super.layoutSubviews()
        let width = min(720, bounds.width - 48)
        let height = min(bounds.height - 60, 520)
        panel.frame = CGRect(x: (bounds.width - width) / 2,
                             y: (bounds.height - height) / 2,
                             width: width, height: height)
        titleLabel.frame = CGRect(x: 60, y: 14, width: width - 120, height: 32)
        closeButton.frame = CGRect(x: width - 52, y: 12, width: 40, height: 36)
        tabBar.frame = CGRect(x: 16, y: 56, width: width - 32, height: 38)
        scrollView.frame = CGRect(x: 16, y: 104, width: width - 32, height: height - 120)
    }

    // MARK: Data

    func reload(hud: DIHud, spireBest: Int32) {
        highlightTab()
        content.arrangedSubviews.forEach { $0.removeFromSuperview() }

        switch activeTab {
        case 1: buildRealms(hud: hud)
        case 2: buildSpire(hud: hud, best: spireBest)
        case 3: buildAudio()
        case 4: buildAccount()
        default: buildPack()
        }
    }

    private var selectedGemIndex: Int32?

    private func buildPack() {
        let count = DioniteBridge.shared.inventoryCount
        if count == 0 {
            content.addArrangedSubview(caption("Your pack is empty. Slay, loot, return."))
            return
        }
        var rows: [(index: Int32, row: ItemRow)] = []
        for index in 0..<count {
            if let row = DioniteBridge.shared.inventoryRow(index) {
                rows.append((index, row))
            }
        }
        // Drop a stale selection if that gem left the pack.
        if let selected = selectedGemIndex,
           !rows.contains(where: { $0.index == selected && ($0.row.kind == 3 || $0.row.kind == 4) }) {
            selectedGemIndex = nil
        }
        let hasGem = rows.contains { $0.row.kind == 3 || $0.row.kind == 4 }
        let hasOpenSocket = rows.contains {
            ($0.row.kind == 0 || $0.row.kind == 1 || $0.row.kind == 2)
                && $0.row.socketFilled < $0.row.sockets
        }
        if selectedGemIndex != nil {
            content.addArrangedSubview(caption("Socketing: tap a weapon, armour or trinket with an open socket. Tap the gem again to cancel."))
        } else if hasGem && hasOpenSocket {
            content.addArrangedSubview(caption("Tap a gem or rune to select it, then tap gear with an open socket."))
        }

        for entry in rows {
            let index = entry.index
            let row = entry.row
            let item = ItemRowView(row: row)
            if selectedGemIndex == index { item.setSelected(true) }
            let isSocketable = row.kind == 3 || row.kind == 4
            let isGear = row.kind == 0 || row.kind == 1 || row.kind == 2
            item.onTap = { [weak self] in
                guard let self = self else { return }
                if isSocketable {
                    self.selectedGemIndex = (self.selectedGemIndex == index) ? nil : index
                    self.reload(hud: self.currentHud, spireBest: self.currentSpireBest)
                } else if isGear, let gem = self.selectedGemIndex {
                    if row.socketFilled < row.sockets {
                        if DioniteBridge.shared.socketGem(item: index,
                                                          socket: row.socketFilled,
                                                          gem: gem) {
                            self.selectedGemIndex = nil
                        }
                    }
                    self.reload(hud: self.currentHud, spireBest: self.currentSpireBest)
                } else {
                    self.onEquip?(index)
                }
            }
            content.addArrangedSubview(item)
        }
    }

    private func buildRealms(hud: DIHud) {
        let names = ["Verdant Wilds", "Ashen Wastes", "Sunken Crypts",
                     "Frozen Spire", "Sky Citadel"]
        for (index, name) in names.enumerated() {
            let unlocked = Int32(index) < hud.unlockedRegions
            let row = RealmRowView(name: name,
                                   index: index,
                                   current: index == Int(hud.region),
                                   unlocked: unlocked)
            if unlocked {
                row.onTap = { [weak self] in self?.onTravel?(Int32(index)) }
            }
            content.addArrangedSubview(row)
        }
        let save = UIButton(type: .system)
        save.setTitle("SAVE PROGRESS", for: .normal)
        save.titleLabel?.font = Theme.display(15)
        save.setTitleColor(Theme.void, for: .normal)
        save.backgroundColor = Theme.goldBright
        Theme.decorate(save, cornerRadius: 6)
        save.heightAnchor.constraint(equalToConstant: 44).isActive = true
        save.addTarget(self, action: #selector(saveTapped), for: .touchUpInside)
        content.addArrangedSubview(save)
    }

    private func buildSpire(hud: DIHud, best: Int32) {
        let blurb = caption("The Infinity Spire climbs without end. Each floor stacks "
                            + "sigil affixes, and your score is only limited by nerve.")
        content.addArrangedSubview(blurb)
        content.addArrangedSubview(caption("Best floor reached: \(best)"))

        let button = UIButton(type: .system)
        let inside = hud.spireFloor != 0
        button.setTitle(inside ? "LEAVE THE SPIRE" : "ENTER THE SPIRE", for: .normal)
        button.titleLabel?.font = Theme.display(17)
        button.setTitleColor(Theme.void, for: .normal)
        button.backgroundColor = inside ? Theme.danger : Theme.goldBright
        Theme.decorate(button, cornerRadius: 6)
        button.heightAnchor.constraint(equalToConstant: 52).isActive = true
        button.addTarget(self, action: #selector(spireTapped), for: .touchUpInside)
        content.addArrangedSubview(button)

        content.addArrangedSubview(caption("— WORLD RANKINGS —"))
        if GameService.shared.isOfflineMode {
            content.addArrangedSubview(caption("World rankings need an online account. "
                                                + "Sign in from the ACCOUNT tab to view them."))
        } else {
            if let rows = GameService.shared.cachedLeaderboard, !rows.isEmpty {
                for (index, entry) in Array(rows.prefix(8)).enumerated() {
                    content.addArrangedSubview(caption(rankingLine(index: index, entry: entry)))
                }
            } else if let error = GameService.shared.leaderboardError {
                content.addArrangedSubview(caption(error))
            } else {
                content.addArrangedSubview(caption("Top runs across every player on the server."))
            }
            content.addArrangedSubview(rankButton())
        }
    }

    private func rankingLine(index: Int, entry: GameService.LeaderboardEntry) -> String {
        let minutes = Int(entry.seconds) / 60
        let seconds = Int(entry.seconds) % 60
        return "\(index + 1).  \(entry.name)   floor \(entry.floor)   "
            + "\(entry.score) pts   \(minutes):\(String(format: "%02d", seconds))"
    }

    private func rankButton() -> UIButton {
        let button = UIButton(type: .system)
        button.setTitle("REFRESH RANKINGS", for: .normal)
        button.titleLabel?.font = Theme.display(14)
        button.setTitleColor(Theme.void, for: .normal)
        button.backgroundColor = Theme.gold
        Theme.decorate(button, cornerRadius: 6)
        button.heightAnchor.constraint(equalToConstant: 40).isActive = true
        button.addTarget(self, action: #selector(rankTapped), for: .touchUpInside)
        return button
    }

    private func caption(_ text: String) -> UILabel {
        let label = UILabel()
        label.text = text
        label.font = Theme.body(15)
        label.textColor = Theme.textSecondary
        label.numberOfLines = 0
        return label
    }

    private func buildAudio() {
        content.addArrangedSubview(caption("Every sound in Dionite is synthesised live — "
                                            + "no audio files ship with this build. "
                                            + "Tune the mix to taste; settings ride with your save."))

        let mute = UIButton(type: .system)
        let state = AudioEngine.shared.mixerState()
        mute.setTitle(state.muted ? "SOUND MUTED — TAP TO UNMUTE" : "SOUND ON — TAP TO MUTE",
                      for: .normal)
        mute.titleLabel?.font = Theme.display(15)
        mute.setTitleColor(state.muted ? Theme.danger : Theme.goldBright, for: .normal)
        mute.backgroundColor = Theme.panel
        Theme.decorate(mute, cornerRadius: 6)
        mute.heightAnchor.constraint(equalToConstant: 44).isActive = true
        mute.addTarget(self, action: #selector(muteTapped), for: .touchUpInside)
        content.addArrangedSubview(mute)

        content.addArrangedSubview(sliderRow(label: "MASTER", value: state.overall, tag: 0))
        content.addArrangedSubview(sliderRow(label: "MUSIC", value: state.music, tag: 1))
        content.addArrangedSubview(sliderRow(label: "EFFECTS", value: state.sfx, tag: 2))
        content.addArrangedSubview(caption("Music and ambience follow the fight: hub, explore, "
                                            + "combat, boss, spire and death each carry their "
                                            + "own generated score."))
    }

    private func buildAccount() {
        if let session = GameService.shared.session {
            let display = session.name.isEmpty ? session.email : session.name
            content.addArrangedSubview(caption("ONLINE ACCOUNT"))
            content.addArrangedSubview(caption("Signed in as \(display) (\(session.email))."))
            content.addArrangedSubview(caption("Cloud saves and spire rankings are active."))
            content.addArrangedSubview(caption("Saves and logs: Files app > On My iPhone > Dionite."))
            return
        }
        content.addArrangedSubview(caption("OFFLINE MODE"))
        content.addArrangedSubview(caption("You are playing offline. No account is needed, "
                                            + "and all progress stays on this device."))
        content.addArrangedSubview(caption("Saves and logs: Files app > On My iPhone > Dionite."))
        let button = UIButton(type: .system)
        button.setTitle("SIGN IN / CREATE ACCOUNT", for: .normal)
        button.titleLabel?.font = Theme.display(15)
        button.setTitleColor(Theme.void, for: .normal)
        button.backgroundColor = Theme.goldBright
        Theme.decorate(button, cornerRadius: 6)
        button.heightAnchor.constraint(equalToConstant: 44).isActive = true
        button.addTarget(self, action: #selector(signInTapped), for: .touchUpInside)
        content.addArrangedSubview(button)
    }

    private func sliderRow(label: String, value: Float, tag: Int) -> UIStackView {
        let row = UIStackView()
        row.axis = .horizontal
        row.spacing = 14
        row.alignment = .center

        let name = UILabel()
        name.text = label
        name.font = Theme.display(13)
        name.textColor = Theme.textPrimary
        name.widthAnchor.constraint(equalToConstant: 92).isActive = true

        let slider = UISlider()
        slider.minimumValue = 0
        slider.maximumValue = 1
        slider.value = max(0, min(1, value))
        slider.minimumTrackTintColor = Theme.gold
        slider.maximumTrackTintColor = Theme.stone
        slider.tag = tag
        slider.addTarget(self, action: #selector(sliderChanged(_:)), for: .valueChanged)

        row.addArrangedSubview(name)
        row.addArrangedSubview(slider)
        row.heightAnchor.constraint(equalToConstant: 36).isActive = true
        return row
    }

    // MARK: Actions

    private func highlightTab() {
        for (index, button) in tabButtons.enumerated() {
            let active = index == activeTab
            button.backgroundColor = active ? Theme.gold.withAlphaComponent(0.22) : .clear
            button.layer.borderColor = active ? Theme.gold.cgColor : Theme.stone.cgColor
            button.setTitleColor(active ? Theme.goldBright : Theme.textSecondary, for: .normal)
        }
    }

    @objc private func tabTapped(_ sender: UIButton) {
        activeTab = sender.tag
        reload(hud: currentHud, spireBest: currentSpireBest)
    }

    @objc private func closeTapped() { onClose?() }
    @objc private func saveTapped() { onSave?() }
    @objc private func muteTapped() {
        let muted = AudioEngine.shared.mixerState().muted
        AudioEngine.shared.setMuted(!muted)
        reload(hud: currentHud, spireBest: currentSpireBest)
    }
    @objc private func sliderChanged(_ sender: UISlider) {
        switch sender.tag {
        case 1:
            AudioEngine.shared.setMusicVolume(sender.value)
        case 2:
            AudioEngine.shared.setSfxVolume(sender.value)
        default:
            AudioEngine.shared.setOverallVolume(sender.value)
        }
    }
    @objc private func spireTapped() {
        if currentHud.spireFloor != 0 { onExitSpire?() } else { onStartSpire?() }
    }
    @objc private func rankTapped() {
        Task { [weak self] in
            await GameService.shared.refreshLeaderboard()
            guard let self = self else { return }
            self.reload(hud: self.currentHud, spireBest: self.currentSpireBest)
        }
    }
    @objc private func signInTapped() { onSignIn?() }

    private var currentHud = DIHud()
    private var currentSpireBest: Int32 = 0

    func present(hud: DIHud, spireBest: Int32, tab: Int = 0) {
        currentHud = hud
        currentSpireBest = spireBest
        activeTab = max(0, min(tabTitles.count - 1, tab))
        selectedGemIndex = nil
        reload(hud: hud, spireBest: spireBest)
        isHidden = false
        setNeedsLayout()
    }
}

// MARK: - Rows

private final class ItemRowView: UIView {
    var onTap: (() -> Void)?

    func setSelected(_ selected: Bool) {
        layer.borderWidth = selected ? 2 : 1
        backgroundColor = selected ? Theme.gold.withAlphaComponent(0.22)
                                  : Theme.void.withAlphaComponent(0.6)
    }

    init(row: ItemRow) {
        super.init(frame: .zero)
        backgroundColor = Theme.void.withAlphaComponent(0.6)
        Theme.decorate(self, cornerRadius: 5)
        layer.borderColor = Theme.rarity(row.rarity).cgColor
        layer.borderWidth = 1

        let nameLabel = UILabel()
        nameLabel.text = (row.equipped ? "▸ " : "") + row.name
        nameLabel.font = Theme.display(15)
        nameLabel.textColor = Theme.rarity(row.rarity)
        nameLabel.frame = CGRect(x: 12, y: 6, width: bounds.width - 24, height: 20)
        nameLabel.autoresizingMask = [.flexibleWidth]
        addSubview(nameLabel)

        let detailLabel = UILabel()
        let stats: String
        if row.kind == 3 || row.kind == 4 {
            stats = row.detail.isEmpty ? "Socketable  ·  tap to select" : row.detail
        } else if row.detail.isEmpty {
            stats = "Item level \(row.ilvl)  ·  \(String(format: "%.1f", row.damage)) damage"
        } else {
            stats = "\(row.detail)  ·  ilvl \(row.ilvl)"
        }
        detailLabel.text = stats
        detailLabel.font = Theme.mono(12)
        detailLabel.textColor = Theme.textSecondary
        detailLabel.adjustsFontSizeToFitWidth = true
        detailLabel.minimumScaleFactor = 0.7
        detailLabel.frame = CGRect(x: 12, y: 27, width: bounds.width - 24, height: 17)
        detailLabel.autoresizingMask = [.flexibleWidth]
        addSubview(detailLabel)

        heightAnchor.constraint(equalToConstant: 52).isActive = true
        addGestureRecognizer(UITapGestureRecognizer(target: self, action: #selector(tapped)))
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    @objc private func tapped() { onTap?() }
}

private final class RealmRowView: UIView {
    var onTap: (() -> Void)?

    init(name: String, index: Int, current: Bool, unlocked: Bool) {
        super.init(frame: .zero)
        backgroundColor = current ? Theme.gold.withAlphaComponent(0.18)
                                  : Theme.void.withAlphaComponent(0.6)
        Theme.decorate(self, cornerRadius: 5)
        layer.borderColor = current ? Theme.gold.cgColor : Theme.stone.cgColor

        let label = UILabel()
        label.text = unlocked ? name : "\(name)  — sealed"
        label.font = Theme.display(16)
        label.textColor = unlocked ? (current ? Theme.goldBright : Theme.textPrimary)
                                   : Theme.textMuted
        label.frame = CGRect(x: 14, y: 8, width: bounds.width - 28, height: 24)
        label.autoresizingMask = [.flexibleWidth]
        addSubview(label)

        heightAnchor.constraint(equalToConstant: 42).isActive = true
        if unlocked {
            addGestureRecognizer(UITapGestureRecognizer(target: self,
                                                        action: #selector(tapped)))
        }
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    @objc private func tapped() { onTap?() }
}
