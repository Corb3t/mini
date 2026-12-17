import SwiftUI
import WebKit
import AppKit

// MARK: - Launch Arguments

struct AppOptions {
    var windowMode: Bool = false
    var selfTest: Bool = false
    var liveProbe: Bool = false
    var initialMode: FleetSourceMode = .live

    static let current: AppOptions = {
        var o = AppOptions()
        let args = CommandLine.arguments
        o.windowMode = args.contains("--window")
        o.selfTest = args.contains("--self-test")
        o.liveProbe = args.contains("--live-probe")
        if args.contains("--demo") {
            o.initialMode = .ideal
        }
        if let idx = args.firstIndex(of: "--scenario"), idx + 1 < args.count,
           let mode = FleetSourceMode(rawValue: args[idx + 1]) {
            o.initialMode = mode
        }
        return o
    }()
}

// MARK: - Detached KVM Session Window Coordinator

@MainActor
final class DetachedWindowManager {
    static let shared = DetachedWindowManager()
    private var controllers: [String: (NSWindow, CommandCenterWebController)] = [:]

    func openConsole(deviceId: String, name: String, host: String, model: String, fleetMode: FleetSourceMode, appearance: AppearanceMode) {
        if let (win, existing) = controllers[deviceId], win.isVisible {
            existing.setAppearance(appearance)
            existing.selectFleetMode(fleetMode)
            win.makeKeyAndOrderFront(nil)
            NSApplication.shared.activate(ignoringOtherApps: true)
            return
        }
        let hash = "detached=1&node=console&data=\(fleetMode.rawValue)&id=\(deviceId)&theme=\(appearance.rawValue)"
        let subController = CommandCenterWebController(
            initialHash: hash,
            frameSize: CGSize(width: 720, height: 500),
            enableLiveBinding: true
        )
        subController.fleetMode = fleetMode
        subController.appearance = appearance

        let view = CommandCenterWebSurface(controller: subController)
            .frame(width: 720, height: 500)
            .background(.regularMaterial)
            .preferredColorScheme(appearance.colorScheme)

        let vc = NSHostingController(rootView: view)
        let win = NSWindow(contentViewController: vc)
        win.title = "\(name) · \(model) (\(host))"
        win.styleMask = [.titled, .closable, .miniaturizable]
        win.center()
        win.isReleasedWhenClosed = false
        win.makeKeyAndOrderFront(nil)
        NSApplication.shared.activate(ignoringOtherApps: true)
        controllers[deviceId] = (win, subController)
    }
}

// MARK: - Shipped MenuBarExtra Popover (Zero Debug Chrome — Exact 620×478 Surface)

struct MenuBarPopoverSurface: View {
    @ObservedObject var controller: CommandCenterWebController

    var body: some View {
        CommandCenterWebSurface(controller: controller)
            .frame(width: 620, height: 478)
            .background(.regularMaterial)
            .preferredColorScheme(controller.appearance.colorScheme)
    }
}

// MARK: - Desktop Window (--window mode: adds fleet source & appearance bar below the popover surface)

struct ReviewWindowPanel: View {
    @ObservedObject var controller: CommandCenterWebController

    var body: some View {
        VStack(spacing: 0) {
            MenuBarPopoverSurface(controller: controller)
            Divider()
            HStack(spacing: 10) {
                Label(controller.fleetMode.isLive ? "Tailscale" : "Demo", systemImage: controller.fleetMode.isLive ? "network" : "play.rectangle")
                    .font(.subheadline.weight(.semibold))
                    .fixedSize()

                Picker("Source", selection: Binding(
                    get: { controller.fleetMode },
                    set: { controller.selectFleetMode($0) }
                )) {
                    ForEach(FleetSourceMode.allCases) { item in
                        Text(item.label).tag(item)
                    }
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                .controlSize(.small)
                .frame(width: 224)

                Picker("Appearance", selection: Binding(
                    get: { controller.appearance },
                    set: { controller.setAppearance($0) }
                )) {
                    ForEach(AppearanceMode.allCases) { mode in
                        Text(mode.label).tag(mode)
                    }
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                .controlSize(.small)
                .frame(width: 162)

                Spacer()

                Menu {
                    Button("Devices", systemImage: "display.2") { controller.jumpTo("devices") }
                    Button("Console", systemImage: "display") { controller.jumpTo("console") }
                    Button("MCP activity", systemImage: "clock.arrow.circlepath") { controller.jumpTo("agents") }
                    Divider()
                    Button("Refresh Tailscale & Snapshots", systemImage: "arrow.clockwise") {
                        Task { await LiveFleetCoordinator.shared.refreshNow(includeScreenshots: true, forceMetadata: true) }
                    }
                    Divider()
                    Button("Command Center Settings…", systemImage: "gearshape") { controller.openPreferences() }
                        .keyboardShortcut(",")
                } label: {
                    Label("Actions", systemImage: "ellipsis.circle")
                        .font(.caption)
                }
                .menuStyle(.borderlessButton)
                .fixedSize()

                Button("Quit") { NSApplication.shared.terminate(nil) }
                    .controlSize(.small)
                    .keyboardShortcut("q")
            }
            .padding(.horizontal, 14)
            .padding(.vertical, 8)
            .background(.regularMaterial)
        }
        .preferredColorScheme(controller.appearance.colorScheme)
    }
}

// MARK: - Native macOS Settings Scene (⌘,)

struct NativePreferencesView: View {
    @ObservedObject var controller: CommandCenterWebController

    var body: some View {
        Form {
            Section("Appearance & Layout") {
                Picker("Appearance", selection: Binding(
                    get: { controller.appearance },
                    set: { controller.setAppearance($0) }
                )) {
                    ForEach(AppearanceMode.allCases) { mode in
                        Text(mode.label).tag(mode)
                    }
                }
                .pickerStyle(.segmented)

                Toggle("Launch JetKVM Command Center at Login", isOn: Binding(
                    get: { controller.launchAtLogin },
                    set: { controller.setLaunchAtLogin($0) }
                ))
            }

            Section("Fleet Source") {
                Picker("Source", selection: Binding(
                    get: { controller.fleetMode },
                    set: { controller.selectFleetMode($0) }
                )) {
                    Text("Live Tailscale Network").tag(FleetSourceMode.live)
                    Text("Demo · Online (4 devices)").tag(FleetSourceMode.ideal)
                    Text("Demo · Issues & Scale (8 devices)").tag(FleetSourceMode.edge)
                    Text("Demo · First-run Empty").tag(FleetSourceMode.empty)
                }
                Text("Live mode auto-discovers JetKVM Minis from your local Tailscale daemon and stores Bearer API tokens (jk_...) exclusively in the macOS Keychain.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
        }
        .formStyle(.grouped)
        .frame(width: 450, height: 260)
        .preferredColorScheme(controller.appearance.colorScheme)
    }
}

// MARK: - Automated Native + WebKit Gate (--self-test)

@MainActor
enum VerificationGate {
    enum GateError: Error {
        case didNotLoad
        case assertionFailed(String)
        case snapshotEncodingFailed(String)
    }

    static func runAll() async throws {
        try PureSwiftSelfTests.run()

        let outDir = URL(fileURLWithPath: ".build/snapshots")
        try FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)

        let controller = CommandCenterWebController(initialHash: "data=ideal", enableLiveBinding: false)
        controller.fleetMode = .ideal
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 620, height: 478),
            styleMask: [.borderless],
            backing: .buffered,
            defer: false
        )
        let host = NSHostingView(rootView: MenuBarPopoverSurface(controller: controller))
        window.contentView = host
        window.setContentSize(host.fittingSize)
        host.layoutSubtreeIfNeeded()

        for _ in 0..<150 {
            if let ready = try? await controller.webView.evaluateJavaScript("typeof window.setScenario === 'function'") as? Bool,
               ready { break }
            try await Task.sleep(for: .milliseconds(100))
        }
        guard try await controller.webView.evaluateJavaScript("typeof window.setScenario === 'function'") as? Bool == true else {
            throw GateError.didNotLoad
        }

        func captureWebView(_ wv: WKWebView, _ key: String) async throws {
            let shot = try await wv.takeSnapshot(configuration: nil)
            guard let raw = shot.tiffRepresentation,
                  let bitmap = NSBitmapImageRep(data: raw),
                  let png = bitmap.representation(using: .png, properties: [:]) else {
                throw GateError.snapshotEncodingFailed(key)
            }
            try png.write(to: outDir.appendingPathComponent("\(key).png"))
            print("Snapshot OK · \(key)")
        }

        // 1. Verify 2×2 paired grid layout, dimensions, zero overflow, and Light/Dark appearances across all 3 demo scenarios
        for scenario in DemoScenario.allCases {
            let count = scenario.expectedTileCount
            for (nsScheme, themeName) in [(NSAppearance.Name.aqua, "light"), (.darkAqua, "dark")] {
                window.appearance = NSAppearance(named: nsScheme)
                _ = try await controller.webView.evaluateJavaScript(
                    "window.setScenario('\(scenario.rawValue)'); document.documentElement.dataset.theme='\(themeName)'; true"
                )
                try await Task.sleep(for: .milliseconds(280))

                let checkJS = """
                document.querySelectorAll('.pick').length === \(count) &&
                document.querySelector('h1').innerText.includes('JetKVM') &&
                !document.querySelector('.proto-hud,.mode,.livebar,.identity .model') &&
                [...document.querySelectorAll('.identity')].every(node =>
                    node.offsetHeight <= 24 &&
                    node.querySelector('.hardware').offsetWidth <= 20 &&
                    node.querySelector('.machine').offsetWidth <= 92 &&
                    node.getBoundingClientRect().top >= node.parentNode.querySelector('.pair').getBoundingClientRect().bottom) &&
                document.querySelectorAll('.pair .lcd').length === \(count) &&
                document.querySelectorAll('.pair .host-frame').length === \(count) &&
                [...document.querySelectorAll('.pair')].every(row => {
                    const a = row.querySelector('.host-frame').getBoundingClientRect(), b = row.querySelector('.lcd').getBoundingClientRect();
                    return a.width >= 177.5 && b.width >= 99.5 && a.right <= b.left + 1 && Math.abs(a.height - b.height) < 2;
                }) &&
                (\(count) !== 4 || document.querySelector('.grid').scrollHeight <= document.querySelector('.grid').clientHeight + 1) &&
                [...document.images].every(im => im.naturalWidth > 0) &&
                document.body.scrollWidth <= window.innerWidth &&
                document.querySelector('footer').getBoundingClientRect().bottom <= window.innerHeight + 1
                """
                let key = "\(scenario.rawValue)-\(themeName)"
                guard try await controller.webView.evaluateJavaScript(checkJS) as? Bool == true else {
                    throw GateError.assertionFailed("\(key): 2x2 grid geometry check failed")
                }
                try await captureWebView(controller.webView, key)
            }
        }

        // 2. Verify live WAAPI FLIP motion
        window.setFrameOrigin(NSPoint(x: -2000, y: -2000))
        window.orderBack(nil)
        window.appearance = NSAppearance(named: .darkAqua)
        _ = try await controller.webView.evaluateJavaScript("window.setScenario('ideal'); document.documentElement.dataset.theme='dark'; true")
        try await Task.sleep(for: .milliseconds(250))
        let reduceMotion = try await controller.webView.evaluateJavaScript("matchMedia('(prefers-reduced-motion: reduce)').matches || document.hidden") as? Bool ?? true
        _ = try await controller.webView.evaluateJavaScript("document.querySelector('[data-unit=alex]').click(); true")
        try await Task.sleep(for: .milliseconds(45))
        let bezelAnimating = try await controller.webView.evaluateJavaScript(
            "document.getAnimations().some(a => a.effect?.target?.classList?.contains('bezel'))"
        ) as? Bool ?? false
        if !reduceMotion {
            guard bezelAnimating else {
                throw GateError.assertionFailed("motion.bezel: expected active WAAPI FLIP animation on .bezel")
            }
            print("Motion check OK · .bezel FLIP spring active")
        } else {
            guard !bezelAnimating else {
                throw GateError.assertionFailed("motion.reduced: expected no animation under Reduce Motion / hidden doc")
            }
            print("Motion check OK · respected reduced/hidden state")
        }
        try await Task.sleep(for: .milliseconds(320))

        // 3. Exercise reference + integrated workflows & assert ZERO vertical scroll clipping in compact sheets
        let steps: [(js: String, expectedText: String, selector: String, mustFitDialogWithoutScroll: Bool, key: String)] = [
            ("window.setScenario('ideal'); true", "Mac mini", ".identity", false, "detail-mini"),
            ("document.querySelector('[data-unit=alex]').click(); true", "Alexandria", ".device-info", false, "detail-nas"),
            ("document.querySelector('.device-info').click(); true", "Transport failover ladder", "dialog", true, "detail-hardware"),
            ("document.querySelector('[aria-label=Close]').click(); true", "Alexandria", ".device-info", false, "detail-grid"),
            ("document.querySelector('.titlebar .segment button:last-child').click(); true", "Unraid OS", ".target", false, "detail-switch"),
            ("document.querySelector('.large-pick').click(); true", "Host & KVM", "dialog", true, "detail-unraid"),
            ("document.querySelector('dialog .interactive-lcd').click(); true", "LCD p2/3", "dialog", true, "detail-lcd-page2"),
            ("document.querySelector('dialog .playback').click(); true", "Play demo", "dialog", true, "detail-paused"),
            ("document.querySelector('dialog .playback').click(); true", "Live demo", "dialog", true, "detail-resumed"),
            ("document.querySelector('[aria-label=Close]').click(); true", "Alexandria", ".device-info", false, "detail-switch-pair"),
            ("document.querySelector('.titlebar .segment button:first-child').click(); true", "Mac mini", ".identity", false, "detail-devices"),
            ("document.querySelector('[data-unit=mini]').click(); true", "Mac mini", ".target", false, "detail-select-mini"),
            ("document.querySelector('.actions .primary').click(); true", "Codex · screenshot", ".mcp-banner", false, "detail-console-mcp-ring"),
            ("document.querySelector('.back').click(); true", "Mac mini", ".identity", false, "detail-back-devices"),
            ("document.querySelector('[data-unit=win]').click(); true", "Windows PC", ".target", false, "detail-windows"),
            ("document.querySelectorAll('.enlarge')[2].click(); true", "Host & KVM", "dialog", true, "detail-paired-full"),
            ("document.querySelector('[aria-label=Close]').click(); true", "Windows PC", ".device-info", false, "detail-paired-grid"),
            ("document.querySelector('.actions .primary').click(); true", "Windows PC", ".console", false, "detail-paired-console"),
            ("document.querySelectorAll('.console-actions button')[2].click(); true", "Type clipboard via USB HID", "dialog", true, "detail-shortcuts-hid"),
            ("document.querySelector('[aria-label=Close]').click(); document.querySelectorAll('.console-actions button')[3].click(); true", "Save changes", "dialog", true, "detail-settings-media"),
            ("document.querySelector('[aria-label=Close]').click(); window.jumpTo('settings'); true", "General & Updates", ".settings-workspace", false, "detail-full-device-settings"),
            ("window.jumpTo('devices'); document.querySelector('.network').click(); true", "Simulated tailnet", "dialog", true, "detail-network"),
            ("document.querySelector('[aria-label=Close]').click(); window.setScenario('edge'); window.jumpTo('agents'); true", "Activity log", ".page", false, "detail-agents-edge"),
            ("window.jumpTo('devices'); true", "Builder", ".grid", false, "detail-edge-grid"),
            ("document.querySelector('[data-unit=build]').click(); true", "Wake USB", ".actions", false, "detail-no-hdmi-wake")
        ]

        for step in steps {
            _ = try await controller.webView.evaluateJavaScript(step.js)
            try await Task.sleep(for: .milliseconds(430))
            let dialogFitClause = step.mustFitDialogWithoutScroll
                ? "(!document.querySelector('dialog') || document.querySelector('dialog').scrollHeight <= document.querySelector('dialog').clientHeight + 2)"
                : "true"
            let verifyJS = """
            (document.querySelector('\(step.selector)')?.textContent || '').includes('\(step.expectedText)') &&
            !document.querySelector('.proto-hud') &&
            [...document.images].every(i => i.naturalWidth > 0) &&
            !document.querySelector('body > .screen') &&
            (!document.querySelector('dialog') || document.querySelector('dialog').scrollWidth <= document.querySelector('dialog').clientWidth + 1) &&
            \(dialogFitClause)
            """
            guard try await controller.webView.evaluateJavaScript(verifyJS) as? Bool == true else {
                let diag = try? await controller.webView.evaluateJavaScript(
                    "JSON.stringify([document.querySelector('\(step.selector)')?.textContent?.slice(0,120), document.querySelector('dialog')?.scrollHeight, document.querySelector('dialog')?.clientHeight])"
                ) as? String
                throw GateError.assertionFailed("\(step.key) failed: \(diag ?? "nil")")
            }
            if step.key.contains("console") {
                let consoleFits = try await controller.webView.evaluateJavaScript(
                    "!document.querySelector('.page.console') || document.querySelector('.page.console').scrollHeight <= document.querySelector('.page.console').clientHeight + 2"
                ) as? Bool ?? false
                guard consoleFits else {
                    throw GateError.assertionFailed("\(step.key): console actions overflowed vertically")
                }
            }
            try await captureWebView(controller.webView, step.key)
        }

        // 4. Verify Live Tailscale UI projection (honest unauthenticated + token setup sheet, zero fake overlays)
        let mockLivePayload = """
        window.__receiveLiveFleet({
          tailnet: 'dog-basilisk.ts.net',
          devices: [
            {
              id: 'mac-mini-kvm',
              name: 'Mac mini',
              screen: 'mac',
              age: null,
              capturedAtMs: null,
              liveImage: null,
              model: 'JetKVM Mini',
              ip: '100.123.147.117',
              lanIP: '100.123.147.117',
              macAddress: '80:F1:B2:DB:B4:EC',
              host: 'mac-mini-kvm.dog-basilisk.ts.net',
              baseURL: 'http://mac-mini-kvm.dog-basilisk.ts.net',
              ssh: 'mac-mini.dog-basilisk.ts.net',
              latency: null,
              relay: false,
              relayCode: 'tor',
              layout: 'en-US',
              quality: 'Auto',
              resolutionLabel: null,
              fps: null,
              streamingViewers: null,
              usbState: null,
              firmware: null,
              tokenConfigured: false,
              tokenSource: null,
              tokenRole: null,
              authError: null,
              fault: 'Needs token',
              lcdPage: 0,
              media: [],
              ladder: [{ id: 'ts', tier: 'Tailscale Direct UDP', endpoint: '100.123.147.117:41641', state: 'Selected', detail: 'Direct UDP active' }],
              isLive: true
            },
            {
              id: 'alexandria-kvm',
              name: 'Alexandria',
              screen: 'unraid',
              age: null,
              capturedAtMs: null,
              liveImage: null,
              model: 'JetKVM Mini',
              ip: '100.81.121.43',
              lanIP: '100.81.121.43',
              macAddress: '80:F1:B2:DC:4A:44',
              host: 'alexandria-kvm.dog-basilisk.ts.net',
              baseURL: 'http://alexandria-kvm.dog-basilisk.ts.net',
              ssh: 'root@alexandria.dog-basilisk.ts.net',
              latency: null,
              relay: false,
              relayCode: 'tor',
              layout: 'en-US',
              quality: 'Auto',
              resolutionLabel: null,
              fps: null,
              streamingViewers: null,
              usbState: null,
              firmware: null,
              tokenConfigured: false,
              tokenSource: null,
              tokenRole: null,
              authError: null,
              fault: 'Needs token',
              lcdPage: 0,
              media: [],
              ladder: [{ id: 'ts', tier: 'Tailscale Direct UDP', endpoint: '100.81.121.43:41641', state: 'Selected', detail: 'Direct UDP active' }],
              isLive: true
            }
          ]
        });
        window.setScenario('live');
        true
        """
        _ = try await controller.webView.evaluateJavaScript(mockLivePayload)
        try await Task.sleep(for: .milliseconds(320))
        let liveGridOK = try await controller.webView.evaluateJavaScript(
            "document.querySelectorAll('.pick').length === 2 && !document.querySelector('.feed-layer') && document.body.textContent.includes('80:F1:B2:DB:B4:EC') && document.body.textContent.includes('Connect token')"
        ) as? Bool ?? false
        guard liveGridOK else {
            throw GateError.assertionFailed("live-onboarding-dark: expected 2 live Minis with real MAC and zero fake feed overlays")
        }
        try await captureWebView(controller.webView, "live-onboarding-dark")

        _ = try await controller.webView.evaluateJavaScript("document.querySelector('.actions .primary').click(); true")
        try await Task.sleep(for: .milliseconds(260))
        let liveSettingsOK = try await controller.webView.evaluateJavaScript(
            "!!document.querySelector('dialog') && document.querySelector('dialog').textContent.includes('API token') && document.querySelector('dialog').scrollHeight <= document.querySelector('dialog').clientHeight + 2"
        ) as? Bool ?? false
        guard liveSettingsOK else {
            let diag = try? await controller.webView.evaluateJavaScript("JSON.stringify([document.querySelector('dialog')?.scrollHeight, document.querySelector('dialog')?.clientHeight])") as? String
            throw GateError.assertionFailed("live-token-sheet: dialog overflow or missing API token field \(diag ?? "nil")")
        }
        try await captureWebView(controller.webView, "live-token-sheet")

        // 5. Verify Dedicated Detached KVM Console Window (720×500)
        let detachedController = CommandCenterWebController(
            initialHash: "detached=1&node=console&data=ideal&id=mini&theme=dark",
            frameSize: CGSize(width: 720, height: 500),
            enableLiveBinding: false
        )
        let detachedWin = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 720, height: 500),
            styleMask: [.borderless],
            backing: .buffered,
            defer: false
        )
        detachedWin.appearance = NSAppearance(named: .darkAqua)
        let detachedHost = NSHostingView(
            rootView: CommandCenterWebSurface(controller: detachedController).frame(width: 720, height: 500)
        )
        detachedWin.contentView = detachedHost
        detachedHost.layoutSubtreeIfNeeded()

        for _ in 0..<100 {
            if let ready = try? await detachedController.webView.evaluateJavaScript("!!document.querySelector('.detached-console')") as? Bool,
               ready { break }
            try await Task.sleep(for: .milliseconds(80))
        }
        try await Task.sleep(for: .milliseconds(250))
        let detachedOK = try await detachedController.webView.evaluateJavaScript(
            "!!document.querySelector('.detached-console') && !document.querySelector('footer') && !document.querySelector('.back') && !!document.querySelector('.quick-macro-bar') && !!document.querySelector('.mcp-banner')"
        ) as? Bool ?? false
        guard detachedOK else {
            throw GateError.assertionFailed("detail-detached-window: missing dedicated detached console chrome")
        }
        try await captureWebView(detachedController.webView, "detail-detached-window")

        withExtendedLifetime((window, detachedWin)) {}
        print("ALL NATIVE + WEBKIT + LIVE PROJECTION + MOTION CHECKS PASSED (31 snapshots)")
    }

    static func runLiveProbe() async throws {
        let outDir = URL(fileURLWithPath: ".build/live-probe")
        try FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)

        let controller = CommandCenterWebController(initialHash: "data=live", enableLiveBinding: true)
        controller.fleetMode = .live
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 620, height: 478),
            styleMask: [.borderless],
            backing: .buffered,
            defer: false
        )
        window.appearance = NSAppearance(named: .darkAqua)
        let host = NSHostingView(rootView: MenuBarPopoverSurface(controller: controller))
        window.contentView = host
        window.setContentSize(host.fittingSize)
        host.layoutSubtreeIfNeeded()

        for _ in 0..<150 {
            if let ready = try? await controller.webView.evaluateJavaScript("typeof window.setScenario === 'function'") as? Bool,
               ready { break }
            try await Task.sleep(for: .milliseconds(100))
        }

        LiveFleetCoordinator.shared.isLiveModeActive = true
        await LiveFleetCoordinator.shared.refreshNow(includeScreenshots: true, forceMetadata: true)
        controller.pushLiveFleet(
            devices: LiveFleetCoordinator.shared.devices,
            suffix: LiveFleetCoordinator.shared.tailnetSuffix
        )

        for d in LiveFleetCoordinator.shared.devices {
            let shotLen = d.liveImage?.count ?? 0
            print("LIVE_DEVICE id=\(d.id) name=\"\(d.name)\" sku=\(d.sku ?? "nil") devID=\(d.deviceID ?? "nil") lanIP=\(d.lanIP ?? "nil") wifi=\"\(d.wifiSSID ?? "")\"(\(d.wifiRSSI.map(String.init) ?? "nil")) rot=\(d.displayRotation) bl=\(d.backlightBrightness) mac=\(d.macAddress ?? "nil") usb=\(d.usbState ?? "nil") fw=\(d.firmware ?? "nil") rttMs=\(d.latency.map(String.init) ?? "nil") shotLen=\(shotLen)")
        }

        func snap(_ key: String) async throws {
            try await Task.sleep(for: .milliseconds(360))
            let shot = try await controller.webView.takeSnapshot(configuration: nil)
            guard let raw = shot.tiffRepresentation,
                  let bitmap = NSBitmapImageRep(data: raw),
                  let png = bitmap.representation(using: .png, properties: [:]) else {
                throw GateError.snapshotEncodingFailed(key)
            }
            try png.write(to: outDir.appendingPathComponent("\(key).png"))
            print("LIVE_SNAPSHOT \(key).png")
        }

        _ = try await controller.webView.evaluateJavaScript("document.documentElement.dataset.theme='dark'; true")
        try await snap("01-grid-dark")

        window.appearance = NSAppearance(named: .aqua)
        _ = try await controller.webView.evaluateJavaScript("document.documentElement.dataset.theme='light'; true")
        try await snap("02-grid-light")

        window.appearance = NSAppearance(named: .darkAqua)
        _ = try await controller.webView.evaluateJavaScript("document.documentElement.dataset.theme='dark'; true")

        let ids = LiveFleetCoordinator.shared.devices.map(\.id)
        for (idx, devId) in ids.enumerated() {
            _ = try await controller.webView.evaluateJavaScript("window.jumpTo('devices'); window.selectDevice('\(devId)'); true")
            try await Task.sleep(for: .milliseconds(220))
            _ = try await controller.webView.evaluateJavaScript("document.querySelector('.target .lcd-pill')?.click(); true")
            try await snap("02b-lcd-home-\(idx)-\(devId)")
            _ = try await controller.webView.evaluateJavaScript("document.querySelectorAll('.lcd-filter button')[2]?.click(); true")
            try await snap("02c-lcd-about-\(idx)-\(devId)")
            _ = try await controller.webView.evaluateJavaScript("document.querySelector('[aria-label=Close]')?.click(); true")
            try await Task.sleep(for: .milliseconds(160))

            _ = try await controller.webView.evaluateJavaScript("window.jumpTo('console'); true")
            try await snap("03-console-\(idx)-\(devId)")

            _ = try await controller.webView.evaluateJavaScript("document.querySelector('.large-pick')?.click(); true")
            try await snap("04-preview-\(idx)-\(devId)")

            _ = try await controller.webView.evaluateJavaScript("document.querySelector('[aria-label=Close]')?.click(); true")
            try await Task.sleep(for: .milliseconds(160))
            _ = try await controller.webView.evaluateJavaScript("document.querySelector('.device-info')?.click(); true")
            try await snap("05-info-\(idx)-\(devId)")
            _ = try await controller.webView.evaluateJavaScript("document.querySelector('[aria-label=Close]')?.click(); true")
        }

        _ = try await controller.webView.evaluateJavaScript("window.jumpTo('agents'); true")
        try await snap("06-mcp-access")

        _ = try await controller.webView.evaluateJavaScript("window.jumpTo('devices'); document.querySelector('.network')?.click(); true")
        try await snap("07-tailscale-sheet")

        withExtendedLifetime(window) {}
    }
}

// MARK: - App Scenes (Clean MenuBarExtra + Optional Desktop Window + Settings Scene)

struct JetKVMMenuOnlyApp: App {
    @StateObject private var controller: CommandCenterWebController

    init() {
        let mode = AppOptions.current.initialMode
        let c = CommandCenterWebController(initialHash: "data=\(mode.rawValue)")
        c.fleetMode = mode
        c.onOpenDetachedConsole = { id, name, host, model in
            DetachedWindowManager.shared.openConsole(
                deviceId: id,
                name: name,
                host: host,
                model: model,
                fleetMode: c.fleetMode,
                appearance: c.appearance
            )
        }
        _controller = StateObject(wrappedValue: c)
        NSApplication.shared.setActivationPolicy(.accessory)
    }

    var body: some Scene {
        MenuBarExtra {
            MenuBarPopoverSurface(controller: controller)
        } label: {
            let badge = PureMenuBarRules.deriveBadge(from: controller.statusState)
            HStack(spacing: 4) {
                Image(systemName: badge.symbolName)
                if let text = badge.titleText {
                    Text(text)
                        .font(.system(size: 11, weight: .medium).monospacedDigit())
                }
            }
            .accessibilityLabel(badge.accessibilityLabel)
        }
        .menuBarExtraStyle(.window)

        Settings {
            NativePreferencesView(controller: controller)
        }
    }
}

struct JetKVMReviewWindowApp: App {
    @StateObject private var controller: CommandCenterWebController

    init() {
        let mode = AppOptions.current.initialMode
        let c = CommandCenterWebController(initialHash: "data=\(mode.rawValue)")
        c.fleetMode = mode
        c.onOpenDetachedConsole = { id, name, host, model in
            DetachedWindowManager.shared.openConsole(
                deviceId: id,
                name: name,
                host: host,
                model: model,
                fleetMode: c.fleetMode,
                appearance: c.appearance
            )
        }
        _controller = StateObject(wrappedValue: c)
        NSApplication.shared.setActivationPolicy(.regular)
    }

    var body: some Scene {
        MenuBarExtra {
            MenuBarPopoverSurface(controller: controller)
        } label: {
            let badge = PureMenuBarRules.deriveBadge(from: controller.statusState)
            HStack(spacing: 4) {
                Image(systemName: badge.symbolName)
                if let text = badge.titleText {
                    Text(text)
                        .font(.system(size: 11, weight: .medium).monospacedDigit())
                }
            }
            .accessibilityLabel(badge.accessibilityLabel)
        }
        .menuBarExtraStyle(.window)

        WindowGroup("JetKVM Command Center") {
            ReviewWindowPanel(controller: controller)
                .frame(width: 620)
                .fixedSize()
                .onAppear {
                    NSApplication.shared.activate(ignoringOtherApps: true)
                }
        }
        .defaultSize(width: 620, height: 520)
        .windowResizability(.contentSize)

        Settings {
            NativePreferencesView(controller: controller)
        }
    }
}

@main
enum JetKVMCommandCenterEntry {
    static func main() {
        _ = NSApplication.shared
        let opts = AppOptions.current
        if opts.selfTest {
            Task { @MainActor in
                do {
                    try await VerificationGate.runAll()
                    exit(EXIT_SUCCESS)
                } catch {
                    print("FAIL self-test: \(error)")
                    exit(EXIT_FAILURE)
                }
            }
            NSApplication.shared.run()
            exit(EXIT_FAILURE)
        }

        if opts.liveProbe {
            Task { @MainActor in
                do {
                    try await VerificationGate.runLiveProbe()
                    exit(EXIT_SUCCESS)
                } catch {
                    print("FAIL live-probe: \(error)")
                    exit(EXIT_FAILURE)
                }
            }
            NSApplication.shared.run()
            exit(EXIT_FAILURE)
        }

        if opts.windowMode {
            JetKVMReviewWindowApp.main()
        } else {
            JetKVMMenuOnlyApp.main()
        }
    }
}
