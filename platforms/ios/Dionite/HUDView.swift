// ============================================================================
// Dionite — HUD.
//
// A UIKit overlay drawn on top of the Metal view. Every value comes from the
// C++ runtime through DioniteBridge; nothing here owns game state.
//
// Visual language follows design_guidelines.json: void-black panels, stone and
// gold borders, serif display type, monospaced numerals, and the Diablo IV
// orb + hotbar arrangement adapted for touch.
// ============================================================================
import UIKit
import simd

// Swift-side mirrors of the C enums so the HUD never depends on how Clang
// imports a plain `typedef enum`.
private enum HudText: Int32 {
    case className = 0
    case resourceName
    case region
    case questTitle
    case questObjective
    case boss
    case prompt
    case tutorialTitle
    case tutorialObjective
    case tutorialHint
    case dialogueSpeaker
    case dialogueRole
    case dialogueText
}

private enum EventKind: Int32 {
    case none = 0
    case info
    case loot
    case levelUp
    case quest
    case boss
    case danger
}

// MARK: - Theme

enum Theme {
    // Modern stylised look: deep blue glass panels, crisp white type and vivid
    // warm accents. One palette is shared by the HUD, menus and sheets.
    static let void = UIColor(red: 0.035, green: 0.050, blue: 0.090, alpha: 1)
    static let panel = UIColor(red: 0.070, green: 0.100, blue: 0.165, alpha: 0.84)
    static let stone = UIColor(white: 1.0, alpha: 0.16)
    static let gold = UIColor(red: 1.000, green: 0.720, blue: 0.240, alpha: 1)
    static let goldBright = UIColor(red: 1.000, green: 0.860, blue: 0.450, alpha: 1)
    static let textPrimary = UIColor(red: 0.970, green: 0.980, blue: 1.000, alpha: 1)
    static let textSecondary = UIColor(red: 0.720, green: 0.780, blue: 0.880, alpha: 1)
    static let textMuted = UIColor(red: 0.480, green: 0.540, blue: 0.640, alpha: 1)
    static let health = UIColor(red: 1.000, green: 0.280, blue: 0.340, alpha: 1)
    static let healthDark = UIColor(red: 0.300, green: 0.080, blue: 0.120, alpha: 1)
    static let resource = UIColor(red: 0.200, green: 0.620, blue: 1.000, alpha: 1)
    static let resourceDark = UIColor(red: 0.060, green: 0.180, blue: 0.360, alpha: 1)
    static let xp = UIColor(red: 1.000, green: 0.800, blue: 0.220, alpha: 1)
    static let danger = UIColor(red: 1.000, green: 0.260, blue: 0.360, alpha: 1)
    static let fire = UIColor(red: 1.000, green: 0.380, blue: 0.240, alpha: 1)

    static func rarity(_ value: Int32) -> UIColor {
        switch value {
        case 1: return UIColor(red: 0.231, green: 0.510, blue: 0.965, alpha: 1) // magic
        case 2: return UIColor(red: 0.984, green: 0.749, blue: 0.212, alpha: 1) // rare
        case 3: return UIColor(red: 0.659, green: 0.333, blue: 0.969, alpha: 1) // epic
        case 4: return UIColor(red: 0.976, green: 0.451, blue: 0.086, alpha: 1) // legendary
        case 5: return UIColor(red: 0.882, green: 0.114, blue: 0.282, alpha: 1) // mythic
        default: return UIColor(red: 0.690, green: 0.690, blue: 0.690, alpha: 1)
        }
    }

    static func display(_ size: CGFloat) -> UIFont {
        return UIFont(name: "AvenirNextCondensed-Heavy", size: size)
            ?? UIFont(name: "AvenirNext-Bold", size: size)
            ?? UIFont.systemFont(ofSize: size, weight: .heavy)
    }

    static func body(_ size: CGFloat) -> UIFont {
        return UIFont(name: "AvenirNext-Medium", size: size)
            ?? UIFont.systemFont(ofSize: size, weight: .medium)
    }

    static func mono(_ size: CGFloat) -> UIFont {
        return UIFont.monospacedSystemFont(ofSize: size, weight: .bold)
    }

    /// Shared panel treatment: rounded glass card with a soft white hairline.
    static func decorate(_ view: UIView, cornerRadius: CGFloat = 6) {
        view.layer.cornerRadius = max(cornerRadius, 10)
        view.layer.cornerCurve = .continuous
        view.layer.borderWidth = 1
        view.layer.borderColor = stone.cgColor
        view.layer.masksToBounds = true
    }
}

// MARK: - Orb

final class OrbView: UIView {
    var fraction: Float = 1 { didSet { setNeedsLayout() } }
    var liquidColor: UIColor = Theme.health
    var trackColor: UIColor = Theme.healthDark

    private let well = UIView()
    private let fill = UIView()
    private let gloss = UIView()

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = false
        well.backgroundColor = trackColor
        well.clipsToBounds = true
        addSubview(well)
        well.addSubview(fill)
        gloss.backgroundColor = UIColor(white: 1, alpha: 0.18)
        well.addSubview(gloss)
        layer.borderColor = UIColor(white: 1.0, alpha: 0.30).cgColor
        layer.borderWidth = 2
        layer.cornerRadius = 8
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func layoutSubviews() {
        super.layoutSubviews()
        well.frame = bounds.insetBy(dx: 3, dy: 3)
        well.layer.cornerRadius = well.bounds.width / 2
        fill.backgroundColor = liquidColor
        let visible = well.bounds.height * CGFloat(max(0, min(1, fraction)))
        fill.frame = CGRect(x: 0, y: well.bounds.height - visible,
                            width: well.bounds.width, height: visible)
        fill.layer.cornerRadius = 2
        gloss.frame = CGRect(x: 0, y: 0, width: well.bounds.width, height: well.bounds.height * 0.42)
        gloss.layer.cornerRadius = gloss.bounds.width / 2
        layer.cornerRadius = bounds.width / 2
    }
}

// MARK: - Ability slot

final class AbilitySlotView: UIView {
    var onTap: ((Int) -> Void)?
    private(set) var index = 0

    private let surface = UIView()
    private let nameLabel = UILabel()
    private let cooldownLabel = UILabel()
    private let lockLabel = UILabel()
    private let wipe = UIView()
    private let readyRing = UIView()

    func configure(index: Int) {
        self.index = index
        surface.backgroundColor = Theme.panel
        Theme.decorate(surface, cornerRadius: 8)
        addSubview(surface)

        wipe.backgroundColor = UIColor(white: 0, alpha: 0.68)
        wipe.layer.cornerRadius = 8
        wipe.clipsToBounds = true
        surface.addSubview(wipe)

        nameLabel.numberOfLines = 2
        nameLabel.textAlignment = .center
        nameLabel.font = Theme.body(10)
        nameLabel.textColor = Theme.textPrimary
        nameLabel.adjustsFontSizeToFitWidth = true
        nameLabel.minimumScaleFactor = 0.6
        surface.addSubview(nameLabel)

        cooldownLabel.textAlignment = .center
        cooldownLabel.font = Theme.mono(13)
        cooldownLabel.textColor = Theme.goldBright
        surface.addSubview(cooldownLabel)

        lockLabel.text = "LOCKED"
        lockLabel.textAlignment = .center
        lockLabel.font = Theme.display(9)
        lockLabel.textColor = Theme.goldBright
        lockLabel.isHidden = true
        surface.addSubview(lockLabel)

        readyRing.layer.cornerRadius = 12
        readyRing.layer.borderWidth = 2
        readyRing.layer.borderColor = Theme.goldBright.cgColor
        readyRing.isUserInteractionEnabled = false
        addSubview(readyRing)

        let tap = UITapGestureRecognizer(target: self, action: #selector(tapped))
        addGestureRecognizer(tap)
    }

    @objc private func tapped() { onTap?(index) }

    override func layoutSubviews() {
        super.layoutSubviews()
        surface.frame = bounds
        readyRing.frame = bounds.insetBy(dx: -1.5, dy: -1.5)
        nameLabel.frame = surface.bounds.insetBy(dx: 3, dy: 10)
        cooldownLabel.frame = CGRect(x: 0, y: bounds.midY - 9, width: bounds.width, height: 18)
        lockLabel.frame = CGRect(x: 0, y: bounds.midY - 7, width: bounds.width, height: 14)
        let fraction = max(0, min(1, wipeFraction))
        wipe.frame = CGRect(x: 0, y: 0, width: bounds.width, height: bounds.height * CGFloat(fraction))
    }

    private var wipeFraction: Float = 0

    override init(frame: CGRect) { super.init(frame: frame) }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    func update(ability: AbilityState, locked: Bool = false) {
        nameLabel.text = ability.name.uppercased()
        if locked {
            wipeFraction = 0.66
            cooldownLabel.text = ""
            lockLabel.isHidden = false
            nameLabel.alpha = 0.26
            surface.backgroundColor = Theme.void.withAlphaComponent(0.86)
            readyRing.layer.borderColor = Theme.stone.cgColor
            readyRing.alpha = 0.30
            setNeedsLayout()
            return
        }
        lockLabel.isHidden = true
        nameLabel.alpha = 1
        surface.backgroundColor = Theme.panel
        let fraction: Float
        if ability.cooldown > 0 && ability.cooldownMax > 0.01 {
            fraction = ability.cooldown / ability.cooldownMax
        } else {
            fraction = 0
        }
        wipeFraction = fraction
        cooldownLabel.text = ability.cooldown > 0.05
            ? String(format: "%.0f", ceil(Double(ability.cooldown)))
            : ""
        readyRing.layer.borderColor = ability.ready ? Theme.goldBright.cgColor
                                                   : Theme.stone.cgColor
        readyRing.alpha = ability.ready ? 1 : 0.45
        setNeedsLayout()
    }
}

// MARK: - Toast

private final class ToastView: UIView {
    private let label = UILabel()
    private let stripe = UIView()

    init(text: String, tint: UIColor) {
        super.init(frame: .zero)
        backgroundColor = Theme.panel.withAlphaComponent(0.92)
        Theme.decorate(self, cornerRadius: 14)
        layer.borderColor = tint.cgColor

        stripe.backgroundColor = tint
        addSubview(stripe)

        label.text = text
        label.font = Theme.display(15)
        label.textColor = Theme.textPrimary
        label.textAlignment = .center
        label.numberOfLines = 2
        addSubview(label)
        alpha = 0
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override var intrinsicContentSize: CGSize { return CGSize(width: 380, height: 34) }

    override func layoutSubviews() {
        super.layoutSubviews()
        stripe.frame = CGRect(x: 0, y: 0, width: 5, height: bounds.height)
        label.frame = bounds.insetBy(dx: 12, dy: 4)
    }
}

// MARK: - HUD

final class HUDView: UIView {
    // Input and navigation callbacks — the view owns no game state.
    var onAbility: ((Int, Bool) -> Void)?
    var onFire: ((Bool) -> Void)?
    var onDash: ((Bool) -> Void)?
    var onPotion: (() -> Void)?
    var onInteract: (() -> Void)?
    var onRespawn: (() -> Void)?
    var onMenu: (() -> Void)?
    var onBag: (() -> Void)?
    var onActions: (() -> Void)?

    // Fishing controls (hold/release semantics for cast and reel).
    var onFishCast: ((Bool) -> Void)?
    var onFishHook: (() -> Void)?
    var onFishReel: ((Bool) -> Void)?
    var onFishResolve: ((Bool) -> Void)?
    var onFishRod: (() -> Void)?
    var onFishBait: (() -> Void)?
    var onPets: (() -> Void)?
    var onHunt: (() -> Void)?
    var onHuntStrike: (() -> Void)?
    var onGather: (() -> Void)?
    var onBuild: (() -> Void)?
    var onTravel: (() -> Void)?
    var onShip: (() -> Void)?
    var onDialogueUse: ((Int) -> Void)?
    var onDialogueClose: (() -> Void)?

    private let bridge = DioniteBridge.shared

    private let levelBadge = UIView()
    private let levelLabel = UILabel()
    private let classLabel = UILabel()
    private let goldLabel = UILabel()
    private let xpTrack = UIView()
    private let xpFill = UIView()

    private let bossCard = UIView()
    private let bossName = UILabel()
    private let bossTrack = UIView()
    private let bossFill = UIView()

    private let promptPill = UILabel()
    private let promptButton = UIButton(type: .system)
    private let toastColumn = UIStackView()

    private let questCard = UIView()
    private let questTitle = UILabel()
    private let questObjective = UILabel()

    // Opening slice: tutorial card + NPC dialogue panel.
    private let tutorialCard = UIView()
    private let tutorialAccent = UIView()
    private let tutorialTitle = UILabel()
    private let tutorialObjective = UILabel()
    private let tutorialHint = UILabel()
    private let dialoguePanel = UIView()
    private let dialogueAccent = UIView()
    private let dialogueSpeaker = UILabel()
    private let dialogueRole = UILabel()
    private let dialogueText = UILabel()
    private var dialogueButtons: [UIButton] = []
    private let menuButton = UIButton(type: .system)
    private let actionButton = UIButton(type: .system)

    private let healthOrb = OrbView()
    private let resourceOrb = OrbView()
    private let potionButton = UIButton(type: .system)
    private let bagButton = UIButton(type: .system)
    private let slots: [AbilitySlotView] =
        (0..<DI_MAX_ABILITIES).map { _ in AbilitySlotView(frame: .zero) }

    private let fireButton = UIButton(type: .system)
    private let dashButton = UIButton(type: .system)

    // Fishing overlay
    private let fishingPanel = UIView()
    private let fishingTitle = UILabel()
    private let fishingStatus = UILabel()
    private let fishingBar = UIView()
    private let fishingFill = UIView()
    private let fishingButton = UIButton(type: .system)
    private let fishingKeep = UIButton(type: .system)
    private let fishingSell = UIButton(type: .system)
    private let fishingRod = UIButton(type: .system)
    private let fishingBait = UIButton(type: .system)

    private let petLabel = UILabel()
    private let huntLabel = UILabel()
    private let strikeButton = UIButton(type: .system)
    private let gatherLabel = UILabel()
    private let buildLabel = UILabel()
    private let travelLabel = UILabel()
    private let shipLabel = UILabel()
    private var fishingPhase: Int32 = 0

    private let deathOverlay = UIView()
    private let deathTitle = UILabel()
    private let deathSubtitle = UILabel()

    private let damageLabels: [UILabel] = (0..<12).map { _ in
        let label = UILabel()
        label.font = Theme.mono(15)
        label.textAlignment = .center
        label.layer.shadowColor = UIColor.black.cgColor
        label.layer.shadowOpacity = 0.9
        label.layer.shadowRadius = 2
        label.layer.shadowOffset = CGSize(width: 0, height: 1)
        label.isHidden = true
        return label
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = true
        backgroundColor = .clear
        buildStaticUI()
        buildFishingUI()

        petLabel.font = Theme.body(10)
        petLabel.textColor = Theme.textSecondary
        petLabel.isUserInteractionEnabled = true
        petLabel.addGestureRecognizer(
            UITapGestureRecognizer(target: self, action: #selector(petsTapped)))
        addSubview(petLabel)

        huntLabel.font = Theme.body(10)
        huntLabel.textColor = Theme.textSecondary
        huntLabel.isUserInteractionEnabled = true
        huntLabel.addGestureRecognizer(
            UITapGestureRecognizer(target: self, action: #selector(huntTapped)))
        addSubview(huntLabel)

        strikeButton.setTitle("STRIKE", for: .normal)
        strikeButton.titleLabel?.font = Theme.display(13)
        strikeButton.setTitleColor(Theme.void, for: .normal)
        strikeButton.backgroundColor = Theme.danger
        Theme.decorate(strikeButton, cornerRadius: 6)
        strikeButton.isHidden = true
        strikeButton.addTarget(self, action: #selector(strikeTapped), for: .touchUpInside)
        addSubview(strikeButton)

        gatherLabel.font = Theme.body(10)
        gatherLabel.textColor = Theme.textSecondary
        gatherLabel.isUserInteractionEnabled = true
        gatherLabel.addGestureRecognizer(
            UITapGestureRecognizer(target: self, action: #selector(gatherTapped)))
        addSubview(gatherLabel)

        buildLabel.font = Theme.body(10)
        buildLabel.textColor = Theme.textSecondary
        buildLabel.isUserInteractionEnabled = true
        buildLabel.addGestureRecognizer(
            UITapGestureRecognizer(target: self, action: #selector(buildTapped)))
        addSubview(buildLabel)

        travelLabel.font = Theme.body(10)
        travelLabel.textColor = Theme.textSecondary
        travelLabel.isUserInteractionEnabled = true
        travelLabel.addGestureRecognizer(
            UITapGestureRecognizer(target: self, action: #selector(travelTapped)))
        addSubview(travelLabel)

        shipLabel.font = Theme.body(10)
        shipLabel.textColor = Theme.textSecondary
        shipLabel.isUserInteractionEnabled = true
        shipLabel.addGestureRecognizer(
            UITapGestureRecognizer(target: self, action: #selector(shipTapped)))
        addSubview(shipLabel)

        for label in [petLabel, huntLabel, gatherLabel, buildLabel, travelLabel, shipLabel] {
            label.adjustsFontSizeToFitWidth = true
            label.minimumScaleFactor = 0.75
            label.textColor = UIColor(white: 0.94, alpha: 0.95)
            label.layer.shadowColor = UIColor.black.cgColor
            label.layer.shadowOpacity = 0.9
            label.layer.shadowRadius = 2
            label.layer.shadowOffset = CGSize(width: 0, height: 1)
            label.backgroundColor = Theme.panel.withAlphaComponent(0.45)
            label.layer.cornerRadius = 4
            label.clipsToBounds = true
        }
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    private func buildStaticUI() {
        levelBadge.backgroundColor = Theme.panel
        levelBadge.layer.borderColor = Theme.gold.cgColor
        levelBadge.layer.borderWidth = 2.5
        levelBadge.layer.cornerRadius = 28
        addSubview(levelBadge)

        levelLabel.font = Theme.display(24)
        levelLabel.textColor = Theme.goldBright
        levelLabel.textAlignment = .center
        levelBadge.addSubview(levelLabel)

        classLabel.font = Theme.display(17)
        classLabel.textColor = Theme.textPrimary
        addSubview(classLabel)

        goldLabel.font = Theme.mono(13)
        goldLabel.textColor = Theme.xp
        addSubview(goldLabel)

        xpTrack.backgroundColor = UIColor(white: 1, alpha: 0.10)
        Theme.decorate(xpTrack, cornerRadius: 2)
        addSubview(xpTrack)
        xpFill.backgroundColor = Theme.xp
        xpFill.layer.cornerRadius = 2
        xpTrack.addSubview(xpFill)

        bossCard.backgroundColor = Theme.panel
        Theme.decorate(bossCard, cornerRadius: 5)
        bossCard.isHidden = true
        addSubview(bossCard)
        bossName.font = Theme.display(14)
        bossName.textColor = Theme.textPrimary
        bossName.textAlignment = .center
        bossCard.addSubview(bossName)
        bossTrack.backgroundColor = UIColor(white: 0, alpha: 0.65)
        Theme.decorate(bossTrack, cornerRadius: 3)
        bossCard.addSubview(bossTrack)
        bossFill.backgroundColor = Theme.danger
        bossFill.layer.cornerRadius = 3
        bossTrack.addSubview(bossFill)

        promptPill.font = Theme.body(15)
        promptPill.textColor = Theme.goldBright
        promptPill.textAlignment = .center
        promptPill.backgroundColor = Theme.panel.withAlphaComponent(0.9)
        Theme.decorate(promptPill, cornerRadius: 13)
        promptPill.isHidden = true
        addSubview(promptPill)

        promptButton.titleLabel?.font = Theme.display(13)
        promptButton.setTitleColor(Theme.void, for: .normal)
        promptButton.backgroundColor = Theme.goldBright
        Theme.decorate(promptButton, cornerRadius: 13)
        promptButton.isHidden = true
        promptButton.addTarget(self, action: #selector(interactTapped), for: .touchUpInside)
        addSubview(promptButton)

        toastColumn.axis = .vertical
        toastColumn.spacing = 6
        toastColumn.alignment = .fill
        addSubview(toastColumn)

        questCard.backgroundColor = Theme.panel
        Theme.decorate(questCard, cornerRadius: 5)
        addSubview(questCard)
        questTitle.font = Theme.display(14)
        questTitle.textColor = Theme.goldBright
        questObjective.font = Theme.body(13)
        questObjective.textColor = Theme.textPrimary
        questObjective.adjustsFontSizeToFitWidth = true
        questObjective.minimumScaleFactor = 0.7
        questCard.addSubview(questTitle)
        questCard.addSubview(questObjective)

        configureCircle(menuButton, diameter: 46, title: "☰")
        menuButton.addTarget(self, action: #selector(menuTapped), for: .touchUpInside)
        addSubview(menuButton)

        configureCircle(actionButton, diameter: 46, title: "✦")
        actionButton.addTarget(self, action: #selector(actionsTapped), for: .touchUpInside)
        addSubview(actionButton)

        configureOrb(healthOrb, liquid: Theme.health, track: Theme.healthDark)
        healthOrb.addGestureRecognizer(UITapGestureRecognizer(target: self,
                                                              action: #selector(potionTapped)))
        healthOrb.isUserInteractionEnabled = true
        addSubview(healthOrb)

        configureOrb(resourceOrb, liquid: Theme.resource, track: Theme.resourceDark)
        addSubview(resourceOrb)

        potionButton.titleLabel?.font = Theme.display(11)
        potionButton.setTitleColor(.white, for: .normal)
        potionButton.backgroundColor = Theme.health.withAlphaComponent(0.88)
        potionButton.layer.borderColor = Theme.gold.cgColor
        potionButton.layer.borderWidth = 1.5
        potionButton.layer.cornerRadius = 13
        potionButton.addTarget(self, action: #selector(potionTapped), for: .touchUpInside)
        addSubview(potionButton)

        bagButton.setTitle("BAG", for: .normal)
        bagButton.titleLabel?.font = Theme.display(13)
        bagButton.setTitleColor(Theme.goldBright, for: .normal)
        bagButton.backgroundColor = Theme.panel.withAlphaComponent(0.88)
        bagButton.layer.borderColor = Theme.gold.cgColor
        bagButton.layer.borderWidth = 1.5
        bagButton.layer.cornerRadius = 8
        bagButton.addTarget(self, action: #selector(bagTapped), for: .touchUpInside)
        addSubview(bagButton)

        for (index, slot) in slots.enumerated() {
            slot.configure(index: index)
            slot.onTap = { [weak self] tapped in self?.onAbility?(tapped, true) }
            addSubview(slot)
        }

        configureCircle(fireButton, diameter: 78, title: "FIRE")
        fireButton.titleLabel?.font = Theme.display(17)
        fireButton.backgroundColor = Theme.fire
        fireButton.setTitleColor(.white, for: .normal)
        fireButton.layer.borderColor = UIColor(white: 1.0, alpha: 0.65).cgColor
        fireButton.layer.borderWidth = 3
        fireButton.addTarget(self, action: #selector(fireDown), for: .touchDown)
        fireButton.addTarget(self, action: #selector(fireUp),
                             for: [.touchUpInside, .touchUpOutside, .touchCancel])
        addSubview(fireButton)

        configureCircle(dashButton, diameter: 64, title: "DASH")
        dashButton.titleLabel?.font = Theme.display(13)
        dashButton.backgroundColor = Theme.panel
        dashButton.addTarget(self, action: #selector(dashDown), for: .touchDown)
        dashButton.addTarget(self, action: #selector(dashUp),
                             for: [.touchUpInside, .touchUpOutside, .touchCancel])
        addSubview(dashButton)

        deathOverlay.backgroundColor = Theme.void.withAlphaComponent(0.86)
        deathOverlay.isHidden = true
        addSubview(deathOverlay)
        deathTitle.font = Theme.display(40)
        deathTitle.textColor = Theme.danger
        deathTitle.textAlignment = .center
        deathTitle.text = "YOU HAVE FALLEN"
        deathOverlay.addSubview(deathTitle)
        deathSubtitle.font = Theme.body(18)
        deathSubtitle.textColor = Theme.textSecondary
        deathSubtitle.textAlignment = .center
        deathSubtitle.text = "Tap anywhere to rise again"
        deathOverlay.addSubview(deathSubtitle)
        let rise = UITapGestureRecognizer(target: self, action: #selector(respawnTapped))
        deathOverlay.addGestureRecognizer(rise)

        // Tutorial card: title, current objective and a control hint.
        tutorialCard.backgroundColor = Theme.panel.withAlphaComponent(0.90)
        Theme.decorate(tutorialCard, cornerRadius: 16)
        tutorialCard.layer.borderColor = Theme.gold.withAlphaComponent(0.65).cgColor
        tutorialCard.isHidden = true
        tutorialCard.isUserInteractionEnabled = false
        addSubview(tutorialCard)
        tutorialAccent.backgroundColor = Theme.goldBright
        tutorialCard.addSubview(tutorialAccent)
        tutorialTitle.font = Theme.display(10.5)
        tutorialTitle.textColor = Theme.goldBright
        tutorialTitle.adjustsFontSizeToFitWidth = true
        tutorialTitle.minimumScaleFactor = 0.7
        tutorialCard.addSubview(tutorialTitle)
        tutorialObjective.font = Theme.body(11.5)
        tutorialObjective.textColor = Theme.textPrimary
        tutorialObjective.numberOfLines = 1
        tutorialObjective.adjustsFontSizeToFitWidth = true
        tutorialObjective.minimumScaleFactor = 0.65
        tutorialCard.addSubview(tutorialObjective)
        tutorialHint.font = Theme.body(9.5)
        tutorialHint.textColor = Theme.textSecondary
        tutorialHint.numberOfLines = 2
        tutorialHint.lineBreakMode = .byTruncatingTail
        tutorialCard.addSubview(tutorialHint)

        // NPC dialogue panel: speaker, role, line text and up to eight options.
        dialoguePanel.backgroundColor = Theme.panel.withAlphaComponent(0.94)
        Theme.decorate(dialoguePanel, cornerRadius: 18)
        dialoguePanel.layer.borderColor = Theme.gold.withAlphaComponent(0.65).cgColor
        dialoguePanel.isHidden = true
        addSubview(dialoguePanel)
        dialogueAccent.backgroundColor = Theme.goldBright
        dialoguePanel.addSubview(dialogueAccent)
        dialogueSpeaker.font = Theme.display(20)
        dialogueSpeaker.textColor = Theme.goldBright
        dialoguePanel.addSubview(dialogueSpeaker)
        dialogueRole.font = Theme.body(12)
        dialogueRole.textColor = Theme.gold
        dialogueRole.textAlignment = .right
        dialoguePanel.addSubview(dialogueRole)
        dialogueText.font = Theme.body(15)
        dialogueText.textColor = Theme.textPrimary
        dialogueText.numberOfLines = 4
        dialoguePanel.addSubview(dialogueText)
        for index in 0..<8 {
            let button = UIButton(type: .system)
            button.tag = index
            button.titleLabel?.font = Theme.display(13)
            button.titleLabel?.adjustsFontSizeToFitWidth = true
            button.titleLabel?.minimumScaleFactor = 0.6
            button.setTitleColor(Theme.textPrimary, for: .normal)
            button.backgroundColor = UIColor(white: 1.0, alpha: 0.08)
            button.contentHorizontalAlignment = .left
            button.contentEdgeInsets = UIEdgeInsets(top: 0, left: 10, bottom: 0, right: 10)
            button.layer.borderColor = UIColor(white: 1.0, alpha: 0.18).cgColor
            button.layer.borderWidth = 1
            button.layer.cornerRadius = 10
            button.isHidden = true
            button.addTarget(self, action: #selector(dialogueOptionTapped(_:)), for: .touchUpInside)
            dialoguePanel.addSubview(button)
            dialogueButtons.append(button)
        }

        for label in damageLabels { addSubview(label) }
    }

    private func configureCircle(_ button: UIButton, diameter: CGFloat, title: String) {
        button.backgroundColor = Theme.panel.withAlphaComponent(0.82)
        button.layer.borderColor = UIColor(white: 1.0, alpha: 0.32).cgColor
        button.layer.borderWidth = 2
        button.layer.cornerRadius = diameter / 2
        button.setTitle(title, for: .normal)
        button.setTitleColor(Theme.textPrimary, for: .normal)
        button.titleLabel?.font = Theme.display(13)
        button.titleLabel?.textAlignment = .center
    }

    private func configureOrb(_ orb: OrbView, liquid: UIColor, track: UIColor) {
        orb.liquidColor = liquid
        orb.trackColor = track
        orb.backgroundColor = Theme.void
    }

    // MARK: Layout

    override func layoutSubviews() {
        super.layoutSubviews()
        let width = bounds.width
        let height = bounds.height
        let midX = width / 2

        levelBadge.frame = CGRect(x: 14, y: 10, width: 56, height: 56)
        levelLabel.frame = levelBadge.bounds
        classLabel.frame = CGRect(x: 78, y: 12, width: 210, height: 24)
        goldLabel.frame = CGRect(x: 78, y: 38, width: 210, height: 18)
        xpTrack.frame = CGRect(x: 78, y: 60, width: 210, height: 5)
        xpFill.frame = CGRect(x: 0, y: 0, width: xpTrack.bounds.width * CGFloat(xpFraction), height: 5)

        // Boss bar runs along the top centre; the quest card keeps the top
        // right corner and only appears when there is room beside the menu.
        let bossWidth = min(340, max(180, width - 640))
        bossCard.frame = CGRect(x: midX - bossWidth / 2, y: 8, width: bossWidth, height: 44)
        bossName.frame = CGRect(x: 8, y: 3, width: bossWidth - 16, height: 18)
        bossTrack.frame = CGRect(x: 10, y: 25, width: bossWidth - 20, height: 11)
        bossFill.frame = CGRect(x: 0, y: 0,
                                width: bossTrack.bounds.width * CGFloat(bossFraction),
                                height: 11)

        let pillWidth: CGFloat = 320
        promptPill.frame = CGRect(x: midX - pillWidth / 2, y: 56, width: pillWidth, height: 28)
        promptButton.frame = CGRect(x: midX - 62, y: 88, width: 124, height: 28)

        toastColumn.frame = CGRect(x: midX - 190, y: 122, width: 380, height: 110)

        questCard.isHidden = width < 900
        questCard.frame = CGRect(x: width - 300, y: 10, width: 236, height: 50)
        questTitle.frame = CGRect(x: 10, y: 4, width: 216, height: 17)
        questObjective.frame = CGRect(x: 10, y: 22, width: 216, height: 22)
        menuButton.frame = CGRect(x: width - 54, y: 10, width: 44, height: 44)
        actionButton.frame = CGRect(x: width - 54, y: 60, width: 44, height: 44)

        // Compact tutorial card: top-left under the level badge, never in the
        // middle of the play field.
        let tutorialWidth = min(272, max(216, width * 0.34))
        tutorialCard.frame = CGRect(x: 12, y: 72, width: tutorialWidth, height: 62)
        tutorialAccent.frame = CGRect(x: 0, y: 0, width: 4, height: 62)
        tutorialTitle.frame = CGRect(x: 12, y: 5, width: tutorialWidth - 22, height: 14)
        tutorialObjective.frame = CGRect(x: 12, y: 19, width: tutorialWidth - 22, height: 17)
        tutorialHint.frame = CGRect(x: 12, y: 36, width: tutorialWidth - 22, height: 24)

        let dialogueWidth = min(560, width - 32)
        let dialogueHeight: CGFloat = 236
        dialoguePanel.frame = CGRect(x: (width - dialogueWidth) / 2,
                                     y: max(64, height - dialogueHeight - 76),
                                     width: dialogueWidth, height: dialogueHeight)
        dialogueAccent.frame = CGRect(x: 0, y: 0, width: 6, height: dialogueHeight)
        dialogueSpeaker.frame = CGRect(x: 20, y: 10, width: dialogueWidth - 214, height: 24)
        dialogueRole.frame = CGRect(x: dialogueWidth - 206, y: 14, width: 186, height: 18)
        dialogueText.frame = CGRect(x: 20, y: 38, width: dialogueWidth - 40, height: 62)
        let optionColumns = 2
        let optionGap: CGFloat = 8
        let optionWidth = (dialogueWidth - 40 - optionGap * CGFloat(optionColumns - 1))
            / CGFloat(optionColumns)
        for (index, button) in dialogueButtons.enumerated() {
            let column = index % optionColumns
            let row = index / optionColumns
            button.frame = CGRect(x: 20 + CGFloat(column) * (optionWidth + optionGap),
                                  y: 104 + CGFloat(row) * 31,
                                  width: optionWidth, height: 27)
        }

        let orbSize: CGFloat = 76
        healthOrb.frame = CGRect(x: 12, y: height - 246, width: orbSize, height: orbSize)
        resourceOrb.frame = CGRect(x: width - orbSize - 12, y: height - orbSize - 14,
                                   width: orbSize, height: orbSize)
        potionButton.frame = CGRect(x: 94, y: height - 204, width: 86, height: 26)

        let slotSize: CGFloat = 44
        let gap: CGFloat = 6
        let barWidth = CGFloat(DI_MAX_ABILITIES) * slotSize
            + CGFloat(DI_MAX_ABILITIES - 1) * gap
        var slotX = midX - barWidth / 2
        let slotY = height - 58
        for slot in slots {
            slot.frame = CGRect(x: slotX, y: slotY, width: slotSize, height: slotSize)
            slotX += slotSize + gap
        }
        if height < 420 {
            // Short screens: tuck BAG above the first slot instead of beside
            // the bar, where it would overlap SMITE on a narrow phone.
            bagButton.frame = CGRect(x: midX - barWidth / 2, y: slotY - 36,
                                     width: 62, height: 30)
        } else {
            bagButton.frame = CGRect(x: max(166, midX - barWidth / 2 - 70),
                                     y: height - 52, width: 62, height: 30)
        }

        fireButton.frame = CGRect(x: width - 92, y: height - 196, width: 74, height: 74)
        dashButton.frame = CGRect(x: width - 180, y: height - 182, width: 60, height: 60)

        deathOverlay.frame = bounds
        deathTitle.frame = CGRect(x: 0, y: height / 2 - 70, width: width, height: 52)
        deathSubtitle.frame = CGRect(x: 0, y: height / 2 - 12, width: width, height: 30)

        let fishWidth = min(360, width - 32)
        fishingPanel.frame = CGRect(x: (width - fishWidth) / 2, y: height - 306,
                                    width: fishWidth, height: 100)
        fishingTitle.frame = CGRect(x: 12, y: 5, width: fishWidth - 130, height: 18)
        fishingStatus.frame = CGRect(x: 12, y: 23, width: fishWidth - 24, height: 18)
        fishingBar.frame = CGRect(x: 12, y: 46, width: fishWidth - 24, height: 8)
        fishingFill.frame = CGRect(x: 0, y: 0,
                                   width: fishingBar.bounds.width * CGFloat(fishFraction),
                                   height: 8)
        let half = (fishWidth - 30) / 2
        fishingKeep.frame = CGRect(x: 12, y: 60, width: half, height: 32)
        fishingSell.frame = CGRect(x: 18 + half, y: 60, width: half, height: 32)
        fishingButton.frame = CGRect(x: 12, y: 60, width: fishWidth - 24, height: 32)
        fishingRod.frame = CGRect(x: fishWidth - 112, y: 4, width: 46, height: 20)
        fishingBait.frame = CGRect(x: fishWidth - 62, y: 4, width: 50, height: 20)

        // Shortcut chips: a tidy 2x3 block under the tutorial card. On short
        // screens they move to a single column on the right to stay clear of
        // the health orb.
        let infoLabels = [petLabel, huntLabel, gatherLabel, buildLabel, travelLabel, shipLabel]
        if height < 420 {
            // Short screens: 2x3 chips tucked beside the tutorial card and
            // clear of the health orb, joystick and FIRE button.
            let colX = min(190, max(tutorialCard.frame.maxX + 8, width - 336))
            let infoY = tutorialCard.frame.maxY + 5
            for (i, label) in infoLabels.enumerated() {
                label.frame = CGRect(x: colX + CGFloat(i % 2) * 146,
                                     y: infoY + CGFloat(i / 2) * 15,
                                     width: 136, height: 15)
            }
        } else {
            let infoY = tutorialCard.frame.maxY + 6
            let cols: [CGFloat] = [12, 12 + 130]
            for (i, label) in infoLabels.enumerated() {
                label.frame = CGRect(x: cols[i % 2], y: infoY + CGFloat(i / 2) * 15,
                                     width: 126, height: 15)
            }
        }
        strikeButton.frame = CGRect(x: (width - 120) / 2, y: height - 366, width: 120, height: 38)
    }

    // MARK: Fishing UI

    private func buildFishingUI() {
        fishingPanel.backgroundColor = Theme.panel.withAlphaComponent(0.95)
        Theme.decorate(fishingPanel, cornerRadius: 8)
        fishingPanel.layer.borderColor = Theme.gold.cgColor
        fishingPanel.isHidden = true
        addSubview(fishingPanel)

        fishingTitle.font = Theme.display(13)
        fishingTitle.textColor = Theme.goldBright
        fishingPanel.addSubview(fishingTitle)

        fishingStatus.font = Theme.body(12)
        fishingStatus.textColor = Theme.textSecondary
        fishingStatus.adjustsFontSizeToFitWidth = true
        fishingStatus.minimumScaleFactor = 0.7
        fishingPanel.addSubview(fishingStatus)

        fishingBar.backgroundColor = UIColor(white: 1, alpha: 0.12)
        Theme.decorate(fishingBar, cornerRadius: 3)
        fishingBar.clipsToBounds = true
        fishingPanel.addSubview(fishingBar)

        fishingFill.backgroundColor = Theme.goldBright
        fishingFill.layer.cornerRadius = 3
        fishingBar.addSubview(fishingFill)

        for button in [fishingButton, fishingKeep, fishingSell] {
            button.titleLabel?.font = Theme.display(13)
            button.setTitleColor(Theme.void, for: .normal)
            button.backgroundColor = Theme.goldBright
            Theme.decorate(button, cornerRadius: 5)
            fishingPanel.addSubview(button)
        }
        fishingKeep.setTitle("KEEP", for: .normal)
        fishingSell.setTitle("SELL", for: .normal)
        fishingSell.backgroundColor = Theme.gold
        fishingKeep.isHidden = true
        fishingSell.isHidden = true

        fishingButton.addTarget(self, action: #selector(fishingTouchDown), for: .touchDown)
        fishingButton.addTarget(self, action: #selector(fishingTouchUp),
                                for: [.touchUpInside, .touchUpOutside, .touchCancel])
        fishingKeep.addTarget(self, action: #selector(fishingKeepTapped), for: .touchUpInside)
        fishingSell.addTarget(self, action: #selector(fishingSellTapped), for: .touchUpInside)

        for button in [fishingRod, fishingBait] {
            button.titleLabel?.font = Theme.display(10)
            button.setTitleColor(Theme.textSecondary, for: .normal)
            button.backgroundColor = Theme.void.withAlphaComponent(0.6)
            Theme.decorate(button, cornerRadius: 4)
            fishingPanel.addSubview(button)
        }
        fishingRod.setTitle("ROD", for: .normal)
        fishingBait.setTitle("BAIT", for: .normal)
        fishingRod.addTarget(self, action: #selector(fishingRodTapped), for: .touchUpInside)
        fishingBait.addTarget(self, action: #selector(fishingBaitTapped), for: .touchUpInside)
    }

    @objc private func fishingTouchDown() {
        switch fishingPhase {
        case 3: onFishHook?()
        case 4: onFishReel?(true)
        default: onFishCast?(true)
        }
    }

    @objc private func fishingTouchUp() {
        if fishingPhase == 0 || fishingPhase == 1 { onFishCast?(false) }
        if fishingPhase == 4 { onFishReel?(false) }
    }

    @objc private func fishingKeepTapped() { onFishResolve?(true) }
    @objc private func fishingSellTapped() { onFishResolve?(false) }
    @objc private func fishingRodTapped() { onFishRod?() }
    @objc private func petsTapped() { onPets?() }
    @objc private func huntTapped() { onHunt?() }
    @objc private func strikeTapped() { onHuntStrike?() }
    @objc private func gatherTapped() { onGather?() }
    @objc private func buildTapped() { onBuild?() }
    @objc private func travelTapped() { onTravel?() }
    @objc private func shipTapped() { onShip?() }
    @objc private func fishingBaitTapped() { onFishBait?() }

    // MARK: State

    private var xpFraction: Float = 0
    private var bossFraction: Float = 0

    /// Refreshes every widget from the runtime snapshot.
    func update(hud: DIHud) {
        levelLabel.text = "\(hud.level)"
        classLabel.text = bridge.hudText(HudText.className.rawValue)
        goldLabel.text = "\(hud.gold)  ·  \(bridge.hudText(HudText.region.rawValue))"
        petLabel.text = hud.petCount > 0
            ? "\(bridge.petStatusText)  ·  Lv \(hud.petLevel)  ▸"
            : "COMPANIONS ▸"
        if hud.huntNearTracks != 0 || hud.huntPhase != 0 {
            huntLabel.text = hud.huntNearTracks != 0
                ? "HUNTING ▸  tracks nearby"
                : "HUNTING ▸  stalking"
            huntLabel.textColor = Theme.goldBright
        } else {
            huntLabel.text = "HUNTING ▸"
            huntLabel.textColor = Theme.textSecondary
        }
        strikeButton.isHidden = hud.huntPhase != 3

        buildLabel.text = "BUILDING ▸"
        buildLabel.textColor = Theme.textSecondary

        if hud.travelPhase == 1 {
            travelLabel.text = "TRAVEL ▸  on the road"
            travelLabel.textColor = Theme.goldBright
        } else if hud.travelVehicle.0 != 0 {
            travelLabel.text = "TRAVEL ▸  \(bridge.travelVehicleText)"
            travelLabel.textColor = Theme.goldBright
        } else {
            travelLabel.text = "TRAVEL ▸"
            travelLabel.textColor = Theme.textSecondary
        }

        if hud.planetActive != 0 {
            shipLabel.text = "SHIPYARD ▸  \(bridge.planetNameText)"
            shipLabel.textColor = Theme.goldBright
        } else if hud.shipReady != 0 {
            shipLabel.text = "SHIPYARD ▸  space-worthy"
            shipLabel.textColor = Theme.goldBright
        } else if hud.shipBuilding != 0 {
            shipLabel.text = "SHIPYARD ▸  installing \(hud.shipStage + 1)/\(hud.shipStageCount)"
            shipLabel.textColor = Theme.goldBright
        } else {
            shipLabel.text = "SHIPYARD ▸  \(hud.shipStage)/\(hud.shipStageCount)"
            shipLabel.textColor = Theme.textSecondary
        }

        if hud.gatherNearNode != 0 || hud.gatherPhase != 0 {
            gatherLabel.text = hud.gatherNearNode != 0
                ? "GATHERING ▸  site in reach"
                : "GATHERING ▸  harvesting"
            gatherLabel.textColor = Theme.goldBright
        } else {
            gatherLabel.text = "GATHERING ▸"
            gatherLabel.textColor = Theme.textSecondary
        }
        xpFraction = hud.xpFrac

        healthOrb.fraction = hud.healthMax > 0 ? hud.health / hud.healthMax : 0
        resourceOrb.fraction = hud.resourceMax > 0 ? hud.resource / hud.resourceMax : 0
        potionButton.setTitle("POTION ×\(hud.potions)", for: .normal)
        let hasPotions = hud.potions > 0
        potionButton.backgroundColor = hasPotions
            ? Theme.health.withAlphaComponent(0.88) : Theme.panel.withAlphaComponent(0.82)
        potionButton.setTitleColor(hasPotions ? .white : Theme.textMuted, for: .normal)

        bossCard.isHidden = hud.bossActive == 0
        if hud.bossActive != 0 {
            bossName.text = bridge.hudText(HudText.boss.rawValue)
            bossFraction = hud.bossFrac
        }

        let prompt = bridge.hudText(HudText.prompt.rawValue)
        let showPrompt = !prompt.isEmpty && hud.dialogueOpen == 0
        promptPill.text = showPrompt ? "‹ \(prompt) ›" : nil
        promptPill.isHidden = !showPrompt
        promptButton.setTitle(prompt.uppercased(), for: .normal)
        promptButton.isHidden = !showPrompt

        questTitle.text = bridge.hudText(HudText.questTitle.rawValue)
        questObjective.text = bridge.hudText(HudText.questObjective.rawValue)

        // NPC dialogue overlay (computed before the tutorial so both stay tidy).
        let dialogueShown = hud.dialogueOpen != 0

        // Opening tutorial card: compact and only while the tutorial is live.
        let tutorialName = bridge.hudText(HudText.tutorialTitle.rawValue)
        let showTutorial = hud.openingActive != 0 && hud.openingComplete == 0 &&
            !tutorialName.isEmpty && hud.dead == 0 && !dialogueShown
        tutorialCard.isHidden = !showTutorial
        if showTutorial {
            let stepNumber = min(hud.tutorialStep + 1, max(hud.tutorialTotal, 1))
            tutorialTitle.text = "\(stepNumber)/\(hud.tutorialTotal)  ·  \(tutorialName.uppercased())"
            tutorialObjective.text = bridge.hudText(HudText.tutorialObjective.rawValue)
            tutorialHint.text = bridge.hudText(HudText.tutorialHint.rawValue)
        }
        for label in [petLabel, huntLabel, gatherLabel, buildLabel, travelLabel, shipLabel] {
            label.isHidden = dialogueShown
        }

        dialoguePanel.isHidden = !dialogueShown
        if dialogueShown {
            dialogueSpeaker.text = bridge.hudText(HudText.dialogueSpeaker.rawValue)
            dialogueRole.text = bridge.hudText(HudText.dialogueRole.rawValue)
            dialogueText.text = bridge.hudText(HudText.dialogueText.rawValue)
            let optionCount = min(dialogueButtons.count, bridge.dialogueOptionCount())
            for (index, button) in dialogueButtons.enumerated() {
                if index < optionCount {
                    button.setTitle(bridge.dialogueOption(index), for: .normal)
                    button.isHidden = false
                } else {
                    button.isHidden = true
                }
            }
        }

        for (index, slot) in slots.enumerated() {
            let locked = hud.openingActive != 0 && hud.openingComplete == 0 && index > 1
            slot.update(ability: bridge.abilityState(index), locked: locked)
        }

        updateFishing(hud)
        deathOverlay.isHidden = hud.dead == 0
        setNeedsLayout()
    }

    private var fishFraction: Float = 0

    private func updateFishing(_ hud: DIHud) {
        fishingPhase = hud.fishingPhase
        let active = hud.fishingNearWater != 0 || hud.fishingPhase != 0
        fishingPanel.isHidden = !active
        guard active else { return }

        let phase = Int(hud.fishingPhase)
        fishingTitle.text = (phase == 5 ? "CATCH" : "FISHING")
            + "  ·  lvl \(hud.fishingLevel)"
        fishingStatus.text = bridge.fishingStatusText

        fishingKeep.isHidden = phase != 5
        fishingSell.isHidden = phase != 5
        fishingButton.isHidden = phase == 5

        switch phase {
        case 1:
            fishingButton.setTitle("RELEASE TO CAST", for: .normal)
            fishFraction = hud.fishingCastPower
        case 2:
            fishingButton.setTitle("WAITING FOR A BITE…", for: .normal)
            fishFraction = 0
        case 3:
            fishingButton.setTitle("HOOK IT!", for: .normal)
            fishFraction = 0
        case 4:
            fishingButton.setTitle("HOLD TO REEL", for: .normal)
            fishFraction = hud.fishingProgress
        default:
            fishingButton.setTitle("CAST", for: .normal)
            fishFraction = 0
        }

        fishingFill.backgroundColor = hud.fishingTension > 0.72 ? Theme.danger : Theme.goldBright
        fishingButton.backgroundColor = phase == 3 ? Theme.danger : Theme.goldBright
        fishingButton.layer.opacity = phase == 2 ? 0.65 : 1
        fishingButton.isEnabled = phase != 2
        setNeedsLayout()
    }

    private var toastSequence = 0

    func show(event: WorldEvent) {
        let tint: UIColor
        switch event.kind {
        case EventKind.loot.rawValue: tint = Theme.goldBright
        case EventKind.levelUp.rawValue: tint = Theme.xp
        case EventKind.quest.rawValue: tint = UIColor(red: 0.2, green: 0.78, blue: 0.5, alpha: 1)
        case EventKind.boss.rawValue: tint = Theme.danger
        case EventKind.danger.rawValue: tint = Theme.danger
        default: tint = Theme.textSecondary
        }
        let toast = ToastView(text: event.text, tint: tint)
        toastSequence += 1
        let tag = toastSequence
        toast.tag = tag
        toast.translatesAutoresizingMaskIntoConstraints = false
        toast.heightAnchor.constraint(equalToConstant: 34).isActive = true
        toastColumn.addArrangedSubview(toast)
        while toastColumn.arrangedSubviews.count > 3 {
            toastColumn.arrangedSubviews.first?.removeFromSuperview()
        }
        UIView.animate(withDuration: 0.22, animations: { toast.alpha = 1 }) { _ in
            UIView.animate(withDuration: 0.4, delay: 2.6, options: [], animations: {
                toast.alpha = 0
            }, completion: { _ in
                if toast.tag == tag { toast.removeFromSuperview() }
            })
        }
    }

    /// Positions floating damage numbers using the current view-projection.
    func show(damage numbers: UnsafeBufferPointer<DIDamageNumber>,
              viewProj: simd_float4x4, size: CGSize) {
        for (index, label) in damageLabels.enumerated() {
            guard index < numbers.count else {
                label.isHidden = true
                continue
            }
            let number = numbers[index]
            let clip = viewProj * SIMD4<Float>(number.x, number.y, number.z, 1)
            guard clip.w > 0.001 else {
                label.isHidden = true
                continue
            }
            let ndcX = clip.x / clip.w
            let ndcY = clip.y / clip.w
            guard abs(ndcX) < 1.25, abs(ndcY) < 1.25 else {
                label.isHidden = true
                continue
            }
            let progress = number.maxAge > 0 ? number.age / number.maxAge : 1
            let rise = CGFloat(progress) * 46
            label.isHidden = false
            label.text = number.crit != 0
                ? String(format: "%.0f!", number.value)
                : String(format: "%.0f", number.value)
            label.textColor = number.crit != 0 ? Theme.xp : Theme.textPrimary
            label.font = Theme.mono(number.crit != 0 ? 19 : 15)
            label.alpha = CGFloat(max(0, 1 - progress))
            let screenX = CGFloat(ndcX * 0.5 + 0.5)
            let screenY = CGFloat(ndcY * 0.5 + 0.5)
            let originX = screenX * size.width
            let originY = (1 - screenY) * size.height
            label.frame = CGRect(x: originX - 44, y: originY - 16 - rise,
                                 width: 88, height: 24)
        }
    }

    // MARK: Touch routing

    /// Decorative panels must not swallow world taps, so anything that is not
    /// an actual control falls through to the Metal view below.
    override func hitTest(_ point: CGPoint, with event: UIEvent?) -> UIView? {
        guard let hit = super.hitTest(point, with: event) else { return nil }
        return isInteractive(hit) ? hit : nil
    }

    private func isInteractive(_ start: UIView) -> Bool {
        var current: UIView? = start
        while let candidate = current, candidate !== self {
            if candidate is UIControl { return true }
            if let gestures = candidate.gestureRecognizers, !gestures.isEmpty { return true }
            current = candidate.superview
        }
        return false
    }

    // MARK: Actions

    @objc private func interactTapped() { onInteract?() }
    @objc private func dialogueOptionTapped(_ sender: UIButton) { onDialogueUse?(sender.tag) }
    @objc private func menuTapped() { onMenu?() }
    @objc private func bagTapped() { onBag?() }
    @objc private func actionsTapped() { onActions?() }
    @objc private func potionTapped() { onPotion?() }
    @objc private func respawnTapped() { onRespawn?() }
    @objc private func fireDown() { onFire?(true) }
    @objc private func fireUp() { onFire?(false) }
    @objc private func dashDown() { onDash?(true) }
    @objc private func dashUp() { onDash?(false) }
}
