import Foundation
import AppKit
import WebKit

@MainActor
final class LiveWebRTCWindowManager {
    static let shared = LiveWebRTCWindowManager()

    @MainActor
    private final class SessionEntry: NSObject, WKNavigationDelegate, NSWindowDelegate, NSToolbarDelegate {
        let id: String
        let allowedHost: String
        let allowedPort: Int?
        let allowedScheme: String
        let baseURL: URL
        let embedURL: URL
        let window: NSWindow
        let webView: WKWebView
        var useEmbedMode = true
        var hasCommittedContent = false
        private var requestedNavigation: WKNavigation?
        var onClose: ((String) -> Void)?

        private static let reconnectId = NSToolbarItem.Identifier("reconnectSession")
        private static let fullScreenId = NSToolbarItem.Identifier("fullScreen")
        private static let moreId = NSToolbarItem.Identifier("sessionOptions")
        private var modeItem = NSMenuItem()
        private let fullScreenButton = NSButton(title: "Full screen", target: nil, action: nil)

        init(id: String, allowedHost: String, allowedPort: Int?, allowedScheme: String, baseURL: URL, embedURL: URL, window: NSWindow, webView: WKWebView) {
            self.id = id
            self.allowedHost = allowedHost.lowercased()
            self.allowedPort = allowedPort
            self.allowedScheme = allowedScheme.lowercased()
            self.baseURL = baseURL
            self.embedURL = embedURL
            self.window = window
            self.webView = webView
            super.init()
            self.webView.navigationDelegate = self
            self.window.delegate = self
            let tb = NSToolbar(identifier: "JetKVMLiveWebRTCToolbar")
            tb.delegate = self
            tb.displayMode = .labelOnly
            tb.allowsUserCustomization = false
            self.window.toolbar = tb
            if #available(macOS 11.0, *) {
                self.window.toolbarStyle = .unifiedCompact
            }
        }

        func loadSession(embedded: Bool) {
            useEmbedMode = embedded
            hasCommittedContent = false
            modeItem.title = embedded ? "Show full JetKVM interface" : "Show compact viewer"
            window.subtitle = "Loading viewer…"
            let target = embedded ? embedURL : baseURL
            requestedNavigation = webView.load(URLRequest(url: target, cachePolicy: .reloadIgnoringLocalCacheData))
        }

        @objc private func toggleEmbedModeAction(_ sender: Any?) {
            loadSession(embedded: !useEmbedMode)
        }

        @objc private func reconnect(_ sender: Any?) {
            loadSession(embedded: useEmbedMode)
        }

        @objc private func toggleFullScreen(_ sender: Any?) {
            window.toggleFullScreen(sender)
        }

        func windowDidEnterFullScreen(_ notification: Notification) {
            fullScreenButton.title = "Exit full screen"
            window.makeFirstResponder(webView)
        }

        func windowDidExitFullScreen(_ notification: Notification) {
            fullScreenButton.title = "Full screen"
            window.makeFirstResponder(webView)
        }

        @objc private func openInBrowserAction(_ sender: Any?) {
            NSWorkspace.shared.open(baseURL)
        }

        func toolbarDefaultItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
            [.flexibleSpace, Self.reconnectId, Self.fullScreenId, Self.moreId]
        }

        func toolbarAllowedItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
            toolbarDefaultItemIdentifiers(toolbar)
        }

        func toolbar(_ toolbar: NSToolbar, itemForItemIdentifier identifier: NSToolbarItem.Identifier, willBeInsertedIntoToolbar flag: Bool) -> NSToolbarItem? {
            if identifier == Self.moreId {
                let item = NSMenuToolbarItem(itemIdentifier: identifier)
                item.label = "More"
                item.image = NSImage(systemSymbolName: "ellipsis.circle", accessibilityDescription: "More session options")
                let menu = NSMenu()
                modeItem = NSMenuItem()
                modeItem.target = self
                modeItem.action = #selector(toggleEmbedModeAction(_:))
                modeItem.title = useEmbedMode ? "Show full JetKVM interface" : "Show compact viewer"
                menu.addItem(modeItem)
                menu.addItem(withTitle: "Open in browser", action: #selector(openInBrowserAction(_:)), keyEquivalent: "").target = self
                item.menu = menu
                return item
            }
            let button: NSButton
            switch identifier {
            case Self.reconnectId:
                button = NSButton(title: "Reconnect", target: self, action: #selector(reconnect(_:)))
                button.toolTip = "Reload the viewer and start a new video connection"
            case Self.fullScreenId:
                button = fullScreenButton
                button.target = self
                button.action = #selector(toggleFullScreen(_:))
            default:
                return nil
            }
            let item = NSToolbarItem(itemIdentifier: identifier)
            item.label = button.title
            button.bezelStyle = .texturedRounded
            button.controlSize = .small
            item.view = button
            return item
        }

        func webView(
            _ webView: WKWebView,
            decidePolicyFor navigationAction: WKNavigationAction,
            decisionHandler: @escaping @MainActor (WKNavigationActionPolicy) -> Void
        ) {
            guard let url = navigationAction.request.url,
                  let scheme = url.scheme?.lowercased() else {
                decisionHandler(.cancel)
                return
            }
            if scheme == "about" || scheme == "blob" || scheme == "data" {
                decisionHandler(.allow)
                return
            }
            guard scheme == "http" || scheme == "https" else {
                decisionHandler(.cancel)
                return
            }
            let targetHost = url.host?.lowercased() ?? ""
            if targetHost == allowedHost && url.port == allowedPort {
                let secureEnough = scheme == "https" || (scheme == "http" && allowedScheme == "http" && JetKVMHostValidator.isTrustedTailscaleHost(targetHost))
                if secureEnough && useEmbedMode && navigationAction.targetFrame?.isMainFrame == true {
                    let isRoot = url.path.isEmpty || url.path == "/"
                    let hasEmbed = URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems?.contains(where: { $0.name == "embed" }) == true
                    if isRoot && !hasEmbed {
                        decisionHandler(.cancel)
                        loadSession(embedded: true)
                        return
                    }
                }
                decisionHandler(secureEnough ? .allow : .cancel)
            } else {
                if navigationAction.navigationType == .linkActivated {
                    NSWorkspace.shared.open(url)
                }
                decisionHandler(.cancel)
            }
        }

        func webView(
            _ webView: WKWebView,
            decidePolicyFor navigationResponse: WKNavigationResponse,
            decisionHandler: @escaping @MainActor (WKNavigationResponsePolicy) -> Void
        ) {
            if navigationResponse.isForMainFrame,
               useEmbedMode && !hasCommittedContent,
               let http = navigationResponse.response as? HTTPURLResponse,
               http.statusCode >= 400 {
                decisionHandler(.cancel)
                loadSession(embedded: false)
                return
            }
            decisionHandler(.allow)
        }

        func webView(_ webView: WKWebView, didCommit navigation: WKNavigation!) {
            hasCommittedContent = true
        }

        func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
            window.subtitle = ""
            window.makeFirstResponder(webView)
        }

        private func handleFailure(_ navigation: WKNavigation?, _ error: Error) {
            if !hasCommittedContent && navigation !== requestedNavigation { return }
            let ns = error as NSError
            if ns.domain == NSURLErrorDomain && ns.code == NSURLErrorCancelled { return }
            if useEmbedMode && !hasCommittedContent {
                loadSession(embedded: false)
            } else {
                window.subtitle = "Viewer failed to load. Try Reconnect."
            }
        }

        func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) {
            handleFailure(navigation, error)
        }

        func webView(_ webView: WKWebView, didFail navigation: WKNavigation!, withError error: Error) {
            handleFailure(navigation, error)
        }

        func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
            window.subtitle = "Viewer stopped. Choose Reconnect."
        }

        func windowWillClose(_ notification: Notification) {
            webView.stopLoading()
            webView.loadHTMLString("", baseURL: nil)
            webView.navigationDelegate = nil
            window.toolbar = nil
            window.contentView = nil
            window.delegate = nil
            onClose?(id)
        }
    }

    private var entries: [String: SessionEntry] = [:]

    func hasOpenSession(for id: String) -> Bool {
        entries[id] != nil
    }

    static func buildEmbedURL(from baseURL: URL) -> URL {
        guard var comps = URLComponents(url: baseURL, resolvingAgainstBaseURL: false) else {
            return baseURL
        }
        var items = comps.queryItems ?? []
        if !items.contains(where: { $0.name == "embed" }) {
            items.append(URLQueryItem(name: "embed", value: "1"))
        }
        comps.queryItems = items
        return comps.url ?? baseURL
    }

    func openInteractiveSession(id: String, name: String, baseURLString: String) {
        guard let url = URL(string: baseURLString),
              let scheme = url.scheme?.lowercased(),
              let host = url.host,
              (scheme == "https" || (scheme == "http" && JetKVMHostValidator.isTrustedTailscaleHost(host))) else {
            return
        }

        if let existing = entries[id] {
            if existing.window.isMiniaturized { existing.window.deminiaturize(nil) }
            existing.window.makeKeyAndOrderFront(nil)
            existing.window.makeFirstResponder(existing.webView)
            NSApplication.shared.activate(ignoringOtherApps: true)
            return
        }

        let embedURL = Self.buildEmbedURL(from: url)
        let cfg = WKWebViewConfiguration()
        cfg.websiteDataStore = .nonPersistent()
        cfg.mediaTypesRequiringUserActionForPlayback = []
        cfg.preferences.isElementFullscreenEnabled = true
        let wv = WKWebView(frame: NSRect(x: 0, y: 0, width: 1180, height: 740), configuration: cfg)

        let win = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 1180, height: 740),
            styleMask: [.titled, .closable, .miniaturizable, .resizable],
            backing: .buffered,
            defer: false
        )
        win.title = "\(name) · Live JetKVM WebRTC (\(host))"
        win.collectionBehavior.insert(.fullScreenPrimary)
        win.contentView = wv
        win.minSize = NSSize(width: 720, height: 480)
        win.center()
        win.isReleasedWhenClosed = false

        let entry = SessionEntry(id: id, allowedHost: host, allowedPort: url.port, allowedScheme: scheme, baseURL: url, embedURL: embedURL, window: win, webView: wv)
        entry.onClose = { [weak self] closedId in
            self?.entries.removeValue(forKey: closedId)
            LiveFleetCoordinator.shared.noteLocalWebRTCWindowChanged()
        }
        entries[id] = entry
        LiveFleetCoordinator.shared.noteLocalWebRTCWindowChanged()

        entry.loadSession(embedded: true)
        win.makeKeyAndOrderFront(nil)
        NSApplication.shared.activate(ignoringOtherApps: true)
    }
}

struct LiveRefreshSummary: Sendable {
    var refreshedShots: Int = 0
    var sleepingOrNoHDMI: Int = 0
    var authErrors: Int = 0
    var missingTokens: Int = 0
    var offlineCount: Int = 0
    var tailscaleError: String?

    var userNotice: String {
        if let tailscaleError, refreshedShots == 0 && sleepingOrNoHDMI == 0 && authErrors == 0 && missingTokens == 0 {
            return tailscaleError
        }
        if refreshedShots > 0 {
            if sleepingOrNoHDMI > 0 {
                return "Refreshed \(refreshedShots) live snapshot\(refreshedShots == 1 ? "" : "s") · \(sleepingOrNoHDMI) without HDMI"
            }
            return "Refreshed \(refreshedShots) live snapshot\(refreshedShots == 1 ? "" : "s")"
        }
        if authErrors > 0 {
            return "API token rejected or unavailable — review Settings"
        }
        if sleepingOrNoHDMI > 0 {
            return "Tailscale telemetry updated · no active HDMI/OS display frame (\(sleepingOrNoHDMI) idle)"
        }
        if missingTokens > 0 {
            return "Tailscale refreshed — connect an API token in Settings to capture screens"
        }
        if offlineCount > 0 {
            return "Discovered KVMs are currently offline in Tailscale"
        }
        return "Tailscale scan complete — no JetKVM devices found"
    }
}

@MainActor
final class LiveFleetCoordinator: ObservableObject {
    static let shared = LiveFleetCoordinator()

    @MainActor
    private struct WeakWindowBox {
        weak var window: NSWindow?
        var isPopover: Bool = false
        var isActivelyVisible: Bool {
            guard let win = window else { return false }
            guard win.isVisible && !win.isMiniaturized else { return false }
            if isPopover || win.isKeyWindow || win.level.rawValue >= NSWindow.Level.popUpMenu.rawValue {
                return true
            }
            return win.occlusionState.contains(.visible)
        }
    }

    private enum TokenResolveError: Error {
        case notConfigured
        case failed(String)
    }

    private let overridesDefaultsKey = "com.corbet.jetkvm.commandcenter.deviceOverrides"
    private let manualDefaultsKey = "com.corbet.jetkvm.commandcenter.manualDevices"

    @Published private(set) var devices: [LiveDeviceUIModel] = []
    @Published private(set) var tailnetSuffix: String = "ts.net"
    @Published private(set) var tailscaleError: String?
    @Published private(set) var liveAuditEvents: [LiveAuditEvent] = []
    @Published private(set) var deskHubCards: [String: DeskCardWidget] = [:]
    @Published private(set) var deskHubConnected: Bool = false
    @Published var isLiveModeActive: Bool = false
    @Published var isPollingPaused: Bool = false

    private var discovered: [DiscoveredTailscaleKVM] = []
    private var manualEntries: [ManualLiveDeviceEntry] = []
    private var overrides: [String: LiveDeviceOverride] = [:]
    private var keychainKnownHosts: [String: Bool] = [:]
    private var resolvedKeychainTokens: [String: String] = [:]
    private var keychainDeniedHosts: Set<String> = []
    private var hasAttemptedInteractiveKeychainRead: Bool = false
    private var resolvedOpTokens: [String: String] = [:]
    private var pollSnapshots: [String: LiveDevicePollSnapshot] = [:]
    private var mutationEpoch: [String: UInt64] = [:]
    private var lastInteractiveActionAt: [String: Date] = [:]
    private var lastBackgroundWidgetPushAt: [String: Date] = [:]
    private var pendingDisplayActivation: Set<String> = []
    private var autoHealedStaleDisplays: [String: String] = [:]
    private var autoHealedHighRateModes: [String: String] = [:]
    private var sessions: [String: JetKVMDeviceSession] = [:]
    private var lcdPages: [String: Int] = [:]
    private var deskHubActiveByTarget: [String: DeskCardWidget] = [:]
    private var deskHubTargetLabelByURL: [String: String] = [:]
    private var activeDeskHubURL: URL?
    private var rttHistoryByDevice: [String: [Int]] = [:]
    private var mcpHistoryByDevice: [String: [Int]] = [:]
    private var netHistoryByDevice: [String: [Int]] = [:]
    private struct InFlightDeviceRefresh {
        let runID: UUID
        let task: Task<LiveRefreshSummary, Never>
        let includeScreenshots: Bool
        let forceMetadata: Bool
        let startEpoch: UInt64
    }

    private struct InFlightFleetRefresh {
        let runID: UUID
        let task: Task<LiveRefreshSummary, Never>
        let includeScreenshots: Bool
        let forceMetadata: Bool
        let startEpochSum: UInt64
    }

    private var listeners: [UUID: (([LiveDeviceUIModel], String, String?, [LiveAuditEvent], [String: DeskCardWidget], Bool) -> Void)] = [:]
    private var visibilityListeners: [UUID: ((Bool) -> Void)] = [:]
    private var pollTask: Task<Void, Never>?
    private var inFlightRefreshTask: InFlightFleetRefresh?
    private var inFlightDeviceRefreshes: [String: InFlightDeviceRefresh] = [:]
    private var popoverVisible = false
    private var hasRegisteredPopoverWindow = false
    private var trackedWindows: [WeakWindowBox] = []
    private var occlusionObserver: NSObjectProtocol?
    private var keyWindowObserver: NSObjectProtocol?
    private var screenSleepObserver: NSObjectProtocol?

    private init() {
        loadPersistedConfig()
        occlusionObserver = NotificationCenter.default.addObserver(
            forName: NSWindow.didChangeOcclusionStateNotification,
            object: nil,
            queue: .main
        ) { [weak self] note in
            guard let win = note.object as? NSWindow else { return }
            Task { @MainActor [weak self] in
                guard let self else { return }
                let nowVisible = self.hasActivelyVisibleSurface()
                self.broadcastVisibility(nowVisible)
                guard self.isLiveModeActive, !self.isPollingPaused else { return }
                if self.trackedWindows.contains(where: { $0.window === win && $0.isActivelyVisible }) {
                    _ = await self.refreshNow(includeScreenshots: true, forceMetadata: false, forceFresh: true)
                }
            }
        }
        keyWindowObserver = NotificationCenter.default.addObserver(
            forName: NSWindow.didBecomeKeyNotification,
            object: nil,
            queue: .main
        ) { [weak self] note in
            guard let win = note.object as? NSWindow else { return }
            Task { @MainActor [weak self] in
                guard let self else { return }
                let nowVisible = self.hasActivelyVisibleSurface()
                self.broadcastVisibility(nowVisible)
                guard self.isLiveModeActive, !self.isPollingPaused else { return }
                if self.trackedWindows.contains(where: { $0.window === win }) {
                    _ = await self.refreshNow(includeScreenshots: true, forceMetadata: false, forceFresh: true)
                }
            }
        }
        screenSleepObserver = NSWorkspace.shared.notificationCenter.addObserver(
            forName: NSWorkspace.screensDidSleepNotification,
            object: nil,
            queue: .main
        ) { [weak self] _ in
            Task { @MainActor [weak self] in
                self?.resolvedOpTokens.removeAll()
            }
        }
    }

    func registerCommandCenterWindow(_ window: NSWindow, isPopover: Bool = false) {
        let wasVisible = hasActivelyVisibleSurface()
        if isPopover {
            hasRegisteredPopoverWindow = true
        }
        trackedWindows.removeAll(where: { $0.window == nil || $0.window === window })
        trackedWindows.append(WeakWindowBox(window: window, isPopover: isPopover))
        let nowVisible = hasActivelyVisibleSurface()
        broadcastVisibility(nowVisible)
        if nowVisible && (!wasVisible || devices.contains(where: { $0.tailscaleOnline && $0.tokenConfigured && $0.fault == nil && $0.liveImage == nil })) && isLiveModeActive && !isPollingPaused {
            Task { _ = await refreshNow(includeScreenshots: true, forceMetadata: false, forceFresh: true) }
        }
    }

    func unregisterCommandCenterWindow(_ window: NSWindow) {
        trackedWindows.removeAll(where: { $0.window == nil || $0.window === window })
        broadcastVisibility(hasActivelyVisibleSurface())
    }

    func setPopoverVisible(_ visible: Bool) {
        guard popoverVisible != visible else { return }
        popoverVisible = visible
        let active = hasActivelyVisibleSurface()
        broadcastVisibility(active)
        if visible && isLiveModeActive && !isPollingPaused {
            Task { _ = await refreshNow(includeScreenshots: true, forceMetadata: false, forceFresh: true) }
        }
    }

    func hasActivelyVisibleSurface() -> Bool {
        trackedWindows.removeAll(where: { $0.window == nil })
        if hasRegisteredPopoverWindow && trackedWindows.contains(where: { $0.isPopover && $0.window != nil }) {
            return trackedWindows.contains(where: \.isActivelyVisible)
        }
        return popoverVisible || trackedWindows.contains(where: \.isActivelyVisible)
    }

    func addVisibilityListener(_ handler: @escaping (Bool) -> Void) -> UUID {
        let id = UUID()
        visibilityListeners[id] = handler
        handler(hasActivelyVisibleSurface())
        return id
    }

    private func broadcastVisibility(_ visible: Bool) {
        for fn in visibilityListeners.values {
            fn(visible)
        }
    }

    func addListener(_ handler: @escaping ([LiveDeviceUIModel], String, String?, [LiveAuditEvent], [String: DeskCardWidget], Bool) -> Void) -> UUID {
        let id = UUID()
        listeners[id] = handler
        if !devices.isEmpty || tailscaleError != nil {
            handler(devices, tailnetSuffix, tailscaleError, liveAuditEvents, deskHubCards, deskHubConnected)
        }
        return id
    }

    func removeListener(_ id: UUID) {
        listeners.removeValue(forKey: id)
        visibilityListeners.removeValue(forKey: id)
    }

    func activateLiveMode() {
        isLiveModeActive = true
        ensurePollLoopRunning()
        let shouldCapture = hasActivelyVisibleSurface() && !isPollingPaused
        Task { _ = await refreshNow(includeScreenshots: shouldCapture, forceMetadata: true) }
    }

    func deactivateLiveMode() {
        isLiveModeActive = false
        resolvedOpTokens.removeAll()
    }

    func setPollingPaused(_ paused: Bool) {
        isPollingPaused = paused
        if !paused && isLiveModeActive && hasActivelyVisibleSurface() {
            Task { _ = await refreshNow(includeScreenshots: true, forceMetadata: false) }
        }
    }

    func cycleLCDPage(deviceId: String) {
        lcdPages[deviceId] = ((lcdPages[deviceId] ?? 0) + 1) % 4
        rebuildProjectedModels()
    }

    func setLCDPage(deviceId: String, page: Int) {
        lcdPages[deviceId] = max(0, min(3, page))
        rebuildProjectedModels()
    }

    private func bumpEpoch(for deviceId: String) -> UInt64 {
        let next = (mutationEpoch[deviceId] ?? 0) &+ 1
        mutationEpoch[deviceId] = next
        return next
    }

    private func noteInteractiveKVMAction(for deviceId: String) {
        lastInteractiveActionAt[deviceId] = Date()
    }

    private func isDeviceKVMActivelyBusy(for deviceId: String, snap: LiveDevicePollSnapshot) -> Bool {
        let now = Date()
        let personActive = snap.personControlUntil.map { $0 > now } ?? false
        let localElapsed = lastInteractiveActionAt[deviceId].map { now.timeIntervalSince($0) }
        return PureMenuBarRules.isKVMActivelyBusy(
            activeAgentCount: snap.liveAgents.count,
            personControlActive: personActive,
            heldKeyCount: snap.heldKeyCount,
            secondsSinceLocalInteraction: localElapsed
        )
    }

    private func shouldSkipBackgroundWidgetPush(for deviceId: String, snap: LiveDevicePollSnapshot) -> Bool {
        let now = Date()
        let personActive = snap.personControlUntil.map { $0 > now } ?? false
        let localElapsed = lastInteractiveActionAt[deviceId].map { now.timeIntervalSince($0) }
        let pushElapsed = lastBackgroundWidgetPushAt[deviceId].map { now.timeIntervalSince($0) }
        return PureMenuBarRules.shouldDeferBackgroundWidgetPush(
            streamingViewers: snap.viewerConnected ? 1 : 0,
            activeAgentCount: snap.liveAgents.count,
            personControlActive: personActive,
            heldKeyCount: snap.heldKeyCount,
            secondsSinceLocalInteraction: localElapsed,
            secondsSinceLastWidgetPush: pushElapsed
        )
    }

    private func keychainHasTokenCached(for host: String) -> Bool {
        let key = host.lowercased()
        if let cached = keychainKnownHosts[key] {
            return cached
        }
        let exists = KeychainTokenStore.hasToken(for: key)
        keychainKnownHosts[key] = exists
        return exists
    }

    func saveDeviceSettings(
        deviceId: String,
        name: String?,
        ssh: String?,
        screen: String?,
        model: String?,
        rawTokenOrOpRef: String?
    ) async -> (ok: Bool, message: String) {
        guard let current = devices.first(where: { $0.id == deviceId }) else {
            return (false, "Device not found")
        }

        let trimmedSSH = ssh?.trimmingCharacters(in: .whitespacesAndNewlines)
        if let t = trimmedSSH, !t.isEmpty, JetKVMHostValidator.buildSSHURL(t) == nil {
            return (false, "Invalid SSH target — expected user@hostname or hostname")
        }
        let tokenInput = rawTokenOrOpRef.map { PureMenuBarRules.extractTokenOrOpRef($0) }
        if let tok = tokenInput, !tok.isEmpty, tok.hasPrefix("op://"), !JetKVMHostValidator.isValidOnePasswordRef(tok) {
            return (false, "Invalid 1Password reference — expected op://vault/item/field")
        }

        _ = bumpEpoch(for: deviceId)
        var ov = overrides[deviceId] ?? LiveDeviceOverride()
        if let name {
            let t = name.trimmingCharacters(in: .whitespacesAndNewlines)
            ov.name = t.isEmpty ? nil : t
        }
        if let t = trimmedSSH {
            ov.ssh = t.isEmpty ? nil : t
        }
        if let screen, !screen.isEmpty { ov.screen = screen }
        if let model, !model.isEmpty { ov.model = model }

        let displayLabel = ov.name ?? current.name
        var statusNote = "Saved settings for \(displayLabel)"
        var tokenOK = true

        if let tok = tokenInput, !tok.isEmpty {
            let hostKey = current.host.lowercased()
            resolvedKeychainTokens.removeValue(forKey: hostKey)
            keychainDeniedHosts.remove(hostKey)
            if tok.hasPrefix("op://") {
                ov.opTokenRef = tok
                KeychainTokenStore.deleteToken(for: current.host)
                keychainKnownHosts[hostKey] = false
                switch await KeychainTokenStore.resolveOnePasswordReference(tok) {
                case .success(let resolved):
                    resolvedOpTokens[hostKey] = resolved
                    _ = KeychainTokenStore.saveToken(resolved, for: current.host)
                    keychainKnownHosts[hostKey] = true
                    statusNote = "Connected 1Password token reference for \(displayLabel)"
                case .failure(let err):
                    tokenOK = false
                    statusNote = "1Password read failed: \(err.localizedDescription)"
                }
            } else {
                ov.opTokenRef = nil
                resolvedOpTokens.removeValue(forKey: hostKey)
                if KeychainTokenStore.saveToken(tok, for: current.host) {
                    keychainKnownHosts[hostKey] = true
                    resolvedKeychainTokens[hostKey] = tok
                    statusNote = "API token saved to Local Vault for \(displayLabel)"
                } else {
                    tokenOK = false
                    statusNote = "Local Vault write failed for \(current.host)"
                }
            }
            if let sess = sessions[current.host] {
                await sess.invalidateStaticCache()
            }
        }

        overrides[deviceId] = ov
        persistConfig()
        rebuildProjectedModels()
        _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: hasActivelyVisibleSurface(), forceMetadata: true)
        if let tok = tokenInput, !tok.isEmpty, tokenOK,
           let refreshed = devices.first(where: { $0.id == deviceId }) {
            if refreshed.fault == "Token invalid" {
                return (false, "Token rejected (401). Copy the full jk_… key from Settings → Agents and API on \(displayLabel).")
            }
            if refreshed.fault == "API off" {
                return (false, "Agents and API access is off on \(displayLabel) (403). Turn it on in Settings → Agents and API, then click Verify & Connect.")
            }
            if refreshed.fault == "Insecure HTTP" {
                return (false, refreshed.authError ?? "Refused cleartext HTTP outside Tailscale.")
            }
            if refreshed.fault == "Offline" {
                return (false, "Saved to Local Vault, but \(displayLabel) is unreachable over Tailscale right now.")
            }
            if let role = refreshed.tokenRole {
                statusNote = "Connected to \(displayLabel) · \(role) access verified"
            }
        }
        return (tokenOK, statusNote)
    }

    func clearDeviceToken(deviceId: String) async -> String {
        guard let current = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        _ = bumpEpoch(for: deviceId)
        let hostKey = current.host.lowercased()
        KeychainTokenStore.deleteToken(for: current.host)
        keychainKnownHosts[hostKey] = false
        resolvedKeychainTokens.removeValue(forKey: hostKey)
        keychainDeniedHosts.remove(hostKey)
        resolvedOpTokens.removeValue(forKey: hostKey)
        var ov = overrides[deviceId] ?? LiveDeviceOverride()
        ov.opTokenRef = nil
        overrides[deviceId] = ov
        pollSnapshots.removeValue(forKey: deviceId)
        if let sess = sessions[current.host] {
            await sess.invalidateStaticCache()
        }
        persistConfig()
        rebuildProjectedModels()
        return "Removed API token from Local Vault for \(current.name)"
    }

    func addManualDevice(name: String, hostOrURL: String, screen: String, model: String, ssh: String, token: String?) async -> (ok: Bool, message: String) {
        guard let parsed = JetKVMHostValidator.parseEndpoint(hostOrURL),
              let baseURL = JetKVMHostValidator.buildBaseURL(for: parsed) else {
            return (false, "Invalid endpoint — enter a valid Tailscale hostname/IP or https://host")
        }
        if baseURL.scheme == "http" && !JetKVMHostValidator.isTrustedTailscaleHost(parsed.host) {
            return (false, "Refused cleartext http:// outside Tailscale — use a Tailscale address or https://")
        }
        let trimmedSSH = ssh.trimmingCharacters(in: .whitespacesAndNewlines)
        if !trimmedSSH.isEmpty && JetKVMHostValidator.buildSSHURL(trimmedSSH) == nil {
            return (false, "Invalid SSH target — expected user@hostname or hostname")
        }
        let trimmedTok = token?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
        if !trimmedTok.isEmpty && trimmedTok.hasPrefix("op://") && !JetKVMHostValidator.isValidOnePasswordRef(trimmedTok) {
            return (false, "Invalid 1Password reference — expected op://vault/item/field")
        }

        let canonicalHost = parsed.canonicalAuthority
        let cleanName = name.trimmingCharacters(in: .whitespacesAndNewlines)

        if parsed.port == nil,
           let discoveredPeer = discovered.first(where: {
               $0.host.caseInsensitiveCompare(canonicalHost) == .orderedSame
                   || $0.ip.caseInsensitiveCompare(parsed.host) == .orderedSame
           }) {
            return await saveDeviceSettings(
                deviceId: discoveredPeer.id,
                name: cleanName.isEmpty ? nil : cleanName,
                ssh: trimmedSSH.isEmpty ? nil : trimmedSSH,
                screen: screen,
                model: model,
                rawTokenOrOpRef: trimmedTok.isEmpty ? nil : trimmedTok
            )
        }

        let slug: String
        if let existingManual = manualEntries.first(where: { $0.host.caseInsensitiveCompare(canonicalHost) == .orderedSame }) {
            slug = existingManual.id
        } else {
            let normalizedChars = canonicalHost.lowercased().map { ch -> Character in
                (ch.isLetter || ch.isNumber) ? ch : "-"
            }
            let collapsed = String(normalizedChars)
                .split(separator: "-", omittingEmptySubsequences: true)
                .joined(separator: "-")
            let baseSlug = "manual-" + (collapsed.isEmpty ? "kvm" : collapsed)
            let reservedIDs = Set(discovered.map(\.id) + manualEntries.map(\.id))
            var candidate = baseSlug
            var suffixNum = 2
            while reservedIDs.contains(candidate) {
                candidate = "\(baseSlug)-\(suffixNum)"
                suffixNum += 1
            }
            slug = candidate
        }

        let entry = ManualLiveDeviceEntry(
            id: slug,
            name: cleanName.isEmpty ? canonicalHost : cleanName,
            host: canonicalHost,
            ip: parsed.host,
            screen: screen,
            model: model,
            ssh: trimmedSSH
        )
        _ = bumpEpoch(for: slug)
        manualEntries.removeAll(where: { $0.host.caseInsensitiveCompare(canonicalHost) == .orderedSame })
        manualEntries.append(entry)

        if !trimmedTok.isEmpty {
            let hostKey = canonicalHost.lowercased()
            if trimmedTok.hasPrefix("op://") {
                var ov = overrides[slug] ?? LiveDeviceOverride()
                ov.opTokenRef = trimmedTok
                overrides[slug] = ov
            } else if KeychainTokenStore.saveToken(trimmedTok, for: canonicalHost) {
                keychainKnownHosts[hostKey] = true
            }
        }
        persistConfig()
        rebuildProjectedModels()
        _ = await refreshNow(onlyDeviceId: slug, includeScreenshots: hasActivelyVisibleSurface(), forceMetadata: true)
        return (true, "Added \(entry.name) (\(canonicalHost))")
    }

    func removeManualDevice(deviceId: String) async -> (ok: Bool, message: String) {
        guard let idx = manualEntries.firstIndex(where: { $0.id == deviceId }) else {
            return (false, "Only manually added endpoints can be removed")
        }
        let removed = manualEntries.remove(at: idx)
        _ = bumpEpoch(for: deviceId)
        KeychainTokenStore.deleteToken(for: removed.host)
        keychainKnownHosts.removeValue(forKey: removed.host.lowercased())
        resolvedOpTokens.removeValue(forKey: removed.host.lowercased())
        overrides.removeValue(forKey: deviceId)
        pollSnapshots.removeValue(forKey: deviceId)
        pendingDisplayActivation.remove(deviceId)
        sessions.removeValue(forKey: removed.host)
        persistConfig()
        rebuildProjectedModels()
        return (true, "Removed manual KVM \(removed.name)")
    }

    private func applyActionOutcome(_ outcome: LiveActionOutcome, for deviceId: String) {
        var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
        var touched = false
        if outcome.personControlLocked {
            snap.personControlUntil = Date().addingTimeInterval(5.0)
            touched = true
        }
        if let shot = outcome.updatedScreenshotDataURL {
            snap.screenshotDataURL = shot
            if let w = outcome.screenshotWidth { snap.screenshotWidth = w }
            if let h = outcome.screenshotHeight { snap.screenshotHeight = h }
            snap.screenshotCapturedAt = outcome.capturedAt ?? Date()
            snap.videoReady = true
            snap.fault = nil
            touched = true
        }
        if touched {
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        }
    }

    private struct TokenRequirementError: Error {
        let message: String
    }

    private func requireToken(for dev: LiveDeviceUIModel) async -> Result<String, TokenRequirementError> {
        switch await activeToken(for: dev.host, deviceId: dev.id) {
        case .success(let tok):
            return .success(tok)
        case .failure(.notConfigured):
            return .failure(TokenRequirementError(message: "Configure an API token in Settings first"))
        case .failure(.failed(let msg)):
            return .failure(TokenRequirementError(message: msg))
        }
    }

    func performShortcut(deviceId: String, label: String, keys: String) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.pressShortcut(keys: keys, token: token)
        applyActionOutcome(outcome, for: deviceId)
        if outcome.ok && outcome.updatedScreenshotDataURL == nil {
            Task { _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: false) }
        }
        return (outcome.ok, outcome.ok ? "Sent \(label) to \(dev.name)" : "\(dev.name): \(outcome.message)")
    }

    func performReleaseKeys(deviceId: String) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.releaseAllKeys(token: token)
        if outcome.ok {
            var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            snap.heldKeyCount = 0
            snap.heldModifiersMask = 0
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        } else {
            applyActionOutcome(outcome, for: deviceId)
        }
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    func performTypeText(deviceId: String, text: String) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.typeText(text, token: token)
        applyActionOutcome(outcome, for: deviceId)
        return (outcome.ok, outcome.ok ? "Typed \(text.count) characters on \(dev.name)" : "\(dev.name): \(outcome.message)")
    }

    func performWake(deviceId: String) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.wakeHost(token: token)
        applyActionOutcome(outcome, for: deviceId)
        if outcome.updatedScreenshotDataURL == nil && outcome.ok {
            try? await Task.sleep(for: .milliseconds(900))
            _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: false)
        }
        return (outcome.ok, outcome.ok ? "Sent USB wake pulse to \(dev.name)" : "\(dev.name): \(outcome.message)")
    }

    func performToggleMedia(deviceId: String, filename: String, mount: Bool) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        if var snap = pollSnapshots[deviceId], let existing = snap.media {
            snap.media = existing.map { m in
                var copy = m
                copy.mounted = m.filename == filename ? mount : false
                return copy
            }
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.toggleStorageMedia(filename: filename, mount: mount, token: token)
        _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: false, forceMetadata: true)
        return (outcome.ok, outcome.message)
    }

    func performSetPhysicalRotation(deviceId: String, rotation: String) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        let previous = pollSnapshots[deviceId]?.displayRotation
        var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
        snap.displayRotation = rotation
        pollSnapshots[deviceId] = snap
        rebuildProjectedModels()

        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.updatePhysicalDisplayRotation(rotation: rotation, token: token)
        if !outcome.ok {
            var revert = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            revert.displayRotation = previous
            pollSnapshots[deviceId] = revert
            rebuildProjectedModels()
        }
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    func performSetPhysicalBacklight(deviceId: String, brightness: Int) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        let previous = pollSnapshots[deviceId]?.backlightBrightness
        var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
        snap.backlightBrightness = max(0, min(255, brightness))
        pollSnapshots[deviceId] = snap
        rebuildProjectedModels()

        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.updatePhysicalBacklight(maxBrightness: brightness, token: token)
        if !outcome.ok {
            var revert = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            revert.backlightBrightness = previous
            pollSnapshots[deviceId] = revert
            rebuildProjectedModels()
        }
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    func performPushDisplayCard(
        deviceId: String,
        mode: String,
        faceId: String,
        card: DeskCardWidget,
        recipe: DeskWidgetRecipe? = nil
    ) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }

        if deskHubCards.isEmpty {
            await refreshDeskHubTelemetry()
        }

        let normalizedMode = (mode == "deskhub" || mode == "ondevice" || mode == "composite" || mode == "macface" || mode == "unraidface" || mode == "bambuface") ? mode : "custom"
        let normalizedFace = faceId.isEmpty
            ? (normalizedMode == "deskhub" ? "auto" : (normalizedMode == "ondevice" ? "link" : (normalizedMode == "macface" ? "pulse" : (normalizedMode == "unraidface" ? "unraid_array_bay" : (normalizedMode == "bambuface" ? "bambu_build_plate" : normalizedMode)))))
            : faceId

        var resolvedCard: DeskCardWidget
        if normalizedMode == "macface" {
            let layoutId = DeskCardWidget.macFaceLayouts.contains(normalizedFace) ? normalizedFace : "pulse"
            let hubSource = deskHubCards["mac_\(layoutId)"] ?? deskHubCards["mac_pulse"]
            resolvedCard = hubSource ?? card
            resolvedCard.layout = layoutId
            resolvedCard.mode = "macface"
            resolvedCard.faceId = layoutId
            resolvedCard.tag = "LIVE"
            resolvedCard.ttlSec = resolvedCard.resolvedNativeFaceTTL(defaultTTL: 45)
            if var tel = resolvedCard.telemetry, tel.missing != true {
                let activeAgents = pollSnapshots[deviceId]?.liveAgents.count ?? 0
                if activeAgents > tel.agents {
                    tel.agents = activeAgents
                    resolvedCard.telemetry = tel
                }
            } else if resolvedCard.telemetry == nil {
                resolvedCard.telemetry = MacDisplayTelemetry(
                    missing: true,
                    cpu: 0,
                    ram: 0,
                    down: 0,
                    up: 0,
                    net: 0,
                    agents: 0,
                    calls: 0,
                    bound: 5,
                    netBound: 5,
                    agentBound: 4,
                    history: nil
                )
            }
        } else if normalizedMode == "unraidface" || normalizedMode == "bambuface" {
            let isUnraid = normalizedMode == "unraidface"
            let validSet = isUnraid ? DeskCardWidget.unraidFaceLayouts : DeskCardWidget.bambuFaceLayouts
            let defaultLayout = isUnraid ? "unraid_array_bay" : "bambu_build_plate"
            let layoutId = validSet.contains(normalizedFace) ? normalizedFace : defaultLayout
            let hubSource = deskHubCards[layoutId] ?? deskHubCards[defaultLayout]
            resolvedCard = hubSource ?? card
            resolvedCard.layout = layoutId
            resolvedCard.mode = normalizedMode
            resolvedCard.faceId = layoutId
            resolvedCard.tag = "LIVE"
            resolvedCard.ttlSec = resolvedCard.resolvedNativeFaceTTL(defaultTTL: isUnraid ? 900 : 45)
            if resolvedCard.rawTelemetry == nil {
                resolvedCard.rawTelemetry = ["missing": .bool(true)]
            }
        } else if normalizedMode == "deskhub" {
            let source: DeskCardWidget?
            if normalizedFace == "auto" {
                source = activeDeskHubCard(for: dev) ?? deskHubCards[dev.screen == "unraid" ? "array" : "ram"] ?? deskHubCards["ram"] ?? deskHubCards["array"]
            } else {
                source = deskHubCards[normalizedFace]
            }
            resolvedCard = source ?? card
            let recipeTitle = (recipe?.title ?? card.title).trimmingCharacters(in: .whitespacesAndNewlines)
            if !recipeTitle.isEmpty {
                resolvedCard.title = recipeTitle
            }
            let desiredTone = recipe?.tone ?? card.tone
            if (1...5).contains(desiredTone) {
                resolvedCard.tone = desiredTone
            }
            resolvedCard.tag = "LIVE"
            resolvedCard.mode = "deskhub"
            resolvedCard.faceId = normalizedFace
        } else if let recipe, (normalizedMode == "composite" || normalizedMode == "ondevice") {
            resolvedCard = evaluateWidgetRecipe(recipe, for: dev, snap: pollSnapshots[deviceId], mode: normalizedMode, faceId: normalizedFace)
        } else if normalizedMode == "ondevice" {
            resolvedCard = synthesizeOnDeviceCard(
                for: dev,
                snap: pollSnapshots[deviceId],
                faceId: normalizedFace,
                titleOverride: card.title,
                toneOverride: card.tone
            )
        } else {
            resolvedCard = card
            resolvedCard.tag = "LIVE"
            resolvedCard.ttlSec = max(card.ttlSec, 300)
            resolvedCard.mode = normalizedMode
            resolvedCard.faceId = normalizedFace
        }

        _ = bumpEpoch(for: deviceId)
        let previousCard = pollSnapshots[deviceId]?.deskCard
        let previousOverride = overrides[deviceId]
        var ov = overrides[deviceId] ?? LiveDeviceOverride()
        ov.widgetMode = normalizedMode
        ov.widgetFaceId = normalizedFace
        ov.widgetRecipe = recipe
        ov.customWidget = resolvedCard
        overrides[deviceId] = ov
        persistConfig()

        lcdPages[deviceId] = 0
        var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
        snap.deskCard = resolvedCard
        pollSnapshots[deviceId] = snap
        rebuildProjectedModels()

        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.pushDisplayCard(resolvedCard, activate: true, token: token)
        if outcome.ok {
            let defaultHubTitle: String? = (normalizedMode == "deskhub" && normalizedFace != "auto") ? deskHubCards[normalizedFace]?.title : nil
            let defaultHubTone: Int? = (normalizedMode == "deskhub" && normalizedFace != "auto") ? deskHubCards[normalizedFace]?.tone : nil
            let titleOv = (defaultHubTitle != nil && resolvedCard.title != defaultHubTitle) ? resolvedCard.title : ""
            let toneOv = (defaultHubTone != nil && resolvedCard.tone != defaultHubTone) ? resolvedCard.tone : 0
            await notifyDeskHubPin(for: dev, mode: normalizedMode, faceId: normalizedFace, titleOverride: titleOv, toneOverride: toneOv)
            if outcome.deferred {
                pendingDisplayActivation.insert(deviceId)
                var pendingSnap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
                pendingSnap.deskCard = previousCard
                pollSnapshots[deviceId] = pendingSnap
                rebuildProjectedModels()
                return (true, "Queued \"\(resolvedCard.title)\" for \(dev.name) (deferred while KVM is active)")
            }
            pendingDisplayActivation.remove(deviceId)
            if normalizedMode == "macface" {
                let layoutId = DeskCardWidget.macFaceLayouts.contains(normalizedFace) ? normalizedFace : "pulse"
                if var latest = deskHubCards["mac_\(layoutId)"] {
                    latest.layout = layoutId
                    latest.mode = "macface"
                    latest.faceId = layoutId
                    latest.ttlSec = latest.resolvedNativeFaceTTL(defaultTTL: 45)
                    var updatedSnap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
                    updatedSnap.deskCard = latest
                    pollSnapshots[deviceId] = updatedSnap
                }
            } else if normalizedMode == "unraidface" || normalizedMode == "bambuface" {
                let isUnraid = normalizedMode == "unraidface"
                let validSet = isUnraid ? DeskCardWidget.unraidFaceLayouts : DeskCardWidget.bambuFaceLayouts
                let defaultLayout = isUnraid ? "unraid_array_bay" : "bambu_build_plate"
                let layoutId = validSet.contains(normalizedFace) ? normalizedFace : defaultLayout
                if var latest = deskHubCards[layoutId] {
                    latest.layout = layoutId
                    latest.mode = normalizedMode
                    latest.faceId = layoutId
                    latest.ttlSec = latest.resolvedNativeFaceTTL(defaultTTL: isUnraid ? 900 : 45)
                    var updatedSnap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
                    updatedSnap.deskCard = latest
                    pollSnapshots[deviceId] = updatedSnap
                }
            }
            rebuildProjectedModels()
            return (true, "Pushed \"\(resolvedCard.title)\" to \(dev.name) physical display")
        }

        if let prevOv = previousOverride {
            overrides[deviceId] = prevOv
        } else {
            overrides.removeValue(forKey: deviceId)
        }
        persistConfig()
        var revert = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
        revert.deskCard = previousCard
        pollSnapshots[deviceId] = revert
        rebuildProjectedModels()
        return (false, "\(dev.name): \(outcome.message)")
    }

    private static func formatCompactUptime(_ seconds: Int?) -> String {
        guard let s = seconds, s > 0 else { return "--" }
        let days = s / 86400
        let hours = (s % 86400) / 3600
        let mins = (s % 3600) / 60
        if days > 0 { return "\(days)d \(hours)h" }
        if hours > 0 { return "\(hours)h \(mins)m" }
        return "\(max(1, mins))m"
    }

    private static func formatRateBps(_ bps: Int?) -> String {
        guard let raw = bps, raw > 0 else { return "0 B/s" }
        if raw < 1024 { return "\(raw) B/s" }
        if raw < 1024 * 1024 {
            let kb = Double(raw) / 1024.0
            return kb < 10.0 ? String(format: "%.1f KB/s", kb) : "\(Int(kb.rounded())) KB/s"
        }
        let mbps = (Double(raw) * 8.0) / 1_000_000.0
        return mbps < 10.0 ? String(format: "%.1f Mbps", mbps) : "\(Int(mbps.rounded())) Mbps"
    }

    private static func formatResetReason(_ raw: String?) -> String {
        let s = (raw ?? "").trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        if s.isEmpty { return "Normal" }
        if s.contains("power") { return "Power-on" }
        if s.contains("sw") || s.contains("soft") { return "Software" }
        if s.contains("wdt") || s.contains("watch") { return "Watchdog" }
        if s.contains("brown") { return "Brownout" }
        if s.contains("panic") { return "Panic" }
        return String(s.prefix(14))
    }

    private static func throughputBarHeight(bps: Int) -> Int {
        if bps <= 0 { return 10 }
        return min(100, max(14, Int((log10(Double(max(100, bps))) - 2.0) * 18.0) + 14))
    }

    private func resolveLiveDataPoint(
        _ pointId: String,
        for dev: LiveDeviceUIModel,
        snap: LiveDevicePollSnapshot?
    ) -> (label: String, value: String, tone: Int, bars: [Int], sourceTitle: String)? {
        if pointId == "none" || pointId.isEmpty { return nil }
        let parts = pointId.split(separator: ":").map(String.init)
        if parts.first == "dh", parts.count >= 3 {
            let face = parts[1] == "auto" ? (dev.screen == "unraid" ? "array" : "ram") : parts[1]
            let card = (parts[1] == "auto" ? activeDeskHubCard(for: dev) : nil) ?? deskHubCards[face]
            guard let card else {
                return (face.capitalized, "--", 4, [], dev.name)
            }
            if parts[2] == "tag", let tagVal = card.statusTag, !tagVal.isEmpty {
                return (face == "spools" ? "AMS RH" : "Status", tagVal, card.tone, card.bars, card.title)
            }
            if parts[2] == "value" {
                return (card.title, card.value, card.tone, card.bars, card.title)
            }
            let rowSource = (card.allRows?.isEmpty == false) ? card.allRows! : card.rows
            if parts[2] == "row", parts.count >= 4, let rIdx = Int(parts[3]), rowSource.indices.contains(rIdx) {
                let pair = rowSource[rIdx]
                let k = pair.first ?? face.capitalized
                let v = pair.count > 1 ? pair[1] : "--"
                return (k, v, card.tone, card.bars, card.title)
            }
            return (card.title, card.value, card.tone, card.bars, card.title)
        }

        let rttBars = snap?.rttHistory ?? dev.rttHistory
        let mcpBars = snap?.mcpHistory ?? dev.mcpHistory
        let netBars = snap?.netHistory ?? dev.netHistory
        let txBps = snap?.netTxBps ?? dev.netTxBps ?? 0
        let rxBps = snap?.netRxBps ?? dev.netRxBps ?? 0
        let field = parts.count >= 2 ? parts[1] : pointId
        switch field {
        case "res":
            let r = (snap?.resolutionLabel ?? dev.resolutionLabel ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            let val = r.isEmpty ? "No HDMI" : r
            return ("Video", val, (val != "No HDMI" && val != "—") ? 2 : 4, rttBars, dev.name)
        case "fps":
            let f = snap?.fps ?? dev.fps
            return ("FPS", f.map { "\($0) fps" } ?? "--", 2, rttBars, dev.name)
        case "usb":
            let u = snap?.usbState ?? dev.usbState ?? "Unknown"
            let ready = u.lowercased() == "configured"
            return ("USB HID", ready ? "HID ready" : u, ready ? 1 : 4, rttBars, dev.name)
        case "rtt":
            let rtt = snap?.latencyMs ?? dev.latency ?? 0
            return ("Tailscale", rtt > 0 ? "\(rtt) ms" : "Direct", rtt >= 80 ? 4 : 2, rttBars, dev.name)
        case "path":
            let p = dev.relay ? "Relay \(dev.relayCode ?? "")".trimmingCharacters(in: .whitespaces) : "Direct UDP"
            return ("Path", p, dev.relay ? 4 : 2, rttBars, dev.name)
        case "net":
            return ("Traffic", Self.formatRateBps(txBps + rxBps), 2, netBars, dev.name)
        case "tx":
            return ("TX Rate", Self.formatRateBps(txBps), 2, netBars, dev.name)
        case "rx":
            return ("RX Rate", Self.formatRateBps(rxBps), 2, netBars, dev.name)
        case "jiggler":
            let on = snap?.jigglerEnabled ?? dev.jigglerEnabled
            return ("Jiggler", on ? "Active" : "Off", on ? 1 : 2, rttBars, dev.name)
        case "os":
            let conn = snap?.osServicesConnected ?? dev.osServicesConnected
            let ver = snap?.osServicesVersion ?? dev.osServicesVersion ?? "On"
            return ("OS Svc", conn ? String("v\(ver)".prefix(16)) : "Off", conn ? 1 : 2, rttBars, dev.name)
        case "media":
            let items = snap?.media ?? dev.media
            if let m = items.first(where: { $0.mounted }) {
                return ("Media", String(m.filename.prefix(16)), 3, [], dev.name)
            }
            return ("Media", items.isEmpty ? "None" : "\(items.count) on SD", 2, [], dev.name)
        case "display":
            let bl = snap?.backlightBrightness ?? dev.backlightBrightness ?? 35
            let rot = snap?.displayRotation ?? dev.displayRotation ?? "270"
            let blStr = bl == 0 ? "Off" : "BL \(bl)"
            return ("Display", "\(blStr) · \(rot)°", 2, [], dev.name)
        case "reset":
            return ("Boot", Self.formatResetReason(snap?.resetReason ?? dev.resetReason), 1, [], dev.name)
        case "lan":
            return ("LAN IP", snap?.lanIP ?? dev.lanIP ?? dev.ip, 2, rttBars, dev.name)
        case "tsip":
            return ("Tailnet", dev.ip.isEmpty ? "--" : dev.ip, 2, rttBars, dev.name)
        case "wifi":
            let wConn = snap?.wifiConnected ?? dev.wifiConnected
            if wConn {
                let ssid = snap?.wifiSSID ?? dev.wifiSSID ?? "Wi-Fi"
                let rssi = (snap?.wifiRSSI ?? dev.wifiRSSI).map { " \($0)dB" } ?? ""
                return ("Wi-Fi", "\(ssid)\(rssi)", 1, rttBars, dev.name)
            }
            let iface = snap?.networkInterface ?? dev.networkInterface ?? "Ethernet"
            return ("Link", iface, 1, rttBars, dev.name)
        case "viewers":
            let v = snap?.streamingViewers ?? dev.streamingViewers ?? 0
            return ("Streams", "\(v) active", 2, rttBars, dev.name)
        case "mcp":
            let c = (snap?.liveAgents ?? dev.liveAgents).count
            return ("MCP", "\(c) active", c > 0 ? 3 : 1, mcpBars, "\(dev.name) MCP")
        case "agent":
            let agents = snap?.liveAgents ?? dev.liveAgents
            let a = agents.first?.agent ?? snap?.lastAgentName ?? dev.lastAgentName ?? "Idle"
            return ("Agent", a, agents.isEmpty ? 1 : 3, mcpBars, "\(dev.name) MCP")
        case "op":
            let agents = snap?.liveAgents ?? dev.liveAgents
            let auditOk = (snap?.auditChainIntact ?? dev.auditChainIntact) == true
            let act = agents.first?.action ?? (auditOk ? "Audit verified" : "Read-only ready")
            return ("Last op", act, 1, mcpBars, "\(dev.name) MCP")
        case "role":
            let role = snap?.tokenRole ?? dev.tokenRole ?? "None"
            return ("Role", role, role == "None" ? 4 : 1, mcpBars, dev.name)
        case "audit":
            let intact = snap?.auditChainIntact ?? dev.auditChainIntact
            let avail = snap?.auditCardAvailable ?? dev.auditCardAvailable
            let val = intact == true ? "Verified" : (avail ? "Unverified" : "No SD")
            return ("Audit SD", val, intact == true ? 1 : 2, mcpBars, dev.name)
        case "uptime":
            return ("Uptime", Self.formatCompactUptime(snap?.uptimeSeconds ?? dev.uptimeSeconds), 1, rttBars, dev.name)
        case "fw":
            return ("Firmware", snap?.firmware ?? dev.firmware ?? "--", 2, [], dev.name)
        default:
            return nil
        }
    }

    private func evaluateWidgetRecipe(
        _ recipe: DeskWidgetRecipe,
        for dev: LiveDeviceUIModel,
        snap: LiveDevicePollSnapshot?,
        mode: String,
        faceId: String
    ) -> DeskCardWidget {
        let primary = resolveLiveDataPoint(recipe.primaryPoint, for: dev, snap: snap)
            ?? resolveLiveDataPoint("kvm:res", for: dev, snap: snap)
            ?? (dev.name, "--", 2, [], dev.name)

        let trimmedTitle = recipe.title.trimmingCharacters(in: .whitespacesAndNewlines)
        let title = trimmedTitle.isEmpty ? primary.sourceTitle : String(trimmedTitle.prefix(24))
        let tone = (1...5).contains(recipe.tone) ? recipe.tone : primary.tone

        let bars: [Int]
        if recipe.sparkSource == "none" {
            bars = []
        } else if recipe.sparkSource == "auto" || recipe.sparkSource.isEmpty {
            bars = primary.bars
        } else if recipe.sparkSource.hasPrefix("dh:") {
            let face = String(recipe.sparkSource.dropFirst(3))
            bars = deskHubCards[face]?.bars ?? primary.bars
        } else if recipe.sparkSource == "kvm:rtt" {
            bars = snap?.rttHistory ?? dev.rttHistory
        } else if recipe.sparkSource == "kvm:net" {
            bars = snap?.netHistory ?? dev.netHistory
        } else if recipe.sparkSource == "kvm:mcp" {
            bars = snap?.mcpHistory ?? dev.mcpHistory
        } else {
            bars = primary.bars
        }

        let builtRows: [[String]] = recipe.rows.prefix(3).compactMap { binding in
            guard let resolved = resolveLiveDataPoint(binding.point, for: dev, snap: snap) else { return nil }
            let customLbl = binding.label.trimmingCharacters(in: .whitespacesAndNewlines)
            let key = customLbl.isEmpty ? resolved.label : customLbl
            return [String(key.prefix(12)), String(resolved.value.prefix(16))]
        }

        return DeskCardWidget(
            title: title,
            tag: "LIVE",
            value: String(primary.value.prefix(18)),
            tone: tone,
            bars: Array(bars.suffix(16)),
            rows: builtRows,
            ttlSec: 120,
            ageSec: 0,
            mode: mode,
            faceId: faceId
        )
    }

    private func activeDeskHubCard(for dev: LiveDeviceUIModel) -> DeskCardWidget? {
        if !dev.ip.isEmpty, let byIP = deskHubActiveByTarget["http://\(dev.ip.lowercased())"] ?? deskHubActiveByTarget[dev.ip.lowercased()] {
            return byIP
        }
        if let byBase = deskHubActiveByTarget[dev.baseURL.lowercased().trimmingCharacters(in: CharacterSet(charactersIn: "/"))] {
            return byBase
        }
        let cleanName = dev.name.lowercased().replacingOccurrences(of: " ", with: "").replacingOccurrences(of: "-", with: "")
        return deskHubActiveByTarget[cleanName]
    }

    private func synthesizeOnDeviceCard(
        for dev: LiveDeviceUIModel,
        snap: LiveDevicePollSnapshot?,
        faceId: String,
        titleOverride: String?,
        toneOverride: Int?
    ) -> DeskCardWidget {
        let trimmedTitle = (titleOverride ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
        if faceId == "health" {
            let up = Self.formatCompactUptime(snap?.uptimeSeconds ?? dev.uptimeSeconds)
            let txBps = snap?.netTxBps ?? dev.netTxBps ?? 0
            let rxBps = snap?.netRxBps ?? dev.netRxBps ?? 0
            let netStr = Self.formatRateBps(txBps + rxBps)
            let linkPt = resolveLiveDataPoint("kvm:wifi", for: dev, snap: snap)
            let auditPt = resolveLiveDataPoint("kvm:audit", for: dev, snap: snap)
            let netBars = snap?.netHistory ?? dev.netHistory
            let tone = (toneOverride != nil && (1...5).contains(toneOverride!)) ? toneOverride! : 1
            return DeskCardWidget(
                title: trimmedTitle.isEmpty ? "\(dev.name) Health" : trimmedTitle,
                tag: "LIVE",
                value: String(up.prefix(18)),
                tone: tone,
                bars: netBars,
                rows: [
                    ["Traffic", String(netStr.prefix(16))],
                    [linkPt?.label ?? "Link", String((linkPt?.value ?? "Ethernet").prefix(16))],
                    [auditPt?.label ?? "Audit SD", String((auditPt?.value ?? "No SD").prefix(16))]
                ],
                ttlSec: 120,
                ageSec: 0,
                mode: "ondevice",
                faceId: "health"
            )
        }
        if faceId == "mcp" {
            let agents = snap?.liveAgents ?? dev.liveAgents
            let count = agents.count
            let actor = agents.first?.agent ?? snap?.lastAgentName ?? dev.lastAgentName ?? "Idle"
            let action = agents.first?.action ?? ((snap?.auditChainIntact ?? dev.auditChainIntact) == true ? "Audit verified" : "Read-only ready")
            let roleLabel = snap?.tokenRole ?? dev.tokenRole ?? "Control"
            let defaultTone = count > 0 ? 3 : 1
            let tone = (toneOverride != nil && (1...5).contains(toneOverride!)) ? toneOverride! : defaultTone
            let valText = count == 0 ? "0 active" : "\(count) active"
            let mcpBars = snap?.mcpHistory ?? dev.mcpHistory
            return DeskCardWidget(
                title: trimmedTitle.isEmpty ? "\(dev.name) MCP" : trimmedTitle,
                tag: "LIVE",
                value: valText,
                tone: tone,
                bars: mcpBars,
                rows: [
                    ["Agent", String(actor.prefix(16))],
                    ["Last op", String(action.prefix(16))],
                    ["Role", String(roleLabel.prefix(16))]
                ],
                ttlSec: 120,
                ageSec: 0,
                mode: "ondevice",
                faceId: "mcp"
            )
        }

        let resRaw = snap?.resolutionLabel ?? dev.resolutionLabel ?? ""
        let res = resRaw.isEmpty ? "No HDMI" : resRaw
        let usbRaw = snap?.usbState ?? dev.usbState ?? "Unknown"
        let usb = usbRaw.lowercased() == "configured" ? "HID ready" : usbRaw
        let rtt = snap?.latencyMs ?? dev.latency ?? 0
        let rttStr = rtt > 0 ? "\(rtt) ms" : "Direct"
        let pathStr = dev.relay ? "Relay \(dev.relayCode ?? "")".trimmingCharacters(in: .whitespaces) : "Direct UDP"
        let linkOk = res != "No HDMI" && res != "—"
        let defaultTone = linkOk ? 2 : 4
        let tone = (toneOverride != nil && (1...5).contains(toneOverride!)) ? toneOverride! : defaultTone
        let rttBars = snap?.rttHistory ?? dev.rttHistory
        return DeskCardWidget(
            title: trimmedTitle.isEmpty ? dev.name : trimmedTitle,
            tag: "LIVE",
            value: String(res.prefix(18)),
            tone: tone,
            bars: rttBars,
            rows: [
                ["USB HID", String(usb.prefix(16))],
                ["Tailscale", String(rttStr.prefix(16))],
                ["Path", String(pathStr.prefix(16))]
            ],
            ttlSec: 120,
            ageSec: 0,
            mode: "ondevice",
            faceId: "link"
        )
    }

    private func candidateDeskHubBaseURLs() -> [URL] {
        var urls: [URL] = []
        if let envRaw = ProcessInfo.processInfo.environment["DESK_HUB_URL"]?.trimmingCharacters(in: .whitespacesAndNewlines),
           !envRaw.isEmpty,
           let u = URL(string: envRaw.trimmingCharacters(in: CharacterSet(charactersIn: "/"))) {
            urls.append(u)
        }
        if let cached = activeDeskHubURL, !urls.contains(cached) {
            urls.append(cached)
        }
        if let local = URL(string: "http://127.0.0.1:8787"), !urls.contains(local) {
            urls.append(local)
        }
        let suffix = tailnetSuffix.trimmingCharacters(in: CharacterSet(charactersIn: "."))
        if !suffix.isEmpty, suffix != "ts.net",
           let remote = URL(string: "http://mac-mini.\(suffix):8787"),
           !urls.contains(remote) {
            urls.append(remote)
        }
        if let fallbackRemote = URL(string: "http://mac-mini.dog-basilisk.ts.net:8787"),
           !urls.contains(fallbackRemote) {
            urls.append(fallbackRemote)
        }
        return urls
    }

    private static func parseDeskCardDict(_ dict: [String: Any], mode: String? = "deskhub", faceId: String? = nil) -> DeskCardWidget? {
        guard let title = dict["title"] as? String,
              let value = dict["value"] as? String else { return nil }
        let tag = (dict["tag"] as? String) ?? "LIVE"
        let tone = (dict["tone"] as? NSNumber)?.intValue ?? 2
        let ttl = (dict["ttl_sec"] as? NSNumber)?.intValue ?? ((dict["ttlSec"] as? NSNumber)?.intValue ?? 120)
        let age = (dict["age_sec"] as? NSNumber)?.intValue ?? ((dict["ageSec"] as? NSNumber)?.intValue ?? 0)
        let bars = ((dict["bars"] as? [NSNumber]) ?? []).map(\.intValue)
        let rawRows = (dict["rows"] as? [[Any]]) ?? []
        let rows: [[String]] = rawRows.compactMap { pair in
            guard pair.count >= 2 else { return nil }
            return ["\(pair[0])", "\(pair[1])"]
        }
        let rawLayout = (dict["layout"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
        let layout = (rawLayout?.isEmpty == false) ? rawLayout : nil
        let rawTelDict = dict["telemetry"] as? [String: Any]
        let isHomelab = layout.map { DeskCardWidget.bambuFaceLayouts.contains($0) || DeskCardWidget.unraidFaceLayouts.contains($0) } ?? false
        let telemetry = isHomelab ? nil : MacDisplayTelemetry.parse(rawTelDict)
        let rawTelemetry = isHomelab ? rawTelDict?.mapValues(JSONValue.fromAny) : nil
        let effMode: String?
        let effFaceId: String?
        if let layout, let nm = DeskCardWidget.nativeMode(forLayout: layout) {
            effMode = nm
            effFaceId = layout
        } else {
            effMode = mode
            effFaceId = faceId
        }
        return DeskCardWidget(
            title: title,
            tag: tag,
            value: value,
            tone: tone,
            bars: bars,
            rows: rows,
            ttlSec: ttl,
            ageSec: age,
            mode: effMode,
            faceId: effFaceId,
            layout: layout,
            telemetry: telemetry,
            rawTelemetry: rawTelemetry
        )
    }

    private func refreshDeskHubTelemetry() async {
        let cfg = URLSessionConfiguration.ephemeral
        cfg.timeoutIntervalForRequest = 1.8
        cfg.timeoutIntervalForResource = 2.4
        let session = URLSession(configuration: cfg)

        for base in candidateDeskHubBaseURLs() {
            guard let url = URL(string: "/api/telemetry", relativeTo: base)?.absoluteURL else { continue }
            var req = URLRequest(url: url)
            req.cachePolicy = .reloadIgnoringLocalCacheData
            req.timeoutInterval = 1.8
            do {
                let (data, resp) = try await session.data(for: req)
                guard let http = resp as? HTTPURLResponse, http.statusCode == 200,
                      let root = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
                    continue
                }
                var parsedCards: [String: DeskCardWidget] = [:]
                let liveFacesObj = root["live_faces"] as? [String: [String: Any]] ?? [:]
                if let cardsObj = root["cards"] as? [String: [String: Any]] {
                    for (fid, cDict) in cardsObj {
                        if var w = Self.parseDeskCardDict(cDict, mode: "deskhub", faceId: fid) {
                            if let lf = liveFacesObj[fid] {
                                if let fArr = lf["fields"] as? [[Any]] {
                                    let extended: [[String]] = fArr.prefix(6).compactMap { pair in
                                        guard pair.count >= 2 else { return nil }
                                        return ["\(pair[0])", "\(pair[1])"]
                                    }
                                    if !extended.isEmpty { w.allRows = extended }
                                }
                                if let rawTag = (lf["tag"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines),
                                   !rawTag.isEmpty, rawTag.uppercased() != "LIVE", rawTag.uppercased() != "SIM" {
                                    w.statusTag = rawTag
                                }
                            }
                            parsedCards[fid] = w
                        }
                    }
                }
                var parsedTargets: [String: DeskCardWidget] = [:]
                var parsedLabels: [String: String] = [:]
                if let miniTargets = root["mini_targets"] as? [[String: Any]] {
                    for mt in miniTargets {
                        if let name = mt["name"] as? String, !name.isEmpty,
                           let tUrl = (mt["url"] as? String)?.lowercased().trimmingCharacters(in: CharacterSet(charactersIn: "/")), !tUrl.isEmpty {
                            parsedLabels[tUrl] = name
                            if tUrl.hasPrefix("http://") {
                                parsedLabels[String(tUrl.dropFirst(7))] = name
                            }
                        }
                    }
                }
                if let autoPush = root["auto_push"] as? [String: [String: Any]] {
                    for (label, entry) in autoPush {
                        if let tUrl = (entry["url"] as? String)?.lowercased().trimmingCharacters(in: CharacterSet(charactersIn: "/")), !tUrl.isEmpty {
                            parsedLabels[tUrl] = label
                            if tUrl.hasPrefix("http://") {
                                parsedLabels[String(tUrl.dropFirst(7))] = label
                            }
                        }
                        let pinned = (entry["pinned"] as? String) ?? "auto"
                        if pinned == "paused" { continue }
                        let face = (entry["face"] as? String) ?? pinned
                        guard let cDict = entry["card"] as? [String: Any],
                              var card = Self.parseDeskCardDict(cDict, mode: "deskhub", faceId: pinned == "auto" ? "auto" : face) else {
                            continue
                        }
                        card.faceId = pinned == "auto" ? "auto" : face
                        let cleanLabel = label.lowercased().replacingOccurrences(of: " ", with: "").replacingOccurrences(of: "-", with: "")
                        parsedTargets[cleanLabel] = card
                        if let tUrl = (entry["url"] as? String)?.lowercased().trimmingCharacters(in: CharacterSet(charactersIn: "/")), !tUrl.isEmpty {
                            parsedTargets[tUrl] = card
                            if tUrl.hasPrefix("http://") {
                                parsedTargets[String(tUrl.dropFirst(7))] = card
                            }
                        }
                    }
                }
                self.activeDeskHubURL = base
                self.deskHubCards = parsedCards
                self.deskHubActiveByTarget = parsedTargets
                self.deskHubTargetLabelByURL = parsedLabels
                self.deskHubConnected = !parsedCards.isEmpty
                return
            } catch {
                continue
            }
        }
        self.deskHubConnected = false
    }

    private func notifyDeskHubPin(
        for dev: LiveDeviceUIModel,
        mode: String,
        faceId: String,
        titleOverride: String,
        toneOverride: Int
    ) async {
        let bases = candidateDeskHubBaseURLs()
        guard !bases.isEmpty else { return }
        let targetURL = !dev.ip.isEmpty ? "http://\(dev.ip)" : dev.baseURL
        let matchedName = deskHubTargetLabelByURL[targetURL.lowercased().trimmingCharacters(in: CharacterSet(charactersIn: "/"))]
            ?? deskHubTargetLabelByURL[dev.ip.lowercased()]
            ?? dev.name
        let pinFace: String
        if mode == "macface" {
            let clean = faceId.isEmpty ? "pulse" : faceId
            pinFace = clean.hasPrefix("mac_") ? clean : "mac_\(clean)"
        } else if mode == "unraidface" {
            let clean = faceId.isEmpty ? "unraid_array_bay" : faceId
            pinFace = clean.hasPrefix("unraid_") ? clean : "unraid_\(clean)"
        } else if mode == "bambuface" {
            let clean = faceId.isEmpty ? "bambu_build_plate" : faceId
            pinFace = clean.hasPrefix("bambu_") ? clean : "bambu_\(clean)"
        } else if mode == "deskhub" {
            pinFace = faceId.isEmpty ? "auto" : faceId
        } else {
            pinFace = "paused"
        }
        let payload: [String: Any] = [
            "target_url": targetURL,
            "target_name": matchedName,
            "face_id": pinFace,
            "title": titleOverride,
            "tone": toneOverride
        ]
        guard let body = try? JSONSerialization.data(withJSONObject: payload) else { return }
        let cfg = URLSessionConfiguration.ephemeral
        cfg.timeoutIntervalForRequest = 2.0
        let session = URLSession(configuration: cfg)

        for base in bases {
            guard let url = URL(string: "/api/pin-mini", relativeTo: base)?.absoluteURL else { continue }
            var req = URLRequest(url: url)
            req.httpMethod = "POST"
            req.setValue("application/json", forHTTPHeaderField: "Content-Type")
            req.httpBody = body
            if let (_, resp) = try? await session.data(for: req),
               let http = resp as? HTTPURLResponse,
               (200...299).contains(http.statusCode) {
                self.activeDeskHubURL = base
                await refreshDeskHubTelemetry()
                return
            }
        }
    }

    func performSetJiggler(deviceId: String, enabled: Bool) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        let previous = pollSnapshots[deviceId]?.jigglerEnabled ?? false
        var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
        snap.jigglerEnabled = enabled
        pollSnapshots[deviceId] = snap
        rebuildProjectedModels()

        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.setJiggler(enabled: enabled, token: token)
        if !outcome.ok {
            var revert = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            revert.jigglerEnabled = previous
            pollSnapshots[deviceId] = revert
            rebuildProjectedModels()
        }
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    private func setSuppressAutoForce1080p60(_ suppress: Bool, for deviceId: String) {
        var ov = overrides[deviceId] ?? LiveDeviceOverride()
        let nextValue: Bool? = suppress ? true : nil
        if ov.suppressAutoForce1080p60 != nextValue {
            ov.suppressAutoForce1080p60 = nextValue
            overrides[deviceId] = ov
            persistConfig()
        }
    }

    func performSetForce1080p60(deviceId: String, enabled: Bool) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        let previous = pollSnapshots[deviceId]?.force1080p60Enabled
        var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
        snap.force1080p60Enabled = enabled
        pollSnapshots[deviceId] = snap
        rebuildProjectedModels()

        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.setForce1080p60(enabled: enabled, token: token)
        if outcome.ok {
            setSuppressAutoForce1080p60(!enabled, for: deviceId)
            autoHealedHighRateModes.removeValue(forKey: deviceId)
            try? await Task.sleep(for: .milliseconds(600))
            _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: hasActivelyVisibleSurface(), forceMetadata: true)
        } else {
            var revert = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            revert.force1080p60Enabled = previous
            pollSnapshots[deviceId] = revert
            rebuildProjectedModels()
        }
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    func performSendWOL(deviceId: String, macAddress: String, broadcastIP: String?) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.sendWakeOnLan(macAddress: macAddress, broadcastIP: broadcastIP, token: token)
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    func performRegionZoom(
        deviceId: String,
        x: Int,
        y: Int,
        width: Int,
        height: Int,
        maxWidth: Int?,
        maxHeight: Int?
    ) async -> (ok: Bool, dataURLOrError: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        return await session.fetchRegionScreenshotDataURL(
            x: x,
            y: y,
            width: width,
            height: height,
            maxWidth: maxWidth ?? dev.screenshotWidth,
            maxHeight: maxHeight ?? dev.screenshotHeight,
            token: token
        )
    }

    func performRemoteClick(deviceId: String, x: Int, y: Int, rightClick: Bool, doubleClick: Bool) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.clickRemoteScreen(x: x, y: y, rightClick: rightClick, doubleClick: doubleClick, token: token)
        applyActionOutcome(outcome, for: deviceId)
        let verb = doubleClick ? "Double-clicked" : (rightClick ? "Right-clicked" : "Clicked")
        return (outcome.ok, outcome.ok ? "\(verb) (\(x), \(y)) on \(dev.name)" : "\(dev.name): \(outcome.message)")
    }

    func performRemoteDrag(deviceId: String, x1: Int, y1: Int, x2: Int, y2: Int) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.dragRemoteScreen(x1: x1, y1: y1, x2: x2, y2: y2, token: token)
        applyActionOutcome(outcome, for: deviceId)
        return (outcome.ok, outcome.ok ? "" : "\(dev.name): \(outcome.message)")
    }

    func performRemoteScroll(deviceId: String, x: Int, y: Int, direction: String?, amount: Int?, dx: Int, dy: Int) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.scrollRemoteScreen(x: x, y: y, direction: direction, amount: amount, dx: dx, dy: dy, token: token)
        applyActionOutcome(outcome, for: deviceId)
        return (outcome.ok, outcome.ok ? "" : "\(dev.name): \(outcome.message)")
    }

    func performLoadCategory(deviceId: String, category: String) async -> String? {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return nil }
        let token: String?
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure: token = nil
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        var payload = await session.loadSettingsCategory(category: category, token: token)
        payload["id"] = deviceId
        guard let data = try? JSONSerialization.data(withJSONObject: payload),
              let json = String(data: data, encoding: .utf8) else { return nil }
        return json
    }

    func performCallRPC(deviceId: String, method: String, params: [String: Any]?, label: String, refreshCategory: String, reqId: String = "") async -> (rpcJSON: String?, settingsJSON: String?, notice: String) {
        let makeErrJSON: (String) -> String? = { msg in
            let obj: [String: Any] = [
                "reqId": reqId,
                "id": deviceId,
                "method": method,
                "ok": false,
                "result": NSNull(),
                "error": msg
            ]
            return (try? JSONSerialization.data(withJSONObject: obj)).flatMap { String(data: $0, encoding: .utf8) }
        }
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (makeErrJSON("Device not found"), nil, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (makeErrJSON(err.message), nil, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let res = await session.invokeAllowedRPC(method: method, params: params, token: token)
        if res.isWrite {
            noteInteractiveKVMAction(for: deviceId)
        }
        if res.ok && method == "setForce1080p60Capture" {
            let enabled = (params?["enabled"] as? Bool) ?? false
            setSuppressAutoForce1080p60(!enabled, for: deviceId)
            autoHealedHighRateModes.removeValue(forKey: deviceId)
        }
        if res.ok && res.isWrite && method != "reboot" && method != "factoryReset" {
            _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: false, forceMetadata: true)
        }
        let replyObj: [String: Any] = [
            "reqId": reqId,
            "id": deviceId,
            "method": method,
            "ok": res.ok,
            "result": res.result ?? NSNull(),
            "error": res.ok ? NSNull() : res.message
        ]
        let rpcJSON = (try? JSONSerialization.data(withJSONObject: replyObj)).flatMap { String(data: $0, encoding: .utf8) }
        var settingsJSON: String?
        if res.ok && !refreshCategory.isEmpty && method != "reboot" && method != "factoryReset" {
            settingsJSON = await performLoadCategory(deviceId: deviceId, category: refreshCategory)
        }
        let note = !res.ok ? "\(dev.name): \(res.message)" : (res.isWrite && !label.isEmpty ? "\(dev.name): \(label)" : "")
        return (rpcJSON, settingsJSON, note)
    }

    func performLocalAuth(deviceId: String, op: String, mode: String, password: String, oldPassword: String, newPassword: String) async -> (authJSON: String?, notice: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (nil, "Device not found") }
        _ = bumpEpoch(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let out = await session.manageLocalAuth(op: op, mode: mode, password: password, oldPassword: oldPassword, newPassword: newPassword)
        let ok = (out["ok"] as? Bool) ?? false
        let msg = (out["message"] as? String) ?? ""
        var authJSON: String?
        if let state = out["localAuth"] {
            let env: [String: Any] = ["id": deviceId, "state": state]
            authJSON = (try? JSONSerialization.data(withJSONObject: env)).flatMap { String(data: $0, encoding: .utf8) }
        }
        let note = (op == "status" && ok) ? "" : "\(dev.name): \(msg)"
        return (authJSON, note)
    }

    func performSetOsServicesDisplay(deviceId: String, displayId: String?, enabled: Bool) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        _ = bumpEpoch(for: deviceId)
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        var outcome = await session.updateOsServicesVideo(displayId: displayId, enabled: enabled, token: token)
        if outcome.ok {
            try? await Task.sleep(for: .milliseconds(1500))
            _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: true)
            if enabled,
               (displayId ?? "").isEmpty,
               let snap = pollSnapshots[deviceId],
               snap.fault == "No HDMI",
               let fallback = snap.osServicesAvailableDisplays.first,
               !fallback.isEmpty {
                let fallbackOut = await session.updateOsServicesVideo(displayId: fallback, enabled: true, token: token)
                if fallbackOut.ok {
                    outcome = fallbackOut
                    _ = bumpEpoch(for: deviceId)
                    try? await Task.sleep(for: .milliseconds(1500))
                    _ = await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: true)
                }
            }
        }
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    func performGuestTerminal(deviceId: String, command: String) async -> (ok: Bool, output: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let payload = command.isEmpty ? "" : (command.hasSuffix("\n") ? command : command + "\n")
        let outcome = await session.executeGuestTerminal(input: payload, token: token)
        applyActionOutcome(outcome, for: deviceId)
        return (outcome.ok, outcome.message)
    }

    func performPushGuestClipboard(deviceId: String, text: String) async -> (ok: Bool, message: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.pushGuestClipboard(text: text, token: token)
        return (outcome.ok, "\(dev.name): \(outcome.message)")
    }

    func performPullGuestClipboard(deviceId: String) async -> (ok: Bool, textOrError: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        let token: String
        switch await requireToken(for: dev) {
        case .success(let t): token = t
        case .failure(let err): return (false, err.message)
        }
        noteInteractiveKVMAction(for: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let res = await session.pullGuestClipboard(token: token)
        if res.ok {
            NSPasteboard.general.clearContents()
            NSPasteboard.general.setString(res.value, forType: .string)
            return (true, res.value)
        } else {
            return (false, "\(dev.name): \(res.value)")
        }
    }

    func openBrowserWebUI(deviceId: String, path: String = "") {
        guard let dev = devices.first(where: { $0.id == deviceId }),
              let base = URL(string: dev.baseURL),
              let scheme = base.scheme?.lowercased(),
              let host = base.host,
              (scheme == "https" || (scheme == "http" && JetKVMHostValidator.isTrustedTailscaleHost(host))) else { return }
        let cleanPath = path.trimmingCharacters(in: CharacterSet(charactersIn: "/"))
        let url = cleanPath.isEmpty ? base : base.appendingPathComponent(cleanPath)
        if let urlScheme = url.scheme?.lowercased(), urlScheme == "http" || urlScheme == "https" {
            NSWorkspace.shared.open(url)
        }
    }

    func openNativeWebRTCConsole(deviceId: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return }
        LiveWebRTCWindowManager.shared.openInteractiveSession(id: dev.id, name: dev.name, baseURLString: dev.baseURL)
    }

    func launchSSHInTerminal(sshTarget: String) -> Bool {
        guard let sshURL = JetKVMHostValidator.buildSSHURL(sshTarget) else {
            return false
        }
        return NSWorkspace.shared.open(sshURL)
    }

    private func hasCommandCenterDrivenWidgets() -> Bool {
        devices.contains { dev in
            guard dev.tailscaleOnline else { return false }
            let mode = overrides[dev.id]?.widgetMode
            return mode == "ondevice" || mode == "composite"
        }
    }

    private func ensurePollLoopRunning() {
        guard pollTask == nil else { return }
        pollTask = Task { [weak self] in
            var tick = 0
            while !Task.isCancelled {
                try? await Task.sleep(for: .milliseconds(4500))
                guard let self else { return }
                if !self.isLiveModeActive { continue }
                tick += 1
                if self.hasActivelyVisibleSurface() && !self.isPollingPaused {
                    _ = await self.refreshNow(includeScreenshots: true, forceMetadata: tick % 14 == 0)
                } else if !self.isPollingPaused && self.hasCommandCenterDrivenWidgets() && tick % 6 == 0 {
                    _ = await self.refreshNow(includeScreenshots: false, forceMetadata: tick % 24 == 0)
                } else if tick % 4 == 0 {
                    await self.refreshTailscaleOnly()
                }
            }
        }
    }

    func refreshTailscaleOnly() async {
        do {
            let (suffix, found) = try await TailscaleDiscovery.fetchLiveStatus()
            let changed = self.tailnetSuffix != suffix || self.discovered != found || self.tailscaleError != nil
            self.tailnetSuffix = suffix
            self.discovered = found
            self.tailscaleError = nil
            if changed {
                rebuildProjectedModels()
            }
        } catch {
            if self.tailscaleError != error.localizedDescription {
                self.tailscaleError = error.localizedDescription
                rebuildProjectedModels()
            }
        }
    }

    @discardableResult
    func refreshNow(onlyDeviceId: String? = nil, includeScreenshots: Bool = true, forceMetadata: Bool = false, forceFresh: Bool = false) async -> LiveRefreshSummary {
        if forceFresh {
            keychainDeniedHosts.removeAll()
        }
        var forceAfterWait = forceFresh
        if let devId = onlyDeviceId {
            while let existing = inFlightDeviceRefreshes[devId] {
                let res = await existing.task.value
                if inFlightDeviceRefreshes[devId]?.runID == existing.runID {
                    inFlightDeviceRefreshes.removeValue(forKey: devId)
                }
                let needsUpgrade = forceAfterWait
                    || (includeScreenshots && !existing.includeScreenshots)
                    || (forceMetadata && !existing.forceMetadata)
                    || ((mutationEpoch[devId] ?? 0) != existing.startEpoch)
                forceAfterWait = false
                if !needsUpgrade {
                    return res
                }
            }
            let runID = UUID()
            let startEpoch = mutationEpoch[devId] ?? 0
            let task = Task { @MainActor in
                await self.performRefreshBody(onlyDeviceId: devId, includeScreenshots: includeScreenshots, forceMetadata: forceMetadata)
            }
            inFlightDeviceRefreshes[devId] = InFlightDeviceRefresh(
                runID: runID,
                task: task,
                includeScreenshots: includeScreenshots,
                forceMetadata: forceMetadata,
                startEpoch: startEpoch
            )
            let res = await task.value
            if inFlightDeviceRefreshes[devId]?.runID == runID {
                inFlightDeviceRefreshes.removeValue(forKey: devId)
            }
            return res
        }

        while let existing = inFlightRefreshTask {
            let summary = await existing.task.value
            if inFlightRefreshTask?.runID == existing.runID {
                inFlightRefreshTask = nil
            }
            let currentSum = mutationEpoch.values.reduce(0, &+)
            let needsUpgrade = forceAfterWait
                || (includeScreenshots && !existing.includeScreenshots)
                || (forceMetadata && !existing.forceMetadata)
                || (currentSum != existing.startEpochSum)
            forceAfterWait = false
            if !needsUpgrade {
                return summary
            }
        }
        let runID = UUID()
        let startSum = mutationEpoch.values.reduce(0, &+)
        let task = Task { @MainActor in
            await self.performRefreshBody(onlyDeviceId: nil, includeScreenshots: includeScreenshots, forceMetadata: forceMetadata)
        }
        inFlightRefreshTask = InFlightFleetRefresh(
            runID: runID,
            task: task,
            includeScreenshots: includeScreenshots,
            forceMetadata: forceMetadata,
            startEpochSum: startSum
        )
        let summary = await task.value
        if inFlightRefreshTask?.runID == runID {
            inFlightRefreshTask = nil
        }
        return summary
    }

    private func performRefreshBody(onlyDeviceId: String?, includeScreenshots: Bool, forceMetadata: Bool) async -> LiveRefreshSummary {
        var summary = LiveRefreshSummary()
        if onlyDeviceId == nil {
            do {
                let (suffix, found) = try await TailscaleDiscovery.fetchLiveStatus()
                self.tailnetSuffix = suffix
                self.discovered = found
                self.tailscaleError = nil
            } catch {
                self.tailscaleError = error.localizedDescription
                summary.tailscaleError = error.localizedDescription
            }
        }
        if onlyDeviceId == nil || deskHubCards.isEmpty {
            await refreshDeskHubTelemetry()
        }
        rebuildProjectedModels()

        let targets = devices.filter { d in
            if let onlyDeviceId { return d.id == onlyDeviceId }
            return d.tailscaleOnline
        }

        summary.offlineCount = devices.filter { !$0.tailscaleOnline }.count

        struct PollOutcome: Sendable {
            var id: String
            var epoch: UInt64
            var hadFreshShot: Bool
            var attemptedHighRateKey: String? = nil
            var snapshot: LiveDevicePollSnapshot?
        }

        var missingTok = 0
        await withTaskGroup(of: PollOutcome.self) { group in
            for dev in targets {
                let startEpoch = mutationEpoch[dev.id] ?? 0
                switch await activeToken(for: dev.host, deviceId: dev.id) {
                case .failure(.notConfigured):
                    missingTok += 1
                    continue
                case .failure(.failed(let errMsg)):
                    var errSnap = pollSnapshots[dev.id] ?? LiveDevicePollSnapshot()
                    errSnap.fault = "Token invalid"
                    errSnap.authError = errMsg
                    pollSnapshots[dev.id] = errSnap
                    summary.authErrors += 1
                    continue
                case .success(let token):
                    let devName = dev.name
                    let devId = dev.id
                    let prevHealed = autoHealedStaleDisplays[devId]
                    let prevHighRateHealed = autoHealedHighRateModes[devId]
                    let suppressAuto1080 = overrides[devId]?.suppressAutoForce1080p60
                    let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
                    group.addTask {
                        var snap = await session.poll(deviceName: devName, token: token, includeScreenshot: includeScreenshots, forceMetadata: forceMetadata)
                        var attemptedHighRate: String? = nil
                        // CGVirtualDisplay IDs increment across macOS sleep/wake or Mini reboot; clear stale pinned IDs to Automatic ("").
                        if snap.fault == "No HDMI",
                           snap.osServicesConnected,
                           snap.tokenRole == "Admin",
                           snap.osServicesVideoEnabledSetting,
                           let staleDisp = snap.osServicesCaptureDisplay,
                           !staleDisp.isEmpty,
                           !snap.osServicesAvailableDisplays.isEmpty,
                           !snap.osServicesAvailableDisplays.contains(staleDisp),
                           prevHealed != staleDisp {
                            let healOut = await session.updateOsServicesVideo(displayId: "", enabled: true, token: token)
                            if healOut.ok {
                                try? await Task.sleep(for: .milliseconds(1500))
                                snap = await session.poll(deviceName: devName, token: token, includeScreenshot: includeScreenshots, forceMetadata: true)
                                if snap.fault == "No HDMI", let explicitDisp = snap.osServicesAvailableDisplays.first, !explicitDisp.isEmpty {
                                    let fbOut = await session.updateOsServicesVideo(displayId: explicitDisp, enabled: true, token: token)
                                    if fbOut.ok {
                                        try? await Task.sleep(for: .milliseconds(1500))
                                        snap = await session.poll(deviceName: devName, token: token, includeScreenshot: includeScreenshots, forceMetadata: true)
                                    }
                                }
                            }
                        }
                        let modeKey = "\(snap.videoWidth ?? 0)x\(snap.videoHeight ?? 0)@\(snap.fps ?? 0)"
                        if PureMenuBarRules.shouldAutoEnableHighRateCapture(
                            fault: snap.fault,
                            tokenRole: snap.tokenRole,
                            force1080p60Enabled: snap.force1080p60Enabled,
                            suppressAutoForce1080p60: suppressAuto1080,
                            alreadyAttemptedKey: prevHighRateHealed,
                            modeKey: modeKey
                        ) {
                            attemptedHighRate = modeKey
                            let heal1080 = await session.setForce1080p60(enabled: true, token: token)
                            if heal1080.ok {
                                try? await Task.sleep(for: .milliseconds(900))
                                snap = await session.poll(deviceName: devName, token: token, includeScreenshot: includeScreenshots, forceMetadata: true)
                                if includeScreenshots && snap.videoReady && snap.screenshotDataURL == nil {
                                    try? await Task.sleep(for: .milliseconds(450))
                                    snap = await session.poll(deviceName: devName, token: token, includeScreenshot: true, forceMetadata: false)
                                }
                            }
                        }
                        return PollOutcome(id: devId, epoch: startEpoch, hadFreshShot: snap.screenshotDataURL != nil, attemptedHighRateKey: attemptedHighRate, snapshot: snap)
                    }
                }
            }
            for await out in group {
                guard let snap = out.snapshot else { continue }
                guard (mutationEpoch[out.id] ?? 0) == out.epoch else { continue }
                guard devices.contains(where: { $0.id == out.id }) else { continue }

                if out.hadFreshShot {
                    summary.refreshedShots += 1
                } else if snap.fault == "Token invalid" || snap.fault == "API off" || snap.fault == "Insecure HTTP" {
                    summary.authErrors += 1
                    if snap.fault == "Token invalid",
                       !(overrides[out.id]?.opTokenRef ?? "").isEmpty,
                       let dev = devices.first(where: { $0.id == out.id }) {
                        let hostKey = dev.host.lowercased()
                        resolvedOpTokens.removeValue(forKey: hostKey)
                        KeychainTokenStore.deleteToken(for: dev.host)
                    }
                } else if snap.fault == "Offline" {
                    summary.offlineCount += 1
                } else {
                    summary.sleepingOrNoHDMI += 1
                }

                var merged = snap
                if merged.videoReady || merged.osServicesVideoActive || (merged.osServicesCaptureDisplay ?? "").isEmpty {
                    autoHealedStaleDisplays.removeValue(forKey: out.id)
                } else if let staleDisp = merged.osServicesCaptureDisplay, !staleDisp.isEmpty, !merged.osServicesAvailableDisplays.contains(staleDisp) {
                    autoHealedStaleDisplays[out.id] = staleDisp
                }
                if merged.videoReady || merged.videoError != "out_of_range" {
                    autoHealedHighRateModes.removeValue(forKey: out.id)
                } else if let attempted = out.attemptedHighRateKey {
                    autoHealedHighRateModes[out.id] = attempted
                }
                if merged.screenshotDataURL == nil, let prev = pollSnapshots[out.id] {
                    merged.screenshotDataURL = prev.screenshotDataURL
                    merged.screenshotWidth = prev.screenshotWidth
                    merged.screenshotHeight = prev.screenshotHeight
                    merged.screenshotCapturedAt = prev.screenshotCapturedAt
                }
                if let rtt = merged.latencyMs, rtt > 0 {
                    var hist = rttHistoryByDevice[out.id] ?? []
                    hist.append(max(12, min(100, 100 - min(85, rtt))))
                    if hist.count > 16 { hist = Array(hist.suffix(16)) }
                    rttHistoryByDevice[out.id] = hist
                }
                var mcpHist = mcpHistoryByDevice[out.id] ?? []
                mcpHist.append(min(100, max(12, merged.liveAgents.count * 32 + 12)))
                if mcpHist.count > 16 { mcpHist = Array(mcpHist.suffix(16)) }
                mcpHistoryByDevice[out.id] = mcpHist
                let totalBps = max(0, (merged.netTxBps ?? 0) + (merged.netRxBps ?? 0))
                var netHist = netHistoryByDevice[out.id] ?? []
                netHist.append(Self.throughputBarHeight(bps: totalBps))
                if netHist.count > 16 { netHist = Array(netHist.suffix(16)) }
                netHistoryByDevice[out.id] = netHist
                merged.rttHistory = rttHistoryByDevice[out.id] ?? []
                merged.mcpHistory = mcpHist
                merged.netHistory = netHist
                pollSnapshots[out.id] = merged
                if includeScreenshots {
                    rebuildProjectedModels()
                }
            }
        }
        for dev in devices {
            let devEpoch = mutationEpoch[dev.id] ?? 0
            var snap = pollSnapshots[dev.id] ?? LiveDevicePollSnapshot()
            snap.rttHistory = rttHistoryByDevice[dev.id] ?? snap.rttHistory
            snap.mcpHistory = mcpHistoryByDevice[dev.id] ?? snap.mcpHistory
            snap.netHistory = netHistoryByDevice[dev.id] ?? snap.netHistory
            let ov = overrides[dev.id]
            let wMode = ov?.widgetMode
            let wFace = ov?.widgetFaceId ?? "auto"
            let needsActivate = pendingDisplayActivation.contains(dev.id)
            var candidateCard: DeskCardWidget?
            var pushedThisTick = false
            if (wMode == "composite" || wMode == "ondevice"), let recipe = ov?.widgetRecipe {
                let freshCard = evaluateWidgetRecipe(recipe, for: dev, snap: snap, mode: wMode ?? "composite", faceId: wFace)
                candidateCard = freshCard
                if !needsActivate {
                    snap.deskCard = freshCard
                    pollSnapshots[dev.id] = snap
                }
                let canPush = needsActivate
                    ? !isDeviceKVMActivelyBusy(for: dev.id, snap: snap)
                    : !shouldSkipBackgroundWidgetPush(for: dev.id, snap: snap)
                if dev.tailscaleOnline, canPush,
                   case .success(let tok) = await activeToken(for: dev.host, deviceId: dev.id) {
                    let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
                    let out = await session.pushDisplayCard(freshCard, activate: needsActivate, token: tok)
                    pushedThisTick = true
                    if out.ok && !out.deferred {
                        lastBackgroundWidgetPushAt[dev.id] = Date()
                        if needsActivate && (mutationEpoch[dev.id] ?? 0) == devEpoch && devices.contains(where: { $0.id == dev.id }) {
                            snap.deskCard = freshCard
                            pollSnapshots[dev.id] = snap
                            pendingDisplayActivation.remove(dev.id)
                        }
                    }
                }
            } else if wMode == "custom", let custom = ov?.customWidget {
                candidateCard = custom
                if !needsActivate {
                    snap.deskCard = custom
                    pollSnapshots[dev.id] = snap
                }
            } else if wMode == "ondevice" {
                let freshCard = synthesizeOnDeviceCard(
                    for: dev,
                    snap: snap,
                    faceId: wFace,
                    titleOverride: ov?.customWidget?.title,
                    toneOverride: ov?.customWidget?.tone
                )
                candidateCard = freshCard
                if !needsActivate {
                    snap.deskCard = freshCard
                    pollSnapshots[dev.id] = snap
                }
                let canPush = needsActivate
                    ? !isDeviceKVMActivelyBusy(for: dev.id, snap: snap)
                    : !shouldSkipBackgroundWidgetPush(for: dev.id, snap: snap)
                if dev.tailscaleOnline, canPush,
                   case .success(let tok) = await activeToken(for: dev.host, deviceId: dev.id) {
                    let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
                    let out = await session.pushDisplayCard(freshCard, activate: needsActivate, token: tok)
                    pushedThisTick = true
                    if out.ok && !out.deferred {
                        lastBackgroundWidgetPushAt[dev.id] = Date()
                        if needsActivate && (mutationEpoch[dev.id] ?? 0) == devEpoch && devices.contains(where: { $0.id == dev.id }) {
                            snap.deskCard = freshCard
                            pollSnapshots[dev.id] = snap
                            pendingDisplayActivation.remove(dev.id)
                        }
                    }
                }
            } else if wMode == "macface" {
                var layoutId = DeskCardWidget.macFaceLayouts.contains(wFace) ? wFace : "pulse"
                if !needsActivate,
                   let activeAuto = activeDeskHubCard(for: dev),
                   let activeLayout = activeAuto.layout,
                   DeskCardWidget.macFaceLayouts.contains(activeLayout),
                   activeLayout != layoutId {
                    layoutId = activeLayout
                    var updatedOv = overrides[dev.id] ?? LiveDeviceOverride()
                    updatedOv.widgetFaceId = activeLayout
                    overrides[dev.id] = updatedOv
                }
                let baseCard = deskHubCards["mac_\(layoutId)"] ?? deskHubCards["mac_pulse"] ?? ov?.customWidget
                if var c = baseCard {
                    c.layout = layoutId
                    c.mode = "macface"
                    c.faceId = layoutId
                    c.ttlSec = c.resolvedNativeFaceTTL(defaultTTL: 45)
                    if var tel = c.telemetry, tel.missing != true, snap.liveAgents.count > tel.agents {
                        tel.agents = snap.liveAgents.count
                        c.telemetry = tel
                    }
                    candidateCard = c
                    if !needsActivate {
                        snap.deskCard = c
                        pollSnapshots[dev.id] = snap
                    }
                }
            } else if wMode == "unraidface" || wMode == "bambuface" {
                let isUnraid = wMode == "unraidface"
                let validSet = isUnraid ? DeskCardWidget.unraidFaceLayouts : DeskCardWidget.bambuFaceLayouts
                let defaultLayout = isUnraid ? "unraid_array_bay" : "bambu_build_plate"
                var layoutId = validSet.contains(wFace) ? wFace : defaultLayout
                if !needsActivate,
                   let activeAuto = activeDeskHubCard(for: dev),
                   let activeLayout = activeAuto.layout,
                   validSet.contains(activeLayout),
                   activeLayout != layoutId {
                    layoutId = activeLayout
                    var updatedOv = overrides[dev.id] ?? LiveDeviceOverride()
                    updatedOv.widgetFaceId = activeLayout
                    overrides[dev.id] = updatedOv
                }
                let baseCard = deskHubCards[layoutId] ?? deskHubCards[defaultLayout] ?? ov?.customWidget
                if var c = baseCard {
                    c.layout = layoutId
                    c.mode = wMode
                    c.faceId = layoutId
                    c.ttlSec = c.resolvedNativeFaceTTL(defaultTTL: isUnraid ? 900 : 45)
                    candidateCard = c
                    if !needsActivate {
                        snap.deskCard = c
                        pollSnapshots[dev.id] = snap
                    }
                }
            } else if wMode == "deskhub" {
                var baseCard = (wFace == "auto") ? activeDeskHubCard(for: dev) : (deskHubCards[wFace] ?? activeDeskHubCard(for: dev))
                if baseCard == nil { baseCard = ov?.customWidget }
                if var c = baseCard {
                    let customTitle = (ov?.widgetRecipe?.title ?? ov?.customWidget?.title ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
                    if !customTitle.isEmpty {
                        c.title = customTitle
                    }
                    let customTone = ov?.widgetRecipe?.tone ?? ov?.customWidget?.tone ?? 0
                    if (1...5).contains(customTone) {
                        c.tone = customTone
                    }
                    c.mode = "deskhub"
                    c.faceId = wFace
                    candidateCard = c
                    if !needsActivate {
                        snap.deskCard = c
                        pollSnapshots[dev.id] = snap
                    }
                }
            } else if let autoCard = activeDeskHubCard(for: dev) {
                candidateCard = autoCard
                if !needsActivate {
                    snap.deskCard = autoCard
                    pollSnapshots[dev.id] = snap
                }
            }
            if needsActivate && !pushedThisTick,
               let cardToActivate = candidateCard ?? ov?.customWidget,
               dev.tailscaleOnline,
               !isDeviceKVMActivelyBusy(for: dev.id, snap: snap),
               case .success(let tok) = await activeToken(for: dev.host, deviceId: dev.id) {
                let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
                let out = await session.pushDisplayCard(cardToActivate, activate: true, token: tok)
                if out.ok && !out.deferred {
                    lastBackgroundWidgetPushAt[dev.id] = Date()
                    snap.deskCard = cardToActivate
                    pollSnapshots[dev.id] = snap
                    pendingDisplayActivation.remove(dev.id)
                }
            }
        }
        summary.missingTokens = missingTok
        rebuildProjectedModels()
        return summary
    }

    private func sessionFor(host: String, baseURLString: String) -> JetKVMDeviceSession {
        if let existing = sessions[host] { return existing }
        let created = JetKVMDeviceSession(host: host, explicitBaseURL: URL(string: baseURLString))
        sessions[host] = created
        return created
    }

    private func activeToken(for host: String, deviceId: String, allowKeychainUI: Bool = false) async -> Result<String, TokenResolveError> {
        let hostKey = host.lowercased()
        if let opRef = overrides[deviceId]?.opTokenRef, !opRef.isEmpty {
            if let cached = resolvedOpTokens[hostKey] {
                return .success(cached)
            }
            if let diskCached = KeychainTokenStore.readToken(for: host) {
                resolvedOpTokens[hostKey] = diskCached
                keychainKnownHosts[hostKey] = true
                return .success(diskCached)
            }
            switch await KeychainTokenStore.resolveOnePasswordReference(opRef) {
            case .success(let val):
                resolvedOpTokens[hostKey] = val
                _ = KeychainTokenStore.saveToken(val, for: host)
                keychainKnownHosts[hostKey] = true
                return .success(val)
            case .failure(let err):
                return .failure(.failed(err.localizedDescription))
            }
        }
        if let cachedKC = resolvedKeychainTokens[hostKey] {
            keychainKnownHosts[hostKey] = true
            return .success(cachedKC)
        }
        if let kc = KeychainTokenStore.readToken(for: host) {
            resolvedKeychainTokens[hostKey] = kc
            keychainDeniedHosts.remove(hostKey)
            keychainKnownHosts[hostKey] = true
            return .success(kc)
        }
        keychainKnownHosts[hostKey] = false
        return .failure(.notConfigured)
    }

    private func rebuildProjectedModels() {
        let now = Date()
        var built: [LiveDeviceUIModel] = []
        var seenHosts = Set<String>()
        var mergedAudit: [LiveAuditEvent] = []

        for item in discovered {
            seenHosts.insert(item.host.lowercased())
            let snap = pollSnapshots[item.id]
            if let evs = snap?.auditEvents {
                mergedAudit.append(contentsOf: evs)
            }
            built.append(PureLiveProjection.projectDevice(
                id: item.id,
                defaultName: item.defaultName,
                host: item.host,
                ip: item.ip,
                defaultMAC: item.macAddress,
                defaultModel: item.model,
                isManual: false,
                tailscaleOnline: item.online,
                directAddr: item.directAddr,
                relayCode: item.relayCode,
                defaultSSH: item.pairedSSHHost,
                defaultScreen: item.defaultScreen,
                override: overrides[item.id],
                hasKeychainToken: keychainHasTokenCached(for: item.host),
                snapshot: snap,
                lcdPage: lcdPages[item.id] ?? 0,
                isPendingActivation: pendingDisplayActivation.contains(item.id),
                localWebRTCOpen: LiveWebRTCWindowManager.shared.hasOpenSession(for: item.id),
                now: now
            ))
        }

        for m in manualEntries where !seenHosts.contains(m.host.lowercased()) {
            let snap = pollSnapshots[m.id]
            if let evs = snap?.auditEvents {
                mergedAudit.append(contentsOf: evs)
            }
            built.append(PureLiveProjection.projectDevice(
                id: m.id,
                defaultName: m.name,
                host: m.host,
                ip: m.ip,
                defaultMAC: nil,
                defaultModel: m.model,
                isManual: true,
                tailscaleOnline: true,
                directAddr: nil,
                relayCode: nil,
                defaultSSH: m.ssh,
                defaultScreen: m.screen,
                override: overrides[m.id],
                hasKeychainToken: keychainHasTokenCached(for: m.host),
                snapshot: snap,
                lcdPage: lcdPages[m.id] ?? 0,
                isPendingActivation: pendingDisplayActivation.contains(m.id),
                localWebRTCOpen: LiveWebRTCWindowManager.shared.hasOpenSession(for: m.id),
                now: now
            ))
        }

        mergedAudit.sort { $0.timestampMs > $1.timestampMs }
        self.liveAuditEvents = Array(mergedAudit.prefix(24))
        self.devices = built
        DetachedWindowManager.shared.syncTitles(devices: built)
        for listener in listeners.values {
            listener(built, tailnetSuffix, tailscaleError, liveAuditEvents, deskHubCards, deskHubConnected)
        }
    }

    func noteLocalWebRTCWindowChanged() {
        rebuildProjectedModels()
    }

    private struct SharedConfigEnvelope: Codable {
        var overrides: [String: LiveDeviceOverride] = [:]
        var manualEntries: [ManualLiveDeviceEntry] = []
    }

    private static var sharedConfigFileURL: URL {
        FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent(".config/jetkvm-command-center/config.json")
    }

    private func loadPersistedConfig() {
        let ud = UserDefaults.standard
        let legacyUD = UserDefaults(suiteName: "com.corbet.jetkvm.commandcenter")
        let stdOverrides = ud.data(forKey: overridesDefaultsKey)
        if let data = stdOverrides ?? legacyUD?.data(forKey: overridesDefaultsKey),
           let decoded = try? JSONDecoder().decode([String: LiveDeviceOverride].self, from: data) {
            overrides = decoded
            if stdOverrides == nil {
                ud.set(data, forKey: overridesDefaultsKey)
            }
        }
        let stdManual = ud.data(forKey: manualDefaultsKey)
        if let data = stdManual ?? legacyUD?.data(forKey: manualDefaultsKey),
           let decoded = try? JSONDecoder().decode([ManualLiveDeviceEntry].self, from: data) {
            manualEntries = decoded
            if stdManual == nil {
                ud.set(data, forKey: manualDefaultsKey)
            }
        }
        let fileURL = Self.sharedConfigFileURL
        if let fileData = try? Data(contentsOf: fileURL),
           let shared = try? JSONDecoder().decode(SharedConfigEnvelope.self, from: fileData) {
            for (k, v) in shared.overrides {
                overrides[k] = v
            }
            for entry in shared.manualEntries where !manualEntries.contains(where: { $0.id == entry.id || $0.host.caseInsensitiveCompare(entry.host) == .orderedSame }) {
                manualEntries.append(entry)
            }
            if let data = try? JSONEncoder().encode(overrides) {
                ud.set(data, forKey: overridesDefaultsKey)
            }
            if let data = try? JSONEncoder().encode(manualEntries) {
                ud.set(data, forKey: manualDefaultsKey)
            }
        }
    }

    private func persistConfig() {
        let ud = UserDefaults.standard
        if let data = try? JSONEncoder().encode(overrides) {
            ud.set(data, forKey: overridesDefaultsKey)
        }
        if let data = try? JSONEncoder().encode(manualEntries) {
            ud.set(data, forKey: manualDefaultsKey)
        }
        let fileURL = Self.sharedConfigFileURL
        let dirURL = fileURL.deletingLastPathComponent()
        try? FileManager.default.createDirectory(at: dirURL, withIntermediateDirectories: true)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let data = try? encoder.encode(SharedConfigEnvelope(overrides: overrides, manualEntries: manualEntries)) {
            try? data.write(to: fileURL, options: .atomic)
            try? FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: fileURL.path)
        }
    }
}
