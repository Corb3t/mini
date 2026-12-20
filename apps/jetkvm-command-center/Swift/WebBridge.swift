import SwiftUI
import WebKit
import AppKit
import ServiceManagement

@MainActor
final class CommandCenterWebController: NSObject, ObservableObject, WKNavigationDelegate, WKScriptMessageHandler {
    let webView: WKWebView
    let pageURL: URL
    let initialHash: String?
    let enableLiveBinding: Bool
    @Published var statusState = MenuBarStatusState()
    @Published var fleetMode: FleetSourceMode = .live
    @Published var appearance: AppearanceMode = .system
    @Published var deviceView: String = "a"
    @Published var privacyBlur: Bool = false
    @Published var demoScenariosVisible: Bool = AppOptions.current.demoUnlocked
    @Published var popoverHeight: CGFloat = 478
    var onOpenDetachedConsole: ((String, String, String, String) -> Void)?
    private var liveListenerId: UUID?
    private var visListenerId: UUID?
    private var lastSentImageStampByDevice: [String: Double] = [:]
    private var inputQueueChain: Task<Void, Never>?
    private var didLoad = false

    init(initialHash: String? = nil, frameSize: CGSize = CGSize(width: 620, height: 478), enableLiveBinding: Bool = true) {
        self.initialHash = initialHash
        self.enableLiveBinding = enableLiveBinding
        if enableLiveBinding, let saved = UserDefaults.standard.string(forKey: "appAppearance") {
            appearance = AppearanceMode(rawValue: saved) ?? .system
        }
        if let bundled = Bundle.main.url(forResource: "CommandCenter", withExtension: "htm") {
            self.pageURL = bundled
        } else {
            self.pageURL = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
                .appendingPathComponent(".build/JetKVMCommandCenter.app/Contents/Resources/CommandCenter.htm")
        }

        let config = WKWebViewConfiguration()
        config.websiteDataStore = .nonPersistent()
        let contentController = WKUserContentController()
        config.userContentController = contentController

        self.webView = WKWebView(frame: CGRect(origin: .zero, size: frameSize), configuration: config)
        super.init()

        contentController.add(self, name: "jetkvmHost")
        webView.navigationDelegate = self
        webView.setValue(false, forKey: "drawsBackground")

        if enableLiveBinding {
            liveListenerId = LiveFleetCoordinator.shared.addListener { [weak self] devices, suffix, tsError, auditEvents, deskCards, deskConn in
                guard let self else { return }
                if self.fleetMode == .live {
                    self.statusState = PureMenuBarRules.deriveLiveStatusState(devices: devices, tailscaleError: tsError)
                }
                self.pushLiveFleet(devices: devices, suffix: suffix, tailscaleError: tsError, auditEvents: auditEvents, deskHubCards: deskCards, deskHubConnected: deskConn)
            }
            visListenerId = LiveFleetCoordinator.shared.addVisibilityListener { [weak self] visible in
                self?.pushHostSurfaceVisible(visible)
            }
        }

        if let hash = initialHash,
           var comps = URLComponents(url: pageURL, resolvingAgainstBaseURL: false) {
            comps.fragment = hash
            webView.loadFileURL(comps.url ?? pageURL, allowingReadAccessTo: pageURL)
        } else {
            webView.loadFileURL(pageURL, allowingReadAccessTo: pageURL)
        }
    }

    func teardown() {
        if let id = liveListenerId {
            LiveFleetCoordinator.shared.removeListener(id)
            liveListenerId = nil
        }
        if let vid = visListenerId {
            LiveFleetCoordinator.shared.removeListener(vid)
            visListenerId = nil
        }
        lastSentImageStampByDevice.removeAll()
        inputQueueChain?.cancel()
        inputQueueChain = nil
        webView.configuration.userContentController.removeScriptMessageHandler(forName: "jetkvmHost")
        webView.navigationDelegate = nil
        webView.stopLoading()
        webView.loadHTMLString("", baseURL: nil)
    }

    private func jsJSON<T: Encodable>(_ value: T) -> String? {
        guard let data = try? JSONEncoder().encode(value) else { return nil }
        return String(data: data, encoding: .utf8)
    }

    func webView(
        _ webView: WKWebView,
        decidePolicyFor navigationAction: WKNavigationAction,
        decisionHandler: @escaping @MainActor (WKNavigationActionPolicy) -> Void
    ) {
        let allowed = navigationAction.request.url?.isFileURL == true
            && navigationAction.request.url?.path == pageURL.path
        decisionHandler(allowed ? .allow : .cancel)
    }

    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        didLoad = true
        lastSentImageStampByDevice.removeAll()
        pushHostCapabilities()
        pushLaunchAtLoginState()
        if enableLiveBinding {
            pushHostSurfaceVisible(LiveFleetCoordinator.shared.hasActivelyVisibleSurface())
        }
        setAppearance(appearance)
        if initialHash == nil {
            selectFleetMode(fleetMode)
        } else if fleetMode == .live && enableLiveBinding {
            LiveFleetCoordinator.shared.activateLiveMode()
            let coord = LiveFleetCoordinator.shared
            statusState = PureMenuBarRules.deriveLiveStatusState(devices: coord.devices, tailscaleError: coord.tailscaleError)
            pushLiveFleet(
                devices: coord.devices,
                suffix: coord.tailnetSuffix,
                tailscaleError: coord.tailscaleError,
                auditEvents: coord.liveAuditEvents,
                deskHubCards: coord.deskHubCards,
                deskHubConnected: coord.deskHubConnected
            )
        }
    }

    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
        lastSentImageStampByDevice.removeAll()
        webView.reload()
    }

    func userContentController(_ userContentController: WKUserContentController, didReceive message: WKScriptMessage) {
        guard message.frameInfo.isMainFrame,
              message.frameInfo.request.url?.isFileURL == true,
              let body = message.body as? [String: Any],
              let type = body["type"] as? String else {
            return
        }

        switch type {
        case "copy":
            if let value = body["value"] as? String, value.count <= 2048 {
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(value, forType: .string)
            }
        case "requestClipboard":
            let reqId = body["reqId"] as? String ?? ""
            let source = NSPasteboard.general.string(forType: .string) ?? ""
            let tooLong = body["forTyping"] as? Bool == true && source.unicodeScalars.prefix(2001).count > 2000
            let clip = tooLong ? "" : String(source.prefix(2000))
            struct ClipReply: Encodable {
                var reqId: String
                var text: String
                var tooLong: Bool
            }
            if let json = jsJSON(ClipReply(reqId: reqId, text: clip, tooLong: tooLong)) {
                webView.evaluateJavaScript("window.__receiveClipboardRead?.(\(json));", completionHandler: nil)
            }
        case "syncState":
            let total = body["total"] as? Int ?? statusState.totalDevices
            let online = body["online"] as? Int ?? statusState.onlineDevices
            let faults = body["faults"] as? Int ?? statusState.faultCount
            let activeViewers = body["activeViewers"] as? Int ?? statusState.activePersonViewers
            let activeMCP = body["activeMCP"] as? Int ?? statusState.activeMCPSessions
            let scRaw = body["scenario"] as? String ?? fleetMode.rawValue
            if let view = body["deviceView"] as? String, (view == "a" || view == "b"), deviceView != view {
                deviceView = view
            }
            if let blur = body["privacyBlur"] as? Bool, privacyBlur != blur {
                privacyBlur = blur
            }
            let nextMode = FleetSourceMode(rawValue: scRaw) ?? .live
            if fleetMode != nextMode {
                fleetMode = nextMode
                if !nextMode.isLive { demoScenariosVisible = true }
                if enableLiveBinding {
                    if nextMode == .live {
                        LiveFleetCoordinator.shared.activateLiveMode()
                    } else {
                        LiveFleetCoordinator.shared.deactivateLiveMode()
                    }
                }
            }
            if nextMode.isLive && enableLiveBinding {
                let coord = LiveFleetCoordinator.shared
                statusState = PureMenuBarRules.deriveLiveStatusState(devices: coord.devices, tailscaleError: coord.tailscaleError)
            } else if let demoSc = DemoScenario(rawValue: nextMode.rawValue) {
                statusState = MenuBarStatusState(
                    totalDevices: total,
                    onlineDevices: online,
                    faultCount: faults,
                    activePersonViewers: activeViewers,
                    activeMCPSessions: activeMCP,
                    mode: .demo(demoSc)
                )
            }
        case "syncHeight":
            if let hNum = body["height"] as? NSNumber {
                let clamped = min(478.0, max(250.0, CGFloat(hNum.doubleValue)))
                if abs(popoverHeight - clamped) >= 1.0 {
                    popoverHeight = clamped
                }
            }

        case "openDetachedConsole":
            let id = body["id"] as? String ?? "mini"
            let name = body["name"] as? String ?? "JetKVM Console"
            let host = body["host"] as? String ?? ""
            let model = body["model"] as? String ?? "JetKVM Mini"
            onOpenDetachedConsole?(id, name, host, model)

        case "liveRefresh":
            guard enableLiveBinding else { return }
            let onlyId = body["id"] as? String
            let targetId = (onlyId?.isEmpty ?? true) ? nil : onlyId
            if let targetId {
                lastSentImageStampByDevice.removeValue(forKey: targetId)
            } else {
                lastSentImageStampByDevice.removeAll()
            }
            Task {
                let summary = await LiveFleetCoordinator.shared.refreshNow(
                    onlyDeviceId: targetId,
                    includeScreenshots: true,
                    forceMetadata: true,
                    forceFresh: true
                )
                sendLiveNotice(summary.userNotice)
            }

        case "liveSetPollPaused":
            guard enableLiveBinding else { return }
            let paused = body["paused"] as? Bool ?? false
            LiveFleetCoordinator.shared.setPollingPaused(paused)

        case "liveCycleLcd":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            LiveFleetCoordinator.shared.cycleLCDPage(deviceId: id)

        case "liveSetLcdPage":
            guard enableLiveBinding,
                  let id = body["id"] as? String,
                  let page = (body["page"] as? NSNumber)?.intValue else { return }
            LiveFleetCoordinator.shared.setLCDPage(deviceId: id, page: page)

        case "liveSaveSettings":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let name = body["name"] as? String
            let ssh = body["ssh"] as? String
            let screen = body["screen"] as? String
            let model = body["model"] as? String
            let token = body["token"] as? String
            let osDisplayChanged = body["osDisplayChanged"] as? Bool ?? false
            let osDisplayId = body["osDisplayId"] as? String
            let osDisplayEnabled = body["osDisplayEnabled"] as? Bool ?? false
            let force1080Changed = body["force1080Changed"] as? Bool ?? false
            let force1080Enabled = body["force1080Enabled"] as? Bool ?? false
            Task {
                let saveRes = await LiveFleetCoordinator.shared.saveDeviceSettings(
                    deviceId: id,
                    name: name,
                    ssh: ssh,
                    screen: screen,
                    model: model,
                    rawTokenOrOpRef: token
                )
                var allOk = saveRes.ok
                var messages = [saveRes.message]
                if allOk && osDisplayChanged {
                    let osRes = await LiveFleetCoordinator.shared.performSetOsServicesDisplay(
                        deviceId: id,
                        displayId: osDisplayId,
                        enabled: osDisplayEnabled
                    )
                    allOk = allOk && osRes.ok
                    messages.append(osRes.message)
                }
                if allOk && force1080Changed {
                    let fRes = await LiveFleetCoordinator.shared.performSetForce1080p60(
                        deviceId: id,
                        enabled: force1080Enabled
                    )
                    allOk = allOk && fRes.ok
                    messages.append(fRes.message)
                }
                sendOpDone(id: id, op: "saveSettings", ok: allOk, message: messages.joined(separator: " · "))
            }

        case "liveClearToken":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            Task {
                let note = await LiveFleetCoordinator.shared.clearDeviceToken(deviceId: id)
                sendOpDone(id: id, op: "clearToken", ok: true, message: note)
            }

        case "liveAddManual":
            guard enableLiveBinding else { return }
            let name = body["name"] as? String ?? ""
            let host = body["host"] as? String ?? ""
            let screen = body["screen"] as? String ?? "mac"
            let model = body["model"] as? String ?? "JetKVM Mini"
            let ssh = body["ssh"] as? String ?? ""
            let token = body["token"] as? String
            Task {
                let res = await LiveFleetCoordinator.shared.addManualDevice(
                    name: name,
                    hostOrURL: host,
                    screen: screen,
                    model: model,
                    ssh: ssh,
                    token: token
                )
                sendOpDone(id: "__manual__", op: "addManual", ok: res.ok, message: res.message)
            }

        case "liveRemoveManual":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            Task {
                let res = await LiveFleetCoordinator.shared.removeManualDevice(deviceId: id)
                sendOpDone(id: id, op: "removeManual", ok: res.ok, message: res.message)
            }

        case "liveShortcut":
            guard enableLiveBinding,
                  let id = body["id"] as? String,
                  let label = body["label"] as? String,
                  let keys = body["keys"] as? String else { return }
            let reqId = body["reqId"] as? String ?? ""
            let quiet = body["quiet"] as? Bool ?? false
            enqueueSerializedInput { [weak self] in
                guard let self else { return }
                let res = await LiveFleetCoordinator.shared.performShortcut(deviceId: id, label: label, keys: keys)
                self.finishInputAction(reqId: reqId, id: id, op: "shortcut", ok: res.ok, message: res.message, quiet: quiet)
            }

        case "liveReleaseKeys":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let reqId = body["reqId"] as? String ?? ""
            let quiet = body["quiet"] as? Bool ?? false
            enqueueSerializedInput { [weak self] in
                guard let self else { return }
                let res = await LiveFleetCoordinator.shared.performReleaseKeys(deviceId: id)
                self.finishInputAction(reqId: reqId, id: id, op: "releaseKeys", ok: res.ok, message: res.message, quiet: quiet)
            }

        case "liveTypeHid":
            guard enableLiveBinding,
                  let id = body["id"] as? String,
                  let text = body["text"] as? String else { return }
            let reqId = body["reqId"] as? String ?? ""
            let quiet = body["quiet"] as? Bool ?? false
            enqueueSerializedInput { [weak self] in
                guard let self else { return }
                let res = await LiveFleetCoordinator.shared.performTypeText(deviceId: id, text: text)
                self.finishInputAction(reqId: reqId, id: id, op: "typeHid", ok: res.ok, message: res.message, quiet: quiet)
            }

        case "liveWake":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            Task {
                let res = await LiveFleetCoordinator.shared.performWake(deviceId: id)
                sendOpDone(id: id, op: "wake", ok: res.ok, message: res.message)
            }

        case "liveToggleMedia":
            guard enableLiveBinding,
                  let id = body["id"] as? String,
                  let filename = body["filename"] as? String else { return }
            let mount = body["mount"] as? Bool ?? true
            Task {
                let res = await LiveFleetCoordinator.shared.performToggleMedia(deviceId: id, filename: filename, mount: mount)
                sendOpDone(id: id, op: "media", ok: res.ok, message: res.message)
            }

        case "liveOpenWebUI":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let path = body["path"] as? String ?? ""
            LiveFleetCoordinator.shared.openBrowserWebUI(deviceId: id, path: path)

        case "liveOpenWebRTCWindow":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            LiveFleetCoordinator.shared.openNativeWebRTCConsole(deviceId: id)

        case "liveOpenSSH":
            guard enableLiveBinding, let ssh = body["ssh"] as? String else { return }
            let ok = LiveFleetCoordinator.shared.launchSSHInTerminal(sshTarget: ssh)
            sendLiveNotice(ok ? "Opened SSH session to \(ssh) in Terminal" : "Rejected invalid SSH target (\(ssh))")

        case "liveSetOsDisplay":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let displayId = body["displayId"] as? String
            let enabled = body["enabled"] as? Bool ?? true
            Task {
                let res = await LiveFleetCoordinator.shared.performSetOsServicesDisplay(deviceId: id, displayId: displayId, enabled: enabled)
                sendOpDone(id: id, op: "osDisplay", ok: res.ok, message: res.message)
            }

        case "liveSetDisplayRotation":
            guard enableLiveBinding, let id = body["id"] as? String, let rotation = body["rotation"] as? String else { return }
            Task {
                let res = await LiveFleetCoordinator.shared.performSetPhysicalRotation(deviceId: id, rotation: rotation)
                sendOpDone(id: id, op: "rotation", ok: res.ok, message: res.message)
            }

        case "liveSetBacklight":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let brightness = (body["brightness"] as? NSNumber)?.intValue ?? 35
            Task {
                let res = await LiveFleetCoordinator.shared.performSetPhysicalBacklight(deviceId: id, brightness: brightness)
                sendOpDone(id: id, op: "backlight", ok: res.ok, message: res.message)
            }

        case "livePushDisplayCard":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let mode = body["mode"] as? String ?? "custom"
            let faceId = body["faceId"] as? String ?? ""
            let cObj = body["card"] as? [String: Any] ?? [:]
            let title = cObj["title"] as? String ?? "Desk Hub"
            let tag = cObj["tag"] as? String ?? (mode == "custom" ? "CUSTOM" : "LIVE")
            let value = cObj["value"] as? String ?? "--"
            let tone = (cObj["tone"] as? NSNumber)?.intValue ?? 2
            let layout = (cObj["layout"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
            let isUnraidDefault = mode == "unraidface" || (layout?.hasPrefix("unraid_") == true)
            let fallbackTtl = isUnraidDefault ? 900 : ((mode == "macface" || mode == "bambuface") ? 45 : 300)
            let ttl = (cObj["ttlSec"] as? NSNumber)?.intValue ?? ((cObj["ttl_sec"] as? NSNumber)?.intValue ?? fallbackTtl)
            let age = max(0, (cObj["ageSec"] as? NSNumber)?.intValue ?? ((cObj["age_sec"] as? NSNumber)?.intValue ?? 0))
            let bars = ((cObj["bars"] as? [NSNumber]) ?? []).map(\.intValue)
            let rawRows = (cObj["rows"] as? [[Any]]) ?? []
            let rows: [[String]] = rawRows.compactMap { pair in
                guard pair.count >= 2 else { return nil }
                return ["\(pair[0])", "\(pair[1])"]
            }
            let rawTelObj = cObj["telemetry"] as? [String: Any]
            let isHomelabLayout = layout.map { DeskCardWidget.bambuFaceLayouts.contains($0) || DeskCardWidget.unraidFaceLayouts.contains($0) } ?? false
            let telemetry = isHomelabLayout ? nil : MacDisplayTelemetry.parse(rawTelObj)
            let rawTelemetry = isHomelabLayout ? rawTelObj?.mapValues(JSONValue.fromAny) : nil
            let card = DeskCardWidget(
                title: title,
                tag: tag,
                value: value,
                tone: tone,
                bars: bars,
                rows: rows,
                ttlSec: ttl,
                ageSec: age,
                mode: mode,
                faceId: faceId,
                layout: (layout?.isEmpty == false) ? layout : nil,
                telemetry: telemetry,
                rawTelemetry: rawTelemetry
            )
            var parsedRecipe: DeskWidgetRecipe?
            if let rObj = body["recipe"] as? [String: Any],
               let primaryPt = rObj["primaryPoint"] as? String, !primaryPt.isEmpty {
                let rPreset = (rObj["preset"] as? String) ?? "\(mode):\(faceId)"
                let rTitle = (rObj["title"] as? String) ?? ""
                let rTone = (rObj["tone"] as? NSNumber)?.intValue ?? 0
                let rSpark = (rObj["sparkSource"] as? String) ?? "auto"
                let rawBindings = (rObj["rows"] as? [[String: Any]]) ?? []
                let rRows: [DeskWidgetRowBinding] = rawBindings.prefix(3).compactMap { item in
                    guard let pt = item["point"] as? String else { return nil }
                    let lbl = (item["label"] as? String) ?? ""
                    return DeskWidgetRowBinding(point: pt, label: lbl)
                }
                parsedRecipe = DeskWidgetRecipe(
                    preset: rPreset,
                    title: rTitle,
                    tone: rTone,
                    primaryPoint: primaryPt,
                    sparkSource: rSpark,
                    rows: rRows
                )
            }
            Task {
                let res = await LiveFleetCoordinator.shared.performPushDisplayCard(
                    deviceId: id,
                    mode: mode,
                    faceId: faceId,
                    card: card,
                    recipe: parsedRecipe
                )
                sendOpDone(id: id, op: "displayCard", ok: res.ok, message: res.message)
            }

        case "liveSetJiggler":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let enabled = body["enabled"] as? Bool ?? false
            Task {
                let res = await LiveFleetCoordinator.shared.performSetJiggler(deviceId: id, enabled: enabled)
                sendOpDone(id: id, op: "jiggler", ok: res.ok, message: res.message)
            }

        case "liveSetForce1080p60":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let enabled = body["enabled"] as? Bool ?? true
            Task {
                let res = await LiveFleetCoordinator.shared.performSetForce1080p60(deviceId: id, enabled: enabled)
                sendOpDone(id: id, op: "force1080p60", ok: res.ok, message: res.message)
            }

        case "liveSendWOL":
            guard enableLiveBinding, let id = body["id"] as? String, let mac = body["macAddress"] as? String else { return }
            let broadcast = body["broadcastIP"] as? String
            Task {
                let res = await LiveFleetCoordinator.shared.performSendWOL(deviceId: id, macAddress: mac, broadcastIP: broadcast)
                sendOpDone(id: id, op: "wol", ok: res.ok, message: res.message)
            }

        case "liveRegionZoom":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x = (body["x"] as? NSNumber)?.intValue ?? 0
            let y = (body["y"] as? NSNumber)?.intValue ?? 0
            let w = (body["width"] as? NSNumber)?.intValue ?? 360
            let h = (body["height"] as? NSNumber)?.intValue ?? 202
            let maxW = (body["maxWidth"] as? NSNumber)?.intValue
            let maxH = (body["maxHeight"] as? NSNumber)?.intValue
            Task {
                let res = await LiveFleetCoordinator.shared.performRegionZoom(
                    deviceId: id,
                    x: x,
                    y: y,
                    width: w,
                    height: h,
                    maxWidth: maxW,
                    maxHeight: maxH
                )
                struct RegionReply: Encodable {
                    var id: String
                    var ok: Bool
                    var dataURL: String?
                    var error: String?
                    var x: Int
                    var y: Int
                    var width: Int
                    var height: Int
                    var sourceWidth: Int?
                    var sourceHeight: Int?
                }
                let payload = RegionReply(
                    id: id,
                    ok: res.ok,
                    dataURL: res.ok ? res.dataURLOrError : nil,
                    error: res.ok ? nil : res.dataURLOrError,
                    x: x,
                    y: y,
                    width: w,
                    height: h,
                    sourceWidth: maxW,
                    sourceHeight: maxH
                )
                if let json = jsJSON(payload) {
                    _ = try? await webView.evaluateJavaScript("window.__receiveRegionZoom?.(\(json));")
                }
            }

        case "liveRemoteClick":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x = (body["x"] as? NSNumber)?.intValue ?? 0
            let y = (body["y"] as? NSNumber)?.intValue ?? 0
            let right = body["right"] as? Bool ?? false
            let doubleClick = body["double"] as? Bool ?? false
            let reqId = body["reqId"] as? String ?? ""
            let quiet = body["quiet"] as? Bool ?? false
            enqueueSerializedInput { [weak self] in
                guard let self else { return }
                let res = await LiveFleetCoordinator.shared.performRemoteClick(deviceId: id, x: x, y: y, rightClick: right, doubleClick: doubleClick)
                self.finishInputAction(reqId: reqId, id: id, op: "click", ok: res.ok, message: res.message, quiet: quiet)
            }

        case "openSettings":
            CommandCenterMenu.shared.showSettings()

        case "setLaunchAtLogin":
            let enabled = body["enabled"] as? Bool ?? false
            setLaunchAtLogin(enabled)

        case "setDemoScenariosVisible":
            let enabled = body["enabled"] as? Bool ?? false
            setDemoScenariosVisible(enabled)

        case "liveGuestTerminal":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let cmd = body["command"] as? String ?? ""
            Task {
                let res = await LiveFleetCoordinator.shared.performGuestTerminal(deviceId: id, command: cmd)
                struct TermReply: Encodable {
                    var id: String
                    var ok: Bool
                    var output: String
                }
                if let json = jsJSON(TermReply(id: id, ok: res.ok, output: res.output)) {
                    _ = try? await webView.evaluateJavaScript("window.__receiveGuestTerminal?.(\(json));")
                }
                sendOpDone(id: id, op: "guestTerminal", ok: res.ok, message: res.ok ? "" : res.output)
            }

        case "livePushGuestClipboard":
            guard enableLiveBinding, let id = body["id"] as? String, let text = body["text"] as? String else { return }
            Task {
                let res = await LiveFleetCoordinator.shared.performPushGuestClipboard(deviceId: id, text: text)
                sendOpDone(id: id, op: "pushClip", ok: res.ok, message: res.message)
            }

        case "livePullGuestClipboard":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            Task {
                let res = await LiveFleetCoordinator.shared.performPullGuestClipboard(deviceId: id)
                let msg = res.ok ? "Pulled \(res.textOrError.count) chars from host clipboard to Mac" : res.textOrError
                sendOpDone(id: id, op: "pullClip", ok: res.ok, message: msg)
            }

        case "liveRemoteDrag":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x1 = (body["from_x"] as? NSNumber)?.intValue ?? (body["x1"] as? NSNumber)?.intValue ?? 0
            let y1 = (body["from_y"] as? NSNumber)?.intValue ?? (body["y1"] as? NSNumber)?.intValue ?? 0
            let x2 = (body["to_x"] as? NSNumber)?.intValue ?? (body["x2"] as? NSNumber)?.intValue ?? 0
            let y2 = (body["to_y"] as? NSNumber)?.intValue ?? (body["y2"] as? NSNumber)?.intValue ?? 0
            let reqId = body["reqId"] as? String ?? ""
            let quiet = body["quiet"] as? Bool ?? true
            enqueueSerializedInput { [weak self] in
                guard let self else { return }
                let res = await LiveFleetCoordinator.shared.performRemoteDrag(deviceId: id, x1: x1, y1: y1, x2: x2, y2: y2)
                self.finishInputAction(reqId: reqId, id: id, op: "drag", ok: res.ok, message: res.message, quiet: quiet)
            }

        case "liveRemoteScroll":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x = (body["x"] as? NSNumber)?.intValue ?? 0
            let y = (body["y"] as? NSNumber)?.intValue ?? 0
            let direction = body["direction"] as? String
            let amount = (body["amount"] as? NSNumber)?.intValue
            let dx = (body["dx"] as? NSNumber)?.intValue ?? 0
            let dy = (body["dy"] as? NSNumber)?.intValue ?? 0
            let reqId = body["reqId"] as? String ?? ""
            let quiet = body["quiet"] as? Bool ?? true
            enqueueSerializedInput { [weak self] in
                guard let self else { return }
                let res = await LiveFleetCoordinator.shared.performRemoteScroll(deviceId: id, x: x, y: y, direction: direction, amount: amount, dx: dx, dy: dy)
                self.finishInputAction(reqId: reqId, id: id, op: "scroll", ok: res.ok, message: res.message, quiet: quiet)
            }

        case "liveLoadCategory":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let category = body["category"] as? String ?? "general"
            Task {
                if let json = await LiveFleetCoordinator.shared.performLoadCategory(deviceId: id, category: category) {
                    _ = try? await webView.evaluateJavaScript("window.__receiveDeviceSettings?.(\(json));")
                }
            }

        case "liveCallRpc":
            guard enableLiveBinding, let id = body["id"] as? String, let method = body["method"] as? String else { return }
            let params = body["params"] as? [String: Any]
            let label = body["label"] as? String ?? method
            let refreshCategory = body["refreshCategory"] as? String ?? ""
            let reqId = body["reqId"] as? String ?? ""
            Task {
                let out = await LiveFleetCoordinator.shared.performCallRPC(deviceId: id, method: method, params: params, label: label, refreshCategory: refreshCategory, reqId: reqId)
                if let rpcJSON = out.rpcJSON {
                    _ = try? await webView.evaluateJavaScript("window.__receiveRpcResult?.(\(rpcJSON));")
                }
                if let settingsJSON = out.settingsJSON {
                    _ = try? await webView.evaluateJavaScript("window.__receiveDeviceSettings?.(\(settingsJSON));")
                }
                if !out.notice.isEmpty { sendLiveNotice(out.notice) }
            }

        case "liveLocalAuth":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let op = body["op"] as? String ?? "status"
            let mode = body["mode"] as? String ?? "password"
            let password = body["password"] as? String ?? ""
            let oldPassword = body["oldPassword"] as? String ?? ""
            let newPassword = body["newPassword"] as? String ?? ""
            Task {
                let out = await LiveFleetCoordinator.shared.performLocalAuth(deviceId: id, op: op, mode: mode, password: password, oldPassword: oldPassword, newPassword: newPassword)
                if let authJSON = out.authJSON {
                    _ = try? await webView.evaluateJavaScript("window.__receiveLocalAuth?.(\(authJSON));")
                }
                if !out.notice.isEmpty { sendLiveNotice(out.notice) }
            }

        default:
            break
        }
    }

    func pushLiveFleet(
        devices: [LiveDeviceUIModel],
        suffix: String,
        tailscaleError: String? = nil,
        auditEvents: [LiveAuditEvent] = [],
        deskHubCards: [String: DeskCardWidget] = [:],
        deskHubConnected: Bool = false
    ) {
        guard didLoad else { return }
        var slimmed: [LiveDeviceUIModel] = []
        slimmed.reserveCapacity(devices.count)
        var currentIds = Set<String>()
        for var d in devices {
            currentIds.insert(d.id)
            if d.liveImage != nil, let stamp = d.capturedAtMs {
                if lastSentImageStampByDevice[d.id] == stamp {
                    d.liveImage = nil
                    d.keepCachedImage = true
                } else {
                    lastSentImageStampByDevice[d.id] = stamp
                }
            } else {
                lastSentImageStampByDevice.removeValue(forKey: d.id)
            }
            slimmed.append(d)
        }
        lastSentImageStampByDevice = lastSentImageStampByDevice.filter { currentIds.contains($0.key) }

        struct Envelope: Encodable {
            var tailnet: String
            var tailscaleError: String?
            var devices: [LiveDeviceUIModel]
            var audit: [LiveAuditEvent]
            var deskHubCards: [String: DeskCardWidget]
            var deskHubConnected: Bool
        }
        guard let json = jsJSON(Envelope(tailnet: suffix, tailscaleError: tailscaleError, devices: slimmed, audit: auditEvents, deskHubCards: deskHubCards, deskHubConnected: deskHubConnected)) else {
            return
        }
        webView.evaluateJavaScript("window.__receiveLiveFleet?.(\(json));", completionHandler: nil)
    }

    func pushHostSurfaceVisible(_ visible: Bool) {
        guard didLoad else { return }
        let flag = visible ? "true" : "false"
        webView.evaluateJavaScript("window.__setHostSurfaceVisible?.(\(flag));", completionHandler: nil)
    }

    func sendLiveNotice(_ message: String) {
        guard didLoad, let json = jsJSON(message) else { return }
        webView.evaluateJavaScript("window.__receiveLiveNotice?.(\(json));", completionHandler: nil)
    }

    private func enqueueSerializedInput(_ operation: @escaping @MainActor () async -> Void) {
        let previous = inputQueueChain
        inputQueueChain = Task { @MainActor in
            _ = await previous?.value
            guard !Task.isCancelled else { return }
            await operation()
        }
    }

    private func finishInputAction(reqId: String, id: String, op: String, ok: Bool, message: String, quiet: Bool) {
        if !reqId.isEmpty {
            sendInputAck(reqId: reqId, id: id, op: op, ok: ok, message: message)
        }
        if !quiet || !ok {
            sendOpDone(id: id, op: op, ok: ok, message: ok && quiet ? "" : message)
        }
    }

    func sendInputAck(reqId: String, id: String, op: String, ok: Bool, message: String) {
        guard didLoad else { return }
        struct InputAck: Encodable {
            var reqId: String
            var id: String
            var op: String
            var ok: Bool
            var message: String
        }
        guard let json = jsJSON(InputAck(reqId: reqId, id: id, op: op, ok: ok, message: message)) else { return }
        webView.evaluateJavaScript("window.__receiveInputAck?.(\(json));", completionHandler: nil)
    }

    func sendOpDone(id: String, op: String, ok: Bool, message: String) {
        guard didLoad else { return }
        struct OpReply: Encodable {
            var id: String
            var op: String
            var ok: Bool
            var message: String
        }
        guard let json = jsJSON(OpReply(id: id, op: op, ok: ok, message: message)) else { return }
        webView.evaluateJavaScript("window.__receiveLiveOpDone?.(\(json));", completionHandler: nil)
    }

    @Published var launchAtLogin: Bool = (SMAppService.mainApp.status == .enabled)

    func refreshLaunchAtLogin() {
        launchAtLogin = SMAppService.mainApp.status == .enabled
        pushLaunchAtLoginState()
    }

    func setLaunchAtLogin(_ enabled: Bool) {
        do {
            if enabled {
                try SMAppService.mainApp.register()
            } else {
                try SMAppService.mainApp.unregister()
            }
            refreshLaunchAtLogin()
            sendLiveNotice(launchAtLogin ? "Enabled Launch at Login" : "Disabled Launch at Login")
        } catch {
            refreshLaunchAtLogin()
            sendLiveNotice("Launch at Login requires launching from ~/Applications (\(error.localizedDescription))")
        }
    }

    func setDemoScenariosVisible(_ visible: Bool) {
        demoScenariosVisible = visible
        if !visible && !fleetMode.isLive {
            selectFleetMode(.live)
        }
        pushHostCapabilities()
    }

    private func pushHostCapabilities() {
        guard didLoad else { return }
        struct HostCaps: Encodable {
            var demoVisible: Bool
        }
        if let json = jsJSON(HostCaps(demoVisible: demoScenariosVisible)) {
            webView.evaluateJavaScript("window.__receiveHostCapabilities?.(\(json));", completionHandler: nil)
        }
    }

    private func pushLaunchAtLoginState() {
        guard didLoad else { return }
        let flag = launchAtLogin ? "true" : "false"
        webView.evaluateJavaScript("window.__receiveLaunchAtLogin?.(\(flag));", completionHandler: nil)
    }

    func selectFleetMode(_ mode: FleetSourceMode) {
        fleetMode = mode
        if !mode.isLive && !demoScenariosVisible {
            demoScenariosVisible = true
            pushHostCapabilities()
        }
        if enableLiveBinding {
            if mode == .live {
                LiveFleetCoordinator.shared.activateLiveMode()
                let coord = LiveFleetCoordinator.shared
                statusState = PureMenuBarRules.deriveLiveStatusState(devices: coord.devices, tailscaleError: coord.tailscaleError)
                pushLiveFleet(
                    devices: coord.devices,
                    suffix: coord.tailnetSuffix,
                    tailscaleError: coord.tailscaleError,
                    auditEvents: coord.liveAuditEvents,
                    deskHubCards: coord.deskHubCards,
                    deskHubConnected: coord.deskHubConnected
                )
            } else {
                LiveFleetCoordinator.shared.deactivateLiveMode()
            }
        }
        if let json = jsJSON(mode.rawValue) {
            webView.evaluateJavaScript("window.setScenario?.(\(json));", completionHandler: nil)
        }
    }

    func jumpTo(_ node: String) {
        if let json = jsJSON(node) {
            webView.evaluateJavaScript("window.jumpTo?.(\(json));", completionHandler: nil)
        }
    }

    func openPreferences() {
        CommandCenterMenu.shared.showSettings()
    }

    func setDeviceView(_ view: String) {
        let normalized = (view == "b") ? "b" : "a"
        deviceView = normalized
        if let json = jsJSON(normalized) {
            webView.evaluateJavaScript("window.setDeviceView?.(\(json));", completionHandler: nil)
        }
    }

    func setPrivacyBlur(_ enabled: Bool) {
        privacyBlur = enabled
        let flag = enabled ? "true" : "false"
        webView.evaluateJavaScript("window.setPrivacyBlur?.(\(flag));", completionHandler: nil)
    }

    func resetDemoFleet() {
        webView.evaluateJavaScript("window.resetDemoFleet?.();", completionHandler: nil)
    }

    func setAppearance(_ mode: AppearanceMode) {
        appearance = mode
        if let json = jsJSON(mode.rawValue) {
            webView.evaluateJavaScript("window.setAppearance?.(\(json));", completionHandler: nil)
        }
    }
}

struct CommandCenterWebSurface: NSViewRepresentable {
    let controller: CommandCenterWebController
    func makeNSView(context: Context) -> WKWebView { controller.webView }
    func updateNSView(_ nsView: WKWebView, context: Context) {}
}
