import Foundation
import Security
import AppKit
import WebKit

// MARK: - Keychain & 1Password Reference Token Store

enum KeychainTokenStore {
    private static let service = "com.corbet.jetkvm.commandcenter.apitoken"

    static func saveToken(_ token: String, for host: String) -> Bool {
        let trimmed = token.trimmingCharacters(in: .whitespacesAndNewlines)
        let account = host.lowercased()
        deleteToken(for: account)
        guard !trimmed.isEmpty, let data = trimmed.data(using: .utf8) else {
            return false
        }
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account,
            kSecAttrAccessible as String: kSecAttrAccessibleAfterFirstUnlock,
            kSecValueData as String: data
        ]
        return SecItemAdd(query as CFDictionary, nil) == errSecSuccess
    }

    static func readToken(for host: String) -> String? {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: host.lowercased(),
            kSecReturnData as String: true,
            kSecMatchLimit as String: kSecMatchLimitOne
        ]
        var item: CFTypeRef?
        guard SecItemCopyMatching(query as CFDictionary, &item) == errSecSuccess,
              let data = item as? Data,
              let token = String(data: data, encoding: .utf8),
              !token.isEmpty else {
            return nil
        }
        return token
    }

    @discardableResult
    static func deleteToken(for host: String) -> Bool {
        let query: [String: Any] = [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: host.lowercased()
        ]
        let status = SecItemDelete(query as CFDictionary)
        return status == errSecSuccess || status == errSecItemNotFound
    }

    static func resolveOnePasswordReference(_ ref: String) async -> Result<String, Error> {
        await Task.detached(priority: .userInitiated) {
            let candidates = ["/opt/homebrew/bin/op", "/usr/local/bin/op"]
            guard let bin = candidates.first(where: { FileManager.default.isExecutableFile(atPath: $0) }) else {
                return .failure(NSError(domain: "1Password", code: 1, userInfo: [NSLocalizedDescriptionKey: "1Password CLI (op) not installed"]))
            }
            let proc = Process()
            proc.executableURL = URL(fileURLWithPath: bin)
            proc.arguments = ["read", "--no-newline", ref]
            let outPipe = Pipe()
            let errPipe = Pipe()
            proc.standardOutput = outPipe
            proc.standardError = errPipe
            do {
                try proc.run()
                proc.waitUntilExit()
                if proc.terminationStatus == 0 {
                    let data = outPipe.fileHandleForReading.readDataToEndOfFile()
                    let val = String(data: data, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
                    if !val.isEmpty { return .success(val) }
                }
                let errData = errPipe.fileHandleForReading.readDataToEndOfFile()
                let errMsg = String(data: errData, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines) ?? "op read failed"
                return .failure(NSError(domain: "1Password", code: Int(proc.terminationStatus), userInfo: [NSLocalizedDescriptionKey: errMsg]))
            } catch {
                return .failure(error)
            }
        }.value
    }
}

// MARK: - Tailscale Local CLI Discovery

struct DiscoveredTailscaleKVM: Equatable, Sendable {
    var id: String
    var defaultName: String
    var host: String
    var ip: String
    var macAddress: String?
    var model: String
    var online: Bool
    var directAddr: String?
    var relayCode: String?
    var pairedSSHHost: String
    var defaultScreen: String
    var magicDNSSuffix: String
}

enum TailscaleDiscovery {
    private struct RawStatus: Decodable {
        var MagicDNSSuffix: String?
        var Peer: [String: RawPeer]?
    }

    private struct RawPeer: Decodable {
        var HostName: String?
        var DNSName: String?
        var OS: String?
        var TailscaleIPs: [String]?
        var Online: Bool?
        var CurAddr: String?
        var Relay: String?
    }

    static func extractHardwareMAC(from hostname: String) -> String? {
        let lower = hostname.lowercased()
        guard lower.hasPrefix("jetkvm-"), lower.count >= 19 else { return nil }
        let hexPart = String(lower.dropFirst(7).prefix(12))
        guard hexPart.count == 12, hexPart.allSatisfy(\.isHexDigit) else { return nil }
        var pairs: [String] = []
        var idx = hexPart.startIndex
        for _ in 0..<6 {
            let next = hexPart.index(idx, offsetBy: 2)
            pairs.append(hexPart[idx..<next].uppercased())
            idx = next
        }
        return pairs.joined(separator: ":")
    }

    static func parseStatusJSON(_ data: Data) throws -> (suffix: String, kvms: [DiscoveredTailscaleKVM]) {
        let decoded = try JSONDecoder().decode(RawStatus.self, from: data)
        let suffix = decoded.MagicDNSSuffix ?? "ts.net"
        let peers = Array((decoded.Peer ?? [:]).values)

        struct NormalizedPeer {
            var hostName: String
            var dnsName: String
            var firstLabel: String
            var os: String
            var ipv4: String
            var online: Bool
            var curAddr: String
            var relay: String
        }

        let normalized: [NormalizedPeer] = peers.compactMap { p in
            let rawDNS = (p.DNSName ?? "").trimmingCharacters(in: CharacterSet(charactersIn: "."))
            guard !rawDNS.isEmpty else { return nil }
            let firstLabel = rawDNS.split(separator: ".").first.map(String.init) ?? rawDNS
            let ipv4 = (p.TailscaleIPs ?? []).first(where: { !$0.contains(":") }) ?? (p.TailscaleIPs?.first ?? "")
            return NormalizedPeer(
                hostName: p.HostName ?? firstLabel,
                dnsName: rawDNS,
                firstLabel: firstLabel,
                os: p.OS ?? "",
                ipv4: ipv4,
                online: p.Online ?? false,
                curAddr: p.CurAddr ?? "",
                relay: p.Relay ?? ""
            )
        }

        var hostByLabel: [String: NormalizedPeer] = [:]
        for p in normalized {
            hostByLabel[p.firstLabel.lowercased()] = p
        }

        var results: [DiscoveredTailscaleKVM] = []
        for p in normalized {
            let lowerHost = p.hostName.lowercased()
            let lowerLabel = p.firstLabel.lowercased()
            let isKVM = lowerHost.hasPrefix("jetkvm") || lowerLabel.hasSuffix("-kvm") || lowerLabel.hasPrefix("jetkvm")
            guard isKVM else { continue }

            let baseSlug: String
            if lowerLabel.hasSuffix("-kvm") {
                baseSlug = String(lowerLabel.dropLast(4))
            } else {
                baseSlug = lowerLabel
            }

            let paired = hostByLabel[baseSlug]
            let mac = extractHardwareMAC(from: p.hostName)
            let isMini = lowerHost.hasPrefix("jetkvm-") || p.os.isEmpty

            let defaultScreen: String
            let defaultSSH: String
            let friendlyName: String

            if let paired {
                friendlyName = paired.hostName
                let osLower = paired.os.lowercased()
                let nameLower = paired.hostName.lowercased()
                if osLower.contains("mac") || osLower.contains("darwin") || nameLower.contains("mac") {
                    defaultScreen = "mac"
                    defaultSSH = paired.dnsName
                } else if nameLower.contains("alexandria") || nameLower.contains("unraid") || nameLower.contains("nas") {
                    defaultScreen = "unraid"
                    defaultSSH = "root@\(paired.dnsName)"
                } else if osLower.contains("windows") {
                    defaultScreen = "windows"
                    defaultSSH = paired.dnsName
                } else if nameLower.contains("pve") || nameLower.contains("proxmox") {
                    defaultScreen = "server"
                    defaultSSH = "root@\(paired.dnsName)"
                } else {
                    defaultScreen = "linux"
                    defaultSSH = paired.dnsName
                }
            } else {
                friendlyName = baseSlug
                    .split(separator: "-")
                    .map { $0.capitalized }
                    .joined(separator: " ")
                if baseSlug.contains("mac") {
                    defaultScreen = "mac"
                } else if baseSlug.contains("alexandria") || baseSlug.contains("unraid") || baseSlug.contains("nas") {
                    defaultScreen = "unraid"
                } else {
                    defaultScreen = "linux"
                }
                defaultSSH = ""
            }

            results.append(DiscoveredTailscaleKVM(
                id: lowerLabel,
                defaultName: friendlyName.isEmpty ? p.firstLabel : friendlyName,
                host: p.dnsName,
                ip: p.ipv4,
                macAddress: mac,
                model: isMini ? "JetKVM Mini" : "JetKVM",
                online: p.online,
                directAddr: p.curAddr.isEmpty ? nil : p.curAddr,
                relayCode: p.relay.isEmpty ? nil : p.relay,
                pairedSSHHost: defaultSSH,
                defaultScreen: defaultScreen,
                magicDNSSuffix: suffix
            ))
        }

        results.sort { a, b in
            if a.online != b.online { return a.online && !b.online }
            return a.defaultName.localizedCaseInsensitiveCompare(b.defaultName) == .orderedAscending
        }
        return (suffix, results)
    }

    static func fetchLiveStatus() async throws -> (suffix: String, kvms: [DiscoveredTailscaleKVM]) {
        try await Task.detached(priority: .utility) {
            let candidates = [
                "/usr/local/bin/tailscale",
                "/opt/homebrew/bin/tailscale",
                "/Applications/Tailscale.app/Contents/MacOS/Tailscale"
            ]
            guard let bin = candidates.first(where: { FileManager.default.isExecutableFile(atPath: $0) }) else {
                throw NSError(domain: "Tailscale", code: 1, userInfo: [NSLocalizedDescriptionKey: "Tailscale CLI not found"])
            }
            let proc = Process()
            proc.executableURL = URL(fileURLWithPath: bin)
            proc.arguments = ["status", "--json"]
            let out = Pipe()
            proc.standardOutput = out
            proc.standardError = Pipe()
            try proc.run()
            let data = out.fileHandleForReading.readDataToEndOfFile()
            proc.waitUntilExit()
            guard proc.terminationStatus == 0, !data.isEmpty else {
                throw NSError(domain: "Tailscale", code: Int(proc.terminationStatus), userInfo: [NSLocalizedDescriptionKey: "Tailscale status command failed"])
            }
            return try parseStatusJSON(data)
        }.value
    }
}

// MARK: - Serialized Per-Device JetKVM Mini Client
// JetKVM Mini runs one API call at a time with queue depth 2 (docs/api.md).
// Isolating all HTTP/RPC/MCP traffic for a single device inside one Swift actor prevents 503 queue overflows.

struct LiveDevicePollSnapshot: Sendable {
    var latencyMs: Int?
    var videoReady: Bool = false
    var streamingViewers: Int = 0
    var resolutionLabel: String?
    var fps: Int?
    var guestOS: String?
    var usbState: String?
    var firmware: String?
    var sku: String?
    var keyboardLayout: String?
    var lanIP: String?
    var ipv6Address: String?
    var networkInterface: String?
    var deviceID: String?
    var macAddress: String?
    var wifiConnected: Bool = false
    var wifiSSID: String?
    var wifiRSSI: Int?
    var wifiHotspotActive: Bool = false
    var wifiHotspotSSID: String?
    var wifiHotspotStations: Int = 0
    var cloudConnected: Bool = false
    var cloudDomain: String?
    var displayRotation: String = "270"
    var backlightBrightness: Int = 35
    var backlightDimAfter: Int = 0
    var backlightOffAfter: Int = 0
    var usbDebuggingActive: Bool = false
    var tailscaleOnlyEnabled: Bool = false
    var jigglerEnabled: Bool = false
    var wolDevices: [LiveWOLDevice] = []
    var tokenRole: String?
    var osServicesConnected: Bool = false
    var osServicesVersion: String?
    var osServicesVideoActive: Bool = false
    var osServicesVideoEnabledSetting: Bool = false
    var osServicesCaptureDisplay: String?
    var osServicesAvailableDisplays: [String] = []
    var guestClipboardReady: Bool = false
    var guestTerminalReady: Bool = false
    var media: [LiveMediaItem]?
    var screenshotDataURL: String?
    var screenshotCapturedAt: Date?
    var fault: String?
    var authError: String?
}

struct LiveActionOutcome: Sendable {
    var ok: Bool
    var message: String
    var updatedScreenshotDataURL: String?
    var capturedAt: Date?
}

actor JetKVMDeviceSession {
    let host: String
    private var baseURL: URL
    private let urlSession: URLSession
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
    private var cachedDisplayRotation: String = "270"
    private var cachedBacklightBrightness: Int = 35
    private var cachedBacklightDimAfter: Int = 0
    private var cachedBacklightOffAfter: Int = 0
    private var cachedUsbDebuggingActive: Bool = false
    private var cachedTailscaleOnly: Bool = false
    private var cachedJigglerEnabled: Bool = false
    private var cachedWOLDevices: [LiveWOLDevice] = []
    private var cachedOsVideoEnabledSetting: Bool = false
    private var cachedOsCaptureDisplay: String?
    private var cachedMedia: [LiveMediaItem] = []
    private var lastMediaRefresh: Date = .distantPast

    init(host: String, explicitBaseURL: URL? = nil) {
        self.host = host
        // JetKVM Mini disables local TLS ("tls": false in device_contract.c) and encrypts HTTP inside the WireGuard/Tailscale tunnel.
        if let explicitBaseURL {
            self.baseURL = explicitBaseURL
        } else {
            self.baseURL = URL(string: "http://\(host)")!
        }
        let cfg = URLSessionConfiguration.ephemeral
        cfg.timeoutIntervalForRequest = 11.0
        cfg.timeoutIntervalForResource = 14.0
        cfg.httpMaximumConnectionsPerHost = 1
        self.urlSession = URLSession(configuration: cfg)
    }

    func currentBaseURLString() -> String {
        baseURL.absoluteString
    }

    func invalidateStaticCache() {
        cachedTokenHash = nil
        cachedRole = nil
        lastMediaRefresh = .distantPast
    }

    func poll(token: String, includeScreenshot: Bool, forceMetadata: Bool = false) async -> LiveDevicePollSnapshot {
        var snap = LiveDevicePollSnapshot()
        let tokenHash = token.hashValue
        if cachedTokenHash != tokenHash {
            cachedTokenHash = tokenHash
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
            cachedDisplayRotation = "270"
            cachedBacklightBrightness = 35
            cachedBacklightDimAfter = 0
            cachedBacklightOffAfter = 0
            cachedUsbDebuggingActive = false
            cachedTailscaleOnly = false
            cachedJigglerEnabled = false
            cachedWOLDevices = []
            cachedOsVideoEnabledSetting = false
            cachedOsCaptureDisplay = nil
            cachedMedia = []
            lastMediaRefresh = .distantPast
        }

        // 1. When screenshots are requested, call GET /api/screenshot first because the Mini auto-sleeps video capture
        // 30s after idle and wakes capture on /api/screenshot (docs/api.md), ensuring getVideoState reads live dimensions.
        var screenshotSucceeded = false
        var screenshotError: RPCWireError?
        if includeScreenshot {
            let shotStart = ContinuousClock.now
            let shotResult = await fetchScreenshot(token: token)
            let shotElapsed = shotStart.duration(to: ContinuousClock.now)
            let shotMs = Int(shotElapsed.components.seconds * 1000 + shotElapsed.components.attoseconds / 1_000_000_000_000_000)
            snap.latencyMs = max(1, shotMs)
            switch shotResult {
            case .success(let dataURL):
                snap.screenshotDataURL = dataURL
                snap.screenshotCapturedAt = Date()
                snap.fault = nil
                screenshotSucceeded = true
            case .failure(let err):
                screenshotError = err
                if err.httpStatus == 401 || err.httpStatus == 403 || err.httpStatus == 0 {
                    applyError(err, into: &snap)
                    return snap
                }
            }
        }

        // 2. Fast telemetry call: getVideoState (measures lightweight JSON-RPC RTT)
        let start = ContinuousClock.now
        let videoResp = await callRPC(method: "getVideoState", params: nil, token: token)
        let elapsed = start.duration(to: ContinuousClock.now)
        let ms = Int(elapsed.components.seconds * 1000 + elapsed.components.attoseconds / 1_000_000_000_000_000)
        snap.latencyMs = max(1, ms)

        switch videoResp {
        case .failure(let err):
            if !screenshotSucceeded {
                applyError(err, into: &snap)
                return snap
            }
        case .success(let resultObj):
            if let dict = resultObj as? [String: Any] {
                let ready = (dict["ready"] as? Bool) ?? false
                snap.videoReady = ready || screenshotSucceeded
                snap.streamingViewers = (dict["streaming"] as? NSNumber)?.intValue ?? 0
                let w = (dict["width"] as? NSNumber)?.intValue ?? 0
                let h = (dict["height"] as? NSNumber)?.intValue ?? 0
                if w > 0 && h > 0 {
                    snap.resolutionLabel = "\(w) × \(h)"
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
                    snap.osServicesVideoActive = (osObj["video"] as? Bool) ?? false
                    if let sender = osObj["sender"] as? [String: Any] {
                        snap.osServicesVersion = sender["version"] as? String
                        if let displays = sender["displays"] as? [String] {
                            snap.osServicesAvailableDisplays = displays
                        }
                    }
                }
                if !ready && !screenshotSucceeded {
                    snap.fault = "No HDMI"
                }
            }
        }

        if !screenshotSucceeded, let screenshotError {
            applyError(screenshotError, into: &snap)
        }

        // 3. USB state (View role)
        if case .success(let usbVal) = await callRPC(method: "getUSBState", params: nil, token: token),
           let usbStr = usbVal as? String {
            snap.usbState = usbStr
        }

        // 4. Static / periodic metadata (role via /api/mcp tools/list, firmware, layout, TF card storage)
        let needsMeta = forceMetadata || cachedRole == nil || Date().timeIntervalSince(lastMediaRefresh) > 15
        if needsMeta {
            if cachedRole == nil {
                cachedRole = await detectTokenRole(token: token)
            }
            if cachedFirmware == nil {
                if case .success(let verVal) = await callRPC(method: "getLocalVersion", params: nil, token: token),
                   let dict = verVal as? [String: Any] {
                    cachedFirmware = (dict["appVersion"] as? String) ?? (dict["systemVersion"] as? String)
                    cachedSKU = dict["sku"] as? String
                }
            }
            if cachedDeviceID == nil {
                if case .success(let idVal) = await callRPC(method: "getDeviceID", params: nil, token: token),
                   let idStr = idVal as? String {
                    cachedDeviceID = idStr
                }
            }
            if cachedKeyboardLayout == nil {
                if case .success(let layVal) = await callRPC(method: "getKeyboardLayout", params: nil, token: token),
                   let layStr = layVal as? String {
                    cachedKeyboardLayout = layStr
                }
            }
            if case .success(let jigVal) = await callRPC(method: "getJigglerState", params: nil, token: token),
               let jigBool = jigVal as? Bool {
                cachedJigglerEnabled = jigBool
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
                    if let ipv4, !ipv4.isEmpty {
                        cachedLanIP = ipv4
                    }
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
                        cachedWifiRSSI = (wDict["rssi"] as? NSNumber)?.intValue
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
                    cachedBacklightBrightness = (bDict["max_brightness"] as? NSNumber)?.intValue ?? 35
                    cachedBacklightDimAfter = (bDict["dim_after"] as? NSNumber)?.intValue ?? 0
                    cachedBacklightOffAfter = (bDict["off_after"] as? NSNumber)?.intValue ?? 0
                }
                if case .success(let dbgVal) = await callRPC(method: "getUsbDebuggingState", params: nil, token: token),
                   let dDict = dbgVal as? [String: Any] {
                    cachedUsbDebuggingActive = (dDict["active"] as? Bool) ?? ((dDict["enabled"] as? Bool) ?? false)
                }
                if case .success(let tsVal) = await callRPC(method: "getTailscaleOnlyAccess", params: nil, token: token),
                   let tDict = tsVal as? [String: Any] {
                    cachedTailscaleOnly = (tDict["enabled"] as? Bool) ?? false
                }
                if snap.osServicesConnected,
                   case .success(let osSetVal) = await callRPC(method: "getOsServicesSettings", params: nil, token: token),
                   let osDict = osSetVal as? [String: Any] {
                    cachedOsVideoEnabledSetting = (osDict["video_enabled"] as? Bool) ?? false
                    cachedOsCaptureDisplay = osDict["capture_display"] as? String
                }
            }
            cachedMedia = await fetchStorageMedia(token: token)
            lastMediaRefresh = Date()
        }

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
        snap.wolDevices = cachedWOLDevices
        snap.osServicesVideoEnabledSetting = cachedOsVideoEnabledSetting
        snap.osServicesCaptureDisplay = cachedOsCaptureDisplay
        snap.media = cachedMedia

        return snap
    }

    func pressShortcut(keys: String, token: String) async -> LiveActionOutcome {
        await callMCPInputTool(name: "press_key", arguments: ["keys": keys], token: token)
    }

    func typeText(_ text: String, token: String) async -> LiveActionOutcome {
        await callMCPInputTool(name: "type_text", arguments: ["text": text], token: token)
    }

    func wakeHost(token: String) async -> LiveActionOutcome {
        let res = await callMCPInputTool(name: "power", arguments: ["action": "wake"], token: token)
        if res.ok { return res }
        switch await callRPC(method: "wakeHost", params: nil, token: token) {
        case .success:
            return LiveActionOutcome(ok: true, message: "Sent USB wake signal", updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }

    func toggleStorageMedia(filename: String, mount: Bool, token: String) async -> LiveActionOutcome {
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
            return LiveActionOutcome(ok: true, message: (mount ? "Mounted " : "Ejected ") + filename, updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }

    func updatePhysicalDisplayRotation(rotation: String, token: String) async -> LiveActionOutcome {
        // rpc_display_settings.c requires double-nested params: {"params": {"rotation": "0"|"90"|"180"|"270"}}.
        switch await callRPC(method: "setDisplayRotation", params: ["params": ["rotation": rotation]], token: token) {
        case .success:
            cachedDisplayRotation = rotation
            lastMediaRefresh = .distantPast
            return LiveActionOutcome(ok: true, message: "Rotated physical display to \(rotation)°", updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }

    func updatePhysicalBacklight(maxBrightness: Int, token: String) async -> LiveActionOutcome {
        let clamped = max(0, min(255, maxBrightness))
        let inner: [String: Any] = [
            "max_brightness": clamped,
            "dim_after": cachedBacklightDimAfter,
            "off_after": cachedBacklightOffAfter
        ]
        switch await callRPC(method: "setBacklightSettings", params: ["params": inner], token: token) {
        case .success:
            cachedBacklightBrightness = clamped
            lastMediaRefresh = .distantPast
            let label = clamped == 0 ? "Turned off physical display backlight" : "Set physical display brightness to \(clamped)/255"
            return LiveActionOutcome(ok: true, message: label, updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }

    func setJiggler(enabled: Bool, token: String) async -> LiveActionOutcome {
        switch await callRPC(method: "setJigglerState", params: ["enabled": enabled], token: token) {
        case .success:
            cachedJigglerEnabled = enabled
            lastMediaRefresh = .distantPast
            return LiveActionOutcome(ok: true, message: enabled ? "Enabled USB mouse jiggler" : "Disabled USB mouse jiggler", updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }

    func sendWakeOnLan(macAddress: String, broadcastIP: String?, token: String) async -> LiveActionOutcome {
        var params: [String: Any] = ["macAddress": macAddress]
        if let broadcastIP, !broadcastIP.isEmpty {
            params["broadcastIP"] = broadcastIP
        }
        switch await callRPC(method: "sendWOLMagicPacket", params: params, token: token) {
        case .success:
            return LiveActionOutcome(ok: true, message: "Sent Wake-on-LAN magic packet to \(macAddress)", updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }

    func fetchRegionScreenshotDataURL(x: Int, y: Int, width: Int, height: Int, token: String) async -> (ok: Bool, dataURLOrError: String) {
        var comps = URLComponents(url: baseURL.appendingPathComponent("api/screenshot"), resolvingAgainstBaseURL: false)!
        comps.queryItems = [URLQueryItem(name: "region", value: "\(max(0, x)),\(max(0, y)),\(max(32, width)),\(max(32, height))")]
        var req = URLRequest(url: comps.url!)
        req.httpMethod = "GET"
        req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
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

    func clickRemoteScreen(x: Int, y: Int, rightClick: Bool, doubleClick: Bool, token: String) async -> LiveActionOutcome {
        var args: [String: Any] = [
            "x": max(0, x),
            "y": max(0, y),
            "button": rightClick ? "right" : "left"
        ]
        if doubleClick { args["double"] = true }
        return await callMCPInputTool(name: "click", arguments: args, token: token)
    }

    func updateOsServicesVideo(displayId: String?, enabled: Bool, token: String) async -> LiveActionOutcome {
        var settings: [String: Any] = ["video_enabled": enabled]
        if let displayId, !displayId.isEmpty {
            settings["capture_display"] = displayId
        }
        lastMediaRefresh = .distantPast
        switch await callRPC(method: "setOsServicesSettings", params: ["settings": settings], token: token) {
        case .success:
            cachedOsVideoEnabledSetting = enabled
            if let displayId, !displayId.isEmpty { cachedOsCaptureDisplay = displayId }
            let msg = enabled ? "OS Services capture set to Display \(displayId ?? "default")" : "Switched video source to physical HDMI"
            return LiveActionOutcome(ok: true, message: msg, updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }

    func executeGuestTerminal(input: String, token: String) async -> LiveActionOutcome {
        await callMCPInputTool(name: "terminal", arguments: ["input": input], token: token)
    }

    func pushGuestClipboard(text: String, token: String) async -> LiveActionOutcome {
        switch await callRPC(method: "guestClipboardSet", params: ["text": text], token: token) {
        case .success(let obj):
            let status = (obj as? [String: Any])?["status"] as? String ?? "ok"
            if status == "ok" {
                return LiveActionOutcome(ok: true, message: "Copied \(text.count) chars to host clipboard via OS Services", updatedScreenshotDataURL: nil, capturedAt: nil)
            }
            return LiveActionOutcome(ok: false, message: "Host clipboard returned \(status)", updatedScreenshotDataURL: nil, capturedAt: nil)
        case .failure(let err):
            return LiveActionOutcome(ok: false, message: err.userMessage, updatedScreenshotDataURL: nil, capturedAt: nil)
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
        "tailscale": ["getTailscaleStatus", "getTailscaleConfig", "getTailscaleControlURL", "getTailscaleOnlyAccess"],
        "mqtt": ["getMqttStatus", "getMqttSettings"],
        "access": ["getTLSState", "getExtraHostnames", "getLocalAuthSessionTimeout", "getCloudState"],
        "advanced": ["getDevChannelState", "getUpdateApiUrl", "getUsbEmulationState", "getUsbDebuggingState", "getVideoLogStatus", "getDevModeState", "getSSHKeyState", "getLocalLoopbackOnly", "getDefaultLogLevel"]
    ]

    static let allowedRPCReadMethods: Set<String> = {
        var all = Set(categoryRPCReads.values.flatMap { $0 })
        all.formUnion(["getUpdateStatus", "checkUpdateComponents", "isUpdatePending", "getPublicIPAddresses", "scanWifiNetworks", "checkMountUrl", "testMqttConnection", "testTfCardOut", "getKeyboardLayoutData", "ping"])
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
        "setTailscaleConfig", "setTailscaleControlURL", "setTailscaleOnlyAccess", "logoutTailscale",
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

    func dragRemoteScreen(x1: Int, y1: Int, x2: Int, y2: Int, token: String) async -> LiveActionOutcome {
        let args: [String: Any] = ["x1": max(0, x1), "y1": max(0, y1), "x2": max(0, x2), "y2": max(0, y2)]
        return await callMCPInputTool(name: "drag", arguments: args, token: token)
    }

    func scrollRemoteScreen(x: Int, y: Int, dx: Int, dy: Int, token: String) async -> LiveActionOutcome {
        var args: [String: Any] = ["x": max(0, x), "y": max(0, y)]
        if dx != 0 { args["dx"] = dx }
        if dy != 0 { args["dy"] = dy }
        return await callMCPInputTool(name: "scroll", arguments: args, token: token)
    }

    private func localHTTPRequest(method: String, path: String, jsonBody: [String: Any]? = nil, cookie: String? = nil) async -> (status: Int, headers: [AnyHashable: Any], json: [String: Any]?, error: String?) {
        let clean = path.hasPrefix("/") ? String(path.dropFirst()) : path
        var req = URLRequest(url: baseURL.appendingPathComponent(clean))
        req.httpMethod = method
        req.setValue(baseURL.absoluteString.trimmingCharacters(in: CharacterSet(charactersIn: "/")), forHTTPHeaderField: "Origin")
        if let cookie { req.setValue(cookie, forHTTPHeaderField: "Cookie") }
        if let jsonBody {
            req.setValue("application/json", forHTTPHeaderField: "Content-Type")
            req.httpBody = try? JSONSerialization.data(withJSONObject: jsonBody)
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

    private func probeLocalAuth() async -> [String: Any] {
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
        if op == "status" {
            return ["ok": true, "localAuth": await probeLocalAuth(), "message": "Loaded local auth state"]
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
                return ["ok": true, "localAuth": await probeLocalAuth(), "message": "Completed initial device setup"]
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
            return ["ok": true, "localAuth": await probeLocalAuth(), "message": okMsg]
        }
        let msg = (res.json?["error"] as? String) ?? res.error ?? "HTTP \(res.status)"
        return ["ok": false, "message": msg]
    }

    func loadSettingsCategory(category: String, token: String?) async -> [String: Any] {
        let methods = Self.categoryRPCReads[category] ?? []
        var values: [String: Any] = [:]
        var errors: [String: String] = [:]
        if category == "access" {
            values["localAuth"] = await probeLocalAuth()
        }
        guard let token, !token.isEmpty else {
            errors["auth"] = "Configure an API token in General settings to read on-device RPC settings."
            return ["category": category, "values": values, "errors": errors]
        }
        for method in methods {
            if (method == "getWifiSettings" || method == "getWifiAccessPoint") && cachedSKU == "jetkvm-mini-ethernet" {
                continue
            }
            switch await callRPC(method: method, params: nil, token: token) {
            case .success(let val):
                values[method] = Self.sanitizeRPCValue(method: method, value: val)
            case .failure(let err):
                errors[method] = err.userMessage
            }
        }
        return ["category": category, "values": values, "errors": errors]
    }

    func invokeAllowedRPC(method: String, params: [String: Any]?, token: String) async -> (ok: Bool, result: Any?, message: String, isWrite: Bool) {
        let isRead = Self.allowedRPCReadMethods.contains(method)
        let isWrite = Self.allowedRPCWriteMethods.contains(method)
        if !isRead && !isWrite {
            return (false, nil, "Method \(method) is not permitted over /api/rpc", false)
        }
        switch await callRPC(method: method, params: params, token: token) {
        case .success(let val):
            if isWrite { lastMediaRefresh = .distantPast }
            return (true, Self.sanitizeRPCValue(method: method, value: val), "Applied", isWrite)
        case .failure(let err):
            return (false, nil, err.userMessage, isWrite)
        }
    }

    func pullGuestClipboard(token: String) async -> (ok: Bool, value: String) {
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

    // MARK: - Internal Wire Helpers

    private struct RPCWireError: Error {
        var httpStatus: Int
        var rpcCode: Int?
        var userMessage: String
    }

    private func applyError(_ err: RPCWireError, into snap: inout LiveDevicePollSnapshot) {
        if err.httpStatus == 401 || err.rpcCode == -32001 {
            snap.fault = "Token invalid"
            snap.authError = err.userMessage
        } else if err.httpStatus == 403 || err.rpcCode == -32004 || err.rpcCode == -32002 {
            snap.fault = "API off"
            snap.authError = err.userMessage
        } else if err.httpStatus == 503 {
            let lower = err.userMessage.lowercased()
            if lower.contains("busy") || lower.contains("wait") || lower.contains("place") {
                snap.fault = "Busy"
            } else {
                snap.fault = "No HDMI"
            }
        } else if err.httpStatus == 0 {
            snap.fault = "Offline"
        } else {
            snap.fault = "No HDMI"
        }
    }

    private func callRPC(method: String, params: [String: Any]?, token: String) async -> Result<Any, RPCWireError> {
        var req = URLRequest(url: baseURL.appendingPathComponent("api/rpc"))
        req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")

        var body: [String: Any] = ["jsonrpc": "2.0", "id": 1, "method": method]
        if let params { body["params"] = params }
        guard let encoded = try? JSONSerialization.data(withJSONObject: body) else {
            return .failure(RPCWireError(httpStatus: 400, rpcCode: -32700, userMessage: "Invalid request encoding"))
        }
        req.httpBody = encoded

        do {
            let (data, resp) = try await urlSession.data(for: req)
            let status = (resp as? HTTPURLResponse)?.statusCode ?? 200
            let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
            if let errObj = json?["error"] as? [String: Any] {
                let code = (errObj["code"] as? NSNumber)?.intValue
                let msg = (errObj["data"] as? String) ?? (errObj["message"] as? String) ?? "HTTP \(status)"
                return .failure(RPCWireError(httpStatus: status, rpcCode: code, userMessage: msg))
            }
            if status >= 400 {
                return .failure(RPCWireError(httpStatus: status, rpcCode: nil, userMessage: "HTTP \(status)"))
            }
            return .success(json?["result"] ?? NSNull())
        } catch {
            return .failure(RPCWireError(httpStatus: 0, rpcCode: nil, userMessage: error.localizedDescription))
        }
    }

    private func detectTokenRole(token: String) async -> String? {
        var req = URLRequest(url: baseURL.appendingPathComponent("api/mcp"))
        req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
        let body: [String: Any] = ["jsonrpc": "2.0", "id": 1, "method": "tools/list"]
        req.httpBody = try? JSONSerialization.data(withJSONObject: body)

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

    private func fetchStorageMedia(token: String) async -> [LiveMediaItem] {
        var mountedFilename: String?
        if case .success(let vmVal) = await callRPC(method: "getVirtualMediaState", params: nil, token: token),
           let vmDict = vmVal as? [String: Any] {
            mountedFilename = (vmDict["filename"] as? String) ?? (vmDict["url"] as? String)
        }

        guard case .success(let listVal) = await callRPC(method: "listStorageFiles", params: nil, token: token),
              let dict = listVal as? [String: Any],
              let files = dict["files"] as? [[String: Any]] else {
            if let mountedFilename {
                return [LiveMediaItem(id: mountedFilename, filename: mountedFilename, size: "Mounted", source: "Virtual Media", mounted: true)]
            }
            return []
        }

        return files.compactMap { f in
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
    }

    private func fetchScreenshot(token: String) async -> Result<String, RPCWireError> {
        var req = URLRequest(url: baseURL.appendingPathComponent("api/screenshot"))
        req.httpMethod = "GET"
        req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")

        do {
            let (data, resp) = try await urlSession.data(for: req)
            let status = (resp as? HTTPURLResponse)?.statusCode ?? 200
            let mime = (resp as? HTTPURLResponse)?.value(forHTTPHeaderField: "Content-Type")?.lowercased() ?? ""
            if status == 200 && (mime.contains("image/jpeg") || (data.count > 4 && data[0] == 0xFF && data[1] == 0xD8)) {
                return .success("data:image/jpeg;base64,\(data.base64EncodedString())")
            }
            let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
            let errObj = json?["error"] as? [String: Any]
            let code = (errObj?["code"] as? NSNumber)?.intValue
            let msg = (errObj?["data"] as? String) ?? (errObj?["message"] as? String) ?? "HTTP \(status)"
            return .failure(RPCWireError(httpStatus: status, rpcCode: code, userMessage: msg))
        } catch {
            return .failure(RPCWireError(httpStatus: 0, rpcCode: nil, userMessage: error.localizedDescription))
        }
    }

    private func callMCPInputTool(name: String, arguments: [String: Any], token: String) async -> LiveActionOutcome {
        var req = URLRequest(url: baseURL.appendingPathComponent("api/mcp"))
        req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue("Bearer \(token)", forHTTPHeaderField: "Authorization")
        let body: [String: Any] = [
            "jsonrpc": "2.0",
            "id": 1,
            "method": "tools/call",
            "params": ["name": name, "arguments": arguments]
        ]
        req.httpBody = try? JSONSerialization.data(withJSONObject: body)

        do {
            let (data, resp) = try await urlSession.data(for: req)
            let status = (resp as? HTTPURLResponse)?.statusCode ?? 200
            guard let json = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] else {
                return LiveActionOutcome(ok: false, message: "HTTP \(status)", updatedScreenshotDataURL: nil, capturedAt: nil)
            }
            if let errObj = json["error"] as? [String: Any] {
                let msg = (errObj["message"] as? String) ?? "HTTP \(status)"
                return LiveActionOutcome(ok: false, message: msg, updatedScreenshotDataURL: nil, capturedAt: nil)
            }
            guard let result = json["result"] as? [String: Any] else {
                return LiveActionOutcome(ok: false, message: "Empty response", updatedScreenshotDataURL: nil, capturedAt: nil)
            }
            let isError = (result["isError"] as? Bool) ?? false
            let content = (result["content"] as? [[String: Any]]) ?? []
            let textPart = content.first(where: { ($0["type"] as? String) == "text" })?["text"] as? String
            var shotURL: String?
            if let imgPart = content.first(where: { ($0["type"] as? String) == "image" }),
               let b64 = imgPart["data"] as? String, !b64.isEmpty {
                shotURL = "data:image/jpeg;base64,\(b64)"
            }
            if isError {
                return LiveActionOutcome(ok: false, message: textPart ?? "Action refused by JetKVM", updatedScreenshotDataURL: nil, capturedAt: nil)
            }
            return LiveActionOutcome(
                ok: true,
                message: textPart ?? "Completed",
                updatedScreenshotDataURL: shotURL,
                capturedAt: shotURL != nil ? Date() : nil
            )
        } catch {
            return LiveActionOutcome(ok: false, message: error.localizedDescription, updatedScreenshotDataURL: nil, capturedAt: nil)
        }
    }
}

// MARK: - Live Native WebRTC Window (Direct Interactive Session to JetKVM Mini)

@MainActor
final class LiveWebRTCWindowManager {
    static let shared = LiveWebRTCWindowManager()
    private var windows: [String: NSWindow] = [:]

    func openInteractiveSession(id: String, name: String, baseURLString: String) {
        guard let url = URL(string: baseURLString) else { return }
        if let existing = windows[id], existing.isVisible {
            existing.makeKeyAndOrderFront(nil)
            NSApplication.shared.activate(ignoringOtherApps: true)
            return
        }
        let cfg = WKWebViewConfiguration()
        cfg.websiteDataStore = .default()
        cfg.mediaTypesRequiringUserActionForPlayback = []
        let wv = WKWebView(frame: NSRect(x: 0, y: 0, width: 1180, height: 740), configuration: cfg)
        wv.load(URLRequest(url: url))

        let win = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 1180, height: 740),
            styleMask: [.titled, .closable, .miniaturizable, .resizable],
            backing: .buffered,
            defer: false
        )
        win.title = "\(name) — Live JetKVM WebRTC (\(url.host ?? baseURLString))"
        win.contentView = wv
        win.minSize = NSSize(width: 720, height: 480)
        win.center()
        win.isReleasedWhenClosed = false
        win.makeKeyAndOrderFront(nil)
        NSApplication.shared.activate(ignoringOtherApps: true)
        windows[id] = win
    }
}

// MARK: - MainActor Live Fleet Coordinator

@MainActor
final class LiveFleetCoordinator: ObservableObject {
    static let shared = LiveFleetCoordinator()

    private let overridesDefaultsKey = "com.corbet.jetkvm.commandcenter.deviceOverrides"
    private let manualDefaultsKey = "com.corbet.jetkvm.commandcenter.manualDevices"

    @Published private(set) var devices: [LiveDeviceUIModel] = []
    @Published private(set) var tailnetSuffix: String = "ts.net"
    @Published var isLiveModeActive: Bool = false
    @Published var isPollingPaused: Bool = false

    private var discovered: [DiscoveredTailscaleKVM] = []
    private var manualEntries: [ManualLiveDeviceEntry] = []
    private var overrides: [String: LiveDeviceOverride] = [:]
    private var resolvedOpTokens: [String: String] = [:]
    private var pollSnapshots: [String: LiveDevicePollSnapshot] = [:]
    private var sessions: [String: JetKVMDeviceSession] = [:]
    private var lcdPages: [String: Int] = [:]
    private var listeners: [UUID: (([LiveDeviceUIModel], String) -> Void)] = [:]
    private var pollTask: Task<Void, Never>?
    private var inFlightRefreshTask: Task<Void, Never>?
    private var visibleSurfaceCount = 0

    private var keyWindowObserver: NSObjectProtocol?

    private init() {
        loadPersistedConfig()
        keyWindowObserver = NotificationCenter.default.addObserver(
            forName: NSWindow.didBecomeKeyNotification,
            object: nil,
            queue: .main
        ) { [weak self] note in
            guard let win = note.object as? NSWindow, win.frame.height >= 200 else { return }
            Task { @MainActor [weak self] in
                guard let self, self.isLiveModeActive, !self.isPollingPaused else { return }
                await self.refreshNow(includeScreenshots: true, forceMetadata: false)
            }
        }
    }

    func addListener(_ handler: @escaping ([LiveDeviceUIModel], String) -> Void) -> UUID {
        let id = UUID()
        listeners[id] = handler
        if !devices.isEmpty {
            handler(devices, tailnetSuffix)
        }
        return id
    }

    func removeListener(_ id: UUID) {
        listeners.removeValue(forKey: id)
    }

    func setSurfaceVisible(_ visible: Bool) {
        if visible {
            visibleSurfaceCount += 1
            if isLiveModeActive && !isPollingPaused {
                Task { await refreshNow(includeScreenshots: true, forceMetadata: false) }
            }
        } else {
            visibleSurfaceCount = max(0, visibleSurfaceCount - 1)
        }
    }

    func activateLiveMode() {
        isLiveModeActive = true
        ensurePollLoopRunning()
        Task { await refreshNow(includeScreenshots: true, forceMetadata: true) }
    }

    func deactivateLiveMode() {
        isLiveModeActive = false
    }

    func setPollingPaused(_ paused: Bool) {
        isPollingPaused = paused
        if !paused && isLiveModeActive {
            Task { await refreshNow(includeScreenshots: true, forceMetadata: false) }
        }
    }

    func cycleLCDPage(deviceId: String) {
        lcdPages[deviceId] = ((lcdPages[deviceId] ?? 0) + 1) % 3
        rebuildProjectedModels()
    }

    func saveDeviceSettings(
        deviceId: String,
        name: String?,
        ssh: String?,
        screen: String?,
        model: String?,
        rawTokenOrOpRef: String?
    ) async -> String {
        guard let current = devices.first(where: { $0.id == deviceId }) else {
            return "Device not found"
        }
        var ov = overrides[deviceId] ?? LiveDeviceOverride()
        if let name, !name.trimmingCharacters(in: .whitespaces).isEmpty { ov.name = name.trimmingCharacters(in: .whitespaces) }
        if let ssh { ov.ssh = ssh.trimmingCharacters(in: .whitespaces) }
        if let screen, !screen.isEmpty { ov.screen = screen }
        if let model, !model.isEmpty { ov.model = model }

        var statusNote = "Saved settings for \(ov.name ?? current.name)"

        if let tokenInput = rawTokenOrOpRef?.trimmingCharacters(in: .whitespacesAndNewlines), !tokenInput.isEmpty {
            if tokenInput.hasPrefix("op://") {
                ov.opTokenRef = tokenInput
                KeychainTokenStore.deleteToken(for: current.host)
                switch await KeychainTokenStore.resolveOnePasswordReference(tokenInput) {
                case .success(let resolved):
                    resolvedOpTokens[current.host.lowercased()] = resolved
                    statusNote = "Connected 1Password token reference for \(ov.name ?? current.name)"
                case .failure(let err):
                    statusNote = "Saved op:// ref, but op read failed: \(err.localizedDescription)"
                }
            } else {
                ov.opTokenRef = nil
                resolvedOpTokens.removeValue(forKey: current.host.lowercased())
                if KeychainTokenStore.saveToken(tokenInput, for: current.host) {
                    statusNote = "API token saved to macOS Keychain for \(ov.name ?? current.name)"
                } else {
                    statusNote = "Keychain write failed for \(current.host)"
                }
            }
            if let sess = sessions[current.host] {
                await sess.invalidateStaticCache()
            }
        }

        overrides[deviceId] = ov
        persistConfig()
        rebuildProjectedModels()
        await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: true)
        return statusNote
    }

    func clearDeviceToken(deviceId: String) async -> String {
        guard let current = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        KeychainTokenStore.deleteToken(for: current.host)
        resolvedOpTokens.removeValue(forKey: current.host.lowercased())
        var ov = overrides[deviceId] ?? LiveDeviceOverride()
        ov.opTokenRef = nil
        overrides[deviceId] = ov
        pollSnapshots.removeValue(forKey: deviceId)
        if let sess = sessions[current.host] {
            await sess.invalidateStaticCache()
        }
        persistConfig()
        rebuildProjectedModels()
        return "Removed API token from Keychain for \(current.name)"
    }

    func addManualDevice(name: String, hostOrURL: String, screen: String, model: String, ssh: String, token: String?) async -> String {
        var cleanedHost = hostOrURL.trimmingCharacters(in: .whitespacesAndNewlines)
        if let parsed = URL(string: cleanedHost), let h = parsed.host {
            cleanedHost = parsed.port != nil ? "\(h):\(parsed.port!)" : h
        }
        cleanedHost = cleanedHost.trimmingCharacters(in: CharacterSet(charactersIn: "/"))
        guard !cleanedHost.isEmpty else { return "Enter a valid Tailscale hostname or IP" }

        let slug = cleanedHost.split(separator: ".").first.map(String.init)?.lowercased() ?? UUID().uuidString
        let entry = ManualLiveDeviceEntry(
            id: slug,
            name: name.isEmpty ? slug : name,
            host: cleanedHost,
            ip: cleanedHost,
            screen: screen,
            model: model,
            ssh: ssh
        )
        manualEntries.removeAll(where: { $0.id == slug || $0.host.caseInsensitiveCompare(cleanedHost) == .orderedSame })
        manualEntries.append(entry)
        if let token = token?.trimmingCharacters(in: .whitespacesAndNewlines), !token.isEmpty {
            if token.hasPrefix("op://") {
                var ov = overrides[slug] ?? LiveDeviceOverride()
                ov.opTokenRef = token
                overrides[slug] = ov
            } else {
                _ = KeychainTokenStore.saveToken(token, for: cleanedHost)
            }
        }
        persistConfig()
        rebuildProjectedModels()
        await refreshNow(onlyDeviceId: slug, includeScreenshots: true, forceMetadata: true)
        return "Added \(entry.name) (\(cleanedHost))"
    }

    func performShortcut(deviceId: String, label: String, keys: String) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.pressShortcut(keys: keys, token: token)
        if let shot = outcome.updatedScreenshotDataURL {
            var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            snap.screenshotDataURL = shot
            snap.screenshotCapturedAt = outcome.capturedAt ?? Date()
            snap.fault = nil
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        } else if outcome.ok {
            Task { await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: false) }
        }
        return outcome.ok ? "Sent \(label) to \(dev.name)" : "\(dev.name): \(outcome.message)"
    }

    func performTypeText(deviceId: String, text: String) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.typeText(text, token: token)
        if let shot = outcome.updatedScreenshotDataURL {
            var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            snap.screenshotDataURL = shot
            snap.screenshotCapturedAt = outcome.capturedAt ?? Date()
            snap.fault = nil
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        }
        return outcome.ok ? "Typed \(text.count) characters on \(dev.name)" : "\(dev.name): \(outcome.message)"
    }

    func performWake(deviceId: String) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.wakeHost(token: token)
        if let shot = outcome.updatedScreenshotDataURL {
            var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            snap.screenshotDataURL = shot
            snap.screenshotCapturedAt = outcome.capturedAt ?? Date()
            snap.videoReady = true
            snap.fault = nil
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        } else {
            Task {
                try? await Task.sleep(for: .milliseconds(900))
                await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: false)
            }
        }
        return outcome.ok ? "Sent USB wake pulse to \(dev.name)" : "\(dev.name): \(outcome.message)"
    }

    func performToggleMedia(deviceId: String, filename: String, mount: Bool) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.toggleStorageMedia(filename: filename, mount: mount, token: token)
        await refreshNow(onlyDeviceId: deviceId, includeScreenshots: false, forceMetadata: true)
        return outcome.message
    }

    func performSetPhysicalRotation(deviceId: String, rotation: String) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure an Admin API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.updatePhysicalDisplayRotation(rotation: rotation, token: token)
        await refreshNow(onlyDeviceId: deviceId, includeScreenshots: false, forceMetadata: true)
        return "\(dev.name): \(outcome.message)"
    }

    func performSetPhysicalBacklight(deviceId: String, brightness: Int) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure an Admin API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.updatePhysicalBacklight(maxBrightness: brightness, token: token)
        await refreshNow(onlyDeviceId: deviceId, includeScreenshots: false, forceMetadata: true)
        return "\(dev.name): \(outcome.message)"
    }

    func performSetJiggler(deviceId: String, enabled: Bool) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.setJiggler(enabled: enabled, token: token)
        await refreshNow(onlyDeviceId: deviceId, includeScreenshots: false, forceMetadata: true)
        return "\(dev.name): \(outcome.message)"
    }

    func performSendWOL(deviceId: String, macAddress: String, broadcastIP: String?) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.sendWakeOnLan(macAddress: macAddress, broadcastIP: broadcastIP, token: token)
        return "\(dev.name): \(outcome.message)"
    }

    func performRegionZoom(deviceId: String, x: Int, y: Int, width: Int, height: Int) async -> (ok: Bool, dataURLOrError: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return (false, "API token required")
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        return await session.fetchRegionScreenshotDataURL(x: x, y: y, width: width, height: height, token: token)
    }

    func performRemoteClick(deviceId: String, x: Int, y: Int, rightClick: Bool, doubleClick: Bool) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.clickRemoteScreen(x: x, y: y, rightClick: rightClick, doubleClick: doubleClick, token: token)
        if let shot = outcome.updatedScreenshotDataURL {
            var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            snap.screenshotDataURL = shot
            snap.screenshotCapturedAt = outcome.capturedAt ?? Date()
            snap.fault = nil
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        }
        return outcome.ok ? "Clicked (\(x), \(y)) on \(dev.name)" : "\(dev.name): \(outcome.message)"
    }

    func performSetOsServicesDisplay(deviceId: String, displayId: String?, enabled: Bool) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure an Admin API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.updateOsServicesVideo(displayId: displayId, enabled: enabled, token: token)
        if outcome.ok {
            try? await Task.sleep(for: .milliseconds(700))
            await refreshNow(onlyDeviceId: deviceId, includeScreenshots: true, forceMetadata: true)
        }
        return "\(dev.name): \(outcome.message)"
    }

    func performGuestTerminal(deviceId: String, command: String) async -> (ok: Bool, output: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return (false, "API token required")
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let payload = command.isEmpty ? "" : (command.hasSuffix("\n") ? command : command + "\n")
        let outcome = await session.executeGuestTerminal(input: payload, token: token)
        return (outcome.ok, outcome.message)
    }

    func performPushGuestClipboard(deviceId: String, text: String) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.pushGuestClipboard(text: text, token: token)
        return "\(dev.name): \(outcome.message)"
    }

    func performRemoteDrag(deviceId: String, x1: Int, y1: Int, x2: Int, y2: Int) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.dragRemoteScreen(x1: x1, y1: y1, x2: x2, y2: y2, token: token)
        if let shot = outcome.updatedScreenshotDataURL {
            var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            snap.screenshotDataURL = shot
            snap.screenshotCapturedAt = outcome.capturedAt ?? Date()
            snap.fault = nil
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        }
        return outcome.ok ? "Dragged on \(dev.name)" : "\(dev.name): \(outcome.message)"
    }

    func performRemoteScroll(deviceId: String, x: Int, y: Int, dx: Int, dy: Int) async -> String {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return "Device not found" }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return "Configure a Control API token in Settings first"
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let outcome = await session.scrollRemoteScreen(x: x, y: y, dx: dx, dy: dy, token: token)
        if let shot = outcome.updatedScreenshotDataURL {
            var snap = pollSnapshots[deviceId] ?? LiveDevicePollSnapshot()
            snap.screenshotDataURL = shot
            snap.screenshotCapturedAt = outcome.capturedAt ?? Date()
            snap.fault = nil
            pollSnapshots[deviceId] = snap
            rebuildProjectedModels()
        }
        return outcome.ok ? "" : "\(dev.name): \(outcome.message)"
    }

    func performLoadCategory(deviceId: String, category: String) async -> String? {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return nil }
        let token = await activeToken(for: dev.host, deviceId: deviceId)
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        var payload = await session.loadSettingsCategory(category: category, token: token)
        payload["id"] = deviceId
        guard let data = try? JSONSerialization.data(withJSONObject: payload),
              let json = String(data: data, encoding: .utf8) else { return nil }
        return json
    }

    func performCallRPC(deviceId: String, method: String, params: [String: Any]?, label: String, refreshCategory: String) async -> (rpcJSON: String?, settingsJSON: String?, notice: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (nil, nil, "Device not found") }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return (nil, nil, "Configure an API token in Settings first")
        }
        let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
        let res = await session.invokeAllowedRPC(method: method, params: params, token: token)
        if res.ok && res.isWrite && method != "reboot" && method != "factoryReset" {
            await refreshNow(onlyDeviceId: deviceId, includeScreenshots: false, forceMetadata: true)
        }
        let replyObj: [String: Any] = [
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

    func performPullGuestClipboard(deviceId: String) async -> (ok: Bool, textOrError: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return (false, "Device not found") }
        guard let token = await activeToken(for: dev.host, deviceId: deviceId) else {
            return (false, "Configure a Control API token in Settings first")
        }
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
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return }
        let cleanPath = path.hasPrefix("/") ? String(path.dropFirst()) : path
        let target = cleanPath.isEmpty ? dev.baseURL : "\(dev.baseURL)/\(cleanPath)"
        if let url = URL(string: target) {
            NSWorkspace.shared.open(url)
        }
    }

    func openNativeWebRTCConsole(deviceId: String) {
        guard let dev = devices.first(where: { $0.id == deviceId }) else { return }
        LiveWebRTCWindowManager.shared.openInteractiveSession(id: dev.id, name: dev.name, baseURLString: dev.baseURL)
    }

    func launchSSHInTerminal(sshTarget: String) -> Bool {
        let trimmed = sshTarget.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return false }
        let allowed = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_@:")
        guard trimmed.unicodeScalars.allSatisfy({ allowed.contains($0) }) else { return false }
        if let sshURL = URL(string: "ssh://\(trimmed)"), NSWorkspace.shared.open(sshURL) {
            return true
        }
        return false
    }

    // MARK: - Discovery & Polling Loop

    private func ensurePollLoopRunning() {
        guard pollTask == nil else { return }
        pollTask = Task { [weak self] in
            var tick = 0
            while !Task.isCancelled {
                try? await Task.sleep(for: .milliseconds(4500))
                guard let self else { return }
                if !self.isLiveModeActive { continue }
                tick += 1
                let surfaceOpen = NSApp.windows.contains(where: { $0.isVisible && $0.frame.height >= 200 })
                if surfaceOpen && !self.isPollingPaused {
                    await self.refreshNow(includeScreenshots: true, forceMetadata: tick % 6 == 0)
                } else if tick % 4 == 0 {
                    // Closed menu bar: update zero-frame Tailscale online state only so the menu bar badge stays accurate.
                    await self.refreshTailscaleOnly()
                } else {
                    self.rebuildProjectedModels()
                }
            }
        }
    }

    func refreshTailscaleOnly() async {
        if let (suffix, found) = try? await TailscaleDiscovery.fetchLiveStatus() {
            self.tailnetSuffix = suffix
            self.discovered = found
            rebuildProjectedModels()
        }
    }

    func refreshNow(onlyDeviceId: String? = nil, includeScreenshots: Bool = true, forceMetadata: Bool = false) async {
        if let existing = inFlightRefreshTask, onlyDeviceId == nil {
            await existing.value
            return
        }
        let task = Task { @MainActor in
            await self.performRefreshBody(onlyDeviceId: onlyDeviceId, includeScreenshots: includeScreenshots, forceMetadata: forceMetadata)
        }
        if onlyDeviceId == nil {
            inFlightRefreshTask = task
        }
        await task.value
        if onlyDeviceId == nil {
            inFlightRefreshTask = nil
        }
    }

    private func performRefreshBody(onlyDeviceId: String?, includeScreenshots: Bool, forceMetadata: Bool) async {
        if onlyDeviceId == nil, let (suffix, found) = try? await TailscaleDiscovery.fetchLiveStatus() {
            self.tailnetSuffix = suffix
            self.discovered = found
        }
        rebuildProjectedModels()

        let targets = devices.filter { d in
            if let onlyDeviceId, d.id != onlyDeviceId { return false }
            return d.fault != "Offline"
        }

        await withTaskGroup(of: (String, LiveDevicePollSnapshot?).self) { group in
            for dev in targets {
                guard let token = await activeToken(for: dev.host, deviceId: dev.id) else {
                    continue
                }
                let session = sessionFor(host: dev.host, baseURLString: dev.baseURL)
                group.addTask {
                    let snap = await session.poll(token: token, includeScreenshot: includeScreenshots, forceMetadata: forceMetadata)
                    return (dev.id, snap)
                }
            }
            for await (id, snap) in group {
                if let snap {
                    var merged = snap
                    if merged.screenshotDataURL == nil, let prev = pollSnapshots[id] {
                        merged.screenshotDataURL = prev.screenshotDataURL
                        merged.screenshotCapturedAt = prev.screenshotCapturedAt
                    }
                    pollSnapshots[id] = merged
                }
            }
        }
        rebuildProjectedModels()
    }

    private func sessionFor(host: String, baseURLString: String) -> JetKVMDeviceSession {
        if let existing = sessions[host] { return existing }
        let created = JetKVMDeviceSession(host: host, explicitBaseURL: URL(string: baseURLString))
        sessions[host] = created
        return created
    }

    private func activeToken(for host: String, deviceId: String) async -> String? {
        if let kc = KeychainTokenStore.readToken(for: host) {
            return kc
        }
        if let opRef = overrides[deviceId]?.opTokenRef, !opRef.isEmpty {
            if let cached = resolvedOpTokens[host.lowercased()] {
                return cached
            }
            if case .success(let val) = await KeychainTokenStore.resolveOnePasswordReference(opRef) {
                resolvedOpTokens[host.lowercased()] = val
                return val
            }
        }
        return nil
    }

    private func rebuildProjectedModels() {
        let now = Date()
        var built: [LiveDeviceUIModel] = []
        var seenHosts = Set<String>()

        for item in discovered {
            seenHosts.insert(item.host.lowercased())
            built.append(projectDevice(
                id: item.id,
                defaultName: item.defaultName,
                host: item.host,
                ip: item.ip,
                defaultMAC: item.macAddress,
                defaultModel: item.model,
                online: item.online,
                directAddr: item.directAddr,
                relayCode: item.relayCode,
                defaultSSH: item.pairedSSHHost,
                defaultScreen: item.defaultScreen,
                now: now
            ))
        }

        for m in manualEntries where !seenHosts.contains(m.host.lowercased()) {
            built.append(projectDevice(
                id: m.id,
                defaultName: m.name,
                host: m.host,
                ip: m.ip,
                defaultMAC: nil,
                defaultModel: m.model,
                online: true,
                directAddr: nil,
                relayCode: nil,
                defaultSSH: m.ssh,
                defaultScreen: m.screen,
                now: now
            ))
        }

        self.devices = built
        for listener in listeners.values {
            listener(built, tailnetSuffix)
        }
    }

    private func projectDevice(
        id: String,
        defaultName: String,
        host: String,
        ip: String,
        defaultMAC: String?,
        defaultModel: String,
        online: Bool,
        directAddr: String?,
        relayCode: String?,
        defaultSSH: String,
        defaultScreen: String,
        now: Date
    ) -> LiveDeviceUIModel {
        let ov = overrides[id]
        let kcTokenExists = KeychainTokenStore.readToken(for: host) != nil
        let opRef = ov?.opTokenRef
        let hasToken = kcTokenExists || (opRef != nil && !(opRef?.isEmpty ?? true))
        let tokenSource = kcTokenExists ? "Keychain" : (opRef != nil ? "1Password" : nil)

        let snap = pollSnapshots[id]
        let model = ov?.model ?? defaultModel
        let baseScheme = (model == "JetKVM Mini" || host.hasSuffix(".ts.net") || host.hasPrefix("100.")) ? "http" : "https"
        let baseURL = "\(baseScheme)://\(host)"

        var screen = ov?.screen ?? defaultScreen
        if ov?.screen == nil, let guestOS = snap?.guestOS {
            if guestOS == "macos" { screen = "mac" }
            else if guestOS == "windows" { screen = "windows" }
        }

        let isRelay = online && directAddr == nil && relayCode != nil
        let fault: String?
        if !online {
            fault = "Offline"
        } else if !hasToken {
            fault = "Needs token"
        } else {
            fault = snap?.fault
        }

        let ageSeconds: Int?
        let capturedMs: Double?
        if let cap = snap?.screenshotCapturedAt {
            ageSeconds = max(0, Int(now.timeIntervalSince(cap).rounded()))
            capturedMs = cap.timeIntervalSince1970 * 1000.0
        } else {
            ageSeconds = nil
            capturedMs = nil
        }

        var ladder: [LiveLadderTier] = []
        if !online {
            ladder.append(LiveLadderTier(id: "ts-down", tier: "Tailscale WireGuard", endpoint: ip, state: "Failed", detail: "Peer offline in tailnet"))
        } else if let directAddr {
            let rttText = snap?.latencyMs.map { "\($0) ms HTTP RTT" } ?? "Direct UDP active"
            ladder.append(LiveLadderTier(id: "ts-direct", tier: "Tailscale Direct UDP", endpoint: directAddr, state: "Selected", detail: rttText))
            if let relayCode {
                ladder.append(LiveLadderTier(id: "ts-derp", tier: "Tailscale DERP (\(relayCode))", endpoint: "derp-\(relayCode)", state: "Standby", detail: "Fallback relay ready"))
            }
        } else {
            let code = relayCode ?? "derp"
            ladder.append(LiveLadderTier(id: "ts-direct", tier: "Tailscale Direct UDP", endpoint: ip, state: "Skipped", detail: "No direct UDP path"))
            ladder.append(LiveLadderTier(id: "ts-derp", tier: "Tailscale DERP (\(code))", endpoint: "derp-\(code)", state: "Selected", detail: snap?.latencyMs.map { "\($0) ms relayed" } ?? "Relayed"))
        }
        ladder.append(LiveLadderTier(
            id: "api-http",
            tier: "JetKVM API (\(baseScheme.uppercased()))",
            endpoint: "\(host)/api/rpc",
            state: hasToken && fault != "Token invalid" && fault != "API off" ? "Selected" : (hasToken ? "Failed" : "Standby"),
            detail: hasToken ? (snap?.tokenRole.map { "\($0) token authenticated" } ?? (snap?.authError ?? "Authenticated")) : "Awaiting API token"
        ))

        if let lanIP = snap?.lanIP, !lanIP.isEmpty {
            let iface = snap?.networkInterface.map { " (\($0))" } ?? ""
            ladder.append(LiveLadderTier(
                id: "lan-ip",
                tier: "Local LAN\(iface)",
                endpoint: lanIP,
                state: "Standby",
                detail: "Physical Mini display IP"
            ))
        }

        return LiveDeviceUIModel(
            id: id,
            name: ov?.name ?? defaultName,
            screen: screen,
            age: ageSeconds,
            capturedAtMs: capturedMs,
            liveImage: snap?.screenshotDataURL,
            model: model,
            ip: ip,
            lanIP: snap?.lanIP ?? ip,
            ipv6Address: snap?.ipv6Address,
            networkInterface: snap?.networkInterface,
            sku: snap?.sku,
            deviceID: snap?.deviceID,
            macAddress: snap?.macAddress ?? defaultMAC,
            wifiConnected: snap?.wifiConnected ?? false,
            wifiSSID: snap?.wifiSSID,
            wifiRSSI: snap?.wifiRSSI,
            wifiHotspotActive: snap?.wifiHotspotActive ?? false,
            wifiHotspotSSID: snap?.wifiHotspotSSID,
            wifiHotspotStations: snap?.wifiHotspotStations ?? 0,
            cloudConnected: snap?.cloudConnected ?? false,
            cloudDomain: snap?.cloudDomain,
            displayRotation: snap?.displayRotation ?? "270",
            backlightBrightness: snap?.backlightBrightness ?? 35,
            backlightDimAfter: snap?.backlightDimAfter ?? 0,
            backlightOffAfter: snap?.backlightOffAfter ?? 0,
            usbDebuggingActive: snap?.usbDebuggingActive ?? false,
            tailscaleOnlyEnabled: snap?.tailscaleOnlyEnabled ?? false,
            jigglerEnabled: snap?.jigglerEnabled ?? false,
            wolDevices: snap?.wolDevices ?? [],
            host: host,
            baseURL: baseURL,
            ssh: ov?.ssh ?? defaultSSH,
            latency: snap?.latencyMs,
            relay: isRelay,
            relayCode: relayCode,
            layout: snap?.keyboardLayout ?? "en-US",
            quality: "Auto",
            resolutionLabel: snap?.resolutionLabel,
            fps: snap?.fps,
            streamingViewers: snap?.streamingViewers,
            usbState: snap?.usbState,
            firmware: snap?.firmware,
            osServicesConnected: snap?.osServicesConnected ?? false,
            osServicesVersion: snap?.osServicesVersion,
            osServicesVideoActive: snap?.osServicesVideoActive ?? false,
            osServicesVideoEnabledSetting: snap?.osServicesVideoEnabledSetting ?? false,
            osServicesCaptureDisplay: snap?.osServicesCaptureDisplay,
            osServicesAvailableDisplays: snap?.osServicesAvailableDisplays ?? [],
            guestClipboardReady: snap?.guestClipboardReady ?? false,
            guestTerminalReady: snap?.guestTerminalReady ?? false,
            tokenConfigured: hasToken,
            tokenSource: tokenSource,
            tokenRole: snap?.tokenRole,
            authError: snap?.authError,
            fault: fault,
            lcdPage: lcdPages[id] ?? 0,
            media: snap?.media ?? [],
            ladder: ladder,
            isLive: true
        )
    }

    private struct SharedConfigFile: Codable {
        var overrides: [String: LiveDeviceOverride]
        var manualEntries: [ManualLiveDeviceEntry]
    }

    private var sharedConfigURL: URL {
        FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent(".config/jetkvm-command-center/config.json")
    }

    private func loadPersistedConfig() {
        if let fileData = try? Data(contentsOf: sharedConfigURL),
           let shared = try? JSONDecoder().decode(SharedConfigFile.self, from: fileData) {
            overrides = shared.overrides
            manualEntries = shared.manualEntries
            return
        }
        let ud = UserDefaults.standard
        if let data = ud.data(forKey: overridesDefaultsKey),
           let decoded = try? JSONDecoder().decode([String: LiveDeviceOverride].self, from: data) {
            overrides = decoded
        }
        if let data = ud.data(forKey: manualDefaultsKey),
           let decoded = try? JSONDecoder().decode([ManualLiveDeviceEntry].self, from: data) {
            manualEntries = decoded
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
        let dir = sharedConfigURL.deletingLastPathComponent()
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let fileData = try? encoder.encode(SharedConfigFile(overrides: overrides, manualEntries: manualEntries)) {
            try? fileData.write(to: sharedConfigURL, options: .atomic)
            try? FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: sharedConfigURL.path)
        }
    }
}
