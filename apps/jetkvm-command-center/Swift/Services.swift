import Foundation
import AppKit

// MARK: - Service Boundary Separating UI Presentation from Device Transport

struct JetKVMEndpointConfig: Codable, Identifiable, Equatable, Sendable {
    var id: String
    var displayName: String
    var baseURL: URL
    var sshHost: String?
    var keychainAccountRef: String
}

protocol JetKVMDeviceTransport: Sendable {
    var isLiveNetworkEnabled: Bool { get }
    func buildRPCRequest(endpoint: JetKVMEndpointConfig, method: String, params: [String: String]?, bearerToken: String) throws -> URLRequest
    func buildScreenshotRequest(endpoint: JetKVMEndpointConfig, region: CGRect?, bearerToken: String) -> URLRequest
}

enum JetKVMTransportError: Error, Equatable {
    case liveNetworkDisabledInDemoMode
    case insecureCleartextRejected(URL)
}

/// Production-ready HTTP / JSON-RPC 2.0 request builder matching `docs/api.md` (`POST /api/rpc`, `GET /api/screenshot`).
/// Explicitly disarmed in Demo Mode so no live devices, Tailscale peers, SSH hosts, or MCP endpoints are contacted unless authorized.
struct JetKVMLiveTransportAdapter: JetKVMDeviceTransport {
    let isLiveNetworkEnabled: Bool

    init(isLiveNetworkEnabled: Bool = false) {
        self.isLiveNetworkEnabled = isLiveNetworkEnabled
    }

    func buildRPCRequest(
        endpoint: JetKVMEndpointConfig,
        method: String,
        params: [String: String]? = nil,
        bearerToken: String
    ) throws -> URLRequest {
        guard isLiveNetworkEnabled else {
            throw JetKVMTransportError.liveNetworkDisabledInDemoMode
        }
        let host = endpoint.baseURL.host?.lowercased() ?? ""
        let isTrustedTailnetOrTLS = endpoint.baseURL.scheme == "https" || host.hasSuffix(".ts.net") || host.hasPrefix("100.")
        guard isTrustedTailnetOrTLS else {
            throw JetKVMTransportError.insecureCleartextRejected(endpoint.baseURL)
        }
        let rpcURL = endpoint.baseURL.appendingPathComponent("api/rpc")
        var req = URLRequest(url: rpcURL)
        req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue("Bearer \(bearerToken)", forHTTPHeaderField: "Authorization")
        let payload = JetKVMJSONRPCRequest(id: 1, method: method, params: params)
        req.httpBody = try JSONEncoder().encode(payload)
        return req
    }

    func buildScreenshotRequest(
        endpoint: JetKVMEndpointConfig,
        region: CGRect? = nil,
        bearerToken: String
    ) -> URLRequest {
        var comps = URLComponents(url: endpoint.baseURL.appendingPathComponent("api/screenshot"), resolvingAgainstBaseURL: false)!
        if let r = region {
            comps.queryItems = [
                URLQueryItem(name: "region", value: "\(Int(r.origin.x)),\(Int(r.origin.y)),\(Int(r.size.width)),\(Int(r.size.height))")
            ]
        }
        var req = URLRequest(url: comps.url!)
        req.httpMethod = "GET"
        req.setValue("Bearer \(bearerToken)", forHTTPHeaderField: "Authorization")
        return req
    }
}

// MARK: - Pure Swift Unit Self-Tests

enum PureSwiftSelfTests {
    static func run() throws {
        // 1. Menu bar badge derivation across states
        let calm = PureMenuBarRules.deriveBadge(
            from: MenuBarStatusState(totalDevices: 4, onlineDevices: 4, faultCount: 0, activeMCPSessions: 2, mode: .demo(.ideal))
        )
        guard !calm.isAlert, calm.titleText == "2 MCP" else {
            throw NSError(domain: "SelfTest", code: 1, userInfo: [NSLocalizedDescriptionKey: "Expected 2 MCP badge, got \(calm)"])
        }

        let alert = PureMenuBarRules.deriveBadge(
            from: MenuBarStatusState(totalDevices: 8, onlineDevices: 7, faultCount: 3, activeMCPSessions: 2, mode: .demo(.edge))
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

        // 2. Bonjour _jetkvm._tcp TXT parser (matching components/jetkvm_mdns/jetkvm_mdns_core.c)
        let txt = JetKVMMDNSTxtRecord.parse(["id": "0123456789ab", "setup": "true", "version": "0.4.8-p4"])
        guard txt?.deviceID == "0123456789ab", txt?.isSetup == true, txt?.firmwareVersion == "0.4.8-p4" else {
            throw NSError(domain: "SelfTest", code: 4, userInfo: [NSLocalizedDescriptionKey: "mDNS TXT parse failed"])
        }

        // 3. Live transport safety guard (must reject calls when disarmed in Demo Mode, and reject cleartext untrusted HTTP)
        let disarmed = JetKVMLiveTransportAdapter(isLiveNetworkEnabled: false)
        let ep = JetKVMEndpointConfig(
            id: "mini",
            displayName: "Mac mini",
            baseURL: URL(string: "https://mac-mini.dog-basilisk.ts.net")!,
            sshHost: "mac-mini.dog-basilisk.ts.net",
            keychainAccountRef: "op://Lab/JetKVM-Mini/token"
        )
        do {
            _ = try disarmed.buildRPCRequest(endpoint: ep, method: "getDeviceID", bearerToken: "jk_demo")
            throw NSError(domain: "SelfTest", code: 5, userInfo: [NSLocalizedDescriptionKey: "Disarmed transport should have thrown"])
        } catch JetKVMTransportError.liveNetworkDisabledInDemoMode {
            // Expected
        }

        let armed = JetKVMLiveTransportAdapter(isLiveNetworkEnabled: true)
        let req = try armed.buildRPCRequest(endpoint: ep, method: "wakeHost", bearerToken: "jk_test_only")
        guard req.url?.path == "/api/rpc", req.httpMethod == "POST" else {
            throw NSError(domain: "SelfTest", code: 6, userInfo: [NSLocalizedDescriptionKey: "Invalid RPC request URL"])
        }

        let regionReq = armed.buildScreenshotRequest(endpoint: ep, region: CGRect(x: 600, y: 0, width: 300, height: 168), bearerToken: "jk_test_only")
        guard regionReq.url?.query == "region=600,0,300,168" else {
            throw NSError(domain: "SelfTest", code: 7, userInfo: [NSLocalizedDescriptionKey: "Invalid screenshot region query"])
        }

        // 4. Tailscale status --json parser & hardware MAC derivation from jetkvm-<mac> hostnames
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
        print("Pure Swift service & model checks OK")
    }
}
