import Foundation
import SwiftUI

// MARK: - Domain Models & Menu Bar State Derivation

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

    var label: String {
        rawValue.capitalized
    }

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
        if state.activeMCPSessions > 0 {
            return MenuBarBadge(
                symbolName: "display.2",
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
}

// MARK: - JetKVM Mini API Wire Contracts (aligned with docs/api.md & components/jetkvm_mdns)

struct JetKVMJSONRPCRequest: Codable, Sendable {
    let jsonrpc: String
    let id: Int
    let method: String
    let params: [String: String]?

    init(id: Int = 1, method: String, params: [String: String]? = nil) {
        self.jsonrpc = "2.0"
        self.id = id
        self.method = method
        self.params = params
    }
}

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

// MARK: - Live Device Override & UI Projection Models

struct LiveDeviceOverride: Codable, Equatable, Sendable {
    var name: String?
    var screen: String?
    var ssh: String?
    var model: String?
    var opTokenRef: String?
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

struct LiveDeviceUIModel: Codable, Equatable, Identifiable, Sendable {
    var id: String
    var name: String
    var screen: String
    var age: Int?
    var capturedAtMs: Double?
    var liveImage: String?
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
    var displayRotation: String
    var backlightBrightness: Int
    var backlightDimAfter: Int
    var backlightOffAfter: Int
    var usbDebuggingActive: Bool
    var tailscaleOnlyEnabled: Bool
    var jigglerEnabled: Bool
    var wolDevices: [LiveWOLDevice]
    var host: String
    var baseURL: String
    var ssh: String
    var latency: Int?
    var relay: Bool
    var relayCode: String?
    var layout: String
    var quality: String
    var resolutionLabel: String?
    var fps: Int?
    var streamingViewers: Int?
    var usbState: String?
    var firmware: String?
    var osServicesConnected: Bool
    var osServicesVersion: String?
    var osServicesVideoActive: Bool
    var osServicesVideoEnabledSetting: Bool
    var osServicesCaptureDisplay: String?
    var osServicesAvailableDisplays: [String]
    var guestClipboardReady: Bool
    var guestTerminalReady: Bool
    var tokenConfigured: Bool
    var tokenSource: String?
    var tokenRole: String?
    var authError: String?
    var fault: String?
    var lcdPage: Int
    var media: [LiveMediaItem]
    var ladder: [LiveLadderTier]
    var isLive: Bool
}
