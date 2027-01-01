import Foundation
import AppKit

enum JetKVMTransportError: LocalizedError, Equatable {
    case liveNetworkDisabledInDemoMode
    case insecureCleartextRejected(URL)
    case invalidRequestEncoding

    var errorDescription: String? {
        switch self {
        case .liveNetworkDisabledInDemoMode:
            return "Live network requests are disabled in Demo Mode"
        case .insecureCleartextRejected(let url):
            return "Refused cleartext HTTP outside Tailscale (\(url.host ?? "host")) — use Tailscale or https://"
        case .invalidRequestEncoding:
            return "Invalid JSON-RPC request payload"
        }
    }
}

struct JetKVMLiveTransportAdapter: Sendable {
    static let userAgent = "JetKVMCommandCenter/2.2 (macOS)"
    static let clientAgentID = "jetkvm-command-center"
    static let zeroedHIDKeyReport: [Int] = [0, 0, 0, 0, 0, 0]
    let isLiveNetworkEnabled: Bool

    init(isLiveNetworkEnabled: Bool = false) {
        self.isLiveNetworkEnabled = isLiveNetworkEnabled
    }

    private func validateTransportSecurity(for baseURL: URL) throws {
        guard isLiveNetworkEnabled else {
            throw JetKVMTransportError.liveNetworkDisabledInDemoMode
        }
        let scheme = baseURL.scheme?.lowercased() ?? ""
        let host = baseURL.host ?? ""
        let trusted = scheme == "https" || (scheme == "http" && JetKVMHostValidator.isTrustedTailscaleHost(host))
        guard trusted else {
            throw JetKVMTransportError.insecureCleartextRejected(baseURL)
        }
    }

    func buildRPCRequest(
        baseURL: URL,
        method: String,
        params: [String: Any]? = nil,
        bearerToken: String
    ) throws -> URLRequest {
        try validateTransportSecurity(for: baseURL)
        var req = URLRequest(url: baseURL.appendingPathComponent("api/rpc"))
        req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue("Bearer \(bearerToken)", forHTTPHeaderField: "Authorization")
        req.setValue(Self.userAgent, forHTTPHeaderField: "User-Agent")
        req.setValue(Self.clientAgentID, forHTTPHeaderField: "X-JetKVM-Agent")
        var body: [String: Any] = ["jsonrpc": "2.0", "id": 1, "method": method]
        if let params { body["params"] = params }
        guard JSONSerialization.isValidJSONObject(body),
              let encoded = try? JSONSerialization.data(withJSONObject: body) else {
            throw JetKVMTransportError.invalidRequestEncoding
        }
        req.httpBody = encoded
        return req
    }

    func buildScreenshotRequest(
        baseURL: URL,
        region: CGRect? = nil,
        bearerToken: String
    ) throws -> URLRequest {
        try validateTransportSecurity(for: baseURL)
        guard var comps = URLComponents(url: baseURL.appendingPathComponent("api/screenshot"), resolvingAgainstBaseURL: false) else {
            throw JetKVMTransportError.invalidRequestEncoding
        }
        if let r = region {
            comps.queryItems = [
                URLQueryItem(name: "region", value: "\(Int(r.origin.x)),\(Int(r.origin.y)),\(Int(r.size.width)),\(Int(r.size.height))")
            ]
        }
        guard let url = comps.url else {
            throw JetKVMTransportError.invalidRequestEncoding
        }
        var req = URLRequest(url: url)
        req.httpMethod = "GET"
        req.cachePolicy = .reloadIgnoringLocalCacheData
        req.setValue("no-cache", forHTTPHeaderField: "Cache-Control")
        req.setValue("Bearer \(bearerToken)", forHTTPHeaderField: "Authorization")
        req.setValue(Self.userAgent, forHTTPHeaderField: "User-Agent")
        req.setValue(Self.clientAgentID, forHTTPHeaderField: "X-JetKVM-Agent")
        return req
    }

    func buildMCPRequest(
        baseURL: URL,
        body: [String: Any],
        bearerToken: String,
        timeoutInterval: TimeInterval? = nil
    ) throws -> URLRequest {
        try validateTransportSecurity(for: baseURL)
        var req = URLRequest(url: baseURL.appendingPathComponent("api/mcp"))
        req.httpMethod = "POST"
        if let timeoutInterval {
            req.timeoutInterval = timeoutInterval
        }
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue("Bearer \(bearerToken)", forHTTPHeaderField: "Authorization")
        req.setValue(Self.userAgent, forHTTPHeaderField: "User-Agent")
        req.setValue(Self.clientAgentID, forHTTPHeaderField: "X-JetKVM-Agent")
        guard JSONSerialization.isValidJSONObject(body),
              let encoded = try? JSONSerialization.data(withJSONObject: body) else {
            throw JetKVMTransportError.invalidRequestEncoding
        }
        req.httpBody = encoded
        return req
    }

    func buildLocalHTTPRequest(
        baseURL: URL,
        method: String,
        path: String,
        jsonBody: [String: Any]? = nil,
        cookie: String? = nil
    ) throws -> URLRequest {
        try validateTransportSecurity(for: baseURL)
        let clean = path.hasPrefix("/") ? String(path.dropFirst()) : path
        var req = URLRequest(url: baseURL.appendingPathComponent(clean))
        req.httpMethod = method
        req.setValue(Self.userAgent, forHTTPHeaderField: "User-Agent")
        req.setValue(baseURL.absoluteString.trimmingCharacters(in: CharacterSet(charactersIn: "/")), forHTTPHeaderField: "Origin")
        if let cookie {
            req.setValue(cookie, forHTTPHeaderField: "Cookie")
        }
        if let jsonBody {
            req.setValue("application/json", forHTTPHeaderField: "Content-Type")
            guard JSONSerialization.isValidJSONObject(jsonBody),
                  let encoded = try? JSONSerialization.data(withJSONObject: jsonBody) else {
                throw JetKVMTransportError.invalidRequestEncoding
            }
            req.httpBody = encoded
        }
        return req
    }

    func buildDisplayCardRequest(
        baseURL: URL,
        cardPayload: [String: Any],
        bearerToken: String
    ) throws -> URLRequest {
        try validateTransportSecurity(for: baseURL)
        var req = URLRequest(url: baseURL.appendingPathComponent("api/display/card"))
        req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue("Bearer \(bearerToken)", forHTTPHeaderField: "Authorization")
        req.setValue(Self.userAgent, forHTTPHeaderField: "User-Agent")
        req.setValue(Self.clientAgentID, forHTTPHeaderField: "X-JetKVM-Agent")
        let activate = (cardPayload["activate"] as? Bool) ?? true
        req.setValue(activate ? "1" : "0", forHTTPHeaderField: "X-Display-Activate")
        guard JSONSerialization.isValidJSONObject(cardPayload),
              let encoded = try? JSONSerialization.data(withJSONObject: cardPayload) else {
            throw JetKVMTransportError.invalidRequestEncoding
        }
        req.httpBody = encoded
        return req
    }
}

enum PureSwiftSelfTests {
    static func run() throws {
        let calm = PureMenuBarRules.deriveBadge(
            from: MenuBarStatusState(totalDevices: 4, onlineDevices: 4, faultCount: 0, activePersonViewers: 0, activeMCPSessions: 2, mode: .demo(.ideal))
        )
        guard !calm.isAlert, calm.symbolName == "eye", calm.titleText == "2 MCP" else {
            throw NSError(domain: "SelfTest", code: 1, userInfo: [NSLocalizedDescriptionKey: "Expected 2 MCP eye badge, got \(calm)"])
        }

        let personOnly = PureMenuBarRules.deriveBadge(
            from: MenuBarStatusState(totalDevices: 2, onlineDevices: 2, faultCount: 0, activePersonViewers: 1, activeMCPSessions: 0, mode: .liveConfigured(endpointCount: 2))
        )
        guard !personOnly.isAlert, personOnly.symbolName == "eye.fill", personOnly.titleText == "1 viewing" else {
            throw NSError(domain: "SelfTest", code: 15, userInfo: [NSLocalizedDescriptionKey: "Expected 1 viewing eye.fill badge, got \(personOnly)"])
        }

        let combinedViewers = PureMenuBarRules.deriveBadge(
            from: MenuBarStatusState(totalDevices: 4, onlineDevices: 4, faultCount: 0, activePersonViewers: 1, activeMCPSessions: 2, mode: .demo(.ideal))
        )
        guard !combinedViewers.isAlert, combinedViewers.symbolName == "eye.fill", combinedViewers.titleText == "1 · 2 MCP" else {
            throw NSError(domain: "SelfTest", code: 16, userInfo: [NSLocalizedDescriptionKey: "Expected 1 · 2 MCP badge, got \(combinedViewers)"])
        }

        let alert = PureMenuBarRules.deriveBadge(
            from: MenuBarStatusState(totalDevices: 8, onlineDevices: 7, faultCount: 3, activePersonViewers: 2, activeMCPSessions: 2, mode: .demo(.edge))
        )
        guard alert.isAlert, alert.titleText == "3 issues" else {
            throw NSError(domain: "SelfTest", code: 2, userInfo: [NSLocalizedDescriptionKey: "Expected 3 issues alert badge, got \(alert)"])
        }

        let empty = PureMenuBarRules.deriveBadge(
            from: MenuBarStatusState(totalDevices: 0, onlineDevices: 0, faultCount: 0, activeMCPSessions: 0, mode: .demo(.empty))
        )
        guard !empty.isAlert, empty.titleText == nil else {
            throw NSError(domain: "SelfTest", code: 3, userInfo: [NSLocalizedDescriptionKey: "Expected empty badge, got \(empty)"])
        }

        let txt = JetKVMMDNSTxtRecord.parse(["id": "0123456789ab", "setup": "true", "version": "0.4.8-p4"])
        guard txt?.deviceID == "0123456789ab", txt?.isSetup == true, txt?.firmwareVersion == "0.4.8-p4" else {
            throw NSError(domain: "SelfTest", code: 4, userInfo: [NSLocalizedDescriptionKey: "mDNS TXT parse failed"])
        }

        guard JetKVMHostValidator.isTrustedTailscaleHost("mac-mini-kvm.dog-basilisk.ts.net"),
              JetKVMHostValidator.isTrustedTailscaleHost("100.64.0.1"),
              JetKVMHostValidator.isTrustedTailscaleHost("100.123.147.117"),
              JetKVMHostValidator.isTrustedTailscaleHost("[fd7a:115c:a1e0::1]"),
              !JetKVMHostValidator.isValidIPv6("fd7a:115c:a1e0::::::::"),
              !JetKVMHostValidator.isTrustedTailscaleHost("fd7a:115c:a1e1::1"),
              !JetKVMHostValidator.isTrustedTailscaleHost("100.0.1.1"),
              !JetKVMHostValidator.isTrustedTailscaleHost("100.128.0.1"),
              !JetKVMHostValidator.isTrustedTailscaleHost("100.evil.example"),
              !JetKVMHostValidator.isTrustedTailscaleHost("192.168.1.111") else {
            throw NSError(domain: "SelfTest", code: 10, userInfo: [NSLocalizedDescriptionKey: "Tailscale CGNAT/IPv6 host validation failed"])
        }

        guard let v6EP = JetKVMHostValidator.parseEndpoint("[fd7a:115c:a1e0::42]:8080"),
              let v6URL = JetKVMHostValidator.buildBaseURL(for: v6EP),
              v6URL.absoluteString == "http://[fd7a:115c:a1e0::42]:8080",
              JetKVMHostValidator.buildSSHURL("root@[fd7a:115c:a1e0::42]")?.absoluteString == "ssh://root@[fd7a:115c:a1e0::42]",
              JetKVMHostValidator.parseEndpoint("foo.com/bar?x=1") == nil,
              JetKVMHostValidator.parseEndpoint("mac-mini-kvm.dog-basilisk.ts.net")?.canonicalAuthority == "mac-mini-kvm.dog-basilisk.ts.net",
              JetKVMHostValidator.buildSSHURL("root@alexandria.dog-basilisk.ts.net")?.absoluteString == "ssh://root@alexandria.dog-basilisk.ts.net",
              JetKVMHostValidator.buildSSHURL("-oProxyCommand=id@host") == nil,
              JetKVMHostValidator.buildSSHURL("root@-evil.host") == nil,
              JetKVMHostValidator.isValidOnePasswordRef("op://Lab/JetKVM-Mini/token"),
              !JetKVMHostValidator.isValidOnePasswordRef("op://-flag/item/field") else {
            throw NSError(domain: "SelfTest", code: 11, userInfo: [NSLocalizedDescriptionKey: "Endpoint / IPv6 / SSH / 1Password validator failed"])
        }

        let disarmed = JetKVMLiveTransportAdapter(isLiveNetworkEnabled: false)
        let tsURL = URL(string: "http://mac-mini-kvm.dog-basilisk.ts.net")!
        do {
            _ = try disarmed.buildRPCRequest(baseURL: tsURL, method: "getDeviceID", bearerToken: "jk_demo")
            throw NSError(domain: "SelfTest", code: 5, userInfo: [NSLocalizedDescriptionKey: "Disarmed transport should have thrown"])
        } catch JetKVMTransportError.liveNetworkDisabledInDemoMode {}

        let armed = JetKVMLiveTransportAdapter(isLiveNetworkEnabled: true)
        do {
            _ = try armed.buildRPCRequest(baseURL: URL(string: "http://192.168.1.50")!, method: "getDeviceID", bearerToken: "jk_demo")
            throw NSError(domain: "SelfTest", code: 12, userInfo: [NSLocalizedDescriptionKey: "Cleartext LAN HTTP should have thrown"])
        } catch JetKVMTransportError.insecureCleartextRejected {}

        do {
            _ = try armed.buildScreenshotRequest(baseURL: URL(string: "http://100.evil.example")!, bearerToken: "jk_demo")
            throw NSError(domain: "SelfTest", code: 13, userInfo: [NSLocalizedDescriptionKey: "Spoofed 100.* domain should have thrown"])
        } catch JetKVMTransportError.insecureCleartextRejected {}

        let releaseReq = try armed.buildRPCRequest(
            baseURL: tsURL,
            method: "keyboardReport",
            params: ["modifier": 0, "keys": JetKVMLiveTransportAdapter.zeroedHIDKeyReport],
            bearerToken: "jk_test_only"
        )
        guard releaseReq.url?.path == "/api/rpc",
              let releaseBody = releaseReq.httpBody,
              let releaseJSON = try JSONSerialization.jsonObject(with: releaseBody) as? [String: Any],
              let releaseParams = releaseJSON["params"] as? [String: Any],
              let releaseKeys = releaseParams["keys"] as? [Int],
              releaseKeys == [0, 0, 0, 0, 0, 0] else {
            throw NSError(domain: "SelfTest", code: 6, userInfo: [NSLocalizedDescriptionKey: "Invalid keyboardReport 6-key payload"])
        }

        let regionReq = try armed.buildScreenshotRequest(baseURL: tsURL, region: CGRect(x: 600, y: 0, width: 300, height: 168), bearerToken: "jk_test_only")
        guard regionReq.url?.query == "region=600,0,300,168" else {
            throw NSError(domain: "SelfTest", code: 7, userInfo: [NSLocalizedDescriptionKey: "Invalid screenshot region query"])
        }

        let dragArgs = JetKVMDeviceSession.buildDragArguments(x1: -4, y1: 10, x2: 1400, y2: 900, boundWidth: 1280, boundHeight: 720)
        guard (dragArgs["from_x"] as? Int) == 0,
              (dragArgs["from_y"] as? Int) == 10,
              (dragArgs["to_x"] as? Int) == 1279,
              (dragArgs["to_y"] as? Int) == 719,
              dragArgs["x1"] == nil else {
            throw NSError(domain: "SelfTest", code: 20, userInfo: [NSLocalizedDescriptionKey: "Invalid MCP drag argument schema"])
        }

        let scrollDown = JetKVMDeviceSession.buildScrollArguments(x: 1300, y: 800, direction: "down", amount: 99, dx: 0, dy: 0, boundWidth: 1280, boundHeight: 720)
        let scrollLeft = JetKVMDeviceSession.buildScrollArguments(x: 50, y: 60, direction: nil, amount: nil, dx: -4, dy: 0, boundWidth: 1280, boundHeight: 720)
        guard let scrollDown,
              (scrollDown["x"] as? Int) == 1279,
              (scrollDown["y"] as? Int) == 719,
              (scrollDown["direction"] as? String) == "down",
              (scrollDown["amount"] as? Int) == 30,
              scrollDown["dx"] == nil,
              scrollDown["dy"] == nil,
              let scrollLeft,
              (scrollLeft["direction"] as? String) == "left",
              (scrollLeft["amount"] as? Int) == 4 else {
            throw NSError(domain: "SelfTest", code: 21, userInfo: [NSLocalizedDescriptionKey: "Invalid MCP scroll argument schema"])
        }

        let sampleCard = DeskCardWidget(
            title: "Alexandria Array",
            tag: "LIVE",
            value: "82.2%",
            tone: 1,
            bars: [78, 80, 81, 82],
            rows: [["Array", "89.7/109.1 TB"], ["Docker", "46/82"]],
            ttlSec: 900,
            ageSec: 5
        )
        let cardReq = try armed.buildDisplayCardRequest(
            baseURL: tsURL,
            cardPayload: sampleCard.clampedWirePayload(activate: true),
            bearerToken: "jk_test_only"
        )
        let bgCardReq = try armed.buildDisplayCardRequest(
            baseURL: tsURL,
            cardPayload: sampleCard.clampedWirePayload(activate: false),
            bearerToken: "jk_test_only"
        )
        guard cardReq.url?.path == "/api/display/card",
              cardReq.httpMethod == "POST",
              cardReq.value(forHTTPHeaderField: "X-Display-Activate") == "1",
              bgCardReq.value(forHTTPHeaderField: "X-Display-Activate") == "0",
              let cardBody = cardReq.httpBody,
              let cardJSON = try JSONSerialization.jsonObject(with: cardBody) as? [String: Any],
              (cardJSON["title"] as? String) == "Alexandria Array",
              (cardJSON["activate"] as? Bool) == true else {
            throw NSError(domain: "SelfTest", code: 18, userInfo: [NSLocalizedDescriptionKey: "Display card request serialization failed"])
        }

        let macFaceCard = DeskCardWidget(
            title: "Pulse",
            tag: "LIVE",
            value: "42% CPU",
            tone: 1,
            bars: [38, 42],
            rows: [],
            ttlSec: 45,
            ageSec: 0,
            mode: "macface",
            faceId: "pulse",
            layout: "pulse",
            telemetry: MacDisplayTelemetry(
                missing: false,
                cpu: 42,
                ram: 68,
                down: 12.4,
                up: 2.8,
                net: 15.2,
                agents: 2,
                calls: 22,
                bound: 15,
                netBound: 20,
                agentBound: 4,
                history: MacDisplayHistory(cpu: [30, 42], ram: [65, 68], down: [10, 12.4], up: [2, 2.8], net: [12, 15.2], agents: [1, 2], calls: [0, 2])
            )
        )
        let macWire = macFaceCard.clampedWirePayload(activate: true)
        guard (macWire["layout"] as? String) == "pulse",
              let telWire = macWire["telemetry"] as? [String: Any],
              (telWire["cpu"] as? Double) == 42,
              (telWire["down"] as? Double) == 12.4,
              (telWire["agents"] as? Int) == 2,
              (telWire["calls"] as? Int) == 22 else {
            throw NSError(domain: "SelfTest", code: 19, userInfo: [NSLocalizedDescriptionKey: "Mac face wire payload serialization failed"])
        }

        let unraidClobberedCard = DeskCardWidget(
            title: "Array Bay",
            tag: "LIVE",
            value: "82% Array",
            tone: 1,
            bars: [12],
            rows: [["Array", "89.8/109.1 TB"]],
            ttlSec: 45,
            ageSec: 272,
            mode: "unraidface",
            faceId: "unraid_array_bay",
            layout: "unraid_array_bay",
            rawTelemetry: ["ttl_sec": .number(900), "capacity": .number(82)]
        )
        let unraidDefaultCard = DeskCardWidget(
            title: "Array Bay",
            tag: "LIVE",
            value: "82% Array",
            tone: 1,
            bars: [],
            rows: [],
            ttlSec: 0,
            ageSec: 180,
            mode: "unraidface",
            faceId: "unraid_array_bay",
            layout: "unraid_array_bay"
        )
        let macShortTtlCard = DeskCardWidget(
            title: "Pulse",
            tag: "LIVE",
            value: "18% CPU",
            tone: 1,
            bars: [],
            rows: [],
            ttlSec: 20,
            ageSec: 4,
            mode: "macface",
            faceId: "pulse",
            layout: "pulse"
        )
        guard unraidClobberedCard.resolvedNativeFaceTTL(defaultTTL: 900) == 900,
              unraidDefaultCard.resolvedNativeFaceTTL(defaultTTL: 900) == 900,
              macShortTtlCard.resolvedNativeFaceTTL(defaultTTL: 45) == 45 else {
            throw NSError(domain: "SelfTest", code: 22, userInfo: [NSLocalizedDescriptionKey: "Native face TTL resolution failed"])
        }

        let now = Date()
        var snap = LiveDevicePollSnapshot()
        snap.fault = "1080p60 refused"
        snap.personControlUntil = now.addingTimeInterval(4)
        snap.viewerConnected = true
        snap.viewerSource = "tailscale"
        snap.viewerPeer = "100.64.0.1"
        snap.viewerConnectedMs = 12000
        snap.streamingViewers = 1
        let projected = PureLiveProjection.projectDevice(
            id: "manual-1",
            defaultName: "Studio",
            host: "studio-kvm.dog-basilisk.ts.net",
            ip: "100.88.1.9",
            defaultMAC: nil,
            defaultModel: "JetKVM Mini",
            isManual: true,
            tailscaleOnline: true,
            directAddr: nil,
            relayCode: nil,
            defaultSSH: "studio.dog-basilisk.ts.net",
            defaultScreen: "mac",
            override: LiveDeviceOverride(name: "", screen: nil, ssh: "", model: nil, opTokenRef: nil),
            hasKeychainToken: true,
            snapshot: snap,
            lcdPage: 0,
            localWebRTCOpen: true,
            now: now
        )
        guard projected.name == "Studio",
              projected.ssh == "studio.dog-basilisk.ts.net",
              projected.lanIP == nil,
              projected.isManual == true,
              projected.fault == "1080p60 refused",
              projected.webUIControlActive == true,
              projected.viewerConnected == true,
              projected.viewerSource == "tailscale",
              projected.viewerPeer == "100.64.0.1",
              projected.viewerConnectedMs == 12000,
              projected.localWebRTCOpen == true,
              PureMenuBarRules.personViewerCount(for: projected) == 1,
              projected.displayRotation == nil,
              projected.backlightBrightness == nil,
              projected.layout == nil else {
            throw NSError(domain: "SelfTest", code: 14, userInfo: [NSLocalizedDescriptionKey: "PureLiveProjection invariant failed"])
        }

        var bgSnap = LiveDevicePollSnapshot()
        bgSnap.videoReady = true
        bgSnap.resolutionLabel = "1920 × 1080"
        bgSnap.fault = nil
        bgSnap.screenshotDataURL = nil
        let bgProjected = PureLiveProjection.projectDevice(
            id: "alexandria-kvm",
            defaultName: "Alexandria",
            host: "alexandria-kvm.dog-basilisk.ts.net",
            ip: "100.81.121.43",
            defaultMAC: nil,
            defaultModel: "JetKVM Mini",
            tailscaleOnline: true,
            directAddr: "192.168.1.199:41641",
            relayCode: "tor",
            defaultSSH: "root@alexandria.dog-basilisk.ts.net",
            defaultScreen: "unraid",
            override: nil,
            hasKeychainToken: true,
            snapshot: bgSnap,
            lcdPage: 0,
            now: now
        )
        guard bgProjected.fault == nil,
              bgProjected.liveImage == nil,
              bgProjected.resolutionLabel == "1920 × 1080" else {
            throw NSError(domain: "SelfTest", code: 20, userInfo: [NSLocalizedDescriptionKey: "Telemetry-only projection invariant failed"])
        }

        let sampleTS = """
        {
          "MagicDNSSuffix": "dog-basilisk.ts.net",
          "Peer": {
            "k1": {
              "HostName": "jetkvm-80f1b2dbb4ec",
              "DNSName": "mac-mini-kvm.dog-basilisk.ts.net.",
              "OS": "",
              "TailscaleIPs": ["100.123.147.117"],
              "Online": true,
              "CurAddr": "192.168.1.44:41641",
              "Relay": "tor"
            },
            "h1": {
              "HostName": "Mac mini",
              "DNSName": "mac-mini.dog-basilisk.ts.net.",
              "OS": "macOS",
              "TailscaleIPs": ["100.100.86.117"],
              "Online": true,
              "CurAddr": "192.168.1.45:41641",
              "Relay": "tor"
            },
            "k2": {
              "HostName": "jetkvm-80f1b2dc4a44",
              "DNSName": "alexandria-kvm.dog-basilisk.ts.net.",
              "OS": "",
              "TailscaleIPs": ["100.81.121.43"],
              "Online": true,
              "CurAddr": "",
              "Relay": "tor"
            },
            "h2": {
              "HostName": "Alexandria",
              "DNSName": "alexandria.dog-basilisk.ts.net.",
              "OS": "linux",
              "TailscaleIPs": ["100.94.146.116"],
              "Online": true,
              "CurAddr": "192.168.1.50:41641",
              "Relay": "tor"
            }
          }
        }
        """.data(using: .utf8)!

        let parsedTS = try TailscaleDiscovery.parseStatusJSON(sampleTS)
        guard parsedTS.suffix == "dog-basilisk.ts.net", parsedTS.kvms.count == 2 else {
            throw NSError(domain: "SelfTest", code: 8, userInfo: [NSLocalizedDescriptionKey: "Expected 2 Tailscale KVMs, got \(parsedTS.kvms.count)"])
        }
        let alex = parsedTS.kvms.first(where: { $0.id == "alexandria-kvm" })
        let mini = parsedTS.kvms.first(where: { $0.id == "mac-mini-kvm" })
        guard alex?.macAddress == "80:F1:B2:DC:4A:44",
              alex?.defaultScreen == "unraid",
              alex?.pairedSSHHost == "root@alexandria.dog-basilisk.ts.net",
              alex?.directAddr == nil,
              mini?.macAddress == "80:F1:B2:DB:B4:EC",
              mini?.defaultScreen == "mac",
              mini?.pairedSSHHost == "mac-mini.dog-basilisk.ts.net",
              mini?.directAddr == "192.168.1.44:41641" else {
            throw NSError(domain: "SelfTest", code: 9, userInfo: [NSLocalizedDescriptionKey: "Tailscale KVM host pairing mismatch"])
        }

        let readMethods: Set<String> = ["getVideoState", "display_card", "getDeviceHealth"]
        guard PureMenuBarRules.isInternalDaemonAgentName("jetkvm-command-center"),
              PureMenuBarRules.isInternalDaemonAgentName("JetKVMCommandCenter/2.2 (macOS)"),
              PureMenuBarRules.isInternalDaemonAgentName("jetkvm-desk-hub"),
              PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(agent: "jetkvm-command-center", token: "", action: "getDeviceHealth", isInput: false, ownReadMethods: readMethods),
              PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(agent: "jetkvm-desk-hub", token: "antigravity-admin", action: "display_card", isInput: false, ownReadMethods: readMethods),
              PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(agent: "", token: "antigravity-admin", action: "Updated Desk Hub display card", isInput: false, ownReadMethods: readMethods),
              PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(agent: "JetKVMCommandCenter", token: "command-center", action: "getVideoState", isInput: false, ownReadMethods: readMethods),
              !PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(agent: "Claude Code", token: "antigravity-admin", action: "screenshot", isInput: false, ownReadMethods: readMethods),
              !PureMenuBarRules.isBackgroundDisplayOrTelemetryActor(agent: "Codex", token: "antigravity-admin", action: "click", isInput: true, ownReadMethods: readMethods) else {
            throw NSError(domain: "SelfTest", code: 10, userInfo: [NSLocalizedDescriptionKey: "MCP background actor filter mismatch"])
        }

        guard PureMenuBarRules.extractTokenOrOpRef("  jk_abcd1234EFGH  ") == "jk_abcd1234EFGH",
              PureMenuBarRules.extractTokenOrOpRef("claude mcp add --header \"Authorization: Bearer jk_demo_tok_987654\"") == "jk_demo_tok_987654",
              PureMenuBarRules.extractTokenOrOpRef("op://Homelab/JetKVM/credential") == "op://Homelab/JetKVM/credential",
              JetKVMHostValidator.isValidOnePasswordRef("op://Homelab/xru2nbarwvxd5tkv3bikj7xt5m/credential"),
              JetKVMHostValidator.isValidOnePasswordRef("op://Homelab/JetKVM Mini Alexandria Antigravity Admin/credential") else {
            throw NSError(domain: "SelfTest", code: 11, userInfo: [NSLocalizedDescriptionKey: "Token extraction mismatch"])
        }

        guard !PureMenuBarRules.shouldDeferBackgroundWidgetPush(
                  streamingViewers: 0, activeAgentCount: 0, personControlActive: false,
                  heldKeyCount: 0, secondsSinceLocalInteraction: nil, secondsSinceLastWidgetPush: 1.0),
              PureMenuBarRules.shouldDeferBackgroundWidgetPush(
                  streamingViewers: 0, activeAgentCount: 1, personControlActive: false,
                  heldKeyCount: 0, secondsSinceLocalInteraction: nil, secondsSinceLastWidgetPush: 20.0),
              PureMenuBarRules.shouldDeferBackgroundWidgetPush(
                  streamingViewers: 0, activeAgentCount: 0, personControlActive: false,
                  heldKeyCount: 0, secondsSinceLocalInteraction: 2.5, secondsSinceLastWidgetPush: 20.0),
              PureMenuBarRules.shouldDeferBackgroundWidgetPush(
                  streamingViewers: 1, activeAgentCount: 0, personControlActive: false,
                  heldKeyCount: 0, secondsSinceLocalInteraction: nil, secondsSinceLastWidgetPush: 4.0),
              !PureMenuBarRules.shouldDeferBackgroundWidgetPush(
                  streamingViewers: 1, activeAgentCount: 0, personControlActive: false,
                  heldKeyCount: 0, secondsSinceLocalInteraction: nil, secondsSinceLastWidgetPush: 12.0),
              !PureMenuBarRules.isKVMActivelyBusy(
                  activeAgentCount: 0, personControlActive: false,
                  heldKeyCount: 0, secondsSinceLocalInteraction: nil),
              PureMenuBarRules.isKVMActivelyBusy(
                  activeAgentCount: 1, personControlActive: false,
                  heldKeyCount: 0, secondsSinceLocalInteraction: nil) else {
            throw NSError(domain: "SelfTest", code: 13, userInfo: [NSLocalizedDescriptionKey: "Widget KVM deferral policy mismatch"])
        }

        let tmpVault = FileManager.default.temporaryDirectory.appendingPathComponent("jetkvm-vault-\(UUID().uuidString).json")
        setenv("JETKVM_TOKENS_FILE", tmpVault.path, 1)
        defer {
            unsetenv("JETKVM_TOKENS_FILE")
            try? FileManager.default.removeItem(at: tmpVault)
        }
        guard KeychainTokenStore.saveToken("jk_local_vault_test_1234", for: "unit-kvm.dog-basilisk.ts.net"),
              KeychainTokenStore.hasToken(for: "unit-kvm.dog-basilisk.ts.net"),
              KeychainTokenStore.readToken(for: "unit-kvm.dog-basilisk.ts.net") == "jk_local_vault_test_1234",
              let attrs = try? FileManager.default.attributesOfItem(atPath: tmpVault.path),
              let perms = (attrs[.posixPermissions] as? NSNumber)?.intValue,
              (perms & 0o777) == 0o600,
              KeychainTokenStore.deleteToken(for: "unit-kvm.dog-basilisk.ts.net"),
              !KeychainTokenStore.hasToken(for: "unit-kvm.dog-basilisk.ts.net") else {
            throw NSError(domain: "SelfTest", code: 12, userInfo: [NSLocalizedDescriptionKey: "Local 0600 token vault round-trip mismatch"])
        }
        guard PureMenuBarRules.isHighRateCaptureRecoverable(width: 1920, height: 1080, fps: 60, force1080p60Enabled: false),
              PureMenuBarRules.isHighRateCaptureRecoverable(width: 1280, height: 1024, fps: 60, force1080p60Enabled: false),
              !PureMenuBarRules.isHighRateCaptureRecoverable(width: 1920, height: 1080, fps: 60, force1080p60Enabled: true),
              !PureMenuBarRules.isHighRateCaptureRecoverable(width: 2560, height: 1440, fps: 60, force1080p60Enabled: false),
              !PureMenuBarRules.isHighRateCaptureRecoverable(width: 3840, height: 2160, fps: 30, force1080p60Enabled: false),
              PureMenuBarRules.classifyOutOfRangeFault(width: 1920, height: 1080, fps: 60, force1080p60Enabled: false) == "1080p60 refused",
              PureMenuBarRules.classifyOutOfRangeFault(width: 1280, height: 1024, fps: 60, force1080p60Enabled: false) == "1080p60 refused",
              PureMenuBarRules.classifyOutOfRangeFault(width: 1920, height: 1080, fps: 60, force1080p60Enabled: true) == "Mode unsupported",
              PureMenuBarRules.classifyOutOfRangeFault(width: 2560, height: 1440, fps: 60, force1080p60Enabled: false) == "Mode unsupported",
              PureMenuBarRules.classifyOutOfRangeFault(width: 3840, height: 2160, fps: 30, force1080p60Enabled: false) == "Mode unsupported",
              PureMenuBarRules.shouldAutoEnableHighRateCapture(
                  fault: "1080p60 refused", tokenRole: "Admin", force1080p60Enabled: false,
                  suppressAutoForce1080p60: nil, alreadyAttemptedKey: nil, modeKey: "1920x1080@60"),
              !PureMenuBarRules.shouldAutoEnableHighRateCapture(
                  fault: "1080p60 refused", tokenRole: "View", force1080p60Enabled: false,
                  suppressAutoForce1080p60: nil, alreadyAttemptedKey: nil, modeKey: "1920x1080@60"),
              !PureMenuBarRules.shouldAutoEnableHighRateCapture(
                  fault: "1080p60 refused", tokenRole: "Control", force1080p60Enabled: false,
                  suppressAutoForce1080p60: nil, alreadyAttemptedKey: nil, modeKey: "1920x1080@60"),
              !PureMenuBarRules.shouldAutoEnableHighRateCapture(
                  fault: "1080p60 refused", tokenRole: "Admin", force1080p60Enabled: false,
                  suppressAutoForce1080p60: true, alreadyAttemptedKey: nil, modeKey: "1920x1080@60"),
              !PureMenuBarRules.shouldAutoEnableHighRateCapture(
                  fault: "1080p60 refused", tokenRole: "Admin", force1080p60Enabled: false,
                  suppressAutoForce1080p60: nil, alreadyAttemptedKey: "1920x1080@60", modeKey: "1920x1080@60"),
              !PureMenuBarRules.shouldAutoEnableHighRateCapture(
                  fault: "Mode unsupported", tokenRole: "Admin", force1080p60Enabled: true,
                  suppressAutoForce1080p60: nil, alreadyAttemptedKey: nil, modeKey: "1920x1080@60") else {
            throw NSError(domain: "SelfTest", code: 23, userInfo: [NSLocalizedDescriptionKey: "High-rate out_of_range classification or auto-enable policy failed"])
        }

        print("Pure Swift service & model checks OK")
    }
}
