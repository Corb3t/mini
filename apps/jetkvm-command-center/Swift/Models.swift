import Foundation
import SwiftUI
import Darwin

enum FleetSourceMode: String, CaseIterable, Identifiable, Sendable {
    case live
    case ideal
    case edge
    case empty

    var id: String { rawValue }
    var isLive: Bool { self == .live }

    var label: String {
        switch self {
        case .live: return "Live"
        case .ideal: return "Online"
        case .edge: return "Issues"
        case .empty: return "Empty"
        }
    }
}

enum DemoScenario: String, CaseIterable, Identifiable, Sendable {
    case ideal
    case edge
    case empty

    var id: String { rawValue }

    var label: String {
        switch self {
        case .ideal: return "Online"
        case .edge: return "Issues"
        case .empty: return "Empty"
        }
    }

    var expectedTileCount: Int {
        switch self {
        case .ideal: return 4
        case .edge: return 8
        case .empty: return 0
        }
    }
}

enum AppearanceMode: String, CaseIterable, Identifiable, Sendable {
    case system
    case light
    case dark

    var id: String { rawValue }
    var label: String { rawValue.capitalized }

    var colorScheme: ColorScheme? {
        switch self {
        case .system: return nil
        case .light: return .light
        case .dark: return .dark
        }
    }
}

enum DataSourceMode: Equatable, Sendable {
    case demo(DemoScenario)
    case liveConfigured(endpointCount: Int)

    var isDemo: Bool {
        if case .demo = self { return true }
        return false
    }
}

struct MenuBarStatusState: Equatable, Sendable {
    var totalDevices: Int = 0
    var onlineDevices: Int = 0
    var faultCount: Int = 0
    var activePersonViewers: Int = 0
    var activeMCPSessions: Int = 0
    var mode: DataSourceMode = .liveConfigured(endpointCount: 0)
}

struct MenuBarBadge: Equatable, Sendable {
    var symbolName: String
    var titleText: String?
    var isAlert: Bool
    var accessibilityLabel: String
}

enum PureMenuBarRules {
    static func deriveBadge(from state: MenuBarStatusState) -> MenuBarBadge {
        if state.totalDevices == 0 {
            return MenuBarBadge(
                symbolName: "display.2",
                titleText: nil,
                isAlert: false,
                accessibilityLabel: "JetKVM Command Center: No devices configured"
            )
        }
        if state.faultCount > 0 {
            let text = state.faultCount == 1 ? "1 issue" : "\(state.faultCount) issues"
            return MenuBarBadge(
                symbolName: "display.trianglebadge.exclamationmark",
                titleText: text,
                isAlert: true,
                accessibilityLabel: "JetKVM Command Center alert: \(text)"
            )
        }
        if state.activePersonViewers > 0 && state.activeMCPSessions > 0 {
            return MenuBarBadge(
                symbolName: "eye.fill",
                titleText: "\(state.activePersonViewers) · \(state.activeMCPSessions) MCP",
                isAlert: false,
                accessibilityLabel: "JetKVM Command Center: \(state.onlineDevices) online, \(state.activePersonViewers) person viewing, \(state.activeMCPSessions) active MCP sessions"
            )
        }
        if state.activePersonViewers > 0 {
            return MenuBarBadge(
                symbolName: "eye.fill",
                titleText: "\(state.activePersonViewers) viewing",
                isAlert: false,
                accessibilityLabel: "JetKVM Command Center: \(state.onlineDevices) online, \(state.activePersonViewers) person viewing"
            )
        }
        if state.activeMCPSessions > 0 {
            return MenuBarBadge(
                symbolName: "eye",
                titleText: "\(state.activeMCPSessions) MCP",
                isAlert: false,
                accessibilityLabel: "JetKVM Command Center: \(state.onlineDevices) online, \(state.activeMCPSessions) active MCP sessions"
            )
        }
        return MenuBarBadge(
            symbolName: "display.2",
            titleText: "\(state.onlineDevices)",
            isAlert: false,
            accessibilityLabel: "JetKVM Command Center: \(state.onlineDevices) online"
        )
    }

    // getVideoState.streaming reports whether the H.264 encoder is awake (woken by /api/screenshot), not peer sessions.
    static func personViewerCount(for device: LiveDeviceUIModel) -> Int {
        guard device.fault != "Offline" else { return 0 }
        if device.viewerConnected || device.webUIControlActive || device.localWebRTCOpen { return 1 }
        return 0
    }

    static func deriveLiveStatusState(devices: [LiveDeviceUIModel], tailscaleError: String?) -> MenuBarStatusState {
        let total = devices.count
        let down = devices.filter { $0.fault == "Offline" }.count
        let online = max(0, total - down)
        var faults = devices.filter { $0.fault != nil && $0.fault != "Needs token" }.count
        if total == 0 && tailscaleError != nil {
            faults += 1
        }
        let activeViewers = devices.reduce(0) { $0 + personViewerCount(for: $1) }
        let activeMCP = devices.reduce(0) { $0 + $1.liveAgents.count }
        return MenuBarStatusState(
            totalDevices: total,
            onlineDevices: online,
            faultCount: faults,
            activePersonViewers: activeViewers,
            activeMCPSessions: activeMCP,
            mode: .liveConfigured(endpointCount: total)
        )
    }

    static func isInternalDaemonAgentName(_ name: String) -> Bool {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return false }
        let base = trimmed.split(whereSeparator: { $0 == "/" || $0 == " " }).first.map(String.init) ?? trimmed
        let norm = base.lowercased()
            .replacingOccurrences(of: "-", with: "")
            .replacingOccurrences(of: "_", with: "")
        return norm == "jetkvmcommandcenter"
            || norm == "commandcenter"
            || norm == "jetkvmdeskhub"
            || norm == "deskhub"
    }

    static func isBackgroundDisplayOrTelemetryActor(
        agent: String,
        token: String,
        action: String,
        isInput: Bool,
        ownReadMethods: Set<String>
    ) -> Bool {
        guard !isInput else { return false }
        if isInternalDaemonAgentName(agent) { return true }
        let lowAction = action.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        if lowAction == "display_card" || lowAction.hasPrefix("updated desk hub") || lowAction.hasPrefix("updated mac telemetry") {
            return true
        }
        if ownReadMethods.contains(action) && (isInternalDaemonAgentName(agent) || isInternalDaemonAgentName(token)) {
            return true
        }
        if agent.isEmpty && token.caseInsensitiveCompare("command-center") == .orderedSame && ownReadMethods.contains(action) {
            return true
        }
        return false
    }

    static func extractTokenOrOpRef(_ raw: String) -> String {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmed.isEmpty || trimmed.hasPrefix("op://") {
            return trimmed
        }
        if let range = trimmed.range(of: #"\bjk_[A-Za-z0-9_-]{8,}\b"#, options: .regularExpression) {
            return String(trimmed[range])
        }
        return trimmed
    }

    static func isKVMActivelyBusy(
        activeAgentCount: Int,
        personControlActive: Bool,
        heldKeyCount: Int,
        secondsSinceLocalInteraction: TimeInterval?
    ) -> Bool {
        if activeAgentCount > 0 || personControlActive || heldKeyCount > 0 {
            return true
        }
        if let sec = secondsSinceLocalInteraction, sec >= 0, sec < 6.0 {
            return true
        }
        return false
    }

    static func shouldDeferBackgroundWidgetPush(
        streamingViewers: Int,
        activeAgentCount: Int,
        personControlActive: Bool,
        heldKeyCount: Int,
        secondsSinceLocalInteraction: TimeInterval?,
        secondsSinceLastWidgetPush: TimeInterval?
    ) -> Bool {
        if isKVMActivelyBusy(
            activeAgentCount: activeAgentCount,
            personControlActive: personControlActive,
            heldKeyCount: heldKeyCount,
            secondsSinceLocalInteraction: secondsSinceLocalInteraction
        ) {
            return true
        }
        if streamingViewers > 0 {
            if let lastPush = secondsSinceLastWidgetPush, lastPush >= 0, lastPush < 10.0 {
                return true
            }
        }
        return false
    }
}

enum JetKVMHostValidator {
    struct ParsedEndpoint: Equatable, Sendable {
        var scheme: String?
        var host: String
        var port: Int?
        var canonicalAuthority: String
    }

    static func parseEndpoint(_ raw: String) -> ParsedEndpoint? {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, trimmed.count <= 255 else { return nil }
        guard !trimmed.contains(where: { $0.isWhitespace || $0 == "?" || $0 == "#" || $0 == "@" || $0 == "\\" }) else {
            return nil
        }

        var working = trimmed
        var explicitScheme: String?
        let lower = working.lowercased()
        if lower.hasPrefix("https://") {
            explicitScheme = "https"
            working = String(working.dropFirst(8))
        } else if lower.hasPrefix("http://") {
            explicitScheme = "http"
            working = String(working.dropFirst(7))
        } else if working.contains("://") {
            return nil
        }

        if working.hasSuffix("/") {
            working = String(working.dropLast())
        }
        guard !working.isEmpty, !working.contains("/") else { return nil }

        var hostPart = working
        var portPart: Int?

        if working.hasPrefix("[") {
            guard let closeIdx = working.firstIndex(of: "]") else { return nil }
            let inside = String(working[working.index(after: working.startIndex)..<closeIdx])
            guard isValidIPv6(inside) else { return nil }
            hostPart = "[\(inside.lowercased())]"
            let rest = working[working.index(after: closeIdx)...]
            if !rest.isEmpty {
                guard rest.first == ":", let p = Int(rest.dropFirst()), (1...65535).contains(p) else { return nil }
                portPart = p
            }
        } else if isValidIPv6(working) {
            hostPart = "[\(working.lowercased())]"
        } else if let colonIdx = working.lastIndex(of: ":"), working.firstIndex(of: ":") == colonIdx {
            let h = String(working[..<colonIdx])
            let pStr = String(working[working.index(after: colonIdx)...])
            guard !pStr.isEmpty, pStr.allSatisfy(\.isNumber), let p = Int(pStr), (1...65535).contains(p) else {
                return nil
            }
            hostPart = h.lowercased()
            portPart = p
            guard isValidIPv4(hostPart) || isValidHostname(hostPart) else { return nil }
        } else {
            hostPart = working.lowercased()
            guard isValidIPv4(hostPart) || isValidHostname(hostPart) else { return nil }
        }

        let canonical = portPart != nil ? "\(hostPart):\(portPart!)" : hostPart
        return ParsedEndpoint(scheme: explicitScheme, host: hostPart, port: portPart, canonicalAuthority: canonical)
    }

    static func isValidIPv4(_ s: String) -> Bool {
        let parts = s.split(separator: ".", omittingEmptySubsequences: false)
        guard parts.count == 4 else { return false }
        for part in parts {
            guard !part.isEmpty, part.count <= 3, part.allSatisfy(\.isNumber),
                  let val = Int(part), (0...255).contains(val) else {
                return false
            }
            if part.count > 1 && part.first == "0" { return false }
        }
        return true
    }

    static func isValidIPv6(_ s: String) -> Bool {
        let bare = s.trimmingCharacters(in: CharacterSet(charactersIn: "[]"))
        guard bare.contains(":"), bare.count >= 2, bare.count <= 45, !bare.contains("%") else { return false }
        var addr = in6_addr()
        return bare.withCString { cstr in
            inet_pton(AF_INET6, cstr, &addr) == 1
        }
    }

    static func isValidHostname(_ s: String) -> Bool {
        guard !s.isEmpty, s.count <= 253 else { return false }
        let labels = s.split(separator: ".", omittingEmptySubsequences: false)
        guard !labels.isEmpty else { return false }
        if labels.allSatisfy({ $0.allSatisfy(\.isNumber) }) { return false }
        for label in labels {
            guard !label.isEmpty, label.count <= 63,
                  let first = label.first, let last = label.last,
                  first.isASCII && (first.isLetter || first.isNumber),
                  last.isASCII && (last.isLetter || last.isNumber) else {
                return false
            }
            for ch in label {
                guard ch.isASCII && (ch.isLetter || ch.isNumber || ch == "-") else { return false }
            }
        }
        return true
    }

    // Tailscale assigns IPv4 from CGNAT 100.64.0.0/10, IPv6 from fd7a:115c:a1e0::/48, and MagicDNS *.ts.net.
    static func isTrustedTailscaleHost(_ rawHost: String) -> Bool {
        let bare = rawHost.lowercased().trimmingCharacters(in: CharacterSet(charactersIn: "[]"))
        if bare.hasSuffix(".ts.net") && isValidHostname(bare) {
            return true
        }
        if isValidIPv4(bare) {
            let octets = bare.split(separator: ".").compactMap { Int($0) }
            if octets.count == 4 && octets[0] == 100 && (64...127).contains(octets[1]) {
                return true
            }
        }
        if isValidIPv6(bare) {
            var addr = in6_addr()
            let ok = bare.withCString { inet_pton(AF_INET6, $0, &addr) == 1 }
            if ok {
                let bytes = withUnsafeBytes(of: &addr) { Array($0) }
                // fd7a:115c:a1e0::/48
                if bytes.count == 16 &&
                   bytes[0] == 0xfd && bytes[1] == 0x7a &&
                   bytes[2] == 0x11 && bytes[3] == 0x5c &&
                   bytes[4] == 0xa1 && bytes[5] == 0xe0 {
                    return true
                }
            }
        }
        return false
    }

    static func buildBaseURL(for endpoint: ParsedEndpoint) -> URL? {
        let scheme: String
        if let explicit = endpoint.scheme {
            scheme = explicit
        } else if isTrustedTailscaleHost(endpoint.host) {
            scheme = "http"
        } else {
            scheme = "https"
        }
        let bare = endpoint.host.trimmingCharacters(in: CharacterSet(charactersIn: "[]"))
        let formattedHost = bare.contains(":") ? "[\(bare)]" : bare
        let portSuffix = endpoint.port.map { ":\($0)" } ?? ""
        return URL(string: "\(scheme)://\(formattedHost)\(portSuffix)")
    }

    static func isValidOnePasswordRef(_ ref: String) -> Bool {
        let trimmed = ref.trimmingCharacters(in: .whitespacesAndNewlines)
        guard trimmed.hasPrefix("op://"), trimmed.count <= 240 else { return false }
        guard !trimmed.unicodeScalars.contains(where: { CharacterSet.newlines.contains($0) || CharacterSet.controlCharacters.contains($0) }) else { return false }
        let body = String(trimmed.dropFirst(5))
        let segments = body.split(separator: "/", omittingEmptySubsequences: false)
        guard segments.count >= 3, segments.allSatisfy({ !$0.trimmingCharacters(in: .whitespaces).isEmpty && !$0.hasPrefix("-") }) else {
            return false
        }
        return true
    }

    static func buildSSHURL(_ raw: String) -> URL? {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, trimmed.count <= 128 else { return nil }
        guard !trimmed.contains(where: { $0.isWhitespace || $0 == "/" || $0 == "?" || $0 == "#" }) else { return nil }

        let userPart: String?
        let hostPortPart: String
        if let atIdx = trimmed.firstIndex(of: "@") {
            guard trimmed.lastIndex(of: "@") == atIdx else { return nil }
            let u = String(trimmed[..<atIdx])
            guard !u.isEmpty, u.count <= 64,
                  let first = u.first, first.isASCII && (first.isLetter || first.isNumber) else {
                return nil
            }
            let allowedUser = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")
            guard u.unicodeScalars.allSatisfy({ allowedUser.contains($0) }) else { return nil }
            userPart = u
            hostPortPart = String(trimmed[trimmed.index(after: atIdx)...])
        } else {
            userPart = nil
            hostPortPart = trimmed
        }

        guard !hostPortPart.hasPrefix("-"),
              let ep = parseEndpoint(hostPortPart),
              ep.scheme == nil else {
            return nil
        }

        let bare = ep.host.trimmingCharacters(in: CharacterSet(charactersIn: "[]"))
        let formattedHost = bare.contains(":") ? "[\(bare)]" : bare
        let userPrefix = userPart.map { "\($0)@" } ?? ""
        let portSuffix = ep.port.map { ":\($0)" } ?? ""
        return URL(string: "ssh://\(userPrefix)\(formattedHost)\(portSuffix)")
    }
}

// Matches components/jetkvm_mdns/jetkvm_mdns_core.c TXT record keys.
struct JetKVMMDNSTxtRecord: Equatable, Sendable {
    var deviceID: String
    var isSetup: Bool
    var firmwareVersion: String

    static func parse(_ dict: [String: String]) -> JetKVMMDNSTxtRecord? {
        guard let id = dict["id"], !id.isEmpty else { return nil }
        return JetKVMMDNSTxtRecord(
            deviceID: id,
            isSetup: dict["setup"] == "true",
            firmwareVersion: dict["version"] ?? "unknown"
        )
    }
}

struct MacDisplayHistory: Codable, Equatable, Sendable {
    var cpu: [Double]
    var ram: [Double]
    var down: [Double]
    var up: [Double]
    var net: [Double]
    var agents: [Double]
    var calls: [Double]

    static func parse(_ raw: [String: Any]?) -> MacDisplayHistory? {
        guard let raw else { return nil }
        func doubles(_ key: String, fallback: String? = nil) -> [Double] {
            let arr = (raw[key] as? [NSNumber]) ?? (fallback.flatMap { raw[$0] as? [NSNumber] }) ?? []
            return arr.suffix(60).map(\.doubleValue)
        }
        return MacDisplayHistory(
            cpu: doubles("cpu"),
            ram: doubles("ram"),
            down: doubles("down", fallback: "netDown"),
            up: doubles("up", fallback: "netUp"),
            net: doubles("net", fallback: "netTotal"),
            agents: doubles("agents", fallback: "mcp"),
            calls: doubles("calls", fallback: "mcpCalls")
        )
    }

    func wireDict() -> [String: Any] {
        [
            "cpu": Array(cpu.suffix(60)),
            "ram": Array(ram.suffix(60)),
            "down": Array(down.suffix(60)),
            "up": Array(up.suffix(60)),
            "net": Array(net.suffix(60)),
            "agents": Array(agents.suffix(60)),
            "calls": Array(calls.suffix(60))
        ]
    }
}

struct MacDisplayTelemetry: Codable, Equatable, Sendable {
    var missing: Bool?
    var cpu: Double
    var ram: Double
    var down: Double
    var up: Double
    var net: Double?
    var agents: Int
    var calls: Int
    var bound: Double?
    var netBound: Double?
    var agentBound: Double?
    var history: MacDisplayHistory?

    static func parse(_ raw: [String: Any]?) -> MacDisplayTelemetry? {
        guard let raw else { return nil }
        let missing = raw["missing"] as? Bool
        let cpu = (raw["cpu"] as? NSNumber)?.doubleValue ?? 0
        let ram = (raw["ram"] as? NSNumber)?.doubleValue ?? 0
        let down = ((raw["down"] ?? raw["netDown"]) as? NSNumber)?.doubleValue ?? 0
        let up = ((raw["up"] ?? raw["netUp"]) as? NSNumber)?.doubleValue ?? 0
        let net = ((raw["net"] ?? raw["netTotal"]) as? NSNumber)?.doubleValue
        let agents = (raw["agents"] as? NSNumber)?.intValue ?? 0
        let calls = ((raw["calls"] ?? raw["mcpCalls"]) as? NSNumber)?.intValue ?? 0
        let bound = (raw["bound"] as? NSNumber)?.doubleValue
        let netBound = ((raw["net_bound"] ?? raw["netBound"]) as? NSNumber)?.doubleValue
        let agentBound = ((raw["agent_bound"] ?? raw["agentBound"]) as? NSNumber)?.doubleValue
        let history = MacDisplayHistory.parse(raw["history"] as? [String: Any])
        return MacDisplayTelemetry(
            missing: missing,
            cpu: cpu,
            ram: ram,
            down: down,
            up: up,
            net: net,
            agents: agents,
            calls: calls,
            bound: bound,
            netBound: netBound,
            agentBound: agentBound,
            history: history
        )
    }

    func wireDict() -> [String: Any] {
        var out: [String: Any] = [
            "cpu": max(0, min(100, cpu)),
            "ram": max(0, min(100, ram)),
            "down": max(0, down),
            "up": max(0, up),
            "agents": max(0, agents),
            "calls": max(0, calls)
        ]
        if let missing { out["missing"] = missing }
        if let net { out["net"] = max(0, net) }
        if let bound { out["bound"] = max(5, bound) }
        if let netBound { out["net_bound"] = max(5, netBound) }
        if let agentBound { out["agent_bound"] = max(4, agentBound) }
        if let history { out["history"] = history.wireDict() }
        return out
    }
}

enum JSONValue: Codable, Equatable, Sendable {
    case null
    case bool(Bool)
    case number(Double)
    case string(String)
    case array([JSONValue])
    case object([String: JSONValue])

    init(from decoder: Decoder) throws {
        let container = try decoder.singleValueContainer()
        if container.decodeNil() {
            self = .null
        } else if let b = try? container.decode(Bool.self) {
            self = .bool(b)
        } else if let n = try? container.decode(Double.self) {
            self = .number(n)
        } else if let s = try? container.decode(String.self) {
            self = .string(s)
        } else if let arr = try? container.decode([JSONValue].self) {
            self = .array(arr)
        } else if let obj = try? container.decode([String: JSONValue].self) {
            self = .object(obj)
        } else {
            self = .null
        }
    }

    func encode(to encoder: Encoder) throws {
        var container = encoder.singleValueContainer()
        switch self {
        case .null: try container.encodeNil()
        case .bool(let b): try container.encode(b)
        case .number(let n): try container.encode(n)
        case .string(let s): try container.encode(s)
        case .array(let arr): try container.encode(arr)
        case .object(let obj): try container.encode(obj)
        }
    }

    static func fromAny(_ any: Any) -> JSONValue {
        if any is NSNull { return .null }
        if let n = any as? NSNumber {
            if CFGetTypeID(n) == CFBooleanGetTypeID() {
                return .bool(n.boolValue)
            }
            return .number(n.doubleValue)
        }
        if let s = any as? String { return .string(s) }
        if let arr = any as? [Any] { return .array(arr.map(fromAny)) }
        if let dict = any as? [String: Any] { return .object(dict.mapValues(fromAny)) }
        return .null
    }

    func toAny() -> Any {
        switch self {
        case .null: return NSNull()
        case .bool(let b): return b
        case .number(let n): return n
        case .string(let s): return s
        case .array(let arr): return arr.map { $0.toAny() }
        case .object(let obj): return obj.mapValues { $0.toAny() }
        }
    }
}

struct DeskCardWidget: Codable, Equatable, Sendable {
    var title: String
    var tag: String
    var value: String
    var tone: Int
    var bars: [Int]
    var rows: [[String]]
    var ttlSec: Int
    var ageSec: Int
    var mode: String?
    var faceId: String?
    var allRows: [[String]]?
    var statusTag: String?
    var layout: String? = nil
    var telemetry: MacDisplayTelemetry? = nil
    var rawTelemetry: [String: JSONValue]? = nil

    static let macFaceLayouts: Set<String> = [
        "pulse", "twin_dials", "channels", "traffic", "agent_watch", "mosaic"
    ]
    static let bambuFaceLayouts: Set<String> = [
        "bambu_build_plate", "bambu_time_dial", "bambu_thermals",
        "bambu_spool_rack", "bambu_layer_stack", "bambu_job_ticket"
    ]
    static let unraidFaceLayouts: Set<String> = [
        "unraid_array_bay", "unraid_container_wall", "unraid_airwaves",
        "unraid_load_rings", "unraid_topology", "unraid_strip_chart"
    ]
    static let allNativeFaceLayouts: Set<String> = macFaceLayouts.union(bambuFaceLayouts).union(unraidFaceLayouts)

    static func nativeMode(forLayout layout: String?) -> String? {
        guard let l = layout?.trimmingCharacters(in: .whitespacesAndNewlines), !l.isEmpty else { return nil }
        if macFaceLayouts.contains(l) { return "macface" }
        if bambuFaceLayouts.contains(l) { return "bambuface" }
        if unraidFaceLayouts.contains(l) { return "unraidface" }
        return nil
    }

    enum CodingKeys: String, CodingKey {
        case title, tag, value, tone, bars, rows, ttlSec, ageSec, mode, faceId, allRows, statusTag, layout, telemetry
    }

    init(
        title: String,
        tag: String,
        value: String,
        tone: Int,
        bars: [Int],
        rows: [[String]],
        ttlSec: Int,
        ageSec: Int,
        mode: String? = nil,
        faceId: String? = nil,
        allRows: [[String]]? = nil,
        statusTag: String? = nil,
        layout: String? = nil,
        telemetry: MacDisplayTelemetry? = nil,
        rawTelemetry: [String: JSONValue]? = nil
    ) {
        self.title = title
        self.tag = tag
        self.value = value
        self.tone = tone
        self.bars = bars
        self.rows = rows
        self.ttlSec = ttlSec
        self.ageSec = ageSec
        self.mode = mode
        self.faceId = faceId
        self.allRows = allRows
        self.statusTag = statusTag
        self.layout = layout
        self.telemetry = telemetry
        self.rawTelemetry = rawTelemetry
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        title = try c.decode(String.self, forKey: .title)
        tag = try c.decode(String.self, forKey: .tag)
        value = try c.decode(String.self, forKey: .value)
        tone = try c.decode(Int.self, forKey: .tone)
        bars = try c.decode([Int].self, forKey: .bars)
        rows = try c.decode([[String]].self, forKey: .rows)
        ttlSec = try c.decode(Int.self, forKey: .ttlSec)
        ageSec = try c.decode(Int.self, forKey: .ageSec)
        mode = try c.decodeIfPresent(String.self, forKey: .mode)
        faceId = try c.decodeIfPresent(String.self, forKey: .faceId)
        allRows = try c.decodeIfPresent([[String]].self, forKey: .allRows)
        statusTag = try c.decodeIfPresent(String.self, forKey: .statusTag)
        layout = try c.decodeIfPresent(String.self, forKey: .layout)
        if let l = layout, Self.bambuFaceLayouts.contains(l) || Self.unraidFaceLayouts.contains(l) {
            telemetry = nil
            rawTelemetry = try c.decodeIfPresent([String: JSONValue].self, forKey: .telemetry)
        } else {
            telemetry = try c.decodeIfPresent(MacDisplayTelemetry.self, forKey: .telemetry)
            rawTelemetry = nil
        }
    }

    func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        try c.encode(title, forKey: .title)
        try c.encode(tag, forKey: .tag)
        try c.encode(value, forKey: .value)
        try c.encode(tone, forKey: .tone)
        try c.encode(bars, forKey: .bars)
        try c.encode(rows, forKey: .rows)
        try c.encode(ttlSec, forKey: .ttlSec)
        try c.encode(ageSec, forKey: .ageSec)
        try c.encodeIfPresent(mode, forKey: .mode)
        try c.encodeIfPresent(faceId, forKey: .faceId)
        try c.encodeIfPresent(allRows, forKey: .allRows)
        try c.encodeIfPresent(statusTag, forKey: .statusTag)
        try c.encodeIfPresent(layout, forKey: .layout)
        if let rawTelemetry, !(layout.map { Self.macFaceLayouts.contains($0) } ?? false) {
            try c.encode(rawTelemetry, forKey: .telemetry)
        } else {
            try c.encodeIfPresent(telemetry, forKey: .telemetry)
        }
    }

    func resolvedNativeFaceTTL(defaultTTL: Int = 45) -> Int {
        var telTtl = 0
        if case .number(let n)? = rawTelemetry?["ttl_sec"] {
            telTtl = Int(n)
        } else if case .number(let n)? = rawTelemetry?["ttlSec"] {
            telTtl = Int(n)
        }
        let best = max(ttlSec, telTtl)
        return max(45, best > 0 ? best : defaultTTL)
    }

    static func fromDeviceCardEnvelope(_ root: [String: Any], fallbackTitle: String) -> DeskCardWidget? {
        if let avail = root["available"] as? Bool, !avail {
            return nil
        }
        let elapsedSec = max(0, ((root["elapsed_sec"] ?? root["elapsedSec"]) as? NSNumber)?.intValue ?? 0)
        guard let card = (root["card"] as? [String: Any]) ?? (root["available"] == nil ? root : nil) else {
            return nil
        }
        let rawLayout = (card["layout"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
        let layout = (rawLayout?.isEmpty == false && rawLayout != "none") ? rawLayout : nil
        let isHomelab = layout.map { bambuFaceLayouts.contains($0) || unraidFaceLayouts.contains($0) } ?? false
        let isMacFace = layout.map { macFaceLayouts.contains($0) } ?? false
        let telDict = card["telemetry"] as? [String: Any]
        let macTel = (!isHomelab && telDict != nil) ? MacDisplayTelemetry.parse(telDict) : nil
        let rawTel = (isHomelab && telDict != nil) ? telDict?.mapValues(JSONValue.fromAny) : nil

        let ttlRaw = ((card["ttl_sec"] ?? card["ttlSec"]) as? NSNumber)?.intValue ?? 0
        let ageRaw = ((card["age_sec"] ?? card["ageSec"]) as? NSNumber)?.intValue ?? 0
        let ttlSec = ttlRaw > 0 ? ttlRaw : (isHomelab ? 900 : 45)
        let ageSec = max(0, ageRaw + elapsedSec)

        let rawTitle = (card["title"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
        let title: String
        if let rawTitle, !rawTitle.isEmpty {
            title = rawTitle
        } else if let layout, !layout.isEmpty {
            title = fallbackTitle.isEmpty ? layout : fallbackTitle
        } else {
            title = fallbackTitle.isEmpty ? "Display Card" : fallbackTitle
        }

        let rawTag = (card["tag"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
        let tag = (rawTag?.isEmpty == false) ? rawTag! : "LIVE"

        let rawValue = (card["value"] as? String)?.trimmingCharacters(in: .whitespacesAndNewlines)
        let value: String
        if let rawValue, !rawValue.isEmpty {
            value = rawValue
        } else if let macTel, macTel.missing != true {
            value = "\(Int(macTel.cpu.rounded()))% CPU"
        } else {
            value = "--"
        }

        let tone = max(1, min(5, (card["tone"] as? NSNumber)?.intValue ?? 1))
        let bars = (card["bars"] as? [NSNumber])?.map(\.intValue) ?? []
        let rows = (card["rows"] as? [[String]]) ?? []
        let mode = nativeMode(forLayout: layout) ?? (isMacFace ? "macface" : "deskhub")

        return DeskCardWidget(
            title: title,
            tag: tag,
            value: value,
            tone: tone,
            bars: bars,
            rows: rows,
            ttlSec: ttlSec,
            ageSec: ageSec,
            mode: mode,
            faceId: layout,
            layout: layout,
            telemetry: macTel,
            rawTelemetry: rawTel
        )
    }

    func clampedWirePayload(activate: Bool) -> [String: Any] {
        let cleanTitle = String(title.trimmingCharacters(in: .whitespacesAndNewlines).prefix(24))
        let cleanTag = String((tag.isEmpty ? "LIVE" : tag).trimmingCharacters(in: .whitespacesAndNewlines).prefix(15))
        let cleanValue = String(value.trimmingCharacters(in: .whitespacesAndNewlines).prefix(18))
        let cleanTone = max(1, min(5, tone))
        let cleanTtl = max(5, min(3600, ttlSec > 0 ? ttlSec : 120))
        let cleanAge = max(0, min(604800, ageSec))
        let cleanBars = Array(bars.suffix(16)).map { max(0, min(100, $0)) }
        let cleanRows: [[String]] = Array(rows.prefix(3)).compactMap { pair in
            guard pair.count >= 2 else { return nil }
            let k = String(pair[0].trimmingCharacters(in: .whitespacesAndNewlines).prefix(12))
            let v = String(pair[1].trimmingCharacters(in: .whitespacesAndNewlines).prefix(16))
            if k.isEmpty && v.isEmpty { return nil }
            return [k, v]
        }
        var payload: [String: Any] = [
            "title": cleanTitle.isEmpty ? "Desk Hub" : cleanTitle,
            "tag": cleanTag,
            "value": cleanValue.isEmpty ? "--" : cleanValue,
            "tone": cleanTone,
            "bars": cleanBars,
            "rows": cleanRows,
            "ttl_sec": cleanTtl,
            "age_sec": cleanAge,
            "activate": activate
        ]
        if let layout = layout?.trimmingCharacters(in: .whitespacesAndNewlines), !layout.isEmpty {
            payload["layout"] = layout
            if let rawTelemetry, !Self.macFaceLayouts.contains(layout) {
                payload["telemetry"] = rawTelemetry.mapValues { $0.toAny() }
            } else if let telemetry {
                payload["telemetry"] = telemetry.wireDict()
            }
        }
        return payload
    }
}

struct DeskHubFeedFace: Codable, Equatable, Sendable {
    var id: String
    var title: String
    var value: String
    var tone: Int
    var bars: [Int]
    var rows: [[String]]
    var ttlSec: Int
    var ageSec: Int
}

struct DeskWidgetRowBinding: Codable, Equatable, Sendable {
    var point: String
    var label: String
}

struct DeskWidgetRecipe: Codable, Equatable, Sendable {
    var preset: String
    var title: String
    var tone: Int
    var primaryPoint: String
    var sparkSource: String
    var rows: [DeskWidgetRowBinding]
}

struct LiveDeviceOverride: Codable, Equatable, Sendable {
    var name: String?
    var screen: String?
    var ssh: String?
    var model: String?
    var opTokenRef: String?
    var widgetMode: String?
    var widgetFaceId: String?
    var widgetRecipe: DeskWidgetRecipe?
    var customWidget: DeskCardWidget?
}

struct ManualLiveDeviceEntry: Codable, Equatable, Identifiable, Sendable {
    var id: String
    var name: String
    var host: String
    var ip: String
    var screen: String
    var model: String
    var ssh: String
}

struct LiveMediaItem: Codable, Equatable, Sendable {
    var id: String
    var filename: String
    var size: String
    var source: String
    var mounted: Bool
}

struct LiveWOLDevice: Codable, Equatable, Sendable {
    var name: String
    var macAddress: String
    var broadcastIP: String?
}

struct LiveLadderTier: Codable, Equatable, Sendable {
    var id: String
    var tier: String
    var endpoint: String
    var state: String
    var detail: String
}

struct LiveAgentActor: Codable, Equatable, Sendable {
    var agent: String
    var model: String
    var role: String
    var action: String
    var inFlight: Bool
    var isInput: Bool
}

struct LiveAuditEvent: Codable, Equatable, Sendable, Identifiable {
    var id: String
    var seq: Int
    var timestampMs: Double
    var actorKind: String
    var actor: String
    var model: String
    var hostName: String
    var detail: String
    var outcome: String
    var persisted: Bool
}

struct LiveDevicePollSnapshot: Equatable, Sendable {
    var latencyMs: Int?
    var videoReady: Bool = false
    var videoError: String?
    var streamingViewers: Int?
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
    var displayRotation: String?
    var backlightBrightness: Int?
    var backlightDimAfter: Int?
    var backlightOffAfter: Int?
    var usbDebuggingActive: Bool = false
    var tailscaleOnlyEnabled: Bool = false
    var jigglerEnabled: Bool = false
    var force1080p60Enabled: Bool?
    var heldKeyCount: Int = 0
    var heldModifiersMask: Int = 0
    var capsLockOn: Bool = false
    var personControlUntil: Date?
    var viewerConnected: Bool = false
    var viewerSource: String?
    var viewerPeer: String?
    var viewerConnectedMs: Int?
    var uptimeSeconds: Int?
    var resetReason: String?
    var liveAgents: [LiveAgentActor] = []
    var lastAgentName: String?
    var lastModelName: String?
    var auditCardAvailable: Bool = false
    var auditChainIntact: Bool?
    var auditVerifiedLines: Int?
    var auditFileBytes: Int?
    var netTxBps: Int?
    var netRxBps: Int?
    var auditEvents: [LiveAuditEvent] = []
    var wolDevices: [LiveWOLDevice] = []
    var tokenRole: String?
    var osServicesConnected: Bool = false
    var osServicesStatusReady: Bool = false
    var osServicesVersion: String?
    var osServicesVideoActive: Bool = false
    var osServicesVideoEnabledSetting: Bool = false
    var osServicesCaptureDisplay: String?
    var osServicesAvailableDisplays: [String] = []
    var guestClipboardReady: Bool = false
    var guestTerminalReady: Bool = false
    var hostCpuPct: Double?
    var hostMemPct: Int?
    var hostLoad1m: Double?
    var hostThermalState: Int?
    var hostOnAc: Bool?
    var hostBatteryPct: Int?
    var hostSessionLocked: Bool?
    var hostSensitiveContext: Bool?
    var media: [LiveMediaItem]?
    var deskCard: DeskCardWidget?
    var rttHistory: [Int] = []
    var mcpHistory: [Int] = []
    var netHistory: [Int] = []
    var screenshotDataURL: String?
    var screenshotWidth: Int?
    var screenshotHeight: Int?
    var screenshotCapturedAt: Date?
    var fault: String?
    var authError: String?
}

struct LiveDeviceUIModel: Codable, Equatable, Identifiable, Sendable {
    var id: String
    var name: String
    var screen: String
    var isManual: Bool
    var isCheckingInitial: Bool
    var age: Int?
    var capturedAtMs: Double?
    var liveImage: String?
    var keepCachedImage: Bool?
    var screenshotWidth: Int?
    var screenshotHeight: Int?
    var model: String
    var ip: String
    var lanIP: String?
    var ipv6Address: String?
    var networkInterface: String?
    var sku: String?
    var deviceID: String?
    var macAddress: String?
    var wifiConnected: Bool
    var wifiSSID: String?
    var wifiRSSI: Int?
    var wifiHotspotActive: Bool
    var wifiHotspotSSID: String?
    var wifiHotspotStations: Int
    var cloudConnected: Bool
    var cloudDomain: String?
    var displayRotation: String?
    var backlightBrightness: Int?
    var backlightDimAfter: Int?
    var backlightOffAfter: Int?
    var usbDebuggingActive: Bool
    var tailscaleOnlyEnabled: Bool
    var jigglerEnabled: Bool
    var force1080p60Enabled: Bool?
    var heldKeyCount: Int
    var heldModifiersMask: Int
    var capsLockOn: Bool
    var webUIControlActive: Bool
    var viewerConnected: Bool
    var viewerSource: String?
    var viewerPeer: String?
    var viewerConnectedMs: Int?
    var localWebRTCOpen: Bool
    var uptimeSeconds: Int?
    var resetReason: String?
    var liveAgents: [LiveAgentActor]
    var lastAgentName: String?
    var lastModelName: String?
    var auditCardAvailable: Bool
    var auditChainIntact: Bool?
    var auditVerifiedLines: Int?
    var auditFileBytes: Int?
    var netTxBps: Int?
    var netRxBps: Int?
    var wolDevices: [LiveWOLDevice]
    var host: String
    var baseURL: String
    var ssh: String
    var tailscaleOnline: Bool
    var latency: Int?
    var relay: Bool
    var relayCode: String?
    var layout: String?
    var quality: String
    var resolutionLabel: String?
    var fps: Int?
    var streamingViewers: Int?
    var usbState: String?
    var firmware: String?
    var osServicesConnected: Bool
    var osServicesStatusReady: Bool
    var osServicesVersion: String?
    var osServicesVideoActive: Bool
    var osServicesVideoEnabledSetting: Bool
    var osServicesCaptureDisplay: String?
    var osServicesAvailableDisplays: [String]
    var guestClipboardReady: Bool
    var guestTerminalReady: Bool
    var hostCpuPct: Double?
    var hostMemPct: Int?
    var hostLoad1m: Double?
    var hostThermalState: Int?
    var hostOnAc: Bool?
    var hostBatteryPct: Int?
    var hostSessionLocked: Bool?
    var hostSensitiveContext: Bool?
    var tokenConfigured: Bool
    var tokenSource: String?
    var tokenRole: String?
    var authError: String?
    var fault: String?
    var lcdPage: Int
    var widgetMode: String?
    var widgetFaceId: String?
    var widgetRecipe: DeskWidgetRecipe?
    var deskCard: DeskCardWidget?
    var rttHistory: [Int]
    var mcpHistory: [Int]
    var netHistory: [Int]
    var media: [LiveMediaItem]
    var ladder: [LiveLadderTier]
    var isLive: Bool
}

enum PureLiveProjection {
    static func projectDevice(
        id: String,
        defaultName: String,
        host: String,
        ip: String,
        defaultMAC: String?,
        defaultModel: String,
        isManual: Bool = false,
        tailscaleOnline: Bool,
        directAddr: String?,
        relayCode: String?,
        defaultSSH: String,
        defaultScreen: String,
        override ov: LiveDeviceOverride?,
        hasKeychainToken: Bool,
        snapshot snap: LiveDevicePollSnapshot?,
        lcdPage: Int,
        isPendingActivation: Bool = false,
        localWebRTCOpen: Bool = false,
        now: Date
    ) -> LiveDeviceUIModel {
        let opRef = ov?.opTokenRef
        let hasOpRef = opRef != nil && !(opRef?.isEmpty ?? true)
        let hasToken = hasKeychainToken || hasOpRef
        let tokenSource = hasOpRef ? "1Password" : (hasKeychainToken ? "Local Vault" : nil)

        let model = ov?.model ?? defaultModel
        let parsed = JetKVMHostValidator.parseEndpoint(host)
        let resolvedURL = parsed.flatMap { JetKVMHostValidator.buildBaseURL(for: $0) }
        let baseScheme = resolvedURL?.scheme ?? (JetKVMHostValidator.isTrustedTailscaleHost(host) ? "http" : "https")
        let baseURL = resolvedURL?.absoluteString ?? "\(baseScheme)://\(host)"

        var screen = ov?.screen ?? defaultScreen
        if ov?.screen == nil, let guestOS = snap?.guestOS {
            if guestOS == "macos" { screen = "mac" }
            else if guestOS == "windows" { screen = "windows" }
        }

        let isRelay = tailscaleOnline && directAddr == nil && relayCode != nil
        let webUILocked = (snap?.personControlUntil).map { $0 > now } ?? false
        let isCheckingInitial = isManual && hasToken && snap == nil

        let fault: String?
        if !tailscaleOnline {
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
        if !tailscaleOnline {
            ladder.append(LiveLadderTier(id: "ts-down", tier: "Tailscale WireGuard", endpoint: ip, state: "Failed", detail: "Peer offline in tailnet"))
        } else if let directAddr {
            let rttText = snap?.latencyMs.map { "\($0) ms HTTP RTT" } ?? "Direct UDP active"
            ladder.append(LiveLadderTier(id: "ts-direct", tier: "Tailscale Direct UDP", endpoint: directAddr, state: "Selected", detail: rttText))
            if let relayCode {
                ladder.append(LiveLadderTier(id: "ts-derp", tier: "Tailscale DERP (\(relayCode))", endpoint: "derp-\(relayCode)", state: "Standby", detail: "Fallback relay ready"))
            }
        } else if let relayCode {
            ladder.append(LiveLadderTier(id: "ts-direct", tier: "Tailscale Direct UDP", endpoint: ip, state: "Skipped", detail: "No direct UDP path"))
            ladder.append(LiveLadderTier(id: "ts-derp", tier: "Tailscale DERP (\(relayCode))", endpoint: "derp-\(relayCode)", state: "Selected", detail: snap?.latencyMs.map { "\($0) ms relayed" } ?? "Relayed"))
        } else {
            let state = fault == "Offline" ? "Failed" : (isCheckingInitial ? "Standby" : "Selected")
            let detail = snap?.latencyMs.map { "\($0) ms HTTP RTT" } ?? (fault == "Offline" ? "Endpoint unreachable" : (isCheckingInitial ? "Probing endpoint…" : "Direct endpoint"))
            ladder.append(LiveLadderTier(id: "direct-host", tier: JetKVMHostValidator.isTrustedTailscaleHost(host) ? "Tailscale Endpoint" : "HTTPS Endpoint", endpoint: host, state: state, detail: detail))
        }

        let apiFailed = fault == "Token invalid" || fault == "API off" || fault == "Insecure HTTP"
        let apiVerified = snap?.tokenRole != nil
        ladder.append(LiveLadderTier(
            id: "api-http",
            tier: "JetKVM API (\(baseScheme.uppercased()))",
            endpoint: "\(host)/api/rpc",
            state: !hasToken ? "Standby" : (apiFailed ? "Failed" : (apiVerified ? "Selected" : "Standby")),
            detail: !hasToken ? "Awaiting API token" : (snap?.tokenRole.map { "\($0) token authenticated" } ?? (snap?.authError ?? "Verifying token…"))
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

        let customName = ov?.name?.trimmingCharacters(in: .whitespacesAndNewlines)
        let customSSH = ov?.ssh?.trimmingCharacters(in: .whitespacesAndNewlines)
        let resolvedName = (customName?.isEmpty == false) ? customName! : defaultName
        let wMode = ov?.widgetMode
        let wFace = ov?.widgetFaceId
        let activeCard: DeskCardWidget?
        if !isPendingActivation, wMode == "custom", let cw = ov?.customWidget {
            activeCard = cw
        } else if let sc = snap?.deskCard {
            activeCard = sc
        } else {
            activeCard = isPendingActivation ? nil : ov?.customWidget
        }

        return LiveDeviceUIModel(
            id: id,
            name: resolvedName,
            screen: screen,
            isManual: isManual,
            isCheckingInitial: isCheckingInitial,
            age: ageSeconds,
            capturedAtMs: capturedMs,
            liveImage: snap?.screenshotDataURL,
            keepCachedImage: nil,
            screenshotWidth: snap?.screenshotWidth,
            screenshotHeight: snap?.screenshotHeight,
            model: model,
            ip: ip,
            lanIP: snap?.lanIP,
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
            displayRotation: snap?.displayRotation,
            backlightBrightness: snap?.backlightBrightness,
            backlightDimAfter: snap?.backlightDimAfter,
            backlightOffAfter: snap?.backlightOffAfter,
            usbDebuggingActive: snap?.usbDebuggingActive ?? false,
            tailscaleOnlyEnabled: snap?.tailscaleOnlyEnabled ?? false,
            jigglerEnabled: snap?.jigglerEnabled ?? false,
            force1080p60Enabled: snap?.force1080p60Enabled,
            heldKeyCount: snap?.heldKeyCount ?? 0,
            heldModifiersMask: snap?.heldModifiersMask ?? 0,
            capsLockOn: snap?.capsLockOn ?? false,
            webUIControlActive: webUILocked,
            viewerConnected: snap?.viewerConnected ?? false,
            viewerSource: snap?.viewerSource,
            viewerPeer: snap?.viewerPeer,
            viewerConnectedMs: snap?.viewerConnectedMs,
            localWebRTCOpen: localWebRTCOpen,
            uptimeSeconds: snap?.uptimeSeconds,
            resetReason: snap?.resetReason,
            liveAgents: snap?.liveAgents ?? [],
            lastAgentName: snap?.lastAgentName,
            lastModelName: snap?.lastModelName,
            auditCardAvailable: snap?.auditCardAvailable ?? false,
            auditChainIntact: snap?.auditChainIntact,
            auditVerifiedLines: snap?.auditVerifiedLines,
            auditFileBytes: snap?.auditFileBytes,
            netTxBps: snap?.netTxBps,
            netRxBps: snap?.netRxBps,
            wolDevices: snap?.wolDevices ?? [],
            host: host,
            baseURL: baseURL,
            ssh: (customSSH?.isEmpty == false) ? customSSH! : defaultSSH,
            tailscaleOnline: tailscaleOnline,
            latency: snap?.latencyMs,
            relay: isRelay,
            relayCode: relayCode,
            layout: snap?.keyboardLayout,
            quality: "Auto",
            resolutionLabel: snap?.resolutionLabel,
            fps: snap?.fps,
            streamingViewers: snap?.streamingViewers,
            usbState: snap?.usbState,
            firmware: snap?.firmware,
            osServicesConnected: snap?.osServicesConnected ?? false,
            osServicesStatusReady: snap?.osServicesStatusReady ?? false,
            osServicesVersion: snap?.osServicesVersion,
            osServicesVideoActive: snap?.osServicesVideoActive ?? false,
            osServicesVideoEnabledSetting: snap?.osServicesVideoEnabledSetting ?? false,
            osServicesCaptureDisplay: snap?.osServicesCaptureDisplay,
            osServicesAvailableDisplays: snap?.osServicesAvailableDisplays ?? [],
            guestClipboardReady: snap?.guestClipboardReady ?? false,
            guestTerminalReady: snap?.guestTerminalReady ?? false,
            hostCpuPct: snap?.hostCpuPct,
            hostMemPct: snap?.hostMemPct,
            hostLoad1m: snap?.hostLoad1m,
            hostThermalState: snap?.hostThermalState,
            hostOnAc: snap?.hostOnAc,
            hostBatteryPct: snap?.hostBatteryPct,
            hostSessionLocked: snap?.hostSessionLocked,
            hostSensitiveContext: snap?.hostSensitiveContext,
            tokenConfigured: hasToken,
            tokenSource: tokenSource,
            tokenRole: snap?.tokenRole,
            authError: snap?.authError,
            fault: fault,
            lcdPage: lcdPage,
            widgetMode: wMode,
            widgetFaceId: wFace,
            widgetRecipe: ov?.widgetRecipe,
            deskCard: activeCard,
            rttHistory: snap?.rttHistory ?? [],
            mcpHistory: snap?.mcpHistory ?? [],
            netHistory: snap?.netHistory ?? [],
            media: snap?.media ?? [],
            ladder: ladder,
            isLive: true
        )
    }
}
