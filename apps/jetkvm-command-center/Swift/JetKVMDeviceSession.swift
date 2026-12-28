import Foundation
import ImageIO

struct LiveActionOutcome: Sendable {
    var ok: Bool
    var message: String
    var updatedScreenshotDataURL: String?
    var screenshotWidth: Int?
    var screenshotHeight: Int?
    var capturedAt: Date?
    var personControlLocked: Bool = false
    var deferred: Bool = false
}

// JetKVM Mini runs one API call at a time with queue depth 2 (docs/api.md:156).
// withExclusiveTurn enforces non-reentrant FIFO serialization across multi-step polls and interactive commands.
actor JetKVMDeviceSession {
    let host: String
    private let baseURL: URL
    private let transport = JetKVMLiveTransportAdapter(isLiveNetworkEnabled: true)
    private let urlSession: URLSession

    private var turnLocked = false
    private var turnWaiters: [CheckedContinuation<Void, Never>] = []
    private var busyBackoffUntil: Date?
    private var widgetBusyBackoffUntil: Date?
    private var lastNoSignalWakeAt: Date?

    private var cachedTokenHash: Int?
    private var cachedRole: String?
    private var cachedFirmware: String?
    private var cachedSKU: String?
    private var cachedKeyboardLayout: String?
    private var cachedLanIP: String?
    private var cachedIPv6: String?
    private var cachedInterface: String?
    private var cachedDeviceID: String?
    private var cachedMAC: String?
    private var cachedWifiConnected: Bool = false
    private var cachedWifiSSID: String?
    private var cachedWifiRSSI: Int?
    private var cachedHotspotActive: Bool = false
    private var cachedHotspotSSID: String?
    private var cachedHotspotStations: Int = 0
    private var cachedCloudConnected: Bool = false
    private var cachedCloudDomain: String?
    private var cachedDisplayRotation: String?
    private var cachedBacklightBrightness: Int?
    private var cachedBacklightDimAfter: Int?
    private var cachedBacklightOffAfter: Int?
    private var cachedUsbDebuggingActive: Bool = false
    private var cachedTailscaleOnly: Bool = false
    private var cachedJigglerEnabled: Bool = false
    private var cachedForce1080p60: Bool?
    private var cachedPersonControlUntil: Date?
    private var cachedViewerConnected: Bool = false
    private var cachedViewerSource: String?
    private var cachedViewerPeer: String?
    private var cachedViewerConnectedMs: Int?
    private var cachedUptimeSeconds: Int?
    private var cachedResetReason: String?
    private var cachedLiveAgents: [LiveAgentActor] = []
    private var cachedLastAgentName: String?
    private var cachedLastModelName: String?
    private var cachedAuditCardAvailable: Bool = false
    private var cachedAuditChainIntact: Bool?
    private var cachedAuditVerifiedLines: Int?
    private var cachedAuditFileBytes: Int?
    private var cachedNetTxBps: Int?
    private var cachedNetRxBps: Int?
    private var cachedAuditEvents: [LiveAuditEvent] = []
    private var cachedWOLDevices: [LiveWOLDevice] = []
    private var cachedOsVideoEnabledSetting: Bool = false
    private var cachedOsCaptureDisplay: String?
    private var cachedDeviceDeskCard: DeskCardWidget?
    private var cachedHostCpuPct: Double?
    private var cachedHostMemPct: Int?
    private var cachedHostLoad1m: Double?
    private var cachedHostThermalState: Int?
    private var cachedHostOnAc: Bool?
    private var cachedHostBatteryPct: Int?
    private var cachedHostSessionLocked: Bool?
    private var cachedHostSensitiveContext: Bool?
    private var cachedMedia: [LiveMediaItem] = []
    private var cachedLastShotWidth: Int?
    private var cachedLastShotHeight: Int?
    private var lastMediaRefresh: Date = .distantPast
    private var lastDisplayCardRefresh: Date = .distantPast
    private var lastHostStatusRefresh: Date = .distantPast

    private var supportsDeviceHealth: Bool?
    private var supportsActivityState: Bool?
    private var supportsTailscaleOnlyRpc: Bool?

    init(host: String, explicitBaseURL: URL?) {
        self.host = host
        if let explicitBaseURL {
            self.baseURL = explicitBaseURL
        } else if let ep = JetKVMHostValidator.parseEndpoint(host), let url = JetKVMHostValidator.buildBaseURL(for: ep) {
            self.baseURL = url
        } else {
            self.baseURL = URL(string: "https://invalid.local")!
        }
        let cfg = URLSessionConfiguration.ephemeral
        cfg.timeoutIntervalForRequest = 11.0
        // type_text paces up to 2,000 characters at 40 ms/keystroke (~82s) before responding (api_mcp.c:26).
        cfg.timeoutIntervalForResource = 120.0
        cfg.httpMaximumConnectionsPerHost = 1
        self.urlSession = URLSession(configuration: cfg)
    }

    private func withExclusiveTurn<T: Sendable>(_ body: () async -> T) async -> T {
        if turnLocked {
            await withCheckedContinuation { cont in
                turnWaiters.append(cont)
            }
        } else {
            turnLocked = true
        }
        defer {
            if !turnWaiters.isEmpty {
                let next = turnWaiters.removeFirst()
                next.resume()
            } else {
                turnLocked = false
            }
        }
        return await body()
    }

    func invalidateStaticCache() {
        cachedTokenHash = nil
        cachedRole = nil
        lastMediaRefresh = .distantPast
        lastDisplayCardRefresh = .distantPast
        lastHostStatusRefresh = .distantPast
        busyBackoffUntil = nil
        lastNoSignalWakeAt = nil
    }

    func poll(deviceName: String, token: String, includeScreenshot: Bool, forceMetadata: Bool = false) async -> LiveDevicePollSnapshot {
        await withExclusiveTurn {
            await performPollLocked(deviceName: deviceName, token: token, includeScreenshot: includeScreenshot, forceMetadata: forceMetadata)
        }
    }

    private func resetCachedValues() {
        cachedRole = nil
        cachedFirmware = nil
        cachedSKU = nil
        cachedKeyboardLayout = nil
        cachedLanIP = nil
        cachedIPv6 = nil
        cachedInterface = nil
        cachedDeviceID = nil
        cachedMAC = nil
        cachedWifiConnected = false
        cachedWifiSSID = nil
        cachedWifiRSSI = nil
        cachedHotspotActive = false
        cachedHotspotSSID = nil
        cachedHotspotStations = 0
        cachedCloudConnected = false
        cachedCloudDomain = nil
        cachedDisplayRotation = nil
        cachedBacklightBrightness = nil
        cachedBacklightDimAfter = nil
        cachedBacklightOffAfter = nil
        cachedUsbDebuggingActive = false
        cachedTailscaleOnly = false
        cachedJigglerEnabled = false
        cachedForce1080p60 = nil
        cachedPersonControlUntil = nil
        cachedDeviceDeskCard = nil
        cachedHostCpuPct = nil
        cachedHostMemPct = nil
        cachedHostLoad1m = nil
        cachedHostThermalState = nil
        cachedHostOnAc = nil
        cachedHostBatteryPct = nil
        cachedHostSessionLocked = nil
        cachedHostSensitiveContext = nil
        lastDisplayCardRefresh = .distantPast
        lastHostStatusRefresh = .distantPast
        cachedViewerConnected = false
        cachedViewerSource = nil
        cachedViewerPeer = nil
        cachedViewerConnectedMs = nil
        cachedUptimeSeconds = nil
        cachedResetReason = nil
        cachedLiveAgents = []
        cachedLastAgentName = nil
        cachedLastModelName = nil
        cachedAuditCardAvailable = false
        cachedAuditChainIntact = nil
        cachedAuditVerifiedLines = nil
        cachedAuditFileBytes = nil
        cachedNetTxBps = nil
        cachedNetRxBps = nil
        cachedAuditEvents = []
        cachedWOLDevices = []
        cachedOsVideoEnabledSetting = false
        cachedOsCaptureDisplay = nil
        cachedMedia = []
        lastMediaRefresh = .distantPast
        supportsDeviceHealth = nil
        supportsActivityState = nil
        supportsTailscaleOnlyRpc = nil
    }

    private func performPollLocked(deviceName: String, token: String, includeScreenshot: Bool, forceMetadata: Bool) async -> LiveDevicePollSnapshot {
        var snap = LiveDevicePollSnapshot()
        let tokenHash = token.hashValue
        if cachedTokenHash != tokenHash {
            cachedTokenHash = tokenHash
            resetCachedValues()
        }

        if forceMetadata {
            busyBackoffUntil = nil
        } else if let backoff = busyBackoffUntil, backoff > Date() {
            snap.fault = "Busy"
            copyCachedFields(into: &snap)
            return snap
        }

        switch await callRPC(method: "getUSBState", params: nil, token: token, allowBusyRetry: true) {
        case .success(let usbVal):
            if let usbStr = usbVal as? String {
                snap.usbState = usbStr
            }
        case .failure(let err):
            if err.httpStatus == 401 || err.httpStatus == 403 || err.httpStatus == 0 || err.isTransportSecurityRejection || err.isBusyQueue {
                applyError(err, into: &snap)
                copyCachedFields(into: &snap)
                return snap
            }
        }

        if (snap.usbState ?? "").lowercased() == "configured" {
            if case .success(let kdVal) = await callRPC(method: "getKeyDownState", params: nil, token: token),
               let kdDict = kdVal as? [String: Any] {
                snap.heldModifiersMask = (kdDict["modifier"] as? NSNumber)?.intValue ?? 0
                let keysArr = (kdDict["keys"] as? [NSNumber])?.map(\.intValue) ?? []
                snap.heldKeyCount = keysArr.filter { $0 != 0 }.count
            }
            if case .success(let ledVal) = await callRPC(method: "getKeyboardLedState", params: nil, token: token),
               let ledDict = ledVal as? [String: Any] {
                snap.capsLockOn = (ledDict["caps_lock"] as? Bool) ?? (ledDict["capsLock"] as? Bool) ?? false
            }
        }

        if supportsDeviceHealth != false {
            switch await callRPC(method: "getDeviceHealth", params: nil, token: token) {
            case .success(let hVal):
                supportsDeviceHealth = true
                if let hDict = hVal as? [String: Any] {
                    cachedUptimeSeconds = (hDict["uptimeSeconds"] as? NSNumber)?.intValue
                    cachedResetReason = hDict["resetReason"] as? String
                    if let rssi = (hDict["wifiRssi"] as? NSNumber)?.intValue {
                        cachedWifiRSSI = rssi
                        cachedWifiConnected = true
                    } else if cachedRole != "Admin" {
                        cachedWifiRSSI = nil
                        cachedWifiConnected = false
                    }
                }
            case .failure(let err) where err.rpcCode == -32601:
                supportsDeviceHealth = false
            case .failure:
                break
            }
        }

        if supportsActivityState != false {
            switch await callRPC(method: "getActivityState", params: ["lite": true], token: token) {
            case .success(let actVal):
                supportsActivityState = true
                if let aDict = actVal as? [String: Any] {
                    if let vDict = aDict["viewer"] as? [String: Any] {
                        cachedViewerConnected = (vDict["connected"] as? Bool) ?? false
                        let src = (vDict["source"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
                        cachedViewerSource = (src?.isEmpty == false) ? src : nil
                        let peer = (vDict["peer"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
                        cachedViewerPeer = (peer?.isEmpty == false) ? peer : nil
                        if let ms = (vDict["connectedMs"] as? NSNumber)?.intValue, ms > 0 {
                            cachedViewerConnectedMs = ms
                        } else {
                            cachedViewerConnectedMs = nil
                        }
                    } else {
                        cachedViewerConnected = false
                        cachedViewerSource = nil
                        cachedViewerPeer = nil
                        cachedViewerConnectedMs = nil
                    }
                    if let la = aDict["lastAgent"] as? String {
                        if PureMenuBarRules.isInternalDaemonAgentName(la) {
                            cachedLastAgentName = nil
                            cachedLastModelName = nil
                        } else {
                            cachedLastAgentName = la
                            cachedLastModelName = aDict["lastModel"] as? String
                        }
                    } else {
                        cachedLastModelName = aDict["lastModel"] as? String
                    }
                    if let net = aDict["network"] as? [String: Any] {
                        cachedNetTxBps = (net["txBps"] as? NSNumber)?.intValue
                        cachedNetRxBps = (net["rxBps"] as? NSNumber)?.intValue
                    }
                    if let sAudit = aDict["storageAudit"] as? [String: Any] {
                        cachedAuditCardAvailable = (sAudit["cardAvailable"] as? Bool) ?? false
                        cachedAuditFileBytes = (sAudit["fileBytes"] as? NSNumber)?.intValue
                    }
                    let ownReadMethods: Set<String> = [
                        "getDeviceHealth", "getActivityState", "getAuditLedger", "getVideoState",
                        "getUSBState", "getKeyDownState", "getKeyboardLedState", "getLocalVersion",
                        "getDeviceID", "getKeyboardLayout", "getJigglerState", "getWakeOnLanDevices",
                        "getNetworkState", "getWifiSettings", "getWifiAccessPoint", "getCloudState",
                        "getDisplayRotation", "getBacklightSettings", "getUsbDebuggingState",
                        "getLocalAccess", "getTailscaleOnlyAccess", "getDeviceCapabilities", "getForce1080p60Capture", "getOsServicesSettings",
                        "listStorageFiles", "getStorageMount", "screenshot", "display_card",
                        "host_status", "Read host status"
                    ]
                    let agentsArr = (aDict["agents"] as? [[String: Any]]) ?? []
                    cachedLiveAgents = agentsArr.compactMap { item in
                        let ag = (item["agent"] as? String) ?? ""
                        let tok = (item["token"] as? String) ?? ""
                        let action = (item["action"] as? String) ?? ""
                        let isInput = (item["input"] as? Bool) ?? false
                        if PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(
                            agent: ag,
                            token: tok,
                            action: action,
                            isInput: isInput,
                            ownReadMethods: ownReadMethods
                        ) {
                            return nil
                        }
                        let name = !ag.isEmpty ? ag : tok
                        guard !name.isEmpty else { return nil }
                        return LiveAgentActor(
                            agent: name,
                            model: (item["model"] as? String) ?? "",
                            role: (item["role"] as? String) ?? "View",
                            action: action,
                            inFlight: (item["inFlight"] as? Bool) ?? false,
                            isInput: isInput
                        )
                    }
                }
            case .failure(let err) where err.rpcCode == -32601:
                supportsActivityState = false
                cachedViewerConnected = false
                cachedViewerSource = nil
                cachedViewerPeer = nil
                cachedViewerConnectedMs = nil
                cachedLiveAgents = []
            case .failure:
                cachedViewerConnected = false
                cachedViewerSource = nil
                cachedViewerPeer = nil
                cachedViewerConnectedMs = nil
                cachedLiveAgents = []
            }
        }

        // GET /api/screenshot wakes capture from its 30s idle sleep (docs/api.md:69) immediately before getVideoState.
        // Within 22s of a no-signal wake, capture is already awake on the Mini so getVideoState (20 ms) avoids repeating an 8s wait.
        let skipWakeScreenshot = !forceMetadata && (lastNoSignalWakeAt.map { Date().timeIntervalSince($0) < 22.0 } ?? false)
        var screenshotSucceeded = false
        var screenshotError: RPCWireError?
        if includeScreenshot && !skipWakeScreenshot {
            let shotStart = ContinuousClock.now
            let shotResult = await fetchScreenshot(token: token, allowBusyRetry: true)
            let shotElapsed = shotStart.duration(to: ContinuousClock.now)
            let shotMs = Int(shotElapsed.components.seconds * 1000 + shotElapsed.components.attoseconds / 1_000_000_000_000_000)
            snap.latencyMs = max(1, shotMs)
            switch shotResult {
            case .success(let shot):
                lastNoSignalWakeAt = nil
                snap.screenshotDataURL = shot.dataURL
                snap.screenshotWidth = shot.width
                snap.screenshotHeight = shot.height
                snap.screenshotCapturedAt = Date()
                cachedLastShotWidth = shot.width
                cachedLastShotHeight = shot.height
                snap.fault = nil
                screenshotSucceeded = true
            case .failure(let err):
                screenshotError = err
                if err.httpStatus == 503 && err.userMessage.lowercased().contains("no picture") {
                    lastNoSignalWakeAt = Date()
                }
                if err.httpStatus == 401 || err.httpStatus == 403 || err.httpStatus == 0 || err.isTransportSecurityRejection || err.isBusyQueue {
                    applyError(err, into: &snap)
                    copyCachedFields(into: &snap)
                    return snap
                }
            }
        }

        let start = ContinuousClock.now
        let videoResp = await callRPC(method: "getVideoState", params: nil, token: token, allowBusyRetry: true)
        let elapsed = start.duration(to: ContinuousClock.now)
        let ms = Int(elapsed.components.seconds * 1000 + elapsed.components.attoseconds / 1_000_000_000_000_000)
        snap.latencyMs = max(1, ms)

        var specificVideoFault: String?
        switch videoResp {
        case .failure(let err):
            if !screenshotSucceeded {
                applyError(err, into: &snap)
                copyCachedFields(into: &snap)
                return snap
            }
        case .success(let resultObj):
            if let dict = resultObj as? [String: Any] {
                let ready = (dict["ready"] as? Bool) ?? false
                let vErr = dict["error"] as? String
                snap.videoError = vErr
                snap.videoReady = ready || screenshotSucceeded
                snap.streamingViewers = (dict["streaming"] as? NSNumber)?.intValue ?? 0
                let w = (dict["width"] as? NSNumber)?.intValue ?? 0
                let h = (dict["height"] as? NSNumber)?.intValue ?? 0
                if w > 0 && h > 0 {
                    snap.resolutionLabel = "\(w) × \(h)"
                } else if let sw = snap.screenshotWidth, let sh = snap.screenshotHeight, sw > 0 && sh > 0 {
                    snap.resolutionLabel = "\(sw) × \(sh)"
                }
                if let fpsNum = dict["fps"] as? NSNumber, fpsNum.doubleValue > 0 {
                    snap.fps = Int(fpsNum.doubleValue.rounded())
                }
                if let guest = dict["guestClipboard"] as? [String: Any] {
                    if let os = guest["os"] as? String, os != "unknown" {
                        snap.guestOS = os
                    }
                    let canRead = (guest["read"] as? Bool) ?? false
                    let canWrite = (guest["write"] as? Bool) ?? false
                    snap.guestClipboardReady = canRead || canWrite
                }
                snap.guestTerminalReady = (dict["guestTerminal"] as? Bool) ?? false
                if let osObj = dict["osServices"] as? [String: Any] {
                    snap.osServicesConnected = (osObj["connected"] as? Bool) ?? false
                    snap.osServicesStatusReady = (osObj["status"] as? Bool) ?? false
                    snap.osServicesVideoActive = (osObj["video"] as? Bool) ?? false
                    if let sender = osObj["sender"] as? [String: Any] {
                        snap.osServicesVersion = sender["version"] as? String
                        if let displays = sender["displays"] as? [String] {
                            snap.osServicesAvailableDisplays = displays
                        }
                    }
                }
                if !ready && !screenshotSucceeded {
                    if vErr == "out_of_range" {
                        specificVideoFault = "1080p60 refused"
                    } else {
                        specificVideoFault = "No HDMI"
                    }
                }
            }
        }

        // api_http.c:51 enforces a 500 ms screenshot wait; retry once if waking capture made getVideoState ready right after timeout.
        if includeScreenshot && !screenshotSucceeded && (snap.videoReady || snap.osServicesVideoActive) {
            if case .success(let retryShot) = await fetchScreenshot(token: token, allowBusyRetry: true) {
                lastNoSignalWakeAt = nil
                snap.screenshotDataURL = retryShot.dataURL
                snap.screenshotWidth = retryShot.width
                snap.screenshotHeight = retryShot.height
                snap.screenshotCapturedAt = Date()
                cachedLastShotWidth = retryShot.width
                cachedLastShotHeight = retryShot.height
                snap.fault = nil
                screenshotError = nil
                screenshotSucceeded = true
            }
        }

        if !screenshotSucceeded {
            if let specificVideoFault {
                snap.fault = specificVideoFault
            } else if let screenshotError, !(snap.videoReady && screenshotError.httpStatus == 503 && !screenshotError.isBusyQueue) {
                applyError(screenshotError, into: &snap)
            }
        }

        let needsMeta = forceMetadata || cachedRole == nil || Date().timeIntervalSince(lastMediaRefresh) > 60
        if needsMeta {
            if cachedRole == nil {
                cachedRole = await detectTokenRole(token: token)
            }
            if case .success(let verVal) = await callRPC(method: "getLocalVersion", params: nil, token: token),
               let dict = verVal as? [String: Any] {
                let fw = (dict["appVersion"] as? String) ?? (dict["systemVersion"] as? String)
                if fw != cachedFirmware {
                    supportsDeviceHealth = nil
                    supportsActivityState = nil
                    supportsTailscaleOnlyRpc = nil
                }
                cachedFirmware = fw
                cachedSKU = dict["sku"] as? String
            }
            if cachedDeviceID == nil {
                if case .success(let idVal) = await callRPC(method: "getDeviceID", params: nil, token: token),
                   let idStr = idVal as? String {
                    cachedDeviceID = idStr
                }
            }
            if case .success(let layVal) = await callRPC(method: "getKeyboardLayout", params: nil, token: token),
               let layStr = layVal as? String {
                cachedKeyboardLayout = layStr
            }
            if case .success(let jigVal) = await callRPC(method: "getJigglerState", params: nil, token: token),
               let jigBool = jigVal as? Bool {
                cachedJigglerEnabled = jigBool
            }
            if supportsActivityState == true && cachedRole == "Admin" {
                let nowMs = Date().timeIntervalSince1970 * 1000.0
                if case .success(let ledgVal) = await callRPC(method: "getAuditLedger", params: ["limit": 10], token: token),
                   let lDict = ledgVal as? [String: Any] {
                    if let chain = lDict["chain"] as? [String: Any] {
                        cachedAuditChainIntact = chain["chainIntact"] as? Bool
                        cachedAuditVerifiedLines = (chain["verifiedLines"] as? NSNumber)?.intValue
                        if let cardAvail = chain["cardAvailable"] as? Bool {
                            cachedAuditCardAvailable = cardAvail
                        }
                    }
                    if let evArr = lDict["events"] as? [[String: Any]] {
                        let ownReadMethods: Set<String> = [
                            "getDeviceHealth", "getActivityState", "getAuditLedger", "getVideoState",
                            "getUSBState", "getKeyDownState", "getKeyboardLedState", "getLocalVersion",
                            "getDeviceID", "getKeyboardLayout", "getJigglerState", "getWakeOnLanDevices",
                            "getNetworkState", "getWifiSettings", "getWifiAccessPoint", "getCloudState",
                            "getDisplayRotation", "getBacklightSettings", "getUsbDebuggingState",
                            "getLocalAccess", "getTailscaleOnlyAccess", "getDeviceCapabilities", "getForce1080p60Capture", "getOsServicesSettings",
                            "listStorageFiles", "getStorageMount", "screenshot", "display_card"
                        ]
                        cachedAuditEvents = evArr.compactMap { ev in
                            let seq = (ev["seq"] as? NSNumber)?.intValue ?? 0
                            let actorType = (ev["actorType"] as? String) ?? "agent"
                            let ag = (ev["agent"] as? String) ?? ""
                            let tok = (ev["token"] as? String) ?? ""
                            let peer = (ev["peer"] as? String) ?? ""
                            let action = (ev["action"] as? String) ?? ((ev["tool"] as? String) ?? "")
                            let isInput = (ev["input"] as? Bool) ?? false
                            if PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(
                                agent: ag,
                                token: tok,
                                action: action,
                                isInput: isInput,
                                ownReadMethods: ownReadMethods
                            ) {
                                return nil
                            }
                            let actor = !ag.isEmpty ? ag : (!tok.isEmpty ? tok : (!peer.isEmpty ? peer : actorType.capitalized))
                            let model = (ev["model"] as? String) ?? ""
                            let outcome = (ev["outcome"] as? String) ?? "ok"
                            let ageMs = (ev["ageMs"] as? NSNumber)?.doubleValue ?? 0
                            let unixSec = (ev["unixSec"] as? NSNumber)?.doubleValue ?? 0
                            let tsMs = unixSec > 1_700_000_000 ? unixSec * 1000.0 : max(0, nowMs - ageMs)
                            return LiveAuditEvent(
                                id: "\(host)-\(seq)",
                                seq: seq,
                                timestampMs: tsMs,
                                actorKind: actorType == "person" || actorType == "viewer" ? "person" : "agent",
                                actor: actor,
                                model: model,
                                hostName: deviceName,
                                detail: action.isEmpty ? outcome : action,
                                outcome: outcome,
                                persisted: (ev["persisted"] as? Bool) ?? false
                            )
                        }
                    }
                }
            }
            if cachedRole == "Control" || cachedRole == "Admin" {
                if case .success(let wolVal) = await callRPC(method: "getWakeOnLanDevices", params: nil, token: token),
                   let wolArr = wolVal as? [[String: Any]] {
                    cachedWOLDevices = wolArr.compactMap { item in
                        guard let name = item["name"] as? String,
                              let mac = item["macAddress"] as? String else { return nil }
                        return LiveWOLDevice(name: name, macAddress: mac, broadcastIP: item["broadcastIP"] as? String)
                    }
                }
            }
            if cachedRole == "Admin" {
                if case .success(let netVal) = await callRPC(method: "getNetworkState", params: nil, token: token),
                   let dict = netVal as? [String: Any] {
                    let ipv4 = (dict["ipv4_address"] as? String)
                        ?? (dict["ipv4_addresses"] as? [String])?.first
                        ?? (dict["ipv4"] as? String)
                    cachedLanIP = (ipv4?.isEmpty == false) ? ipv4 : nil
                    if let v6Arr = dict["ipv6_addresses"] as? [[String: Any]],
                       let v6 = v6Arr.first?["address"] as? String, !v6.isEmpty {
                        cachedIPv6 = v6
                    } else {
                        cachedIPv6 = nil
                    }
                    if let iface = dict["interface_name"] as? String, !iface.isEmpty {
                        cachedInterface = iface
                    }
                    if let mac = dict["mac_address"] as? String, !mac.isEmpty {
                        cachedMAC = mac.uppercased()
                    }
                }
                if cachedSKU == "jetkvm-mini-wireless" {
                    if case .success(let wifiVal) = await callRPC(method: "getWifiSettings", params: nil, token: token),
                       let wDict = wifiVal as? [String: Any] {
                        cachedWifiConnected = (wDict["connected"] as? Bool) ?? false
                        cachedWifiSSID = wDict["ssid"] as? String
                        cachedWifiRSSI = cachedWifiConnected ? (wDict["rssi"] as? NSNumber)?.intValue : nil
                    }
                    if case .success(let apVal) = await callRPC(method: "getWifiAccessPoint", params: nil, token: token),
                       let apDict = apVal as? [String: Any] {
                        let enabled = (apDict["enabled"] as? Bool) ?? false
                        let active = (apDict["active"] as? Bool) ?? false
                        cachedHotspotActive = enabled && active
                        cachedHotspotSSID = apDict["ssid"] as? String
                        cachedHotspotStations = (apDict["stations"] as? NSNumber)?.intValue ?? 0
                    }
                }
                if case .success(let cloudVal) = await callRPC(method: "getCloudState", params: nil, token: token),
                   let cDict = cloudVal as? [String: Any] {
                    cachedCloudConnected = (cDict["connected"] as? Bool) ?? false
                    cachedCloudDomain = cDict["url"] as? String
                }
                if case .success(let rotVal) = await callRPC(method: "getDisplayRotation", params: nil, token: token),
                   let rDict = rotVal as? [String: Any],
                   let rot = rDict["rotation"] as? String {
                    cachedDisplayRotation = rot
                }
                if case .success(let blVal) = await callRPC(method: "getBacklightSettings", params: nil, token: token),
                   let bDict = blVal as? [String: Any] {
                    cachedBacklightBrightness = (bDict["max_brightness"] as? NSNumber)?.intValue
                    cachedBacklightDimAfter = (bDict["dim_after"] as? NSNumber)?.intValue
                    cachedBacklightOffAfter = (bDict["off_after"] as? NSNumber)?.intValue
                }
                if case .success(let dbgVal) = await callRPC(method: "getUsbDebuggingState", params: nil, token: token),
                   let dDict = dbgVal as? [String: Any] {
                    cachedUsbDebuggingActive = (dDict["active"] as? Bool) ?? ((dDict["enabled"] as? Bool) ?? false)
                }
                if supportsTailscaleOnlyRpc == nil {
                    if case .success(let capsVal) = await callRPC(method: "getDeviceCapabilities", params: nil, token: token),
                       let caps = capsVal as? [String] {
                        supportsTailscaleOnlyRpc = caps.contains("tailscale_only")
                    }
                }
                if supportsTailscaleOnlyRpc == true {
                    if case .success(let tsVal) = await callRPC(method: "getTailscaleOnlyAccess", params: nil, token: token),
                       let tDict = tsVal as? [String: Any] {
                        cachedTailscaleOnly = (tDict["enabled"] as? Bool) ?? false
                    }
                } else {
                    cachedTailscaleOnly = false
                }
                if case .success(let f60Val) = await callRPC(method: "getForce1080p60Capture", params: nil, token: token),
                   let f60Dict = f60Val as? [String: Any] {
                    cachedForce1080p60 = f60Dict["enabled"] as? Bool
                }
                if case .success(let osSetVal) = await callRPC(method: "getOsServicesSettings", params: nil, token: token),
                   let osDict = osSetVal as? [String: Any] {
                    cachedOsVideoEnabledSetting = (osDict["video_enabled"] as? Bool) ?? false
                    cachedOsCaptureDisplay = osDict["capture_display"] as? String
                }
            }
            cachedMedia = await fetchStorageMedia(token: token)
            lastMediaRefresh = Date()
        }

        if forceMetadata || Date().timeIntervalSince(lastDisplayCardRefresh) > 12 {
            if let card = await fetchDisplayCard(token: token, fallbackTitle: deviceName) {
                cachedDeviceDeskCard = card
            }
            lastDisplayCardRefresh = Date()
        }

        if snap.osServicesStatusReady {
            if forceMetadata || Date().timeIntervalSince(lastHostStatusRefresh) > 30 {
                await fetchHostStatus(token: token)
                lastHostStatusRefresh = Date()
            }
        } else {
            cachedHostCpuPct = nil
            cachedHostMemPct = nil
            cachedHostLoad1m = nil
            cachedHostThermalState = nil
            cachedHostOnAc = nil
            cachedHostBatteryPct = nil
            cachedHostSessionLocked = nil
            cachedHostSensitiveContext = nil
        }

        copyCachedFields(into: &snap)
        return snap
    }

    private func copyCachedFields(into snap: inout LiveDevicePollSnapshot) {
        snap.tokenRole = cachedRole
        snap.firmware = cachedFirmware
        snap.sku = cachedSKU
        snap.deviceID = cachedDeviceID
        snap.keyboardLayout = cachedKeyboardLayout
        snap.lanIP = cachedLanIP
        snap.ipv6Address = cachedIPv6
        snap.networkInterface = cachedInterface
        snap.macAddress = cachedMAC
        snap.wifiConnected = cachedWifiConnected
        snap.wifiSSID = cachedWifiSSID
        snap.wifiRSSI = cachedWifiRSSI
        snap.wifiHotspotActive = cachedHotspotActive
        snap.wifiHotspotSSID = cachedHotspotSSID
        snap.wifiHotspotStations = cachedHotspotStations
        snap.cloudConnected = cachedCloudConnected
        snap.cloudDomain = cachedCloudDomain
        snap.displayRotation = cachedDisplayRotation
        snap.backlightBrightness = cachedBacklightBrightness
        snap.backlightDimAfter = cachedBacklightDimAfter
        snap.backlightOffAfter = cachedBacklightOffAfter
        snap.usbDebuggingActive = cachedUsbDebuggingActive
        snap.tailscaleOnlyEnabled = cachedTailscaleOnly
        snap.jigglerEnabled = cachedJigglerEnabled
        snap.force1080p60Enabled = cachedForce1080p60
        snap.personControlUntil = cachedPersonControlUntil
        snap.viewerConnected = cachedViewerConnected
        snap.viewerSource = cachedViewerSource
        snap.viewerPeer = cachedViewerPeer
        snap.viewerConnectedMs = cachedViewerConnectedMs
        snap.uptimeSeconds = cachedUptimeSeconds
        snap.resetReason = cachedResetReason
        snap.liveAgents = cachedLiveAgents
        snap.lastAgentName = cachedLastAgentName
        snap.lastModelName = cachedLastModelName
        snap.auditCardAvailable = cachedAuditCardAvailable
        snap.auditChainIntact = cachedAuditChainIntact
        snap.auditVerifiedLines = cachedAuditVerifiedLines
        snap.auditFileBytes = cachedAuditFileBytes
        snap.netTxBps = cachedNetTxBps
        snap.netRxBps = cachedNetRxBps
        snap.auditEvents = cachedAuditEvents
        snap.wolDevices = cachedWOLDevices
        snap.osServicesVideoEnabledSetting = cachedOsVideoEnabledSetting
        snap.osServicesCaptureDisplay = cachedOsCaptureDisplay
        snap.deskCard = cachedDeviceDeskCard
        snap.hostCpuPct = cachedHostCpuPct
        snap.hostMemPct = cachedHostMemPct
        snap.hostLoad1m = cachedHostLoad1m
        snap.hostThermalState = cachedHostThermalState
        snap.hostOnAc = cachedHostOnAc
        snap.hostBatteryPct = cachedHostBatteryPct
        snap.hostSessionLocked = cachedHostSessionLocked
        snap.hostSensitiveContext = cachedHostSensitiveContext
        snap.media = cachedMedia
    }

    func pressShortcut(keys: String, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            await callMCPInputTool(name: "press_key", arguments: ["keys": keys], token: token)
        }
    }

    func typeText(_ text: String, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            let dynamicTimeout = max(20.0, min(115.0, Double(text.count) * 0.06 + 8.0))
            return await callMCPInputTool(name: "type_text", arguments: ["text": text], token: token, timeoutOverride: dynamicTimeout)
        }
    }

    func releaseAllKeys(token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            // rpc_usb.c:798 requires keys to contain JETKVM_HIDRPC_KEY_COUNT (6) uint8 slots.
            switch await callRPC(
                method: "keyboardReport",
                params: ["modifier": 0, "keys": JetKVMLiveTransportAdapter.zeroedHIDKeyReport],
                token: token
            ) {
            case .success:
                return LiveActionOutcome(ok: true, message: "Released all held USB HID keys & modifiers")
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage, personControlLocked: err.isPersonControl)
            }
        }
    }

    func wakeHost(token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            let res = await callMCPInputTool(name: "power", arguments: ["action": "wake"], token: token)
            if res.ok { return res }
            switch await callRPC(method: "wakeHost", params: nil, token: token) {
            case .success:
                return LiveActionOutcome(ok: true, message: "Sent USB wake signal")
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage, personControlLocked: err.isPersonControl)
            }
        }
    }

    func pushDisplayCard(_ card: DeskCardWidget, activate: Bool, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            if !activate, let until = widgetBusyBackoffUntil, Date() < until {
                return LiveActionOutcome(ok: true, message: "Deferred background widget push while KVM is active", deferred: true)
            }
            let payload = card.clampedWirePayload(activate: activate)
            let req: URLRequest
            do {
                req = try transport.buildDisplayCardRequest(baseURL: baseURL, cardPayload: payload, bearerToken: token)
            } catch {
                return LiveActionOutcome(ok: false, message: error.localizedDescription)
            }
            var attempts = 2
            while attempts > 0 {
                attempts -= 1
                do {
                    let (data, resp) = try await urlSession.data(for: req)
                    let httpResp = resp as? HTTPURLResponse
                    let status = httpResp?.statusCode ?? 200
                    let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
                    if (200...299).contains(status) {
                        busyBackoffUntil = nil
                        let deferred = (json?["deferred"] as? Bool) == true
                        let kvmBusy = (json?["kvmBusy"] as? Bool) == true || httpResp?.value(forHTTPHeaderField: "X-KVM-Busy") != nil
                        let viewerThrottled = httpResp?.value(forHTTPHeaderField: "X-Display-Throttled") != nil
                        if deferred || kvmBusy {
                            let retryMs = (json?["retryAfterMs"] as? NSNumber)?.doubleValue ?? 5000.0
                            widgetBusyBackoffUntil = Date().addingTimeInterval(min(30.0, max(2.0, retryMs / 1000.0)))
                            let reason = (viewerThrottled && !kvmBusy) ? "while video stream is active" : "while KVM is active"
                            return LiveActionOutcome(ok: true, message: "Deferred \"\(card.title)\" \(reason)", deferred: true)
                        }
                        widgetBusyBackoffUntil = nil
                        return LiveActionOutcome(ok: true, message: "Pushed \"\(card.title)\" to physical display")
                    }
                    let errObj = json?["error"] as? [String: Any]
                    let retryAfter = parseRetryAfter(resp: httpResp, errObj: errObj)
                    if status == 503 && attempts > 0 {
                        let delaySec = retryAfter.map(Double.init) ?? 0.35
                        let delayMs = Int(min(1.0, max(0.3, delaySec)) * 1000.0)
                        try? await Task.sleep(for: .milliseconds(delayMs))
                        continue
                    }
                    let msg = (errObj?["data"] as? String) ?? (errObj?["message"] as? String) ?? "HTTP \(status)"
                    return LiveActionOutcome(ok: false, message: msg)
                } catch {
                    return LiveActionOutcome(ok: false, message: error.localizedDescription)
                }
            }
            return LiveActionOutcome(ok: false, message: "Device busy (HTTP 503)")
        }
    }

    func toggleStorageMedia(filename: String, mount: Bool, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            let result: Result<Any, RPCWireError>
            if mount {
                let lower = filename.lowercased()
                let mode = lower.hasSuffix(".iso") ? "CDROM" : "Disk"
                // rpc_virtual_media.c requires mountWithStorage params to have exactly 2 fields: filename and mode.
                result = await callRPC(method: "mountWithStorage", params: ["filename": filename, "mode": mode], token: token)
            } else {
                result = await callRPC(method: "unmountImage", params: nil, token: token)
            }
            lastMediaRefresh = .distantPast
            switch result {
            case .success:
                return LiveActionOutcome(ok: true, message: (mount ? "Mounted " : "Ejected ") + filename)
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func updatePhysicalDisplayRotation(rotation: String, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            // rpc_display_settings.c requires double-nested params: {"params": {"rotation": "0"|"90"|"180"|"270"}}.
            switch await callRPC(method: "setDisplayRotation", params: ["params": ["rotation": rotation]], token: token) {
            case .success:
                cachedDisplayRotation = rotation
                lastMediaRefresh = .distantPast
                return LiveActionOutcome(ok: true, message: "Rotated physical display to \(rotation)°")
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func updatePhysicalBacklight(maxBrightness: Int, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            if cachedBacklightDimAfter == nil || cachedBacklightOffAfter == nil {
                switch await callRPC(method: "getBacklightSettings", params: nil, token: token) {
                case .success(let blVal):
                    if let bDict = blVal as? [String: Any] {
                        cachedBacklightDimAfter = (bDict["dim_after"] as? NSNumber)?.intValue
                        cachedBacklightOffAfter = (bDict["off_after"] as? NSNumber)?.intValue
                    }
                case .failure(let err):
                    return LiveActionOutcome(ok: false, message: "Could not read current display timers: \(err.userMessage)")
                }
            }
            guard let dimAfter = cachedBacklightDimAfter, let offAfter = cachedBacklightOffAfter else {
                return LiveActionOutcome(ok: false, message: "Backlight timer settings unavailable — refresh first")
            }
            let clamped = max(0, min(255, maxBrightness))
            let inner: [String: Any] = [
                "max_brightness": clamped,
                "dim_after": dimAfter,
                "off_after": offAfter
            ]
            switch await callRPC(method: "setBacklightSettings", params: ["params": inner], token: token) {
            case .success:
                cachedBacklightBrightness = clamped
                lastMediaRefresh = .distantPast
                let label = clamped == 0 ? "Turned off physical display backlight" : "Set physical display brightness to \(clamped)/255"
                return LiveActionOutcome(ok: true, message: label)
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func setJiggler(enabled: Bool, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            switch await callRPC(method: "setJigglerState", params: ["enabled": enabled], token: token) {
            case .success:
                cachedJigglerEnabled = enabled
                lastMediaRefresh = .distantPast
                return LiveActionOutcome(ok: true, message: enabled ? "Enabled USB mouse jiggler" : "Disabled USB mouse jiggler")
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func setForce1080p60(enabled: Bool, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            switch await callRPC(method: "setForce1080p60Capture", params: ["enabled": enabled], token: token) {
            case .success:
                cachedForce1080p60 = enabled
                lastMediaRefresh = .distantPast
                return LiveActionOutcome(
                    ok: true,
                    message: enabled ? "Enabled 1080p60 capture (encoded at 30 fps)" : "Restored default 1080p60 limit"
                )
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func sendWakeOnLan(macAddress: String, broadcastIP: String?, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            var params: [String: Any] = ["macAddress": macAddress]
            if let broadcastIP, !broadcastIP.isEmpty {
                params["broadcastIP"] = broadcastIP
            }
            switch await callRPC(method: "sendWOLMagicPacket", params: params, token: token) {
            case .success:
                return LiveActionOutcome(ok: true, message: "Sent Wake-on-LAN magic packet to \(macAddress)")
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func fetchRegionScreenshotDataURL(
        x: Int,
        y: Int,
        width: Int,
        height: Int,
        maxWidth: Int?,
        maxHeight: Int?,
        token: String
    ) async -> (ok: Bool, dataURLOrError: String) {
        await withExclusiveTurn {
            let boundW = maxWidth ?? cachedLastShotWidth
            let boundH = maxHeight ?? cachedLastShotHeight
            var clampedW = max(32, width)
            var clampedH = max(32, height)
            var clampedX = max(0, x)
            var clampedY = max(0, y)
            if let bw = boundW, bw > 0 {
                clampedW = min(clampedW, bw)
                clampedX = max(0, min(clampedX, bw - clampedW))
            }
            if let bh = boundH, bh > 0 {
                clampedH = min(clampedH, bh)
                clampedY = max(0, min(clampedY, bh - clampedH))
            }
            let rect = CGRect(x: clampedX, y: clampedY, width: clampedW, height: clampedH)
            let req: URLRequest
            do {
                req = try transport.buildScreenshotRequest(baseURL: baseURL, region: rect, bearerToken: token)
            } catch {
                return (false, error.localizedDescription)
            }
            do {
                let (data, resp) = try await urlSession.data(for: req)
                let status = (resp as? HTTPURLResponse)?.statusCode ?? 200
                if status == 200 && data.count > 4 && data[0] == 0xFF && data[1] == 0xD8 {
                    return (true, "data:image/jpeg;base64,\(data.base64EncodedString())")
                }
                let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
                let errObj = json?["error"] as? [String: Any]
                let msg = (errObj?["data"] as? String) ?? (errObj?["message"] as? String) ?? "HTTP \(status)"
                return (false, msg)
            } catch {
                return (false, error.localizedDescription)
            }
        }
    }

    func clickRemoteScreen(x: Int, y: Int, rightClick: Bool, doubleClick: Bool, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            var clampedX = max(0, x)
            var clampedY = max(0, y)
            if let bw = cachedLastShotWidth, bw > 0 { clampedX = min(clampedX, bw - 1) }
            if let bh = cachedLastShotHeight, bh > 0 { clampedY = min(clampedY, bh - 1) }
            // Matches components/webrtc_transport/api_mcp.c tool_click ("button" + "count": 1..3).
            var args: [String: Any] = [
                "x": clampedX,
                "y": clampedY,
                "button": rightClick ? "right" : "left"
            ]
            if doubleClick { args["count"] = 2 }
            return await callMCPInputTool(name: "click", arguments: args, token: token)
        }
    }

    static let categoryRPCReads: [String: [String]] = [
        "general": ["getDeviceCapabilities", "getDeviceID", "getLocalVersion", "getAutoUpdateState", "getDevChannelState", "getUpdateApiUrl"],
        "video": ["getVideoState", "getStreamQualityFactor", "getSupportedVideoCodecs", "getVideoCodecPreference", "getEDID", "getEDIDPresets", "getForce1080p60Capture", "getHostDisplayIdleMode", "getVideoSleepMode", "getAudioConfig", "getCameraState", "getMicrophoneState", "getOsServicesSettings"],
        "mouse": ["getUsbDevices", "getJigglerState", "getJigglerConfig", "getTimezones"],
        "keyboard": ["getKeyboardLayout", "getKeyboardLayouts", "getKeyboardTargetSystem", "getKeyboardLedState", "getKeyboardMacros"],
        "media": ["getVirtualMediaState", "getStorageState", "getStorageSpace", "listStorageFiles", "getStorageDownloadState"],
        "os-services": ["getVideoState", "getOsServicesSettings", "getStorageState"],
        "hardware": ["getDisplayRotation", "getBacklightSettings", "getDisplaySchedule", "getDisplayScheduleTimezones", "getUsbEmulationState", "getUsbDevices", "getUsbConfig", "getWakeOnLanDevices", "getActiveExtension", "getATXState", "getDCPowerState", "getSerialSettings"],
        "network": ["getNetworkState", "getNetworkSettings", "getMacAddressSettings", "getWifiSettings", "getWifiAccessPoint"],
        "tailscale": ["getTailscaleStatus", "getTailscaleConfig", "getTailscaleControlURL", "getDeviceCapabilities"],
        "mqtt": ["getMqttStatus", "getMqttSettings"],
        "access": ["getTLSState", "getExtraHostnames", "getLocalAuthSessionTimeout", "getCloudState"],
        "advanced": ["getDevChannelState", "getUpdateApiUrl", "getUsbEmulationState", "getUsbDebuggingState", "getVideoLogStatus", "getDevModeState", "getSSHKeyState", "getLocalLoopbackOnly", "getDefaultLogLevel"]
    ]

    static let allowedRPCReadMethods: Set<String> = {
        var all = Set(categoryRPCReads.values.flatMap { $0 })
        all.formUnion(["getUpdateStatus", "checkUpdateComponents", "isUpdatePending", "getPublicIPAddresses", "scanWifiNetworks", "checkMountUrl", "testMqttConnection", "testTfCardOut", "getKeyboardLayoutData", "ping", "getDeviceHealth", "getActivityState", "getAuditLedger"])
        return all
    }()

    static let allowedRPCWriteMethods: Set<String> = [
        "setAutoUpdateState", "tryUpdate", "tryUpdateComponents", "reboot", "factoryReset",
        "setStreamQualityFactor", "setVideoCodecPreference", "setEDID", "setForce1080p60Capture", "setHostDisplayIdleMode", "setVideoSleepMode", "setAudioConfig",
        "setUsbDevices", "setUsbDeviceState", "setUsbEmulationState", "setUsbConfig", "setJigglerState", "setJigglerConfig",
        "setKeyboardLayout", "setKeyboardTargetSystem", "setKeyboardMacros", "runKeyboardMacro",
        "mountWithHTTP", "mountWithStorage", "mountBuiltinInstaller", "unmountImage", "deleteStorageFile", "startStorageDownload", "downloadToStorage", "cancelStorageDownload", "formatStorage",
        "setOsServicesSettings", "guestUpdateStart", "guestFileDrop",
        "setDisplayRotation", "setBacklightSettings", "setDisplaySchedule", "setWakeOnLanDevices", "sendWOLMagicPacket",
        "setActiveExtension", "setATXPowerAction", "setDCPowerState", "setDCRestoreState", "setSerialSettings", "sendCustomCommand",
        "setNetworkSettings", "renewDHCPLease", "setMacAddressSettings", "setWifiBand", "saveWifiNetwork", "connectWifiNetwork", "removeWifiNetwork", "setWifiAccessPoint",
        "setTailscaleConfig", "setTailscaleControlURL", "setLocalAccess", "setTailscaleOnlyAccess", "logoutTailscale",
        "setMqttSettings",
        "setTLSState", "setExtraHostnames", "setLocalAuthSessionTimeout", "setCloudUrl", "deregisterDevice",
        "setDevChannelState", "setUpdateApiUrl", "setDevModeState", "setSSHKeyState", "setLocalLoopbackOnly", "setDefaultLogLevel",
        "wakeHost"
    ]

    private static func sanitizeRPCValue(method: String, value: Any) -> Any {
        if method == "getMqttSettings", var dict = value as? [String: Any] {
            let hasPw = !((dict["password"] as? String) ?? "").isEmpty
            dict["passwordConfigured"] = hasPw
            dict["password"] = ""
            return dict
        }
        if method == "getTLSState", var dict = value as? [String: Any] {
            let hasKey = !((dict["privateKey"] as? String) ?? "").isEmpty
            dict["privateKeyConfigured"] = hasKey
            dict["privateKey"] = ""
            return dict
        }
        return value
    }

    static func buildDragArguments(
        x1: Int,
        y1: Int,
        x2: Int,
        y2: Int,
        boundWidth: Int?,
        boundHeight: Int?
    ) -> [String: Any] {
        var cx1 = max(0, x1), cy1 = max(0, y1), cx2 = max(0, x2), cy2 = max(0, y2)
        if let bw = boundWidth, bw > 0 {
            cx1 = min(cx1, bw - 1)
            cx2 = min(cx2, bw - 1)
        }
        if let bh = boundHeight, bh > 0 {
            cy1 = min(cy1, bh - 1)
            cy2 = min(cy2, bh - 1)
        }
        return ["from_x": cx1, "from_y": cy1, "to_x": cx2, "to_y": cy2]
    }

    static func buildScrollArguments(
        x: Int,
        y: Int,
        direction: String?,
        amount: Int?,
        dx: Int,
        dy: Int,
        boundWidth: Int?,
        boundHeight: Int?
    ) -> [String: Any]? {
        var cx = max(0, x), cy = max(0, y)
        if let bw = boundWidth, bw > 0 { cx = min(cx, bw - 1) }
        if let bh = boundHeight, bh > 0 { cy = min(cy, bh - 1) }
        let resolvedDir: String
        let resolvedAmount: Int
        if let d = direction?.lowercased(), ["up", "down", "left", "right"].contains(d) {
            resolvedDir = d
            resolvedAmount = max(1, min(30, amount ?? 3))
        } else if abs(dy) >= abs(dx), dy != 0 {
            resolvedDir = dy > 0 ? "up" : "down"
            resolvedAmount = max(1, min(30, abs(dy)))
        } else if dx != 0 {
            resolvedDir = dx > 0 ? "right" : "left"
            resolvedAmount = max(1, min(30, abs(dx)))
        } else {
            return nil
        }
        return ["x": cx, "y": cy, "direction": resolvedDir, "amount": resolvedAmount]
    }

    func dragRemoteScreen(x1: Int, y1: Int, x2: Int, y2: Int, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            let args = Self.buildDragArguments(
                x1: x1,
                y1: y1,
                x2: x2,
                y2: y2,
                boundWidth: cachedLastShotWidth,
                boundHeight: cachedLastShotHeight
            )
            return await callMCPInputTool(name: "drag", arguments: args, token: token)
        }
    }

    func scrollRemoteScreen(
        x: Int,
        y: Int,
        direction: String? = nil,
        amount: Int? = nil,
        dx: Int = 0,
        dy: Int = 0,
        token: String
    ) async -> LiveActionOutcome {
        await withExclusiveTurn {
            guard let args = Self.buildScrollArguments(
                x: x,
                y: y,
                direction: direction,
                amount: amount,
                dx: dx,
                dy: dy,
                boundWidth: cachedLastShotWidth,
                boundHeight: cachedLastShotHeight
            ) else {
                return LiveActionOutcome(ok: false, message: "Invalid scroll direction")
            }
            return await callMCPInputTool(name: "scroll", arguments: args, token: token)
        }
    }

    private func localHTTPRequest(method: String, path: String, jsonBody: [String: Any]? = nil, cookie: String? = nil) async -> (status: Int, headers: [AnyHashable: Any], json: [String: Any]?, error: String?) {
        let req: URLRequest
        do {
            req = try transport.buildLocalHTTPRequest(baseURL: baseURL, method: method, path: path, jsonBody: jsonBody, cookie: cookie)
        } catch {
            return (0, [:], nil, error.localizedDescription)
        }
        do {
            let (data, resp) = try await urlSession.data(for: req)
            let http = resp as? HTTPURLResponse
            let code = http?.statusCode ?? 200
            let parsed = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
            return (code, http?.allHeaderFields ?? [:], parsed, nil)
        } catch {
            return (0, [:], nil, error.localizedDescription)
        }
    }

    private func probeLocalAuthLocked() async -> [String: Any] {
        let st = await localHTTPRequest(method: "GET", path: "/device/status")
        if st.status == 0 {
            return ["reachable": false, "error": st.error ?? "Unreachable"]
        }
        let isSetup = (st.json?["isSetup"] as? Bool) ?? true
        if !isSetup {
            return ["reachable": true, "isSetup": false, "authMode": "unconfigured"]
        }
        let dev = await localHTTPRequest(method: "GET", path: "/device")
        if dev.status == 401 {
            return ["reachable": true, "isSetup": true, "authMode": "password"]
        }
        if dev.status == 200 {
            let mode = (dev.json?["authMode"] as? String) ?? "noPassword"
            return ["reachable": true, "isSetup": true, "authMode": mode]
        }
        return ["reachable": true, "isSetup": isSetup, "authMode": "unknown"]
    }

    func manageLocalAuth(op: String, mode: String, password: String, oldPassword: String, newPassword: String) async -> [String: Any] {
        await withExclusiveTurn {
            if op == "status" {
                return ["ok": true, "localAuth": await probeLocalAuthLocked(), "message": "Loaded local auth state"]
            }
            if op == "setup" {
                let authMode = mode == "noPassword" ? "noPassword" : "password"
                var payload: [String: Any] = ["localAuthMode": authMode]
                if authMode == "password" {
                    if password.isEmpty { return ["ok": false, "message": "Enter a local device password"] }
                    payload["password"] = password
                }
                let res = await localHTTPRequest(method: "POST", path: "/device/setup", jsonBody: payload)
                if (200..<300).contains(res.status) {
                    return ["ok": true, "localAuth": await probeLocalAuthLocked(), "message": "Completed initial device setup"]
                }
                let msg = (res.json?["error"] as? String) ?? res.error ?? "HTTP \(res.status)"
                return ["ok": false, "message": msg]
            }

            var cookiePair: String?
            if op == "update" || op == "delete" {
                let verifyPw = op == "update" ? oldPassword : password
                if verifyPw.isEmpty { return ["ok": false, "message": "Enter current local password"] }
                let login = await localHTTPRequest(method: "POST", path: "/auth/login-local", jsonBody: ["password": verifyPw])
                if !(200..<300).contains(login.status) {
                    let msg = (login.json?["error"] as? String) ?? login.error ?? "Login failed (HTTP \(login.status))"
                    return ["ok": false, "message": msg]
                }
                if let setCookie = login.headers.first(where: { String(describing: $0.key).lowercased() == "set-cookie" })?.value as? String {
                    cookiePair = setCookie.components(separatedBy: ";").first?.trimmingCharacters(in: .whitespaces)
                }
            }

            let res: (status: Int, headers: [AnyHashable: Any], json: [String: Any]?, error: String?)
            let okMsg: String
            switch op {
            case "create":
                if password.isEmpty { return ["ok": false, "message": "Enter a new local password"] }
                res = await localHTTPRequest(method: "POST", path: "/auth/password-local", jsonBody: ["password": password])
                okMsg = "Enabled local device password protection"
            case "update":
                if newPassword.isEmpty { return ["ok": false, "message": "Enter a new local password"] }
                res = await localHTTPRequest(method: "PUT", path: "/auth/password-local", jsonBody: ["oldPassword": oldPassword, "newPassword": newPassword], cookie: cookiePair)
                okMsg = "Updated local device password"
            case "delete":
                res = await localHTTPRequest(method: "DELETE", path: "/auth/local-password", jsonBody: ["password": password], cookie: cookiePair)
                okMsg = "Disabled local device password protection"
            default:
                return ["ok": false, "message": "Unsupported local auth operation: \(op)"]
            }

            if (200..<300).contains(res.status) {
                return ["ok": true, "localAuth": await probeLocalAuthLocked(), "message": okMsg]
            }
            let msg = (res.json?["error"] as? String) ?? res.error ?? "HTTP \(res.status)"
            return ["ok": false, "message": msg]
        }
    }

    func loadSettingsCategory(category: String, token: String?) async -> [String: Any] {
        await withExclusiveTurn {
            let methods = Self.categoryRPCReads[category] ?? []
            var values: [String: Any] = [:]
            var errors: [String: String] = [:]
            if category == "access" {
                values["localAuth"] = await probeLocalAuthLocked()
            }
            guard let token, !token.isEmpty else {
                errors["auth"] = "Configure an API token in General settings to read on-device RPC settings."
                return ["category": category, "values": values, "errors": errors]
            }
            for method in methods {
                if (method == "getWifiSettings" || method == "getWifiAccessPoint") && cachedSKU == "jetkvm-mini-ethernet" {
                    continue
                }
                switch await callRPC(method: method, params: nil, token: token, allowBusyRetry: true) {
                case .success(let val):
                    values[method] = Self.sanitizeRPCValue(method: method, value: val)
                case .failure(let err):
                    errors[method] = err.userMessage
                }
            }
            if category == "tailscale",
               let caps = values["getDeviceCapabilities"] as? [String],
               caps.contains("tailscale_only") {
                switch await callRPC(method: "getTailscaleOnlyAccess", params: nil, token: token, allowBusyRetry: true) {
                case .success(let val):
                    values["getTailscaleOnlyAccess"] = Self.sanitizeRPCValue(method: "getTailscaleOnlyAccess", value: val)
                case .failure(let err):
                    errors["getTailscaleOnlyAccess"] = err.userMessage
                }
            }
            return ["category": category, "values": values, "errors": errors]
        }
    }

    func invokeAllowedRPC(method: String, params: [String: Any]?, token: String) async -> (ok: Bool, result: Any?, message: String, isWrite: Bool) {
        await withExclusiveTurn {
            let isRead = Self.allowedRPCReadMethods.contains(method)
            let isWrite = Self.allowedRPCWriteMethods.contains(method)
            if !isRead && !isWrite {
                return (false, nil, "Method \(method) is not permitted over /api/rpc", false)
            }
            switch await callRPC(method: method, params: params, token: token, allowBusyRetry: isRead) {
            case .success(let val):
                if isWrite { lastMediaRefresh = .distantPast }
                return (true, Self.sanitizeRPCValue(method: method, value: val), "Applied", isWrite)
            case .failure(let err):
                return (false, nil, err.userMessage, isWrite)
            }
        }
    }

    func updateOsServicesVideo(displayId: String?, enabled: Bool, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            var settings: [String: Any] = ["video_enabled": enabled]
            if enabled, let displayId {
                settings["capture_display"] = displayId
            }
            lastMediaRefresh = .distantPast
            switch await callRPC(method: "setOsServicesSettings", params: ["settings": settings], token: token) {
            case .success:
                cachedOsVideoEnabledSetting = enabled
                if enabled, let displayId { cachedOsCaptureDisplay = displayId }
                let label = (displayId?.isEmpty == false) ? "Display \(displayId!)" : "Automatic"
                let msg = enabled ? "OS Services capture set to \(label)" : "Switched video source to physical HDMI"
                return LiveActionOutcome(ok: true, message: msg)
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func executeGuestTerminal(input: String, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            await callMCPInputTool(name: "terminal", arguments: ["input": input], token: token)
        }
    }

    func pushGuestClipboard(text: String, token: String) async -> LiveActionOutcome {
        await withExclusiveTurn {
            switch await callRPC(method: "guestClipboardSet", params: ["text": text], token: token) {
            case .success(let obj):
                let status = (obj as? [String: Any])?["status"] as? String ?? "ok"
                if status == "ok" {
                    return LiveActionOutcome(ok: true, message: "Copied \(text.count) chars to host clipboard via OS Services")
                }
                return LiveActionOutcome(ok: false, message: "Host clipboard returned \(status)")
            case .failure(let err):
                return LiveActionOutcome(ok: false, message: err.userMessage)
            }
        }
    }

    func pullGuestClipboard(token: String) async -> (ok: Bool, value: String) {
        await withExclusiveTurn {
            switch await callRPC(method: "guestClipboardGet", params: nil, token: token) {
            case .success(let obj):
                guard let dict = obj as? [String: Any],
                      (dict["status"] as? String) == "ok",
                      let text = dict["text"] as? String else {
                    let st = (obj as? [String: Any])?["status"] as? String ?? "empty"
                    return (false, "Host clipboard is \(st)")
                }
                return (true, text)
            case .failure(let err):
                return (false, err.userMessage)
            }
        }
    }

    private struct RPCWireError: Error {
        var httpStatus: Int
        var rpcCode: Int?
        var retryAfterSeconds: Int?
        var isTransportSecurityRejection: Bool = false
        var userMessage: String

        var isPersonControl: Bool {
            httpStatus == 409 || rpcCode == -32005
        }

        var isBusyQueue: Bool {
            guard httpStatus == 503 else { return false }
            let lower = userMessage.lowercased()
            return retryAfterSeconds != nil || lower.contains("busy") || lower.contains("wait") || lower.contains("place")
        }
    }

    private struct DecodedScreenshot {
        var dataURL: String
        var width: Int?
        var height: Int?
    }

    private static func decodeImageDimensions(_ data: Data) -> (width: Int?, height: Int?) {
        guard let src = CGImageSourceCreateWithData(data as CFData, nil),
              let props = CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString: Any] else {
            return (nil, nil)
        }
        let w = (props[kCGImagePropertyPixelWidth] as? NSNumber)?.intValue
        let h = (props[kCGImagePropertyPixelHeight] as? NSNumber)?.intValue
        return (w, h)
    }

    private func applyError(_ err: RPCWireError, into snap: inout LiveDevicePollSnapshot) {
        if err.isTransportSecurityRejection {
            snap.fault = "Insecure HTTP"
            snap.authError = err.userMessage
        } else if err.httpStatus == 401 || err.rpcCode == -32001 {
            snap.fault = "Token invalid"
            snap.authError = err.userMessage
        } else if err.httpStatus == 403 || err.rpcCode == -32004 || err.rpcCode == -32002 {
            snap.fault = "API off"
            snap.authError = err.userMessage
        } else if err.isPersonControl {
            cachedPersonControlUntil = Date().addingTimeInterval(5.0)
            snap.personControlUntil = cachedPersonControlUntil
        } else if err.httpStatus == 503 {
            if err.isBusyQueue {
                snap.fault = "Busy"
                if let sec = err.retryAfterSeconds, sec > 0 {
                    busyBackoffUntil = Date().addingTimeInterval(Double(min(30, max(2, sec))))
                }
            } else {
                snap.fault = "No HDMI"
            }
        } else if err.httpStatus == 0 {
            snap.fault = "Offline"
        } else {
            snap.fault = "No HDMI"
        }
    }

    private func parseRetryAfter(resp: HTTPURLResponse?, errObj: [String: Any]?) -> Int? {
        if let dataDict = errObj?["data"] as? [String: Any],
           let sec = (dataDict["retry_after"] as? NSNumber)?.intValue, sec > 0 {
            return sec
        }
        if let header = resp?.value(forHTTPHeaderField: "Retry-After"),
           let sec = Int(header.trimmingCharacters(in: .whitespaces)), sec > 0 {
            return sec
        }
        return nil
    }

    private func callRPC(method: String, params: [String: Any]?, token: String, allowBusyRetry: Bool = false) async -> Result<Any, RPCWireError> {
        let req: URLRequest
        do {
            req = try transport.buildRPCRequest(baseURL: baseURL, method: method, params: params, bearerToken: token)
        } catch let tErr as JetKVMTransportError {
            return .failure(RPCWireError(httpStatus: 400, rpcCode: nil, isTransportSecurityRejection: true, userMessage: tErr.localizedDescription))
        } catch {
            return .failure(RPCWireError(httpStatus: 400, rpcCode: -32700, userMessage: error.localizedDescription))
        }

        let first = await executeRPCRequest(req)
        if allowBusyRetry, case .failure(let err) = first, err.isBusyQueue, (err.retryAfterSeconds ?? 1) <= 2 {
            try? await Task.sleep(for: .milliseconds(Int.random(in: 320...520)))
            return await executeRPCRequest(req)
        }
        return first
    }

    private func executeRPCRequest(_ req: URLRequest) async -> Result<Any, RPCWireError> {
        do {
            let (data, resp) = try await urlSession.data(for: req)
            let httpResp = resp as? HTTPURLResponse
            let status = httpResp?.statusCode ?? 200
            let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
            if let errObj = json?["error"] as? [String: Any] {
                let code = (errObj["code"] as? NSNumber)?.intValue
                let retryAfter = parseRetryAfter(resp: httpResp, errObj: errObj)
                let msg = (errObj["data"] as? String) ?? (errObj["message"] as? String) ?? "HTTP \(status)"
                let wireErr = RPCWireError(httpStatus: status, rpcCode: code, retryAfterSeconds: retryAfter, userMessage: msg)
                if wireErr.isPersonControl {
                    cachedPersonControlUntil = Date().addingTimeInterval(5.0)
                }
                if wireErr.isBusyQueue, let sec = retryAfter {
                    busyBackoffUntil = Date().addingTimeInterval(Double(min(30, max(2, sec))))
                }
                return .failure(wireErr)
            }
            if status >= 400 {
                let retryAfter = parseRetryAfter(resp: httpResp, errObj: nil)
                return .failure(RPCWireError(httpStatus: status, rpcCode: nil, retryAfterSeconds: retryAfter, userMessage: "HTTP \(status)"))
            }
            busyBackoffUntil = nil
            return .success(json?["result"] ?? NSNull())
        } catch {
            return .failure(RPCWireError(httpStatus: 0, rpcCode: nil, userMessage: error.localizedDescription))
        }
    }

    private func detectTokenRole(token: String) async -> String? {
        guard let req = try? transport.buildMCPRequest(
            baseURL: baseURL,
            body: ["jsonrpc": "2.0", "id": 1, "method": "tools/list"],
            bearerToken: token
        ) else {
            return nil
        }
        guard let (data, resp) = try? await urlSession.data(for: req),
              (resp as? HTTPURLResponse)?.statusCode == 200,
              let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any],
              let result = json["result"] as? [String: Any],
              let tools = result["tools"] as? [[String: Any]] else {
            return nil
        }
        let names = Set(tools.compactMap { $0["name"] as? String })
        if names.contains("call_method") { return "Admin" }
        if names.contains("press_key") { return "Control" }
        if names.contains("screenshot") { return "View" }
        return nil
    }

    private func fetchDisplayCard(token: String, fallbackTitle: String) async -> DeskCardWidget? {
        guard let req = try? transport.buildDisplayCardGetRequest(baseURL: baseURL, bearerToken: token) else {
            return nil
        }
        guard let (data, resp) = try? await urlSession.data(for: req),
              (resp as? HTTPURLResponse)?.statusCode == 200,
              let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] else {
            return nil
        }
        return DeskCardWidget.fromDeviceCardEnvelope(json, fallbackTitle: fallbackTitle)
    }

    private func fetchHostStatus(token: String) async {
        guard let req = try? transport.buildMCPRequest(
            baseURL: baseURL,
            body: [
                "jsonrpc": "2.0",
                "id": 2,
                "method": "tools/call",
                "params": ["name": "host_status", "arguments": [:] as [String: Any]]
            ],
            bearerToken: token
        ) else {
            return
        }
        guard let (data, resp) = try? await urlSession.data(for: req),
              (resp as? HTTPURLResponse)?.statusCode == 200,
              let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any],
              let result = json["result"] as? [String: Any],
              let content = result["content"] as? [[String: Any]],
              let text = content.first?["text"] as? String,
              let innerData = text.data(using: .utf8),
              let inner = (try? JSONSerialization.jsonObject(with: innerData)) as? [String: Any] else {
            return
        }
        let snapObj = (inner["snapshot"] as? [String: Any]) ?? inner
        if let cpu = (snapObj["cpuPct"] as? NSNumber)?.doubleValue {
            cachedHostCpuPct = cpu
        }
        if let used = (snapObj["memUsedBytes"] as? NSNumber)?.doubleValue,
           let total = (snapObj["memTotalBytes"] as? NSNumber)?.doubleValue,
           total > 0 {
            cachedHostMemPct = max(0, min(100, Int((used / total * 100.0).rounded())))
        }
        cachedHostLoad1m = (snapObj["load1m"] as? NSNumber)?.doubleValue
        if let thermal = snapObj["thermal"] as? [String: Any] {
            cachedHostThermalState = (thermal["state"] as? NSNumber)?.intValue
        }
        if let power = snapObj["power"] as? [String: Any] {
            cachedHostOnAc = power["onAc"] as? Bool
            cachedHostBatteryPct = (power["batteryPct"] as? NSNumber)?.intValue
        }
        cachedHostSessionLocked = snapObj["sessionLocked"] as? Bool
        cachedHostSensitiveContext = snapObj["sensitiveContext"] as? Bool
    }

    private func fetchStorageMedia(token: String) async -> [LiveMediaItem] {
        var mountedFilename: String?
        var mountedSource: String = "Virtual Media"
        if case .success(let vmVal) = await callRPC(method: "getVirtualMediaState", params: nil, token: token),
           let vmDict = vmVal as? [String: Any] {
            let fn = (vmDict["filename"] as? String) ?? (vmDict["url"] as? String)
            if let fn, !fn.isEmpty {
                mountedFilename = fn
            }
            if let src = vmDict["source"] as? String, !src.isEmpty {
                mountedSource = src
            }
        }

        guard case .success(let listVal) = await callRPC(method: "listStorageFiles", params: nil, token: token),
              let dict = listVal as? [String: Any],
              let files = dict["files"] as? [[String: Any]] else {
            if let mountedFilename {
                return [LiveMediaItem(id: mountedFilename, filename: mountedFilename, size: "Mounted", source: mountedSource, mounted: true)]
            }
            return []
        }

        var items: [LiveMediaItem] = files.compactMap { f in
            guard let name = f["filename"] as? String else { return nil }
            let bytes = (f["size"] as? NSNumber)?.int64Value ?? 0
            let sizeStr = ByteCountFormatter.string(fromByteCount: bytes, countStyle: .file)
            return LiveMediaItem(
                id: name,
                filename: name,
                size: sizeStr,
                source: "TF Card",
                mounted: mountedFilename == name
            )
        }
        if let mountedFilename, !items.contains(where: { $0.filename == mountedFilename }) {
            items.insert(
                LiveMediaItem(id: mountedFilename, filename: mountedFilename, size: "Mounted", source: mountedSource, mounted: true),
                at: 0
            )
        }
        return items
    }

    private func fetchScreenshot(token: String, allowBusyRetry: Bool = false) async -> Result<DecodedScreenshot, RPCWireError> {
        let req: URLRequest
        do {
            req = try transport.buildScreenshotRequest(baseURL: baseURL, region: nil, bearerToken: token)
        } catch let tErr as JetKVMTransportError {
            return .failure(RPCWireError(httpStatus: 400, rpcCode: nil, isTransportSecurityRejection: true, userMessage: tErr.localizedDescription))
        } catch {
            return .failure(RPCWireError(httpStatus: 400, rpcCode: nil, userMessage: error.localizedDescription))
        }

        var attemptsLeft = allowBusyRetry ? 2 : 1
        while attemptsLeft > 0 {
            attemptsLeft -= 1
            do {
                let (data, resp) = try await urlSession.data(for: req)
                let httpResp = resp as? HTTPURLResponse
                let status = httpResp?.statusCode ?? 200
                let mime = httpResp?.value(forHTTPHeaderField: "Content-Type")?.lowercased() ?? ""
                if status == 200 && (mime.contains("image/jpeg") || (data.count > 4 && data[0] == 0xFF && data[1] == 0xD8)) {
                    busyBackoffUntil = nil
                    let dims = Self.decodeImageDimensions(data)
                    return .success(DecodedScreenshot(
                        dataURL: "data:image/jpeg;base64,\(data.base64EncodedString())",
                        width: dims.width,
                        height: dims.height
                    ))
                }
                let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
                let errObj = json?["error"] as? [String: Any]
                let code = (errObj?["code"] as? NSNumber)?.intValue
                let retryAfter = parseRetryAfter(resp: httpResp, errObj: errObj)
                let msg = (errObj?["data"] as? String) ?? (errObj?["message"] as? String) ?? "HTTP \(status)"
                let lowerMsg = msg.lowercased()
                let isRetryable503 = retryAfter != nil
                    || lowerMsg.contains("busy")
                    || lowerMsg.contains("wait")
                    || lowerMsg.contains("place")
                    || lowerMsg.contains("switching")
                    || lowerMsg.contains("connects")
                if status == 503 && attemptsLeft > 0 && isRetryable503 {
                    let delaySec = retryAfter.map(Double.init) ?? 0.35
                    let delayMs = Int(min(1.0, max(0.3, delaySec)) * 1000.0)
                    try? await Task.sleep(for: .milliseconds(delayMs))
                    continue
                }
                return .failure(RPCWireError(httpStatus: status, rpcCode: code, retryAfterSeconds: retryAfter, userMessage: msg))
            } catch {
                return .failure(RPCWireError(httpStatus: 0, rpcCode: nil, userMessage: error.localizedDescription))
            }
        }
        return .failure(RPCWireError(httpStatus: 503, rpcCode: nil, userMessage: "Busy"))
    }

    private func callMCPInputTool(
        name: String,
        arguments: [String: Any],
        token: String,
        timeoutOverride: TimeInterval? = nil
    ) async -> LiveActionOutcome {
        let body: [String: Any] = [
            "jsonrpc": "2.0",
            "id": 1,
            "method": "tools/call",
            "params": ["name": name, "arguments": arguments]
        ]
        let req: URLRequest
        do {
            req = try transport.buildMCPRequest(
                baseURL: baseURL,
                body: body,
                bearerToken: token,
                timeoutInterval: timeoutOverride
            )
        } catch {
            return LiveActionOutcome(ok: false, message: error.localizedDescription)
        }

        do {
            let (data, resp) = try await urlSession.data(for: req)
            let status = (resp as? HTTPURLResponse)?.statusCode ?? 200
            guard let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] else {
                return LiveActionOutcome(ok: false, message: "HTTP \(status)", personControlLocked: status == 409)
            }
            if let errObj = json["error"] as? [String: Any] {
                let code = (errObj["code"] as? NSNumber)?.intValue
                let msg = (errObj["message"] as? String) ?? "HTTP \(status)"
                let locked = status == 409 || code == -32005
                if locked { cachedPersonControlUntil = Date().addingTimeInterval(5.0) }
                return LiveActionOutcome(ok: false, message: locked ? "Operator active in Web UI (-32005) — wait 5s or release Take control" : msg, personControlLocked: locked)
            }
            guard let result = json["result"] as? [String: Any] else {
                return LiveActionOutcome(ok: false, message: "Empty response")
            }
            let isError = (result["isError"] as? Bool) ?? false
            let content = (result["content"] as? [[String: Any]]) ?? []
            let textPart = content.first(where: { ($0["type"] as? String) == "text" })?["text"] as? String
            var shotURL: String?
            var shotW: Int?
            var shotH: Int?
            if let imgPart = content.first(where: { ($0["type"] as? String) == "image" }),
               let b64 = imgPart["data"] as? String, !b64.isEmpty {
                shotURL = "data:image/jpeg;base64,\(b64)"
                if let raw = Data(base64Encoded: b64) {
                    let dims = Self.decodeImageDimensions(raw)
                    shotW = dims.width
                    shotH = dims.height
                    if let w = dims.width { cachedLastShotWidth = w }
                    if let h = dims.height { cachedLastShotHeight = h }
                }
            }
            if isError {
                let msg = textPart ?? "Action refused by JetKVM"
                let lower = msg.lowercased()
                let locked = status == 409 || lower.contains("-32005") || lower.contains("person") || lower.contains("has control")
                if locked { cachedPersonControlUntil = Date().addingTimeInterval(5.0) }
                return LiveActionOutcome(ok: false, message: msg, personControlLocked: locked)
            }
            return LiveActionOutcome(
                ok: true,
                message: textPart ?? "Completed",
                updatedScreenshotDataURL: shotURL,
                screenshotWidth: shotW,
                screenshotHeight: shotH,
                capturedAt: shotURL != nil ? Date() : nil
            )
        } catch {
            return LiveActionOutcome(ok: false, message: error.localizedDescription)
        }
    }
}
