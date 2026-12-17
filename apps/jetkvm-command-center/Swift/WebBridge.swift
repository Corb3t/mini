import SwiftUI
import WebKit
import AppKit
import ServiceManagement

// MARK: - Locked-Down Local WebKit Controller & Native Bridge

@MainActor
final class CommandCenterWebController: NSObject, ObservableObject, WKNavigationDelegate, WKScriptMessageHandler {
    let webView: WKWebView
    let pageURL: URL
    let initialHash: String?
    let enableLiveBinding: Bool
    @Published var statusState = MenuBarStatusState()
    @Published var fleetMode: FleetSourceMode = .live
    @Published var appearance: AppearanceMode = .system
    var onOpenDetachedConsole: ((String, String, String, String) -> Void)?
    private var liveListenerId: UUID?
    private var didLoad = false

    init(initialHash: String? = nil, frameSize: CGSize = CGSize(width: 620, height: 478), enableLiveBinding: Bool = true) {
        self.initialHash = initialHash
        self.enableLiveBinding = enableLiveBinding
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
            liveListenerId = LiveFleetCoordinator.shared.addListener { [weak self] devices, suffix in
                self?.pushLiveFleet(devices: devices, suffix: suffix)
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
        pushClipboardCache()
        pushLaunchAtLoginState()
        setAppearance(appearance)
        if initialHash == nil {
            selectFleetMode(fleetMode)
        } else if fleetMode == .live && enableLiveBinding {
            LiveFleetCoordinator.shared.activateLiveMode()
            pushLiveFleet(devices: LiveFleetCoordinator.shared.devices, suffix: LiveFleetCoordinator.shared.tailnetSuffix)
        }
    }

    func webViewWebContentProcessDidTerminate(_ webView: WKWebView) {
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
            if let value = body["value"] as? String, value.count <= 1024 {
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(value, forType: .string)
                pushClipboardCache()
            }
        case "requestClipboard":
            pushClipboardCache()
        case "syncState":
            let total = body["total"] as? Int ?? statusState.totalDevices
            let online = body["online"] as? Int ?? statusState.onlineDevices
            let faults = body["faults"] as? Int ?? statusState.faultCount
            let activeMCP = body["activeMCP"] as? Int ?? statusState.activeMCPSessions
            let scRaw = body["scenario"] as? String ?? fleetMode.rawValue
            let nextMode = FleetSourceMode(rawValue: scRaw) ?? .live
            if fleetMode != nextMode {
                fleetMode = nextMode
                if enableLiveBinding {
                    if nextMode == .live {
                        LiveFleetCoordinator.shared.activateLiveMode()
                    } else {
                        LiveFleetCoordinator.shared.deactivateLiveMode()
                    }
                }
            }
            let dsMode: DataSourceMode
            if let demoSc = DemoScenario(rawValue: nextMode.rawValue) {
                dsMode = .demo(demoSc)
            } else {
                dsMode = .liveConfigured(endpointCount: total)
            }
            statusState = MenuBarStatusState(
                totalDevices: total,
                onlineDevices: online,
                faultCount: faults,
                activeMCPSessions: activeMCP,
                mode: dsMode
            )
        case "openDetachedConsole":
            let id = body["id"] as? String ?? "mini"
            let name = body["name"] as? String ?? "JetKVM Console"
            let host = body["host"] as? String ?? ""
            let model = body["model"] as? String ?? "JetKVM Mini"
            onOpenDetachedConsole?(id, name, host, model)

        case "liveRefresh":
            guard enableLiveBinding else { return }
            let onlyId = body["id"] as? String
            Task {
                await LiveFleetCoordinator.shared.refreshNow(
                    onlyDeviceId: (onlyId?.isEmpty ?? true) ? nil : onlyId,
                    includeScreenshots: true,
                    forceMetadata: false
                )
                let count = LiveFleetCoordinator.shared.devices.filter { $0.liveImage != nil }.count
                sendLiveNotice(count > 0 ? "Refreshed live Tailscale snapshots" : "Tailscale refreshed — add API token to capture screenshots")
            }

        case "liveSetPollPaused":
            guard enableLiveBinding else { return }
            let paused = body["paused"] as? Bool ?? false
            LiveFleetCoordinator.shared.setPollingPaused(paused)

        case "liveCycleLcd":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            LiveFleetCoordinator.shared.cycleLCDPage(deviceId: id)

        case "liveSaveSettings":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let name = body["name"] as? String
            let ssh = body["ssh"] as? String
            let screen = body["screen"] as? String
            let model = body["model"] as? String
            let token = body["token"] as? String
            Task {
                let note = await LiveFleetCoordinator.shared.saveDeviceSettings(
                    deviceId: id,
                    name: name,
                    ssh: ssh,
                    screen: screen,
                    model: model,
                    rawTokenOrOpRef: token
                )
                sendLiveNotice(note)
            }

        case "liveClearToken":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            Task {
                let note = await LiveFleetCoordinator.shared.clearDeviceToken(deviceId: id)
                sendLiveNotice(note)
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
                let note = await LiveFleetCoordinator.shared.addManualDevice(
                    name: name,
                    hostOrURL: host,
                    screen: screen,
                    model: model,
                    ssh: ssh,
                    token: token
                )
                sendLiveNotice(note)
            }

        case "liveShortcut":
            guard enableLiveBinding,
                  let id = body["id"] as? String,
                  let label = body["label"] as? String,
                  let keys = body["keys"] as? String else { return }
            Task {
                let note = await LiveFleetCoordinator.shared.performShortcut(deviceId: id, label: label, keys: keys)
                sendLiveNotice(note)
            }

        case "liveTypeHid":
            guard enableLiveBinding,
                  let id = body["id"] as? String,
                  let text = body["text"] as? String else { return }
            Task {
                let note = await LiveFleetCoordinator.shared.performTypeText(deviceId: id, text: text)
                sendLiveNotice(note)
            }

        case "liveWake":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            Task {
                let note = await LiveFleetCoordinator.shared.performWake(deviceId: id)
                sendLiveNotice(note)
            }

        case "liveToggleMedia":
            guard enableLiveBinding,
                  let id = body["id"] as? String,
                  let filename = body["filename"] as? String else { return }
            let mount = body["mount"] as? Bool ?? true
            Task {
                let note = await LiveFleetCoordinator.shared.performToggleMedia(deviceId: id, filename: filename, mount: mount)
                sendLiveNotice(note)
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
            sendLiveNotice(ok ? "Opened SSH session to \(ssh) in Terminal" : "Could not launch SSH URL for \(ssh)")

        case "liveSetOsDisplay":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let displayId = body["displayId"] as? String
            let enabled = body["enabled"] as? Bool ?? true
            Task {
                let note = await LiveFleetCoordinator.shared.performSetOsServicesDisplay(deviceId: id, displayId: displayId, enabled: enabled)
                sendLiveNotice(note)
            }

        case "liveSetDisplayRotation":
            guard enableLiveBinding, let id = body["id"] as? String, let rotation = body["rotation"] as? String else { return }
            Task {
                let note = await LiveFleetCoordinator.shared.performSetPhysicalRotation(deviceId: id, rotation: rotation)
                sendLiveNotice(note)
            }

        case "liveSetBacklight":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let brightness = (body["brightness"] as? NSNumber)?.intValue ?? 35
            Task {
                let note = await LiveFleetCoordinator.shared.performSetPhysicalBacklight(deviceId: id, brightness: brightness)
                sendLiveNotice(note)
            }

        case "liveSetJiggler":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let enabled = body["enabled"] as? Bool ?? false
            Task {
                let note = await LiveFleetCoordinator.shared.performSetJiggler(deviceId: id, enabled: enabled)
                sendLiveNotice(note)
            }

        case "liveSendWOL":
            guard enableLiveBinding, let id = body["id"] as? String, let mac = body["macAddress"] as? String else { return }
            let broadcast = body["broadcastIP"] as? String
            Task {
                let note = await LiveFleetCoordinator.shared.performSendWOL(deviceId: id, macAddress: mac, broadcastIP: broadcast)
                sendLiveNotice(note)
            }

        case "liveRegionZoom":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x = (body["x"] as? NSNumber)?.intValue ?? 0
            let y = (body["y"] as? NSNumber)?.intValue ?? 0
            let w = (body["width"] as? NSNumber)?.intValue ?? 360
            let h = (body["height"] as? NSNumber)?.intValue ?? 202
            Task {
                let res = await LiveFleetCoordinator.shared.performRegionZoom(deviceId: id, x: x, y: y, width: w, height: h)
                struct RegionReply: Encodable {
                    var id: String
                    var ok: Bool
                    var dataURL: String?
                    var error: String?
                }
                let payload = RegionReply(id: id, ok: res.ok, dataURL: res.ok ? res.dataURLOrError : nil, error: res.ok ? nil : res.dataURLOrError)
                if let data = try? JSONEncoder().encode(payload),
                   let json = String(data: data, encoding: .utf8) {
                    _ = try? await webView.evaluateJavaScript("window.__receiveRegionZoom?.(\(json));")
                }
            }

        case "liveRemoteClick":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x = (body["x"] as? NSNumber)?.intValue ?? 0
            let y = (body["y"] as? NSNumber)?.intValue ?? 0
            let right = body["right"] as? Bool ?? false
            let doubleClick = body["double"] as? Bool ?? false
            Task {
                let note = await LiveFleetCoordinator.shared.performRemoteClick(deviceId: id, x: x, y: y, rightClick: right, doubleClick: doubleClick)
                sendLiveNotice(note)
            }

        case "setLaunchAtLogin":
            let enabled = body["enabled"] as? Bool ?? false
            setLaunchAtLogin(enabled)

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
                if let data = try? JSONEncoder().encode(TermReply(id: id, ok: res.ok, output: res.output)),
                   let json = String(data: data, encoding: .utf8) {
                    _ = try? await webView.evaluateJavaScript("window.__receiveGuestTerminal?.(\(json));")
                }
            }

        case "livePushGuestClipboard":
            guard enableLiveBinding, let id = body["id"] as? String, let text = body["text"] as? String else { return }
            Task {
                let note = await LiveFleetCoordinator.shared.performPushGuestClipboard(deviceId: id, text: text)
                sendLiveNotice(note)
            }

        case "livePullGuestClipboard":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            Task {
                let res = await LiveFleetCoordinator.shared.performPullGuestClipboard(deviceId: id)
                if res.ok {
                    pushClipboardCache()
                    sendLiveNotice("Pulled \(res.textOrError.count) chars from host clipboard to Mac")
                } else {
                    sendLiveNotice(res.textOrError)
                }
            }

        case "liveRemoteDrag":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x1 = (body["x1"] as? NSNumber)?.intValue ?? 0
            let y1 = (body["y1"] as? NSNumber)?.intValue ?? 0
            let x2 = (body["x2"] as? NSNumber)?.intValue ?? 0
            let y2 = (body["y2"] as? NSNumber)?.intValue ?? 0
            Task {
                let note = await LiveFleetCoordinator.shared.performRemoteDrag(deviceId: id, x1: x1, y1: y1, x2: x2, y2: y2)
                if !note.isEmpty { sendLiveNotice(note) }
            }

        case "liveRemoteScroll":
            guard enableLiveBinding, let id = body["id"] as? String else { return }
            let x = (body["x"] as? NSNumber)?.intValue ?? 0
            let y = (body["y"] as? NSNumber)?.intValue ?? 0
            let dx = (body["dx"] as? NSNumber)?.intValue ?? 0
            let dy = (body["dy"] as? NSNumber)?.intValue ?? 0
            Task {
                let note = await LiveFleetCoordinator.shared.performRemoteScroll(deviceId: id, x: x, y: y, dx: dx, dy: dy)
                if !note.isEmpty { sendLiveNotice(note) }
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
            Task {
                let out = await LiveFleetCoordinator.shared.performCallRPC(deviceId: id, method: method, params: params, label: label, refreshCategory: refreshCategory)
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

    func pushLiveFleet(devices: [LiveDeviceUIModel], suffix: String) {
        guard didLoad else { return }
        struct Envelope: Encodable {
            var tailnet: String
            var devices: [LiveDeviceUIModel]
        }
        guard let data = try? JSONEncoder().encode(Envelope(tailnet: suffix, devices: devices)),
              let json = String(data: data, encoding: .utf8) else { return }
        webView.evaluateJavaScript("window.__receiveLiveFleet?.(\(json));", completionHandler: nil)
    }

    func sendLiveNotice(_ message: String) {
        guard didLoad,
              let data = try? JSONEncoder().encode(message),
              let json = String(data: data, encoding: .utf8) else { return }
        webView.evaluateJavaScript("window.__receiveLiveNotice?.(\(json));", completionHandler: nil)
    }

    @Published var launchAtLogin: Bool = (SMAppService.mainApp.status == .enabled)

    func setLaunchAtLogin(_ enabled: Bool) {
        do {
            if enabled {
                try SMAppService.mainApp.register()
            } else {
                try SMAppService.mainApp.unregister()
            }
            launchAtLogin = (SMAppService.mainApp.status == .enabled)
            pushLaunchAtLoginState()
            sendLiveNotice(launchAtLogin ? "Enabled Launch at Login" : "Disabled Launch at Login")
        } catch {
            launchAtLogin = (SMAppService.mainApp.status == .enabled)
            pushLaunchAtLoginState()
            sendLiveNotice("Launch at Login requires launching from ~/Applications (\(error.localizedDescription))")
        }
    }

    private func pushLaunchAtLoginState() {
        guard didLoad else { return }
        let flag = launchAtLogin ? "true" : "false"
        webView.evaluateJavaScript("window.__receiveLaunchAtLogin?.(\(flag));", completionHandler: nil)
    }

    private func pushClipboardCache() {
        let clip = NSPasteboard.general.string(forType: .string) ?? "sudo zpool status -v"
        let trimmed = String(clip.prefix(512))
        if let encoded = try? JSONEncoder().encode(trimmed),
           let jsonString = String(data: encoded, encoding: .utf8) {
            webView.evaluateJavaScript("window.__jetkvmClipboardText = \(jsonString);", completionHandler: nil)
        }
    }

    func selectFleetMode(_ mode: FleetSourceMode) {
        fleetMode = mode
        if enableLiveBinding {
            if mode == .live {
                LiveFleetCoordinator.shared.activateLiveMode()
                pushLiveFleet(devices: LiveFleetCoordinator.shared.devices, suffix: LiveFleetCoordinator.shared.tailnetSuffix)
            } else {
                LiveFleetCoordinator.shared.deactivateLiveMode()
            }
        }
        webView.evaluateJavaScript("window.setScenario?.('\(mode.rawValue)')", completionHandler: nil)
    }

    func selectScenario(_ scenario: DemoScenario) {
        if let mapped = FleetSourceMode(rawValue: scenario.rawValue) {
            selectFleetMode(mapped)
        }
    }

    func jumpTo(_ node: String) {
        webView.evaluateJavaScript("window.jumpTo?.('\(node)')", completionHandler: nil)
    }

    func openPreferences() {
        webView.evaluateJavaScript("window.openPreferences?.()", completionHandler: nil)
    }

    func setAppearance(_ mode: AppearanceMode) {
        appearance = mode
        webView.evaluateJavaScript("window.setAppearance?.('\(mode.rawValue)')", completionHandler: nil)
    }

    func triggerGlobalMCPPause() {
        webView.evaluateJavaScript("window.triggerGlobalPause?.()", completionHandler: nil)
    }
}

struct CommandCenterWebSurface: NSViewRepresentable {
    let controller: CommandCenterWebController
    func makeNSView(context: Context) -> WKWebView { controller.webView }
    func updateNSView(_ nsView: WKWebView, context: Context) {}
}
