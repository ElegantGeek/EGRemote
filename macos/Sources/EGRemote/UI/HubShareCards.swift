import AppKit
import CoreImage.CIFilterBuiltins
import QuartzCore

// MARK: - QR Code Generator

enum QRCodeImage {
    private static let context = CIContext()

    static func make(from string: String) -> NSImage? {
        let filter = CIFilter.qrCodeGenerator()
        filter.message = string.data(using: .utf8)!
        filter.correctionLevel = "L"
        guard let output = filter.outputImage else { return nil }
        let extent = output.extent.integral
        let n = Int(extent.width)
        guard n >= 21, n == Int(extent.height) else { return nil }

        // Render 1-pixel-per-module bitmap (top-down RGBA8) to read module matrix.
        var pixels = [UInt8](repeating: 255, count: n * n * 4)
        context.render(
            output,
            toBitmap: &pixels,
            rowBytes: n * 4,
            bounds: extent,
            format: .RGBA8,
            colorSpace: CGColorSpaceCreateDeviceRGB()
        )

        // Crop CoreImage's outer quiet zone to the active QR module bounds.
        var minX = n, maxX = -1, minY = n, maxY = -1
        for y in 0..<n {
            for x in 0..<n where pixels[(y * n + x) * 4] < 128 {
                if x < minX { minX = x }
                if x > maxX { maxX = x }
                if y < minY { minY = y }
                if y > maxY { maxY = y }
            }
        }
        let q = maxX - minX + 1
        guard q >= 21, q == (maxY - minY + 1) else { return nil }

        let canvasSize: CGFloat = 352 // 4x of 88pt
        let m = canvasSize / CGFloat(q)
        guard let cgCtx = CGContext(
            data: nil,
            width: Int(canvasSize),
            height: Int(canvasSize),
            bitsPerComponent: 8,
            bytesPerRow: 0,
            space: CGColorSpaceCreateDeviceRGB(),
            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue
        ) else { return nil }

        cgCtx.setAllowsAntialiasing(true)
        cgCtx.setShouldAntialias(true)
        let fg = CGColor(srgbRed: 0.11, green: 0.11, blue: 0.13, alpha: 1.0)
        cgCtx.setFillColor(fg)
        cgCtx.setStrokeColor(fg)

        // CIContext.render writes top-down (y=0 is top row).
        // After cropping to [minX...maxX, minY...maxY], the three 7x7 finder patterns
        // sit at top-left (0,0), top-right (q-7,0), and bottom-left (0,q-7).
        func isFinder(_ x: Int, _ y: Int) -> Bool {
            (x < 7 && y < 7) || (x >= q - 7 && y < 7) || (x < 7 && y >= q - 7)
        }

        // Draw non-finder modules cleanly (CGContext is bottom-up, so flip Y).
        let overlap: CGFloat = 0.25
        for y in 0..<q {
            for x in 0..<q {
                if isFinder(x, y) { continue }
                let sx = minX + x
                let sy = minY + y
                if pixels[(sy * n + sx) * 4] < 128 {
                    let rect = CGRect(
                        x: CGFloat(x) * m - overlap * 0.5,
                        y: CGFloat(q - 1 - y) * m - overlap * 0.5,
                        width: m + overlap,
                        height: m + overlap
                    )
                    cgCtx.fill(rect)
                }
            }
        }

        // Draw the three 7x7 finder patterns with only the outer-facing corner rounded.
        enum OuterCorner { case topLeft, topRight, bottomLeft }
        func oneCornerPath(_ r: CGRect, corner: OuterCorner, radius: CGFloat) -> CGPath {
            let p = CGMutablePath()
            let tl: CGFloat = corner == .topLeft ? radius : 0
            let tr: CGFloat = corner == .topRight ? radius : 0
            let bl: CGFloat = corner == .bottomLeft ? radius : 0
            p.move(to: CGPoint(x: r.minX + tl, y: r.maxY))
            p.addArc(tangent1End: CGPoint(x: r.maxX, y: r.maxY), tangent2End: CGPoint(x: r.maxX, y: r.minY), radius: tr)
            p.addArc(tangent1End: CGPoint(x: r.maxX, y: r.minY), tangent2End: CGPoint(x: r.minX, y: r.minY), radius: 0)
            p.addArc(tangent1End: CGPoint(x: r.minX, y: r.minY), tangent2End: CGPoint(x: r.minX, y: r.maxY), radius: bl)
            p.addArc(tangent1End: CGPoint(x: r.minX, y: r.maxY), tangent2End: CGPoint(x: r.maxX, y: r.maxY), radius: tl)
            p.closeSubpath()
            return p
        }

        let finders: [(Int, Int, OuterCorner)] = [
            (0, 0, .topLeft),
            (q - 7, 0, .topRight),
            (0, q - 7, .bottomLeft),
        ]
        cgCtx.setLineJoin(.miter)
        for (fx, fy, corner) in finders {
            let bx = CGFloat(fx) * m
            let by = CGFloat(q - fy - 7) * m
            let ringRect = CGRect(x: bx + 0.5 * m, y: by + 0.5 * m, width: 6 * m, height: 6 * m)
            cgCtx.setLineWidth(m)
            cgCtx.addPath(oneCornerPath(ringRect, corner: corner, radius: 2.0 * m))
            cgCtx.strokePath()

            let coreRect = CGRect(x: bx + 2 * m, y: by + 2 * m, width: 3 * m, height: 3 * m)
            cgCtx.addPath(oneCornerPath(coreRect, corner: corner, radius: 1.0 * m))
            cgCtx.fillPath()
        }

        guard let cg = cgCtx.makeImage() else { return nil }
        return NSImage(cgImage: cg, size: NSSize(width: canvasSize, height: canvasSize))
    }

    @MainActor
    static func makeCrispView(image: NSImage? = nil) -> NSView {
        let view = NSView()
        view.wantsLayer = true
        view.translatesAutoresizingMaskIntoConstraints = false
        view.layer?.magnificationFilter = .linear
        view.layer?.minificationFilter = .trilinear
        view.layer?.contentsGravity = .resizeAspect
        setCrispImage(image, on: view)
        return view
    }

    @MainActor
    static func setCrispImage(_ image: NSImage?, on view: NSView) {
        view.layer?.contents = image?.cgImage(forProposedRect: nil, context: nil, hints: nil)
    }
}

@MainActor
private struct QRCodeBadge {
    static let badgeSize: CGFloat = 88

    let view = ThemedView()
    private let qrView = QRCodeImage.makeCrispView()
    private var currentURL: String?

    init() {
        view.pinSize(width: Self.badgeSize, height: Self.badgeSize)
        view.layer?.cornerRadius = 8
        view.layer?.cornerCurve = .continuous
        view.addSubview(qrView)
        qrView.pinCenter(in: view)
        let qrWidth = qrView.widthAnchor.constraint(equalToConstant: Self.badgeSize)
        let qrHeight = qrView.heightAnchor.constraint(equalToConstant: Self.badgeSize)
        NSLayoutConstraint.activate([qrWidth, qrHeight])
        view.onAppearance = { container, dark in
            container.layer?.backgroundColor = dark ? NSColor.white.cgColor : nil
            let size: CGFloat = dark ? (Self.badgeSize - 8) : Self.badgeSize
            qrWidth.constant = size
            qrHeight.constant = size
        }
    }

    mutating func update(url: String?) {
        if let url {
            if url != currentURL {
                currentURL = url
                let image = QRCodeImage.make(from: url)
                QRCodeImage.setCrispImage(image, on: qrView)
                view.isHidden = (image == nil)
            }
        } else {
            currentURL = nil
            QRCodeImage.setCrispImage(nil, on: qrView)
            view.isHidden = true
        }
    }
}

@MainActor
private func configureShareCopyButton(_ button: ModernButton, copied: Bool, lang: AppLanguage) {
    button.variant = copied ? .success : .primary
    button.setStableWidth(
        forTitles: [lang.t("share.copyLink"), lang.t("share.copied")],
        leadingSymbols: ["link", "checkmark"]
    )
    button.configure(
        title: copied ? lang.t("share.copied") : lang.t("share.copyLink"),
        leadingSymbol: copied ? "checkmark" : "link"
    )
}

@MainActor
private func configureTotpCopyButton(_ button: ModernButton, copied: Bool, lang: AppLanguage) {
    button.variant = copied ? .success : .secondary
    button.setStableWidth(
        forTitles: [lang.t("direct.totp.copyLink"), lang.t("share.copied")],
        leadingSymbols: ["doc.on.doc", "checkmark"]
    )
    button.configure(
        title: copied ? lang.t("share.copied") : lang.t("direct.totp.copyLink"),
        leadingSymbol: copied ? "checkmark" : "doc.on.doc"
    )
}

@MainActor
func configureAICopyButton(_ button: ModernButton, copied: Bool, lang: AppLanguage) {
    button.variant = copied ? .success : .secondary
    button.configure(
        title: copied ? lang.t("ai.copied") : lang.t("ai.copy"),
        leadingSymbol: copied ? "checkmark" : "doc.on.doc"
    )
}

// MARK: - Dependency Install Section

/// Determinate progress bar used by the Tailscale / EasyTier one-click installer.
@MainActor
private final class InstallProgressBar: NSView {
    private let fillView = ThemedView(style: .fill(.controlAccentColor))
    private var fillWidth: NSLayoutConstraint!

    var progress: Double = 0 {
        didSet { layoutFill() }
    }

    override init(frame: NSRect) {
        super.init(frame: frame)
        wantsLayer = true
        layer?.cornerRadius = 3.5
        layer?.masksToBounds = true
        layer?.backgroundColor = NSColor.labelColor.withAlphaComponent(0.12).cgColor
        translatesAutoresizingMaskIntoConstraints = false
        pinSize(height: 7)

        fillView.layer?.cornerRadius = 3.5
        fillView.translatesAutoresizingMaskIntoConstraints = false
        addSubview(fillView)
        NSLayoutConstraint.activate([
            fillView.leadingAnchor.constraint(equalTo: leadingAnchor),
            fillView.topAnchor.constraint(equalTo: topAnchor),
            fillView.bottomAnchor.constraint(equalTo: bottomAnchor)
        ])
        fillWidth = fillView.widthAnchor.constraint(equalTo: widthAnchor, multiplier: 0)
        fillWidth.isActive = true
        layoutFill()
    }

    required convenience init?(coder: NSCoder) { fatalError() }

    private func layoutFill() {
        let clamped = min(1, max(0, progress))
        fillWidth.isActive = false
        fillWidth = fillView.widthAnchor.constraint(equalTo: widthAnchor, multiplier: clamped)
        fillWidth.isActive = true
        fillView.isHidden = clamped <= 0.001
    }
}

/// Shared install CTA / progress / error block for the two dependency cards.
@MainActor
final class DependencyInstallSection: NSView {
    var onInstall: (() -> Void)?
    var onRetry: (() -> Void)?
    var onOpenSite: (() -> Void)?

    private let actionButton = ModernButton(variant: .primary, compact: false)
    private let progressBar = InstallProgressBar()
    private let percentLabel = HubTheme.makeLabel("0%", size: 11.5, weight: .medium, monospaced: true, color: .secondaryLabelColor)
    private let stageLabel = HubTheme.makeLabel("", size: 11.5, color: .secondaryLabelColor)
    private let errorTitleLabel = HubTheme.makeLabel("", size: 12.5, weight: .semibold, color: .systemOrange)
    private let errorDetailLabel = HubTheme.makeLabel("", size: 12, color: .systemOrange, singleLine: false)
    private let retryButton = ModernButton(variant: .secondary, compact: true)
    private let siteButton = ModernButton(variant: .secondary, compact: true)

    private lazy var progressRow = HubTheme.makeStack([progressBar, percentLabel], orientation: .horizontal, alignment: .centerY, spacing: 8)
    private lazy var errorRow = HubTheme.makeStack([retryButton, siteButton], orientation: .horizontal, alignment: .centerY, spacing: 8)

    override init(frame: NSRect) {
        super.init(frame: frame)
        translatesAutoresizingMaskIntoConstraints = false

        progressBar.pinSize(width: 180)
        percentLabel.setContentHuggingPriority(.required, for: .horizontal)
        retryButton.configure(title: AppLanguage.shared.t("installer.retry"))
        siteButton.configure(title: AppLanguage.shared.t("installer.officialSite"))
        retryButton.onClick = { [weak self] in self?.onRetry?() }
        siteButton.onClick = { [weak self] in self?.onOpenSite?() }

        let stack = HubTheme.makeStack(
            [actionButton, progressRow, stageLabel, errorTitleLabel, errorDetailLabel, errorRow],
            orientation: .vertical,
            alignment: .leading,
            spacing: 10
        )
        addSubview(stack)
        stack.pinEdges(to: self)
    }

    required convenience init?(coder: NSCoder) { fatalError() }

    func update(
        snapshot: DependencyInstaller.Snapshot,
        product: String,
        ctaTitle: String,
        siteURL: URL?,
        lang: AppLanguage
    ) {
        siteButton.isHidden = siteURL == nil
        switch snapshot.state {
        case .idle, .done:
            actionButton.isHidden = false
            actionButton.isLoading = false
            actionButton.isEnabled = true
            actionButton.configure(title: ctaTitle, leadingSymbol: "arrow.down.circle")
            actionButton.onClick = { [weak self] in self?.onInstall?() }
            progressRow.isHidden = true
            stageLabel.isHidden = true
            errorTitleLabel.isHidden = true
            errorDetailLabel.isHidden = true
            errorRow.isHidden = true

        case .downloading, .verifying, .installing:
            let phaseKey: String
            switch snapshot.state {
            case .downloading: phaseKey = "installer.phase.getting"
            case .verifying: phaseKey = "installer.phase.verifying"
            default: phaseKey = "installer.phase.installing"
            }
            let phase = lang.t(phaseKey)
            actionButton.isHidden = false
            actionButton.isLoading = true
            actionButton.isEnabled = false
            actionButton.configure(title: "\(phase) \(product)…")
            actionButton.onClick = nil
            let percent = Int((snapshot.progress * 100 + 0.5).rounded(.down))
            percentLabel.stringValue = "\(min(100, max(0, percent)))%"
            progressBar.progress = snapshot.progress
            progressRow.isHidden = false
            stageLabel.stringValue = "\(phase) \(product)…"
            stageLabel.isHidden = false
            errorTitleLabel.isHidden = true
            errorDetailLabel.isHidden = true
            errorRow.isHidden = true

        case .error:
            actionButton.isHidden = true
            progressRow.isHidden = true
            stageLabel.isHidden = true
            errorTitleLabel.isHidden = false
            errorDetailLabel.isHidden = false
            errorRow.isHidden = false
            errorTitleLabel.stringValue = lang.t("installer.failed")
            errorDetailLabel.stringValue = snapshot.error?.isEmpty == false
                ? snapshot.error!
                : lang.t("installer.failedFallback")
            retryButton.configure(title: lang.t("installer.retry"))
            siteButton.configure(title: lang.t("installer.officialSite"))
        }
    }
}

// MARK: - Port Editor Popover

final class PortEditorViewController: NSViewController {
    private let initialPort: UInt16
    private let onApplyPort: (UInt16, @escaping @MainActor (String?) -> Void) -> Void
    private let onDismiss: () -> Void

    private let titleLabel = HubTheme.makeLabel("", size: 12.5, weight: .semibold)
    private let textField = NSTextField()
    private let applyButton = ModernButton(variant: .primary, compact: true)
    private let footnoteLabel = HubTheme.makeLabel("", size: 11, color: .secondaryLabelColor, singleLine: false)
    private var isApplying = false
    private var applyGen: UInt64 = 0

    init(
        initialPort: UInt16,
        onApplyPort: @escaping (UInt16, @escaping @MainActor (String?) -> Void) -> Void,
        onDismiss: @escaping () -> Void
    ) {
        self.initialPort = initialPort
        self.onApplyPort = onApplyPort
        self.onDismiss = onDismiss
        super.init(nibName: nil, bundle: nil)
    }

    required convenience init?(coder: NSCoder) { fatalError() }

    override func loadView() {
        let lang = AppLanguage.shared
        let container = NSView()
        container.translatesAutoresizingMaskIntoConstraints = false

        titleLabel.stringValue = lang.t("direct.portTitle")

        textField.translatesAutoresizingMaskIntoConstraints = false
        textField.bezelStyle = .roundedBezel
        textField.font = NSFont.monospacedSystemFont(ofSize: 12.5, weight: .regular)
        textField.placeholderString = "7444"
        textField.stringValue = String(initialPort)
        textField.target = self
        textField.action = #selector(submitDraftAction(_:))
        (textField.cell as? NSTextFieldCell)?.sendsActionOnEndEditing = false
        textField.pinSize(width: 96)

        applyButton.configure(title: lang.t("direct.portApply"))
        applyButton.onClick = { [weak self] in self?.submitDraft() }

        let inputRow = HubTheme.makeStack([textField, applyButton], orientation: .horizontal, alignment: .centerY, spacing: 8)
        footnoteLabel.stringValue = lang.t("direct.portHint")
        footnoteLabel.preferredMaxLayoutWidth = 196

        let stack = HubTheme.makeStack([titleLabel, inputRow, footnoteLabel], orientation: .vertical, alignment: .leading, spacing: 10)
        container.addSubview(stack)
        container.pinSize(width: 224)
        stack.pinEdges(to: container, inset: 14)

        self.view = container
    }

    override func viewWillDisappear() {
        super.viewWillDisappear()
        applyGen &+= 1
    }

    func setError(_ message: String?) {
        if let message {
            footnoteLabel.stringValue = message
            footnoteLabel.textColor = .systemOrange
        } else {
            footnoteLabel.stringValue = AppLanguage.shared.t("direct.portHint")
            footnoteLabel.textColor = .secondaryLabelColor
        }
    }

    @objc private func submitDraftAction(_ sender: Any?) {
        submitDraft()
    }

    private func submitDraft() {
        guard !isApplying else { return }
        let lang = AppLanguage.shared
        let trimmed = textField.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let num = Int(trimmed), (1024...65535).contains(num),
              num != Int(TSAccess.localPort), num != TSAccess.remotePort else {
            setError(lang.t("direct.portInvalid"))
            return
        }
        isApplying = true
        applyButton.isEnabled = false
        applyGen &+= 1
        let gen = applyGen
        onApplyPort(UInt16(num)) { [weak self] err in
            guard let self else { return }
            self.isApplying = false
            self.applyButton.isEnabled = true
            guard self.applyGen == gen, self.isViewLoaded, self.view.window != nil else { return }
            if let err {
                self.setError(err)
            } else {
                self.setError(nil)
                self.onDismiss()
            }
        }
    }
}

// MARK: - Tailscale Share Card

@MainActor
final class TailscaleShareCard {
    let view = NSView()
    var onCopyLink: (() -> Void)? {
        get { copyButton.onClick }
        set { copyButton.onClick = newValue }
    }
    var onCopyErrorForAI: (() -> Void)? {
        get { aiCopyButton.onClick }
        set { aiCopyButton.onClick = newValue }
    }
    var onInstall: (() -> Void)?
    var onRetry: (() -> Void)?

    private let deviceNameLabel = HubTheme.makeLabel("", size: 15, weight: .semibold)
    private let subtitleLabel = InlineLinkLabel(size: 12.5)
    private let tailscaleActionButton = ModernButton(variant: .secondary, compact: true)
    private let aiCopyButton = ModernButton(variant: .secondary, compact: true, title: AppLanguage.shared.t("ai.copy"))
    private let copyButton = ModernButton(variant: .primary, compact: false)
    private let installSection = DependencyInstallSection()
    private var qrBadge = QRCodeBadge()

    init() {
        let iconBadge = IconBadge(
            size: 40,
            cornerRadius: 11,
            symbol: HostController.localDeviceType == "desktop" ? "desktopcomputer" : "laptopcomputer",
            symbolSize: 18,
            symbolWeight: .medium,
            tone: .accent
        )
        view.translatesAutoresizingMaskIntoConstraints = false
        deviceNameLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)

        let titleStack = HubTheme.makeStack([deviceNameLabel, subtitleLabel], orientation: .vertical, alignment: .leading, spacing: 2)
        let headerRow = HubTheme.makeStack([iconBadge.view, titleStack], orientation: .horizontal, alignment: .centerY, spacing: 12)

        aiCopyButton.isHidden = true

        let leftStack = HubTheme.makeStack([headerRow, tailscaleActionButton, aiCopyButton, copyButton, installSection], orientation: .vertical, alignment: .leading, spacing: 12)
        let spacer = HubTheme.makeSpacer(minWidth: 8, priority: .init(1))
        let mainRow = HubTheme.makeStack([leftStack, spacer, qrBadge.view], orientation: .horizontal, alignment: .centerY, spacing: 14)
        view.addSubview(mainRow)
        mainRow.pinEdges(to: view)
    }

    func update(state: HubState, lang: AppLanguage) {
        let httpsRequired = state.networkError?.contains("login.tailscale.com/admin/dns") == true
        let notInstalled = state.networkError == TSAccess.AccessError.notInstalled.errorDescription
        let showAI = state.networkError.map { !AITroubleshoot.isSimpleTailscalePrerequisite($0) } ?? false

        deviceNameLabel.stringValue = state.deviceName
        installSection.isHidden = !notInstalled
        installSection.onInstall = { [weak self] in self?.onInstall?() }
        installSection.onRetry = { [weak self] in self?.onRetry?() }
        installSection.onOpenSite = {
            if let url = DependencyInstaller.Target.tailscale.officialSiteURL {
                NSWorkspace.shared.open(url)
            }
        }
        if let error = state.networkError {
            let tunRequired = error == TSAccess.AccessError.tunRequired.errorDescription
            if notInstalled {
                subtitleLabel.setPlainText(lang.t("tailscale.notInstalled"), color: .systemOrange)
                installSection.update(
                    snapshot: state.installerTailscale,
                    product: "Tailscale",
                    ctaTitle: lang.t("tailscale.getTailscale"),
                    siteURL: DependencyInstaller.Target.tailscale.officialSiteURL,
                    lang: lang
                )
            } else if httpsRequired {
                subtitleLabel.setPlainText(lang.t("tailscale.httpsRequired"), color: .systemOrange)
            } else {
                let text = tunRequired ? lang.t("tailscale.tunRequired") : (showAI ? lang.t("ai.tailscaleFailed") : error)
                subtitleLabel.setPlainText(text, color: .systemOrange)
            }
        } else if state.remoteURL != nil {
            subtitleLabel.setPlainText(lang.t("share.scanOrCopy"), color: .secondaryLabelColor)
        } else {
            subtitleLabel.setPlainText(lang.t("share.connecting"), color: .secondaryLabelColor)
        }

        tailscaleActionButton.isHidden = !httpsRequired
        if httpsRequired {
            tailscaleActionButton.configure(title: lang.t("tailscale.openConsole"), leadingSymbol: "arrow.up.right")
            tailscaleActionButton.onClick = {
                if let url = URL(string: "https://login.tailscale.com/admin/dns") {
                    NSWorkspace.shared.open(url)
                }
            }
        }

        aiCopyButton.isHidden = !showAI
        if showAI {
            configureAICopyButton(aiCopyButton, copied: state.aiCopiedTarget == .tailscale, lang: lang)
        }

        let hasURL = state.remoteURL != nil
        copyButton.isHidden = !hasURL
        if hasURL {
            configureShareCopyButton(copyButton, copied: state.copied, lang: lang)
        }
        qrBadge.update(url: state.remoteURL)
    }
}

// MARK: - Direct Share Card

@MainActor
final class DirectShareCard: NSObject, NSTextFieldDelegate {
    let view = NSView()
    var onToggleEnabled: ((Bool) -> Void)?
    var onSelectAddress: ((String) -> Void)?
    var onCopyLink: (() -> Void)?
    var onRotateToken: (() -> Void)?
    var onVerifyTotp: ((String, @escaping @MainActor (String?) -> Void) -> Void)?
    var onSetPort: ((UInt16, @escaping @MainActor (String?) -> Void) -> Void)?
    var onCopyErrorForAI: (() -> Void)? {
        get { aiCopyButton.onClick }
        set { aiCopyButton.onClick = newValue }
    }

    private let iconBadge = IconBadge(
        size: 40,
        cornerRadius: 11,
        symbol: "network",
        symbolSize: 18,
        symbolWeight: .medium,
        tone: .accent
    )
    private let titleLabel = HubTheme.makeLabel("", size: 15, weight: .semibold)
    let portPill = HubActionControl()
    private let portLabel = HubTheme.makeLabel("", size: 11, weight: .medium, monospaced: true, color: .secondaryLabelColor)
    private let subtitleLabel = HubTheme.makeLabel("", size: 12.5, color: .secondaryLabelColor)
    private let enableSwitch = NSSwitch()

    private let expandedStack = HubTheme.makeStack(orientation: .vertical, alignment: .width, spacing: 16)
    private let noInterfaceLabel = HubTheme.makeLabel("", size: 12, color: .secondaryLabelColor)
    private let interfacePicker = HubActionControl()
    private let interfaceLabel = HubTheme.makeLabel("", size: 12.5, weight: .medium, monospaced: true)
    private let interfaceChevron = HubTheme.makeSymbolView("chevron.up.down", size: 10, weight: .semibold, tint: .secondaryLabelColor)
    private let copyButton = ModernButton(variant: .primary, compact: false)
    private let aiCopyButton = ModernButton(variant: .secondary, compact: true, title: AppLanguage.shared.t("ai.copy"))
    private let aiRow = HubTheme.makeStack(orientation: .horizontal, alignment: .centerY, spacing: 8)
    private var qrBadge = QRCodeBadge()

    // TOTP binding section (separate from the connection QR)
    private let totpIconBadge = IconBadge(
        size: 30,
        cornerRadius: 8,
        symbol: "lock.shield",
        symbolSize: 14,
        symbolWeight: .medium,
        tone: .accent
    )
    private let totpTitleLabel = HubTheme.makeLabel("", size: 13, weight: .semibold)
    private let totpStatusLabel = HubTheme.makeLabel("", size: 11.5, weight: .semibold)
    private let totpSubtitleLabel = HubTheme.makeLabel("", size: 12, color: .secondaryLabelColor, singleLine: false)
    private let totpPendingStack = HubTheme.makeStack(orientation: .vertical, alignment: .width, spacing: 8)
    private let totpCopyButton = ModernButton(variant: .secondary, compact: true)
    private let totpCodeField = NSTextField()
    private let totpVerifyButton = ModernButton(variant: .primary, compact: true)
    private let totpErrorLabel = HubTheme.makeLabel("", size: 11.5, color: .systemOrange, singleLine: false)
    private var totpQrBadge = QRCodeBadge()
    private let totpBoundRow = HubTheme.makeStack(orientation: .horizontal, alignment: .centerY, spacing: 8)
    private let totpBoundNoteLabel = HubTheme.makeLabel("", size: 11.5, color: .secondaryLabelColor, singleLine: false)
    private let totpResetButton = ModernButton(variant: .secondary, compact: true)

    private var currentInterfaces: [DirectNetworkInterface] = []
    private var selectedInterfaceAddress: String?
    private var currentPort: UInt16 = DirectNetworkConfig.defaultPort
    private var portPopover: NSPopover?
    private var currentState: HubState?
    private var totpVerifying = false
    private var totpCopied = false
    private var totpCopyResetWork: DispatchWorkItem?
    private var lastTotpBound: Bool?

    override init() {
        super.init()
        view.translatesAutoresizingMaskIntoConstraints = false

        portPill.wantsLayer = true
        portPill.translatesAutoresizingMaskIntoConstraints = false
        portPill.isPill = true
        portPill.tracksHover = true
        portPill.customAccessibilityLabel = AppLanguage.shared.t("direct.portTitle")
        portLabel.setContentCompressionResistancePriority(.required, for: .horizontal)
        portPill.addSubview(portLabel)
        portLabel.pinEdges(to: portPill, horizontal: 7, vertical: 2)
        portPill.hoverLabel = portLabel
        portPill.hoverFill = (.labelColor, 0.06, 0.11)
        portPill.onClick = { [weak self] in self?.togglePortPopover() }

        let titleRow = HubTheme.makeStack([titleLabel, portPill], orientation: .horizontal, alignment: .centerY, spacing: 6)
        subtitleLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)

        let headerTextStack = HubTheme.makeStack([titleRow, subtitleLabel], orientation: .vertical, alignment: .leading, spacing: 2)

        enableSwitch.controlSize = .small
        enableSwitch.translatesAutoresizingMaskIntoConstraints = false
        enableSwitch.target = self
        enableSwitch.action = #selector(switchToggled(_:))

        let topRow = HubTheme.makeStack([iconBadge.view, headerTextStack, HubTheme.makeSpacer(minWidth: 8), enableSwitch], orientation: .horizontal, alignment: .centerY, spacing: 12)

        interfacePicker.wantsLayer = true
        interfacePicker.translatesAutoresizingMaskIntoConstraints = false
        interfacePicker.tracksHover = true
        interfacePicker.customAccessibilityRole = .popUpButton
        interfacePicker.layer?.cornerRadius = 8
        interfacePicker.layer?.cornerCurve = .continuous
        interfacePicker.layer?.borderWidth = 1
        interfacePicker.focusRingCornerRadius = 8
        interfaceLabel.font = NSFont.monospacedDigitSystemFont(ofSize: 12.5, weight: .medium)
        interfaceLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        interfaceChevron.setContentHuggingPriority(.required, for: .horizontal)
        let pickerStack = HubTheme.makeStack(
            [interfaceLabel, HubTheme.makeSpacer(minWidth: 8, priority: .init(1)), interfaceChevron],
            orientation: .horizontal,
            alignment: .centerY,
            spacing: 6
        )
        interfacePicker.addSubview(pickerStack)
        pickerStack.pinEdges(to: interfacePicker, horizontal: 10, vertical: 0)
        interfacePicker.heightAnchor.constraint(equalToConstant: 34).isActive = true
        interfacePicker.widthAnchor.constraint(lessThanOrEqualToConstant: 230).isActive = true
        interfacePicker.onAppearance = { ctrl, dark, hovering in
            guard let layer = ctrl.layer else { return }
            if dark {
                layer.backgroundColor = NSColor.white.withAlphaComponent(hovering ? 0.11 : 0.07).cgColor
                layer.borderColor = NSColor.white.withAlphaComponent(hovering ? 0.22 : 0.14).cgColor
            } else {
                let base = NSColor.controlBackgroundColor
                let bg = hovering ? (base.blended(withFraction: 0.05, of: .labelColor) ?? base) : base
                layer.backgroundColor = bg.cgColor
                layer.borderColor = NSColor.labelColor.withAlphaComponent(hovering ? 0.18 : 0.11).cgColor
            }
            layer.shadowColor = NSColor.black.withAlphaComponent(0.04).cgColor
            layer.shadowRadius = 2
            layer.shadowOffset = CGSize(width: 0, height: -1)
            layer.shadowOpacity = 1
        }
        interfacePicker.onClick = { [weak self] in self?.showInterfaceMenu() }

        copyButton.onClick = { [weak self] in self?.onCopyLink?() }
        copyButton.setContentHuggingPriority(.defaultLow, for: .horizontal)

        let leftControls = HubTheme.makeStack([noInterfaceLabel, interfacePicker, copyButton], orientation: .vertical, alignment: .width, spacing: 12)
        leftControls.setContentHuggingPriority(.defaultHigh, for: .horizontal)
        let bodyRow = HubTheme.makeStack([leftControls, HubTheme.makeSpacer(minWidth: 8, priority: .init(1)), qrBadge.view], orientation: .horizontal, alignment: .centerY, spacing: 14)

        expandedStack.addArrangedSubview(HubTheme.makeDivider(alpha: 0.45))
        expandedStack.addArrangedSubview(bodyRow)

        aiRow.addArrangedSubview(aiCopyButton)
        aiRow.addArrangedSubview(HubTheme.makeSpacer(priority: .init(1)))
        aiRow.isHidden = true

        // TOTP pending-binding section
        totpTitleLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        totpStatusLabel.setContentHuggingPriority(.required, for: .horizontal)
        let totpTitleRow = HubTheme.makeStack([totpTitleLabel, totpStatusLabel, HubTheme.makeSpacer(priority: .init(1))], orientation: .horizontal, alignment: .centerY, spacing: 6)
        let totpHeader = HubTheme.makeStack(
            [totpIconBadge.view, HubTheme.makeStack([totpTitleRow, totpSubtitleLabel], orientation: .vertical, alignment: .leading, spacing: 2)],
            orientation: .horizontal,
            alignment: .centerY,
            spacing: 10
        )

        totpCodeField.translatesAutoresizingMaskIntoConstraints = false
        totpCodeField.bezelStyle = .roundedBezel
        totpCodeField.font = NSFont.monospacedDigitSystemFont(ofSize: 13, weight: .medium)
        totpCodeField.delegate = self
        totpCodeField.target = self
        totpCodeField.action = #selector(totpCodeSubmit(_:))
        totpCodeField.pinSize(width: 132)

        totpVerifyButton.onClick = { [weak self] in self?.submitTotpCode() }
        let totpCodeRow = HubTheme.makeStack([totpCodeField, totpVerifyButton, HubTheme.makeSpacer(priority: .init(1))], orientation: .horizontal, alignment: .centerY, spacing: 8)
        let totpLeftStack = HubTheme.makeStack([totpCopyButton, totpCodeRow, totpErrorLabel], orientation: .vertical, alignment: .leading, spacing: 8)
        totpCopyButton.onClick = { [weak self] in self?.copyTotpLink() }
        let totpPendingRow = HubTheme.makeStack([totpLeftStack, HubTheme.makeSpacer(minWidth: 8, priority: .init(1)), totpQrBadge.view], orientation: .horizontal, alignment: .centerY, spacing: 14)
        totpPendingStack.addArrangedSubview(totpPendingRow)

        let boundCheck = HubTheme.makeSymbolView("checkmark.circle.fill", size: 15, weight: .semibold, tint: .systemGreen)
        totpBoundNoteLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        totpResetButton.onClick = { [weak self] in self?.confirmResetTotp() }
        for item in [boundCheck, totpBoundNoteLabel, HubTheme.makeSpacer(minWidth: 8, priority: .init(1)), totpResetButton] {
            totpBoundRow.addArrangedSubview(item)
        }

        expandedStack.addArrangedSubview(HubTheme.makeDivider(alpha: 0.45))
        expandedStack.addArrangedSubview(totpHeader)
        expandedStack.addArrangedSubview(totpPendingStack)
        expandedStack.addArrangedSubview(totpBoundRow)

        let rootStack = HubTheme.makeStack([topRow, aiRow, expandedStack], orientation: .vertical, alignment: .width, spacing: 12)
        view.addSubview(rootStack)
        rootStack.pinEdges(to: view)
    }

    func update(state: HubState, lang: AppLanguage) {
        currentState = state
        titleLabel.stringValue = lang.t("direct.title")
        currentPort = state.directPort
        portLabel.stringValue = ":\(state.directPort)"
        portPill.customAccessibilityLabel = "\(lang.t("direct.portTitle")) :\(state.directPort)"
        portPill.toolTip = lang.t("direct.portTooltip")
        iconBadge.configure(symbol: "network", tone: state.directEnabled ? .accent : .muted)

        if state.directError != nil {
            subtitleLabel.stringValue = lang.t("ai.directFailed")
            subtitleLabel.textColor = .systemOrange
            aiRow.isHidden = false
            configureAICopyButton(aiCopyButton, copied: state.aiCopiedTarget == .direct, lang: lang)
        } else {
            aiRow.isHidden = true
            if state.directEnabled {
                subtitleLabel.stringValue = lang.t("direct.active")
                subtitleLabel.textColor = .secondaryLabelColor
            } else {
                subtitleLabel.stringValue = lang.t("direct.inactive")
                subtitleLabel.textColor = .secondaryLabelColor
            }
        }

        enableSwitch.state = state.directEnabled ? .on : .off
        expandedStack.isHidden = !state.directEnabled

        if !state.directEnabled {
            return
        }

        currentInterfaces = state.directInterfaces
        if state.directInterfaces.isEmpty {
            noInterfaceLabel.stringValue = lang.t("direct.noInterface")
            noInterfaceLabel.isHidden = false
            interfacePicker.isHidden = true
            selectedInterfaceAddress = nil
        } else {
            noInterfaceLabel.isHidden = true
            interfacePicker.isHidden = false
            let selected = state.directInterfaces.first(where: { $0.address == state.selectedDirectAddress })
                ?? state.directInterfaces[0]
            selectedInterfaceAddress = selected.address
            interfaceLabel.stringValue = selected.label
            interfacePicker.customAccessibilityLabel = selected.label
            interfaceChevron.isHidden = state.directInterfaces.count <= 1
        }

        let shareURL = state.directShareURL
        configureShareCopyButton(copyButton, copied: state.directCopied, lang: lang)
        copyButton.isEnabled = (shareURL != nil)
        // Connection QR is always the viewer URL; TOTP has its own section and QR below.
        qrBadge.update(url: shareURL)

        let pending = !state.directTotpBound
        totpTitleLabel.stringValue = lang.t("direct.totp.title")
        totpStatusLabel.stringValue = lang.t(pending ? "direct.totp.pending" : "direct.totp.bound")
        totpStatusLabel.textColor = pending ? .systemOrange : .systemGreen
        totpSubtitleLabel.stringValue = lang.t(pending ? "direct.totp.pendingSub" : "direct.totp.boundSub")
        totpPendingStack.isHidden = !pending
        totpBoundRow.isHidden = pending
        totpQrBadge.update(url: pending ? state.directTotpURI : nil)
        totpCodeField.placeholderString = lang.t("direct.totp.placeholder")
        totpBoundNoteLabel.stringValue = lang.t("direct.totp.boundNote")
        configureTotpCopyButton(totpCopyButton, copied: totpCopied, lang: lang)
        totpCopyButton.isEnabled = (state.directTotpURI != nil)
        totpResetButton.configure(title: lang.t("direct.totp.reset"))
        totpVerifyButton.configure(title: lang.t(totpVerifying ? "direct.totp.verifying" : "direct.totp.verify"))

        if lastTotpBound != state.directTotpBound {
            lastTotpBound = state.directTotpBound
            totpCodeField.stringValue = ""
            totpErrorLabel.stringValue = ""
            totpVerifying = false
            totpVerifyButton.configure(title: lang.t("direct.totp.verify"))
        }
        totpErrorLabel.isHidden = totpErrorLabel.stringValue.isEmpty
        totpCodeField.isEnabled = pending && !totpVerifying
        totpCopyButton.isEnabled = pending && state.directTotpURI != nil && !totpVerifying
        updateTotpVerifyEnabled()
    }

    private func updateTotpVerifyEnabled() {
        let state = currentState
        let pending = state.map { $0.directEnabled && !$0.directTotpBound } ?? false
        let digits = totpCodeField.stringValue.filter(\.isNumber)
        totpVerifyButton.isEnabled = pending && !totpVerifying && digits.count == 6
    }

    private func setTotpError(_ text: String?) {
        totpErrorLabel.stringValue = text ?? ""
        totpErrorLabel.isHidden = (text ?? "").isEmpty
    }

    func controlTextDidChange(_ obj: Notification) {
        guard (obj.object as? NSTextField) === totpCodeField else { return }
        let digits = String(totpCodeField.stringValue.filter(\.isNumber).prefix(6))
        if digits != totpCodeField.stringValue {
            totpCodeField.stringValue = digits
        }
        if !totpErrorLabel.stringValue.isEmpty {
            setTotpError(nil)
        }
        updateTotpVerifyEnabled()
    }

    @objc private func totpCodeSubmit(_ sender: Any?) {
        submitTotpCode()
    }

    private func submitTotpCode() {
        guard !totpVerifying else { return }
        let lang = AppLanguage.shared
        let code = String(totpCodeField.stringValue.filter(\.isNumber).prefix(6))
        guard code.count == 6 else {
            setTotpError(lang.t("direct.totp.invalidFormat"))
            return
        }
        guard let onVerifyTotp else {
            setTotpError(lang.t("direct.totp.verifyFailed"))
            return
        }
        totpVerifying = true
        setTotpError(nil)
        totpVerifyButton.configure(title: lang.t("direct.totp.verifying"))
        totpCodeField.isEnabled = false
        totpVerifyButton.isEnabled = false
        onVerifyTotp(code) { [weak self] error in
            guard let self else { return }
            self.totpVerifying = false
            if let error {
                NSLog("EGRemote Direct TOTP: %@", error)
                self.setTotpError(AppLanguage.shared.t("direct.totp.verifyFailed"))
                self.totpVerifyButton.configure(title: AppLanguage.shared.t("direct.totp.verify"))
                self.totpCodeField.isEnabled = !(self.currentState?.directTotpBound ?? true)
                self.updateTotpVerifyEnabled()
            } else {
                self.totpCodeField.stringValue = ""
                self.setTotpError(nil)
                if let state = self.currentState {
                    self.update(state: state, lang: AppLanguage.shared)
                }
            }
        }
    }

    private func copyTotpLink() {
        guard let uri = currentState?.directTotpURI else { return }
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(uri, forType: .string)
        totpCopied = true
        totpCopyResetWork?.cancel()
        let lang = AppLanguage.shared
        configureTotpCopyButton(totpCopyButton, copied: true, lang: lang)
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            self.totpCopied = false
            if let state = self.currentState {
                self.update(state: state, lang: AppLanguage.shared)
            }
        }
        totpCopyResetWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.6, execute: work)
    }

    private func confirmResetTotp() {
        let lang = AppLanguage.shared
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = lang.t("direct.totp.resetConfirmTitle")
        alert.informativeText = lang.t("direct.totp.resetConfirmBody")
        alert.addButton(withTitle: lang.t("direct.totp.reset"))
        let cancelButton = alert.addButton(withTitle: lang.t("direct.totp.cancel"))
        cancelButton.keyEquivalent = "\u{1b}"
        if alert.runModal() == .alertFirstButtonReturn {
            onRotateToken?()
        }
    }

    @objc private func switchToggled(_ sender: NSSwitch) {
        onToggleEnabled?(sender.state == .on)
    }

    private func showInterfaceMenu() {
        guard !currentInterfaces.isEmpty else { return }
        let menu = NSMenu()
        for iface in currentInterfaces {
            let item = NSMenuItem(title: iface.label, action: #selector(interfaceSelected(_:)), keyEquivalent: "")
            item.target = self
            item.representedObject = iface.address
            item.state = (iface.address == selectedInterfaceAddress) ? .on : .off
            menu.addItem(item)
        }
        menu.popUp(positioning: nil, at: NSPoint(x: 0, y: interfacePicker.bounds.maxY + 4), in: interfacePicker)
    }

    @objc private func interfaceSelected(_ sender: NSMenuItem) {
        guard let address = sender.representedObject as? String else { return }
        onSelectAddress?(address)
    }

    func togglePortPopover() {
        if let popover = portPopover, popover.isShown {
            popover.close()
            return
        }
        let popover = NSPopover()
        popover.behavior = .transient
        popover.contentViewController = PortEditorViewController(
            initialPort: currentPort,
            onApplyPort: { [weak self] port, done in
                guard let self, let handler = self.onSetPort else { done(nil); return }
                handler(port, done)
            },
            onDismiss: { [weak popover] in popover?.close() }
        )
        popover.show(relativeTo: portPill.bounds, of: portPill, preferredEdge: .maxY)
        portPopover = popover
    }

    func closePortPopover() {
        portPopover?.close()
    }
}

// MARK: - EasyTier Share Card

@MainActor
final class EasyTierShareCard: NSObject {
    let view = NSView()
    var onPickConfig: (() -> Void)?
    var onStart: (() -> Void)?
    var onStop: (() -> Void)?
    var onInstall: (() -> Void)?
    var onRetry: (() -> Void)?

    private let iconBadge = IconBadge(
        size: 40,
        cornerRadius: 11,
        symbol: "point.3.connected.trianglepath",
        symbolSize: 18,
        symbolWeight: .medium,
        tone: .accent
    )
    private let titleLabel = HubTheme.makeLabel("", size: 15, weight: .semibold)
    private let subtitleLabel = InlineLinkLabel(size: 12.5)
    private let configLabel = HubTheme.makeLabel("", size: 12.5, weight: .medium, monospaced: true, color: .secondaryLabelColor)
    private let chooseButton = ModernButton(variant: .secondary, compact: true, title: AppLanguage.shared.t("easytier.choose"))
    private let actionButton = ModernButton(variant: .primary, compact: false)
    private let statusLabel = HubTheme.makeLabel("", size: 12, color: .secondaryLabelColor)
    private let installLinkLabel = InlineLinkLabel(size: 12.5)
    private let installSection = DependencyInstallSection()
    private var configRow: NSStackView!
    private var actionRow: NSStackView!
    private var configPicker = HubActionControl()

    private var currentRunning = false

    override init() {
        super.init()
        view.translatesAutoresizingMaskIntoConstraints = false

        configPicker.wantsLayer = true
        configPicker.tracksHover = true
        configPicker.layer?.cornerRadius = 8
        configPicker.layer?.cornerCurve = .continuous
        configPicker.layer?.borderWidth = 1
        configPicker.focusRingCornerRadius = 8
        configLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        let pickerStack = HubTheme.makeStack(
            [configLabel, HubTheme.makeSpacer(minWidth: 8, priority: .init(1))],
            orientation: .horizontal,
            alignment: .centerY,
            spacing: 6
        )
        configPicker.addSubview(pickerStack)
        pickerStack.pinEdges(to: configPicker, horizontal: 10, vertical: 0)
        configPicker.heightAnchor.constraint(equalToConstant: 34).isActive = true
        configPicker.onClick = { [weak self] in self?.onPickConfig?() }
        chooseButton.onClick = { [weak self] in self?.onPickConfig?() }

        let headerTextStack = HubTheme.makeStack([titleLabel, subtitleLabel], orientation: .vertical, alignment: .leading, spacing: 2)
        let topRow = HubTheme.makeStack([iconBadge.view, headerTextStack, HubTheme.makeSpacer(minWidth: 8)], orientation: .horizontal, alignment: .centerY, spacing: 12)
        configRow = HubTheme.makeStack([configPicker, chooseButton], orientation: .horizontal, alignment: .centerY, spacing: 8)
        actionRow = HubTheme.makeStack([actionButton, HubTheme.makeSpacer(minWidth: 8, priority: .init(1)), statusLabel], orientation: .horizontal, alignment: .centerY, spacing: 8)

        let rootStack = HubTheme.makeStack([topRow, configRow, actionRow, installLinkLabel, installSection], orientation: .vertical, alignment: .width, spacing: 12)
        view.addSubview(rootStack)
        rootStack.pinEdges(to: view)
    }

    func update(state: HubState, lang: AppLanguage) {
        titleLabel.stringValue = lang.t("easytier.title")
        currentRunning = state.easyTierRunning
        actionButton.configure(title: lang.t(state.easyTierRunning ? "easytier.stop" : "easytier.start"), leadingSymbol: state.easyTierRunning ? "stop.fill" : "play.fill")
        actionButton.onClick = { [weak self] in
            guard let self else { return }
            if self.currentRunning { self.onStop?() } else { self.onStart?() }
        }

        if !state.easyTierInstalled {
            subtitleLabel.setPlainText(lang.t("easytier.notInstalled"), color: .systemOrange)
            installSection.isHidden = false
            installSection.onInstall = { [weak self] in self?.onInstall?() }
            installSection.onRetry = { [weak self] in self?.onRetry?() }
            installSection.onOpenSite = {
                if let url = DependencyInstaller.Target.easytier.officialSiteURL {
                    NSWorkspace.shared.open(url)
                }
            }
            installSection.update(
                snapshot: state.installerEasyTier,
                product: "EasyTier",
                ctaTitle: lang.t("easytier.download"),
                siteURL: DependencyInstaller.Target.easytier.officialSiteURL,
                lang: lang
            )
            installLinkLabel.setPlainText("", color: .secondaryLabelColor)
            installLinkLabel.isHidden = true
            configRow.isHidden = true
            actionRow.isHidden = true
            configLabel.stringValue = ""
            actionButton.isEnabled = false
            statusLabel.stringValue = ""
            configPicker.isHidden = true
            chooseButton.isHidden = true
            return
        }

        installSection.isHidden = true
        installLinkLabel.isHidden = true
        configRow.isHidden = false
        actionRow.isHidden = false
        configPicker.isHidden = false
        chooseButton.isHidden = false
        subtitleLabel.setPlainText(lang.t("easytier.active"), color: .secondaryLabelColor)
        actionButton.isEnabled = true
        if let path = state.easyTierConfigPath, !path.isEmpty {
            configLabel.stringValue = path
        } else {
            configLabel.stringValue = lang.t("easytier.noConfig")
        }

        if state.easyTierRunning {
            subtitleLabel.setPlainText(lang.t("easytier.active"), color: .secondaryLabelColor)
            statusLabel.stringValue = ""
        } else if let code = state.easyTierExitCode {
            subtitleLabel.setPlainText(lang.t("easytier.inactive"), color: .secondaryLabelColor)
            statusLabel.stringValue = lang.t("easytier.exitCode", ["code": "\(code)"])
        } else {
            subtitleLabel.setPlainText(lang.t("easytier.inactive"), color: .secondaryLabelColor)
            statusLabel.stringValue = ""
        }
    }
}
