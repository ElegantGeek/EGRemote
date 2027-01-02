import AppKit
import ServiceManagement

struct HubState: Equatable {
    enum AICopyTarget: Equatable {
        case tailscale, direct, discovery
    }

    let languageCode: String
    let deviceName: String
    let remoteURL: String?
    let networkError: String?
    let displayError: String?
    let screenRecording: Bool
    let accessibility: Bool
    let launchAtLogin: Bool
    let lockScreenAccess: Bool
    let connections: Int
    let peers: [DesktopPeer]
    let incomingPeerIDs: Set<String>
    let connectingPeerIDs: [String]
    let wakingPeerIDs: [String]
    let peerWakeFeedback: [String: HubViewModel.WakeFeedback]
    let copiedPeerID: String?
    let discovering: Bool
    let discoveryError: String?
    let copied: Bool
    let directEnabled: Bool
    let directPort: UInt16
    let directTotpBound: Bool
    let directTotpQrShown: Bool
    let directTotpSecret: String
    let directTotpURI: String?
    let directInterfaces: [DirectNetworkInterface]
    let selectedDirectAddress: String
    let directError: String?
    let directCopied: Bool
    let easyTierInstalled: Bool
    let easyTierRunning: Bool
    let easyTierExitCode: Int32?
    let easyTierConfigPath: String?
    let installerTailscale: DependencyInstaller.Snapshot
    let installerEasyTier: DependencyInstaller.Snapshot
    let shareTab: HubViewModel.ShareTab
    let aiCopiedTarget: AICopyTarget?
    let updaterState: AppUpdater.State
    let appVersion: String

    static func activeDirectIP(
        enabled: Bool,
        interfaces: [DirectNetworkInterface],
        selectedAddress: String
    ) -> String? {
        guard enabled else { return nil }
        return interfaces.first(where: { $0.address == selectedAddress })?.address
            ?? interfaces.first?.address
    }

    var directShareURL: String? {
        Self.activeDirectIP(
            enabled: directEnabled,
            interfaces: directInterfaces, selectedAddress: selectedDirectAddress
        ).map { DirectNetwork.baseURL(ip: $0, port: directPort) }
    }

}

@MainActor
final class HubViewModel {
    private let host: HostController
    let updater: AppUpdater
    private let onSyncTailnet: (@escaping @MainActor () -> Void) -> Void
    private let onShareTabChanged: (() -> Void)?
    private let onOpenPeer: (DesktopPeer) -> Void
    private let onPeersUpdated: ([DesktopPeer]) -> Void
    private let readRecent: () -> [String: String]

    struct ServiceHooks {
        var launchAtLoginStatus: @MainActor () -> SMAppService.Status = { SMAppService.mainApp.status }
        var setLaunchAtLogin: @MainActor (Bool) async throws -> Void = { enabled in
            try await LoginItemService.setEnabled(enabled)
        }
        var lockScreenStatus: @MainActor () -> SMAppService.Status = { PrivilegedDaemonService.service.status }
        var setLockScreen: @MainActor (Bool) throws -> Void = { try PrivilegedDaemonService.setEnabled($0) }
        var openLoginItemsSettings: @MainActor () -> Void = { SMAppService.openSystemSettingsLoginItems() }
        var presentError: @MainActor (
            _ tag: String,
            _ title: String,
            _ summary: String,
            _ context: String,
            _ rawError: String,
            _ status: String
        ) -> Void = NonModalAlert.presentError
    }
    var serviceHooks = ServiceHooks()

    var onChange: ((HubState) -> Void)?
    private var batchDepth = 0
    private var pendingChange = false

    var deviceName = "" {
        didSet { if deviceName != oldValue { notifyChange() } }
    }
    var remoteURL: String? {
        didSet { if remoteURL != oldValue { notifyChange() } }
    }
    var networkError: String? {
        didSet { if networkError != oldValue { notifyChange() } }
    }
    var displayError: String? {
        didSet { if displayError != oldValue { notifyChange() } }
    }
    var screenRecording = false {
        didSet { if screenRecording != oldValue { notifyChange() } }
    }
    var accessibility = false {
        didSet { if accessibility != oldValue { notifyChange() } }
    }
    var launchAtLogin = false {
        didSet { if launchAtLogin != oldValue { notifyChange() } }
    }
    var lockScreenAccess = false {
        didSet { if lockScreenAccess != oldValue { notifyChange() } }
    }
    var connections = 0 {
        didSet { if connections != oldValue { notifyChange() } }
    }
    var peers: [DesktopPeer] = [] {
        didSet {
            guard peers != oldValue else { return }
            if let id = copiedPeerID, !peers.contains(where: { $0.id == id && $0.available && $0.url != nil }) {
                copiedPeerID = nil
            } else {
                notifyChange()
            }
        }
    }
    var connectingPeerIDs: [String] = [] {
        didSet { if connectingPeerIDs != oldValue { notifyChange() } }
    }
    var wakingPeerIDs: [String] = [] {
        didSet { if wakingPeerIDs != oldValue { notifyChange() } }
    }
    struct WakeFeedback: Equatable {
        let message: String
        let isError: Bool
        var detail: String? = nil
    }
    var peerWakeFeedback: [String: WakeFeedback] = [:] {
        didSet { if peerWakeFeedback != oldValue { notifyChange() } }
    }
    var copiedPeerID: String? {
        didSet { if copiedPeerID != oldValue { notifyChange() } }
    }
    var aiCopiedTarget: HubState.AICopyTarget? {
        didSet { if aiCopiedTarget != oldValue { notifyChange() } }
    }
    var discovering = false {
        didSet { if discovering != oldValue { notifyChange() } }
    }
    var discoveryError: String? {
        didSet { if discoveryError != oldValue { notifyChange() } }
    }
    var copied = false {
        didSet { if copied != oldValue { notifyChange() } }
    }
    var directEnabled = false {
        didSet { if directEnabled != oldValue { notifyChange() } }
    }
    var directPort: UInt16 = DirectNetworkConfig.defaultPort {
        didSet { if directPort != oldValue { notifyChange() } }
    }
    var directTotpBound = false {
        didSet { if directTotpBound != oldValue { notifyChange() } }
    }
    var directTotpQrShown = false {
        didSet { if directTotpQrShown != oldValue { notifyChange() } }
    }
    var directTotpSecret = "" {
        didSet { if directTotpSecret != oldValue { notifyChange() } }
    }
    let easyTier = EasyTierManager()
    var easyTierInstalled = false {
        didSet { if easyTierInstalled != oldValue { notifyChange() } }
    }
    var easyTierRunning = false {
        didSet { if easyTierRunning != oldValue { notifyChange() } }
    }
    var easyTierExitCode: Int32? {
        didSet { if easyTierExitCode != oldValue { notifyChange() } }
    }
    var easyTierConfigPath: String? {
        didSet { if easyTierConfigPath != oldValue { notifyChange() } }
    }
    var directInterfaces: [DirectNetworkInterface] = [] {
        didSet { if directInterfaces != oldValue { notifyChange() } }
    }
    var selectedDirectAddress = "" {
        didSet { if selectedDirectAddress != oldValue { notifyChange() } }
    }
    var directError: String? {
        didSet { if directError != oldValue { notifyChange() } }
    }
    var directCopied = false {
        didSet { if directCopied != oldValue { notifyChange() } }
    }
    var shareTab: ShareTab = HubViewModel.savedShareTab {
        didSet {
            #if !EGREMOTE_RELEASE_APP || EGREMOTE_UI_TEST
            let uiTestMode = UITestHarness.isEnabled(CommandLine.arguments)
            #else
            let uiTestMode = false
            #endif
            if !uiTestMode { UserDefaults.standard.set(shareTab.persistedValue, forKey: "ShareTab") }
            guard shareTab != oldValue else { return }
            notifyChange()
            guard !uiTestMode else { return }
            if !wantsTailscalePolling { cancelPendingPeerRefresh() }
            onShareTabChanged?()
            if shareTab == .tailscale { refreshPeers() }
        }
    }

    private var directInFlight = false
    private var desiredDirectEnabled: Bool?
    private var copyResetWork: DispatchWorkItem?
    private var directCopyResetWork: DispatchWorkItem?
    private var peerCopyResetWork: DispatchWorkItem?
    private var aiCopyResetWork: DispatchWorkItem?

    enum ShareTab: Equatable {
        case tailscale, direct, easytier

        var persistedValue: String {
            switch self {
            case .tailscale: "tailscale"
            case .direct: "direct"
            case .easytier: "easytier"
            }
        }
        init(persistedValue: String?) {
            switch persistedValue {
            case "direct": self = .direct
            case "easytier": self = .easytier
            default: self = .tailscale
            }
        }
    }

    static var savedShareTab: ShareTab { ShareTab(persistedValue: UserDefaults.standard.string(forKey: "ShareTab")) }

    var directShareURL: String? {
        HubState.activeDirectIP(
            enabled: directEnabled,
            interfaces: directInterfaces, selectedAddress: selectedDirectAddress
        ).map { DirectNetwork.baseURL(ip: $0, port: directPort) }
    }

    var directTotpURI: String? {
        guard directEnabled, !directTotpBound, !directTotpSecret.isEmpty else { return nil }
        return HubState.activeDirectIP(
            enabled: directEnabled,
            interfaces: directInterfaces, selectedAddress: selectedDirectAddress
        ).map { DirectNetwork.otpauthURL(secret: directTotpSecret, hostname: $0) }
    }

    var wantsTailscalePolling: Bool {
        Self.shouldPoll(host: host, tab: shareTab, hasPeers: !peers.isEmpty)
    }

    static func shouldPoll(host: HostController, tab: ShareTab, hasPeers: Bool) -> Bool {
        !host.directConfig.enabled || tab == .tailscale || host.access != nil || host.retainsRemoteOrigin || hasPeers
    }

    init(
        host: HostController,
        updater: AppUpdater? = nil,
        initialStatus: PlatformStatusCache.Snapshot? = nil,
        onSyncTailnet: @escaping (@escaping @MainActor () -> Void) -> Void,
        onShareTabChanged: (() -> Void)? = nil,
        onOpenPeer: @escaping (DesktopPeer) -> Void,
        onPeersUpdated: @escaping ([DesktopPeer]) -> Void,
        readRecent: @escaping () -> [String: String]
    ) {
        self.host = host
        self.updater = updater ?? .shared
        self.onSyncTailnet = onSyncTailnet
        self.onShareTabChanged = onShareTabChanged
        self.onOpenPeer = onOpenPeer
        self.onPeersUpdated = onPeersUpdated
        self.readRecent = readRecent
        easyTier.onChange = { [weak self] in self?.syncEasyTier(refresh: false) }
        host.installer.onChange = { [weak self] in
            guard let self else { return }
            self.notifyChange()
        }
        host.installer.onFinished = { [weak self] target in
            guard let self else { return }
            switch target {
            case .tailscale:
                TSAccess.invalidateCachedExecutable()
                self.onSyncTailnet { self.refreshLocal() }
            case .easytier:
                self.syncEasyTier()
            }
        }
        refreshLocal(status: initialStatus)
    }

    deinit {
        copyResetWork?.cancel()
        directCopyResetWork?.cancel()
        peerCopyResetWork?.cancel()
        aiCopyResetWork?.cancel()
        for work in wakeFeedbackWork.values {
            work.cancel()
        }
    }

    func makeState() -> HubState {
        let incoming = Set(peers.compactMap { host.media.isControlled(by: $0.id) ? $0.id : nil })
        return HubState(
            languageCode: AppLanguage.shared.resolvedCode,
            deviceName: deviceName,
            remoteURL: remoteURL,
            networkError: networkError,
            displayError: displayError,
            screenRecording: screenRecording,
            accessibility: accessibility,
            launchAtLogin: launchAtLogin,
            lockScreenAccess: lockScreenAccess,
            connections: connections,
            peers: peers,
            incomingPeerIDs: incoming,
            connectingPeerIDs: connectingPeerIDs,
            wakingPeerIDs: wakingPeerIDs,
            peerWakeFeedback: peerWakeFeedback,
            copiedPeerID: copiedPeerID,
            discovering: discovering,
            discoveryError: discoveryError,
            copied: copied,
            directEnabled: directEnabled,
            directPort: directPort,
            directTotpBound: directTotpBound,
            directTotpQrShown: directTotpQrShown,
            directTotpSecret: directTotpSecret,
            directTotpURI: directTotpURI,
            directInterfaces: directInterfaces,
            selectedDirectAddress: selectedDirectAddress,
            directError: directError,
            directCopied: directCopied,
            easyTierInstalled: easyTierInstalled,
            easyTierRunning: easyTierRunning,
            easyTierExitCode: easyTierExitCode,
            easyTierConfigPath: easyTierConfigPath,
            installerTailscale: host.installer.snapshot(.tailscale),
            installerEasyTier: host.installer.snapshot(.easytier),
            shareTab: shareTab,
            aiCopiedTarget: aiCopiedTarget,
            updaterState: updater.state,
            appVersion: updater.currentVersion
        )
    }

    func notifyChange() {
        if batchDepth > 0 {
            pendingChange = true
            return
        }
        onChange?(makeState())
    }

    func performBatch(_ updates: () -> Void) {
        batchDepth += 1
        updates()
        batchDepth -= 1
        if batchDepth == 0 && pendingChange {
            pendingChange = false
            onChange?(makeState())
        }
    }

    func refreshLocal(status: PlatformStatusCache.Snapshot? = nil) {
        performBatch {
            deviceName = Host.current().localizedName ?? "Mac"
            remoteURL = host.access?.url.absoluteString
            networkError = host.networkError
            displayError = host.displayError
            if let status {
                screenRecording = status.screenRecording
                accessibility = status.accessibility
                launchAtLogin = status.launchAtLogin
                lockScreenAccess = status.lockScreenAccess
            } else {
                let perms = PlatformPermissions.status()
                screenRecording = perms["screen"] ?? false
                accessibility = perms["control"] ?? false
                launchAtLogin = serviceHooks.launchAtLoginStatus() == .enabled
                lockScreenAccess = serviceHooks.lockScreenStatus() == .enabled
            }
            let prevConnections = connections
            connections = host.media.sessionCount
            if prevConnections == 0 && connections > 0 {
                updater.checkIfStale()
            }
            if !directInFlight {
                directEnabled = host.directConfig.enabled
            }
            directPort = host.directConfig.port
            directTotpBound = host.directConfig.totpBound
            directTotpQrShown = host.directConfig.totpQrShown
            directTotpSecret = (host.directConfig.totpSecret)
            directError = host.directError
            syncEasyTier()
            let ifaces = DirectNetwork.interfaces()
            directInterfaces = ifaces
            if !ifaces.contains(where: { $0.address == selectedDirectAddress }) {
                selectedDirectAddress = ifaces.first?.address ?? ""
            }
        }
    }

    private var viewingEpoch: UInt64 = 0
    private var peerViewingUpdates: [String: (viewing: Bool, epoch: UInt64)] = [:]
    private var refreshInFlight = false
    private var pendingPeerRefreshSkipSync: Bool?
    private var pendingPeerRefreshCompletions: [@MainActor () -> Void] = []

    private func cancelPendingPeerRefresh() {
        pendingPeerRefreshSkipSync = nil
        let waiters = pendingPeerRefreshCompletions
        pendingPeerRefreshCompletions = []
        waiters.forEach { $0() }
    }

    func refreshPeers(skipSync: Bool = false, background: Bool = false, completion: (@MainActor () -> Void)? = nil) {
        if background && !wantsTailscalePolling { completion?(); return }
        if !background { updater.checkIfStale() }
        guard !refreshInFlight else {
            if !background {
                pendingPeerRefreshSkipSync = (pendingPeerRefreshSkipSync ?? true) && skipSync
                if let completion { pendingPeerRefreshCompletions.append(completion) }
            } else {
                completion?()
            }
            return
        }
        refreshInFlight = true
        let silentRetry = background && discoveryError != nil && peers.isEmpty
        let startEpoch = viewingEpoch
        if !silentRetry { performBatch { discovering = true; discoveryError = nil } }
        let finish: @MainActor () -> Void = { [weak self] in
            guard let self else { completion?(); return }
            self.refreshInFlight = false
            self.discovering = false
            completion?()
            guard let nextSkipSync = self.pendingPeerRefreshSkipSync else { return }
            self.pendingPeerRefreshSkipSync = nil
            let waiters = self.pendingPeerRefreshCompletions
            self.pendingPeerRefreshCompletions = []
            self.refreshPeers(skipSync: nextSkipSync, background: false) { waiters.forEach { $0() } }
        }
        let afterSync: @MainActor () -> Void = { [weak self] in
            guard let self else {
                completion?()
                return
            }
            guard let access = self.host.access else {
                self.performBatch {
                    self.peers = []
                    self.discoveryError = self.host.networkError
                }
                self.onPeersUpdated([])
                finish()
                return
            }
            let onPartial: @Sendable ([DesktopPeer]) -> Void = { [weak self] partial in
                DispatchQueue.main.async {
                    guard let self, self.refreshInFlight else { return }
                    let updates = Dictionary(uniqueKeysWithValues: partial.map { ($0.id, $0) })
                    let existingIDs = Set(self.peers.map(\.id))
                    let found = self.peers.map { updates[$0.id] ?? $0 }
                        + partial.filter { !existingIDs.contains($0.id) }
                    let merged = self.reconcileViewing(found, since: startEpoch)
                    self.performBatch {
                        self.discoveryError = nil
                        self.peers = merged
                    }
                    self.onPeersUpdated(merged)
                }
            }
            PeerDiscovery.discover(
                recent: self.readRecent(),
                nodes: access.peers,
                onPartial: onPartial
            ) { [weak self] result in
                DispatchQueue.main.async {
                    guard let self else {
                        completion?()
                        return
                    }
                    switch result {
                    case .success(let found):
                        let merged = self.reconcileViewing(found, since: startEpoch)
                        self.performBatch {
                            self.discoveryError = nil
                            self.peers = merged
                        }
                        self.onPeersUpdated(merged)
                    case .failure(let error):
                        self.discoveryError = error.localizedDescription
                    }
                    finish()
                }
            }
        }
        if skipSync {
            afterSync()
        } else {
            onSyncTailnet {
                afterSync()
            }
        }
    }

    private func reconcileViewing(_ found: [DesktopPeer], since startEpoch: UInt64) -> [DesktopPeer] {
        guard viewingEpoch > startEpoch else { return found }
        return found.map { p in
            guard let recent = peerViewingUpdates[p.id], recent.epoch > startEpoch, recent.viewing != p.viewing else {
                return p
            }
            return DesktopPeer(
                id: p.id, name: p.name, available: p.available,
                latencyMs: p.latencyMs, networkPath: p.networkPath,
                viewing: recent.viewing, deviceType: p.deviceType, url: p.url,
                lan: p.lan, lastSeen: p.lastSeen
            )
        }
    }

    func copyURL() {
        guard let remoteURL else { return }
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(remoteURL, forType: .string)
        copied = true
        copyResetWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            self?.copied = false
        }
        copyResetWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.6, execute: work)
    }

    func setDirectEnabled(_ enabled: Bool) {
        directEnabled = enabled
        desiredDirectEnabled = enabled
        guard !directInFlight else { return }
        directInFlight = true
        drainDirectEnabled()
    }

    private func drainDirectEnabled() {
        guard let target = desiredDirectEnabled else {
            directInFlight = false
            refreshLocal()
            return
        }
        desiredDirectEnabled = nil
        host.updateDirect(enabled: target) { [weak self] result in
            guard let self else { return }
            switch result {
            case .success:
                self.performBatch {
                    self.directPort = self.host.directConfig.port
                    self.directTotpBound = self.host.directConfig.totpBound
                    self.directTotpQrShown = self.host.directConfig.totpQrShown
                    self.directTotpSecret = (self.host.directConfig.totpSecret)
                    self.directError = self.host.directError
                }
            case .failure(let error):
                NSLog("EGRemote Direct Network: %@", error.localizedDescription)
                self.directError = error.localizedDescription
            }
            self.drainDirectEnabled()
        }
    }

    private func syncEasyTier(refresh: Bool = true) {
        if refresh {
            // refresh() fires easyTier.onChange synchronously, which re-enters
            // syncEasyTier(refresh: false) to copy the new fields and notify.
            easyTier.refresh()
            return
        }
        easyTierInstalled = easyTier.detectedBinary != nil
        easyTierRunning = easyTier.state == .running
        easyTierExitCode = easyTier.lastExitCode
        easyTierConfigPath = easyTier.configPath
        notifyChange()
    }

    func selectEasyTierConfig() {
        easyTier.pickConfig()
        syncEasyTier()
    }

    func installTailscale() {
        host.installer.install(.tailscale)
    }

    func installEasyTier() {
        host.installer.install(.easytier)
    }

    func startEasyTier() {
        easyTier.start()
        syncEasyTier()
    }

    func stopEasyTier() {
        easyTier.stop()
        syncEasyTier()
    }

    func rotateDirectToken() {
        host.updateDirect(rotateTotp: true) { [weak self] result in
            if case .failure(let error) = result {
                NSLog("EGRemote Direct Network: %@", error.localizedDescription)
            }
            self?.refreshLocal()
        }
    }

    func verifyDirectTotp(_ code: String, completion: @escaping @MainActor (String?) -> Void) {
        host.bindDirectTotp(code: code) { [weak self] result in
            switch result {
            case .success:
                self?.refreshLocal()
                completion(nil)
            case .failure(let error):
                completion(error.localizedDescription)
            }
        }
    }

    func setDirectPort(_ port: UInt16, completion: @escaping @MainActor (String?) -> Void) {
        host.updateDirect(port: port) { [weak self] result in
            self?.refreshLocal()
            switch result {
            case .success: completion(nil)
            case .failure(let error): completion(error.localizedDescription)
            }
        }
    }

    func copyDirectURL() {
        guard let directShareURL else { return }
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(directShareURL, forType: .string)
        directCopied = true
        directCopyResetWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            self?.directCopied = false
        }
        directCopyResetWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.6, execute: work)
    }

    func copyPeerURL(_ peer: DesktopPeer) {
        guard peer.available, let url = peer.url else { return }
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(url.absoluteString, forType: .string)
        copiedPeerID = peer.id
        peerCopyResetWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            self?.copiedPeerID = nil
        }
        peerCopyResetWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5, execute: work)
    }

    func copyTroubleshootingForAI(_ target: HubState.AICopyTarget) {
        switch target {
        case .tailscale:
            guard let err = networkError else { return }
            let status = "tailscaleURL=\(remoteURL ?? "none"), directEnabled=\(directEnabled), directPort=\(directPort)"
            AITroubleshoot.copyPrompt(context: "Tailscale host setup", error: err, status: status)
        case .direct:
            guard let err = directError else { return }
            let status = "enabled=\(directEnabled), port=\(directPort), interfaces=\(directInterfaces.count)"
            AITroubleshoot.copyPrompt(context: "Direct Network (port \(directPort))", error: err, status: status)
        case .discovery:
            guard let err = discoveryError else { return }
            let status = "tailscaleURL=\(remoteURL ?? "none"), directEnabled=\(directEnabled)"
            AITroubleshoot.copyPrompt(context: "Tailscale peer discovery", error: err, status: status)
        }
        aiCopiedTarget = target
        aiCopyResetWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            guard let self, self.aiCopiedTarget == target else { return }
            self.aiCopiedTarget = nil
        }
        aiCopyResetWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.0, execute: work)
    }

    func requestPermission(_ kind: String) {
        _ = PlatformPermissions.request(kind)
        refreshLocal()
    }

    @MainActor
    private enum ServiceSetting {
        case launchAtLogin
        case remoteUnlock

        var logLabel: String {
            self == .launchAtLogin ? "EGRemote login item" : "EGRemote daemon"
        }
        var alertTag: String {
            self == .launchAtLogin ? "launch-at-login-error" : "remote-unlock-error"
        }
        var alertTitleKey: String {
            self == .launchAtLogin ? "alert.launchAtLoginFailed" : "alert.remoteUnlockFailed"
        }
        var alertSummaryKey: String {
            self == .launchAtLogin ? "alert.launchAtLoginSummary" : "alert.remoteUnlockSummary"
        }
        var aiContext: String {
            self == .launchAtLogin ? "Launch at Login (SMAppService.mainApp)" : "Remote Unlock (SMAppService.daemon)"
        }
        var extraStatus: String {
            self == .launchAtLogin ? "" : ", plist=\(PrivilegedDaemonService.plistName)"
        }
    }

    static func serviceStatusName(_ status: SMAppService.Status) -> String {
        switch status {
        case .notRegistered: return "notRegistered"
        case .enabled: return "enabled"
        case .requiresApproval: return "requiresApproval"
        case .notFound: return "notFound"
        @unknown default: return "unknown(\(status.rawValue))"
        }
    }

    private func handleServiceToggleResult(
        _ setting: ServiceSetting,
        enabled: Bool,
        error: Error?,
        status: SMAppService.Status
    ) {
        let statusName = Self.serviceStatusName(status)
        let inApplications = Bundle.main.bundleURL.standardizedFileURL.path.hasPrefix("/Applications/")
        let diagStatus = "action=\(enabled ? "enable" : "disable"), status=\(statusName), inApplications=\(inApplications)\(setting.extraStatus)"
        let needsApproval = enabled && status == .requiresApproval

        if error != nil || needsApproval {
            if let error {
                NSLog("%@: %@", setting.logLabel, error.localizedDescription)
            }
            if needsApproval {
                serviceHooks.openLoginItemsSettings()
            }
            let rawError: String
            if let error {
                let nsError = error as NSError
                rawError = "\(nsError.domain) (\(nsError.code)): \(error.localizedDescription)"
            } else {
                rawError = "SMAppService requires user approval in System Settings (status=requiresApproval)"
            }
            serviceHooks.presentError(
                setting.alertTag,
                AppLanguage.t(setting.alertTitleKey),
                AppLanguage.t(needsApproval ? "alert.loginItemRequiresApproval" : setting.alertSummaryKey),
                setting.aiContext,
                rawError,
                diagStatus
            )
        }
        refreshLocal()
    }

    func setLaunchAtLogin(_ enabled: Bool) {
        Task { [weak self] in
            guard let self else { return }
            var caught: Error?
            do {
                try await self.serviceHooks.setLaunchAtLogin(enabled)
            } catch {
                caught = error
            }
            PlatformStatusCache.shared.invalidate()
            self.handleServiceToggleResult(
                .launchAtLogin,
                enabled: enabled,
                error: caught,
                status: self.serviceHooks.launchAtLoginStatus()
            )
        }
    }

    func setLockScreenAccess(_ enabled: Bool) {
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            var caught: Error?
            do {
                try self.serviceHooks.setLockScreen(enabled)
            } catch {
                caught = error
            }
            self.handleServiceToggleResult(
                .remoteUnlock,
                enabled: enabled,
                error: caught,
                status: self.serviceHooks.lockScreenStatus()
            )
        }
    }

    func setPeerViewing(id: String, viewing: Bool) {
        viewingEpoch &+= 1
        peerViewingUpdates[id] = (viewing, viewingEpoch)
        guard let idx = peers.firstIndex(where: { $0.id == id }), peers[idx].viewing != viewing else { return }
        let p = peers[idx]
        peers[idx] = DesktopPeer(
            id: p.id, name: p.name, available: p.available,
            latencyMs: p.latencyMs, networkPath: p.networkPath,
            viewing: viewing, deviceType: p.deviceType, url: p.url,
            lan: p.lan, lastSeen: p.lastSeen
        )
        onPeersUpdated(peers)
    }

    func refreshViewingPeers() {
        guard wantsTailscalePolling else { return }
        let targets = peers.compactMap { peer -> (String, URL)? in
            guard peer.available, peer.viewing, let url = peer.url else { return nil }
            return (peer.id, url)
        }
        guard !targets.isEmpty else { return }
        for (id, url) in targets {
            PeerDiscovery.probeViewing(url: url) { [weak self] viewing in
                guard let viewing else { return }
                DispatchQueue.main.async {
                    guard let self, !self.connectingPeerIDs.contains(id) else { return }
                    self.setPeerViewing(id: id, viewing: viewing)
                }
            }
        }
    }

    func isControlled(by peerID: String) -> Bool {
        host.media.isControlled(by: peerID)
    }

    func connect(to peer: DesktopPeer) {
        guard !connectingPeerIDs.contains(peer.id) else { return }
        onOpenPeer(peer)
    }

    private var wakeFeedbackWork: [String: DispatchWorkItem] = [:]

    func wake(peer: DesktopPeer) {
        guard !peer.available, !peer.lan.isEmpty, !wakingPeerIDs.contains(peer.id) else { return }
        let peerID = peer.id
        let targetLANs = peer.lan
        let onlineSnapshot = peers
        let localName = deviceName
        wakingPeerIDs.append(peerID)
        peerWakeFeedback[peerID] = nil
        wakeFeedbackWork[peerID]?.cancel()
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let wakeResult = Result {
                try WakeOnLAN.wakeInterfaces(
                    targetLANs,
                    onlinePeers: onlineSnapshot,
                    localDeviceName: localName
                )
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.wakingPeerIDs.removeAll { $0 == peerID }
                switch wakeResult {
                case .success:
                    let msg = AppLanguage.shared.t("devices.waking")
                    self.peerWakeFeedback[peerID] = WakeFeedback(message: msg, isError: false)
                    let work = DispatchWorkItem { [weak self] in
                        guard let self else { return }
                        self.peerWakeFeedback[peerID] = nil
                        self.refreshPeers(skipSync: false, background: true)
                    }
                    self.wakeFeedbackWork[peerID] = work
                    DispatchQueue.main.asyncAfter(deadline: .now() + 4.0, execute: work)
                case .failure(let error):
                    let raw = error.localizedDescription
                    let key = (raw.contains("no online EGRemote peer") || raw.contains("Not on "))
                        ? "devices.wakeNoRelay"
                        : "devices.wakeFailed"
                    let msg = AppLanguage.shared.t(key)
                    self.peerWakeFeedback[peerID] = WakeFeedback(
                        message: msg,
                        isError: true,
                        detail: raw.isEmpty ? nil : raw
                    )
                    let work = DispatchWorkItem { [weak self] in
                        self?.peerWakeFeedback[peerID] = nil
                    }
                    self.wakeFeedbackWork[peerID] = work
                    DispatchQueue.main.asyncAfter(deadline: .now() + 5.0, execute: work)
                }
            }
        }
    }
}
