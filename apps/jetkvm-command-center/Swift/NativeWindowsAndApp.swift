import SwiftUI
import WebKit
import AppKit
import Combine

struct AppOptions {
    var windowMode: Bool = false
    var selfTest: Bool = false
    var liveProbe: Bool = false
    var demoUnlocked: Bool = false
    var initialMode: FleetSourceMode = .live
    var probeOutPath: String = ".build/live-probe"

    static let current: AppOptions = {
        var o = AppOptions()
        let args = CommandLine.arguments
        o.windowMode = args.contains("--window")
        o.selfTest = args.contains("--self-test")
        o.liveProbe = args.contains("--live-probe")
        if args.contains("--demo") {
            o.demoUnlocked = true
            o.initialMode = .ideal
        }
        if let idx = args.firstIndex(of: "--scenario"), idx + 1 < args.count,
           let mode = FleetSourceMode(rawValue: args[idx + 1]) {
            o.demoUnlocked = !mode.isLive
            o.initialMode = mode
        }
        if let outIdx = args.firstIndex(of: "--probe-out"), outIdx + 1 < args.count {
            o.probeOutPath = args[outIdx + 1]
        }
        return o
    }()
}

struct WindowRegistrationProbe: NSViewRepresentable {
    var isPopover: Bool = false

    final class ProbeView: NSView {
        var isPopover: Bool = false

        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            if let win = window {
                let pop = isPopover
                Task { @MainActor in
                    LiveFleetCoordinator.shared.registerCommandCenterWindow(win, isPopover: pop)
                }
            }
        }
    }

    func makeNSView(context: Context) -> NSView {
        let v = ProbeView(frame: .zero)
        v.isPopover = isPopover
        return v
    }

    func updateNSView(_ nsView: NSView, context: Context) {
        (nsView as? ProbeView)?.isPopover = isPopover
    }
}

@MainActor
final class DetachedWindowManager {
    static let shared = DetachedWindowManager()

    @MainActor
    private final class DetachedEntry: NSObject, NSWindowDelegate {
        let id: String
        let window: NSWindow
        let controller: CommandCenterWebController
        var onClose: ((String) -> Void)?

        init(id: String, window: NSWindow, controller: CommandCenterWebController) {
            self.id = id
            self.window = window
            self.controller = controller
            super.init()
            self.window.delegate = self
        }

        func windowWillClose(_ notification: Notification) {
            LiveFleetCoordinator.shared.unregisterCommandCenterWindow(window)
            controller.teardown()
            window.contentViewController = nil
            window.delegate = nil
            onClose?(id)
        }
    }

    private var entries: [String: DetachedEntry] = [:]

    func openConsole(deviceId: String, name: String, host: String, model: String, fleetMode: FleetSourceMode, appearance: AppearanceMode) {
        if let existing = entries[deviceId] {
            existing.controller.setAppearance(appearance)
            existing.controller.selectFleetMode(fleetMode)
            existing.window.makeKeyAndOrderFront(nil)
            NSApplication.shared.activate(ignoringOtherApps: true)
            return
        }

        var queryComps = URLComponents()
        queryComps.queryItems = [
            URLQueryItem(name: "detached", value: "1"),
            URLQueryItem(name: "node", value: "console"),
            URLQueryItem(name: "data", value: fleetMode.rawValue),
            URLQueryItem(name: "id", value: deviceId),
            URLQueryItem(name: "theme", value: appearance.rawValue)
        ]
        let hash = queryComps.percentEncodedQuery ?? "detached=1&node=console"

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

        let entry = DetachedEntry(id: deviceId, window: win, controller: subController)
        entry.onClose = { [weak self] closedId in
            self?.entries.removeValue(forKey: closedId)
        }
        entries[deviceId] = entry
        LiveFleetCoordinator.shared.registerCommandCenterWindow(win)

        win.makeKeyAndOrderFront(nil)
        NSApplication.shared.activate(ignoringOtherApps: true)
    }
}

struct MenuBarPopoverSurface: View {
    @ObservedObject var controller: CommandCenterWebController

    var body: some View {
        CommandCenterWebSurface(controller: controller)
            .frame(width: 620, height: controller.popoverHeight)
            .background(.regularMaterial)
            .background(WindowRegistrationProbe(isPopover: true).frame(width: 0, height: 0))
            .preferredColorScheme(controller.appearance.colorScheme)
            .onAppear {
                LiveFleetCoordinator.shared.setPopoverVisible(true)
            }
            .onDisappear {
                LiveFleetCoordinator.shared.setPopoverVisible(false)
            }
    }
}

struct ReviewWindowPanel: View {
    @ObservedObject var controller: CommandCenterWebController

    var body: some View {
        VStack(spacing: 0) {
            CommandCenterWebSurface(controller: controller)
                .frame(width: 620, height: controller.popoverHeight)
                .background(.regularMaterial)
                .background(WindowRegistrationProbe().frame(width: 0, height: 0))
            if controller.demoScenariosVisible {
                Divider()
                HStack(spacing: 10) {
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
                    .frame(width: 240)

                    Spacer()

                    Button("Settings…") { controller.openPreferences() }
                        .controlSize(.small)
                        .keyboardShortcut(",")

                    Button("Quit") { NSApplication.shared.terminate(nil) }
                        .controlSize(.small)
                        .keyboardShortcut("q")
                }
                .padding(.horizontal, 14)
                .padding(.vertical, 8)
                .background(.regularMaterial)
            }
        }
        .preferredColorScheme(controller.appearance.colorScheme)
    }
}

struct NativePreferencesView: View {
    @ObservedObject var controller: CommandCenterWebController

    var body: some View {
        Form {
            Section("Appearance & Startup") {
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

            Section("Tailscale & Demo Mode") {
                Toggle("Enable offline demo scenarios", isOn: Binding(
                    get: { controller.demoScenariosVisible },
                    set: { controller.setDemoScenariosVisible($0) }
                ))
                if controller.demoScenariosVisible {
                    Picker("Active source", selection: Binding(
                        get: { controller.fleetMode },
                        set: { controller.selectFleetMode($0) }
                    )) {
                        Text("Live Tailscale Network").tag(FleetSourceMode.live)
                        Text("Demo · Online").tag(FleetSourceMode.ideal)
                        Text("Demo · Degraded").tag(FleetSourceMode.edge)
                        Text("Demo · Empty").tag(FleetSourceMode.empty)
                    }
                }
                Text("Live mode discovers JetKVM Minis from your local Tailscale daemon and stores API tokens in 1Password (op://) or a chmod 0600 Local Vault.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
        }
        .formStyle(.grouped)
        .frame(width: 450, height: 270)
        .preferredColorScheme(controller.appearance.colorScheme)
    }
}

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

        for scenario in DemoScenario.allCases {
            let count = scenario.expectedTileCount
            for (nsScheme, themeName) in [(NSAppearance.Name.aqua, "light"), (.darkAqua, "dark")] {
                window.appearance = NSAppearance(named: nsScheme)
                _ = try await controller.webView.evaluateJavaScript(
                    "window.setScenario('\(scenario.rawValue)'); document.documentElement.dataset.theme='\(themeName)'; true"
                )
                try await Task.sleep(for: .milliseconds(280))
                window.setContentSize(NSSize(width: 620, height: controller.popoverHeight))
                host.layoutSubtreeIfNeeded()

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
                (\(count) !== 4 || (
                    document.querySelector('.grid').scrollHeight <= document.querySelector('.grid').clientHeight + 1 &&
                    document.querySelectorAll('.grid .viewer-overlay').length === 3 &&
                    document.querySelector('[data-unit=mini] .viewer-overlay .viewer-count')?.textContent === '1' &&
                    document.querySelector('[data-unit=mini] .viewer-overlay')?.textContent?.includes('Codex') &&
                    document.querySelector('[data-unit=alex] .viewer-overlay .viewer-count')?.textContent === '2' &&
                    document.querySelector('[data-unit=alex] .viewer-overlay')?.textContent?.includes('Claude') &&
                    document.querySelector('[data-unit=win] .viewer-overlay .viewer-count')?.textContent === '1' &&
                    document.querySelector('[data-unit=win] .viewer-overlay')?.textContent?.includes('1 person viewing') &&
                    !document.querySelector('[data-unit=pve] .viewer-overlay')
                )) &&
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
            ("document.querySelector('.target .lcd-pill').click(); true", "Push to Mini", "dialog", true, "detail-widget-studio"),
            ("document.querySelector('.widget-push-btn').click(); document.querySelector('[aria-label=Close]').click(); true", "Screen widget", ".target", false, "detail-widget-pushed"),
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
            window.setContentSize(NSSize(width: 620, height: controller.popoverHeight))
            host.layoutSubtreeIfNeeded()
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
              tailscaleOnline: true,
              latency: null,
              relay: false,
              relayCode: 'tor',
              layout: null,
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
              tailscaleOnline: true,
              latency: null,
              relay: false,
              relayCode: 'tor',
              layout: null,
              quality: 'Auto',
              resolutionLabel: null,
              fps: null,
              streamingViewers: 1,
              viewerConnected: true,
              viewerSource: 'tailscale',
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
        window.setContentSize(NSSize(width: 620, height: controller.popoverHeight))
        host.layoutSubtreeIfNeeded()
        try await Task.sleep(for: .milliseconds(80))
        guard controller.popoverHeight < 370 else {
            throw GateError.assertionFailed("live-onboarding-dark: expected compact 1-row popover height < 370, got \(controller.popoverHeight)")
        }
        let liveGridOK = try await controller.webView.evaluateJavaScript(
            "document.querySelectorAll('.pick').length === 2 && !document.querySelector('.feed-layer') && document.querySelector('[data-unit=\"alexandria-kvm\"] .viewer-overlay .viewer-count')?.textContent === '1' && document.querySelector('[data-unit=\"alexandria-kvm\"] .viewer-overlay')?.textContent?.includes('1 person viewing') && !document.querySelector('[data-unit=\"mac-mini-kvm\"] .viewer-overlay') && document.body.textContent.includes('80:F1:B2:DB:B4:EC') && document.body.textContent.includes('Connect token') && (document.querySelector('[data-point=target]').getBoundingClientRect().top - document.querySelector('.grid').getBoundingClientRect().bottom <= 6) && document.querySelector('footer').getBoundingClientRect().bottom <= window.innerHeight + 1"
        ) as? Bool ?? false
        guard liveGridOK else {
            throw GateError.assertionFailed("live-onboarding-dark: expected 2 live Minis with zero excess whitespace and real MAC")
        }
        try await captureWebView(controller.webView, "live-onboarding-dark")

        _ = try await controller.webView.evaluateJavaScript("document.querySelector('.actions .primary').click(); true")
        try await Task.sleep(for: .milliseconds(260))
        window.setContentSize(NSSize(width: 620, height: controller.popoverHeight))
        host.layoutSubtreeIfNeeded()
        try await Task.sleep(for: .milliseconds(60))
        let liveSettingsOK = try await controller.webView.evaluateJavaScript(
            "!!document.querySelector('dialog') && document.querySelector('dialog').textContent.includes('API token') && document.querySelector('dialog').scrollHeight <= document.querySelector('dialog').clientHeight + 2"
        ) as? Bool ?? false
        guard liveSettingsOK else {
            let diag = try? await controller.webView.evaluateJavaScript("JSON.stringify([document.querySelector('dialog')?.scrollHeight, document.querySelector('dialog')?.clientHeight])") as? String
            throw GateError.assertionFailed("live-token-sheet: dialog overflow or missing API token field \(diag ?? "nil")")
        }
        try await captureWebView(controller.webView, "live-token-sheet")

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
        let outDir = URL(fileURLWithPath: AppOptions.current.probeOutPath)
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
        _ = await LiveFleetCoordinator.shared.refreshNow(includeScreenshots: true, forceMetadata: true)
        controller.pushLiveFleet(
            devices: LiveFleetCoordinator.shared.devices,
            suffix: LiveFleetCoordinator.shared.tailnetSuffix,
            tailscaleError: LiveFleetCoordinator.shared.tailscaleError,
            auditEvents: LiveFleetCoordinator.shared.liveAuditEvents,
            deskHubCards: LiveFleetCoordinator.shared.deskHubCards,
            deskHubConnected: LiveFleetCoordinator.shared.deskHubConnected
        )

        for d in LiveFleetCoordinator.shared.devices {
            let shotLen = d.liveImage?.count ?? 0
            print("LIVE_DEVICE id=\(d.id) name=\"\(d.name)\" sku=\(d.sku ?? "nil") devID=\(d.deviceID ?? "nil") lanIP=\(d.lanIP ?? "nil") wifi=\"\(d.wifiSSID ?? "")\"(\(d.wifiRSSI.map(String.init) ?? "nil")) rot=\(d.displayRotation ?? "nil") bl=\(d.backlightBrightness.map(String.init) ?? "nil") mac=\(d.macAddress ?? "nil") usb=\(d.usbState ?? "nil") fw=\(d.firmware ?? "nil") rttMs=\(d.latency.map(String.init) ?? "nil") shot=\(d.screenshotWidth.map(String.init) ?? "?")x\(d.screenshotHeight.map(String.init) ?? "?")(\(shotLen))")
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
            guard let encodedData = try? JSONEncoder().encode(devId),
                  let jsDevId = String(data: encodedData, encoding: .utf8) else { continue }
            _ = try await controller.webView.evaluateJavaScript("window.jumpTo('devices'); window.selectDevice(\(jsDevId)); true")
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

@MainActor
final class MainCommandCenterWindowManager: NSObject, NSWindowDelegate {
    static let shared = MainCommandCenterWindowManager()

    private var window: NSWindow?
    private var controller: CommandCenterWebController?
    private var heightCancellable: AnyCancellable?

    func show(syncFrom primary: CommandCenterWebController?) {
        if let existing = window {
            if let primary, let controller {
                controller.setAppearance(primary.appearance)
                if controller.fleetMode != primary.fleetMode {
                    controller.selectFleetMode(primary.fleetMode)
                }
            }
            existing.makeKeyAndOrderFront(nil)
            existing.orderFrontRegardless()
            NSApplication.shared.activate(ignoringOtherApps: true)
            return
        }

        let mode = primary?.fleetMode ?? AppOptions.current.initialMode
        let appearance = primary?.appearance ?? .system
        let subController = CommandCenterWebController(initialHash: "data=\(mode.rawValue)")
        subController.fleetMode = mode
        subController.appearance = appearance
        subController.demoScenariosVisible = primary?.demoScenariosVisible ?? AppOptions.current.demoUnlocked
        subController.onOpenDetachedConsole = { [weak subController] id, name, host, model in
            guard let subController else { return }
            DetachedWindowManager.shared.openConsole(
                deviceId: id,
                name: name,
                host: host,
                model: model,
                fleetMode: subController.fleetMode,
                appearance: subController.appearance
            )
        }

        let initialH = max(260, min(620, subController.popoverHeight))
        let root = ReviewWindowPanel(controller: subController)
        let hostView = NSHostingView(rootView: root)
        hostView.frame = NSRect(x: 0, y: 0, width: 620, height: initialH)
        let win = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 620, height: initialH),
            styleMask: [.titled, .closable, .miniaturizable],
            backing: .buffered,
            defer: false
        )
        win.contentView = hostView
        win.setContentSize(NSSize(width: 620, height: initialH))
        win.title = "JetKVM Command Center"
        win.isReleasedWhenClosed = false
        win.delegate = self
        win.center()

        heightCancellable = subController.$popoverHeight
            .receive(on: RunLoop.main)
            .sink { [weak win, weak subController] h in
                guard let win, let subController else { return }
                let extraBar: CGFloat = subController.demoScenariosVisible ? 42 : 0
                let targetH = max(260, min(640, h)) + extraBar
                if abs(win.contentLayoutRect.height - targetH) > 0.5 || abs(win.contentLayoutRect.width - 620) > 0.5 {
                    var frame = win.frame
                    let newFrameSize = win.frameRect(forContentRect: NSRect(x: 0, y: 0, width: 620, height: targetH)).size
                    frame.origin.y += frame.size.height - newFrameSize.height
                    frame.size = newFrameSize
                    win.setFrame(frame, display: true)
                }
            }

        self.controller = subController
        self.window = win
        LiveFleetCoordinator.shared.registerCommandCenterWindow(win)

        win.makeKeyAndOrderFront(nil)
        win.orderFrontRegardless()
        NSApplication.shared.activate(ignoringOtherApps: true)
    }

    func windowWillClose(_ notification: Notification) {
        heightCancellable = nil
        if let window {
            LiveFleetCoordinator.shared.unregisterCommandCenterWindow(window)
            window.contentView = nil
            window.delegate = nil
        }
        controller?.teardown()
        controller = nil
        window = nil
    }
}

@MainActor
final class NativeStatusBarController: NSObject, NSPopoverDelegate {
    private let controller: CommandCenterWebController
    private let statusItem: NSStatusItem
    private let popover: NSPopover
    private var cancellables = Set<AnyCancellable>()

    init(controller: CommandCenterWebController) {
        self.controller = controller
        let ud = UserDefaults.standard
        if ud.object(forKey: "NSStatusItem Preferred Position Item-0") == nil {
            ud.set(255.0, forKey: "NSStatusItem Preferred Position Item-0")
        }
        ud.set(true, forKey: "NSStatusItem Visible Item-0")
        ud.set(true, forKey: "NSStatusItem VisibleCC Item-0")
        self.statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        self.popover = NSPopover()
        super.init()

        statusItem.behavior = []
        statusItem.isVisible = true

        let host = NSHostingController(rootView: MenuBarPopoverSurface(controller: controller))
        popover.contentViewController = host
        popover.behavior = .transient
        popover.animates = false
        popover.contentSize = NSSize(width: 620, height: controller.popoverHeight)
        popover.delegate = self

        if let button = statusItem.button {
            button.target = self
            button.action = #selector(handleStatusButton(_:))
            button.sendAction(on: [.leftMouseUp, .rightMouseUp])
            button.font = NSFont.monospacedDigitSystemFont(ofSize: 11.5, weight: .medium)
        }

        applyBadge(PureMenuBarRules.deriveBadge(from: controller.statusState))

        controller.$statusState
            .receive(on: RunLoop.main)
            .sink { [weak self] state in
                self?.applyBadge(PureMenuBarRules.deriveBadge(from: state))
            }
            .store(in: &cancellables)

        controller.$popoverHeight
            .receive(on: RunLoop.main)
            .sink { [weak self] h in
                guard let self else { return }
                let clamped = max(260, min(620, h))
                if abs(self.popover.contentSize.height - clamped) > 0.5 {
                    self.popover.contentSize = NSSize(width: 620, height: clamped)
                }
            }
            .store(in: &cancellables)
    }

    private func applyBadge(_ badge: MenuBarBadge) {
        guard let button = statusItem.button else { return }
        let symCfg = NSImage.SymbolConfiguration(pointSize: 13, weight: .medium)
        let img = NSImage(systemSymbolName: badge.symbolName, accessibilityDescription: badge.accessibilityLabel)?
            .withSymbolConfiguration(symCfg)
        img?.isTemplate = true
        button.image = img
        if let text = badge.titleText, !text.isEmpty {
            button.title = " \(text)"
            button.imagePosition = .imageLeading
        } else {
            button.title = ""
            button.imagePosition = .imageOnly
        }
        button.toolTip = badge.accessibilityLabel
        button.setAccessibilityLabel(badge.accessibilityLabel)
    }

    @objc private func handleStatusButton(_ sender: NSStatusBarButton) {
        if let event = NSApp.currentEvent,
           event.type == .rightMouseUp || event.modifierFlags.contains(.control) {
            showContextMenu(on: sender)
            return
        }
        togglePopover()
    }

    func togglePopover() {
        if popover.isShown {
            popover.performClose(nil)
            return
        }
        guard let button = statusItem.button else {
            MainCommandCenterWindowManager.shared.show(syncFrom: controller)
            return
        }
        popover.contentSize = NSSize(width: 620, height: max(260, min(620, controller.popoverHeight)))
        popover.show(relativeTo: button.bounds, of: button, preferredEdge: .minY)
        popover.contentViewController?.view.window?.makeKey()
    }

    private func showContextMenu(on button: NSStatusBarButton) {
        let menu = NSMenu()
        let openItem = NSMenuItem(title: "Open Command Center Window", action: #selector(openMainWindowAction), keyEquivalent: "o")
        openItem.target = self
        menu.addItem(openItem)

        let refreshItem = NSMenuItem(title: "Refresh Snapshots", action: #selector(refreshFleetAction), keyEquivalent: "r")
        refreshItem.target = self
        menu.addItem(refreshItem)

        menu.addItem(.separator())

        let quitItem = NSMenuItem(title: "Quit JetKVM Command Center", action: #selector(quitAppAction), keyEquivalent: "q")
        quitItem.target = self
        menu.addItem(quitItem)

        statusItem.menu = menu
        button.performClick(nil)
        statusItem.menu = nil
    }

    @objc private func openMainWindowAction() {
        if popover.isShown { popover.performClose(nil) }
        MainCommandCenterWindowManager.shared.show(syncFrom: controller)
    }

    @objc private func refreshFleetAction() {
        Task {
            _ = await LiveFleetCoordinator.shared.refreshNow(includeScreenshots: true, forceMetadata: true, forceFresh: true)
        }
    }

    @objc private func quitAppAction() {
        NSApplication.shared.terminate(nil)
    }

    func popoverWillShow(_ notification: Notification) {
        if let win = popover.contentViewController?.view.window {
            LiveFleetCoordinator.shared.registerCommandCenterWindow(win, isPopover: true)
        }
        LiveFleetCoordinator.shared.setPopoverVisible(true)
    }

    func popoverDidClose(_ notification: Notification) {
        LiveFleetCoordinator.shared.setPopoverVisible(false)
    }
}

@MainActor
final class JetKVMMenuAppDelegate: NSObject, NSApplicationDelegate {
    static weak var primaryController: CommandCenterWebController?
    private var statusBarController: NativeStatusBarController?

    private static var wasLaunchedAsLoginItem: Bool {
        guard let event = NSAppleEventManager.shared().currentAppleEvent else { return false }
        let keyPropData: AEKeyword = 0x7072_6F70
        let launchedAsLoginItem: OSType = 0x6C67_6974
        return event.paramDescriptor(forKeyword: keyPropData)?.enumCodeValue == launchedAsLoginItem
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApplication.shared.setActivationPolicy(.accessory)
        if let controller = Self.primaryController {
            statusBarController = NativeStatusBarController(controller: controller)
        }
        if !Self.wasLaunchedAsLoginItem && !CommandLine.arguments.contains("--background") {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
                MainCommandCenterWindowManager.shared.show(syncFrom: Self.primaryController)
            }
        }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        false
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        MainCommandCenterWindowManager.shared.show(syncFrom: Self.primaryController)
        return true
    }
}

struct JetKVMMenuOnlyApp: App {
    @NSApplicationDelegateAdaptor(JetKVMMenuAppDelegate.self) private var appDelegate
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
        JetKVMMenuAppDelegate.primaryController = c
    }

    var body: some Scene {
        Settings {
            NativePreferencesView(controller: controller)
        }
    }
}

struct JetKVMReviewWindowApp: App {
    @StateObject private var menuController: CommandCenterWebController
    @StateObject private var windowController: CommandCenterWebController

    init() {
        let mode = AppOptions.current.initialMode
        func makeController() -> CommandCenterWebController {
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
            return c
        }
        _menuController = StateObject(wrappedValue: makeController())
        _windowController = StateObject(wrappedValue: makeController())
        NSApplication.shared.setActivationPolicy(.regular)
    }

    var body: some Scene {
        MenuBarExtra {
            MenuBarPopoverSurface(controller: menuController)
        } label: {
            let badge = PureMenuBarRules.deriveBadge(from: menuController.statusState)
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

        Window("JetKVM Command Center", id: "review") {
            ReviewWindowPanel(controller: windowController)
                .frame(width: 620)
                .fixedSize()
                .onAppear {
                    NSApplication.shared.activate(ignoringOtherApps: true)
                }
        }
        .defaultSize(width: 620, height: 520)
        .windowResizability(.contentSize)

        Settings {
            NativePreferencesView(controller: windowController)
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
