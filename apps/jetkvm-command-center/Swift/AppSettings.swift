import AppKit
import SwiftUI

@MainActor
final class CommandCenterMenu: NSObject, ObservableObject {
    enum Pane: String, CaseIterable {
        case general = "General", sources = "Sources", shortcuts = "Shortcuts", updates = "Updates"

        var height: CGFloat {
            switch self {
            case .general: return 446
            case .sources: return 224
            case .shortcuts: return 404
            case .updates: return 266
            }
        }

        var icon: String {
            switch self {
            case .general: return "gearshape"
            case .sources: return "network"
            case .shortcuts: return "keyboard"
            case .updates: return "arrow.triangle.2.circlepath"
            }
        }
    }

    static let shared = CommandCenterMenu()
    static let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "Unknown"
    static let build = Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? "Unknown"
    @Published var pane = Pane.general
    @Published var checking = false
    @Published var result: AppReleases.Result?
    @Published var checkedSource: FleetSourceMode?
    private var monitor: Any?
    private var openSettings: (() -> Void)?
    private var openCenter: (() -> Void)?
    private weak var controller: CommandCenterWebController?
    weak var companion: CommandCenterWebController?

    func selectSource(_ source: FleetSourceMode) {
        for surface in [controller, companion].compactMap({ $0 }) where surface.fleetMode != source {
            surface.selectFleetMode(source)
        }
    }

    func install(controller: CommandCenterWebController, settings: OpenSettingsAction, window: OpenWindowAction) {
        self.controller = controller
        openSettings = { settings() }
        openCenter = { [weak controller] in
            if AppOptions.current.windowMode {
                window(id: "review")
            } else {
                MainCommandCenterWindowManager.shared.show(syncFrom: controller)
            }
        }
        guard monitor == nil else { return }
        monitor = NSEvent.addLocalMonitorForEvents(matching: [.rightMouseDown, .leftMouseDown]) { [weak self] event in
            guard let self, let button = Self.target(for: event) else { return event }
            NSMenu.popUpContextMenu(self.makeMenu(), with: event, for: button)
            return nil
        }
    }

    static func requestsMenu(_ type: NSEvent.EventType, _ flags: NSEvent.ModifierFlags) -> Bool {
        type == .rightMouseDown || (type == .leftMouseDown && flags.contains(.control))
    }

    static func target(for event: NSEvent) -> NSStatusBarButton? {
        guard requestsMenu(event.type, event.modifierFlags), let root = event.window?.contentView else { return nil }
        let point = root.superview?.convert(event.locationInWindow, from: nil) ?? event.locationInWindow
        var view = root.hitTest(point)
        while let candidate = view {
            if let button = candidate as? NSStatusBarButton { return button }
            view = candidate.superview
        }
        return nil
    }

    func makeMenu() -> NSMenu {
        let menu = NSMenu()
        func add(_ title: String, _ action: Selector, _ key: String = "") {
            menu.addItem(withTitle: title, action: action, keyEquivalent: key).target = self
        }
        add("Open Command Center", #selector(showCenter))
        menu.addItem(.separator())
        add("Settings…", #selector(showSettings), ",")
        add("Check for Updates…", #selector(checkForUpdates))
        add("About JetKVM Command Center", #selector(about))
        menu.addItem(.separator())
        menu.addItem(withTitle: "Quit JetKVM Command Center", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q").target = NSApp
        return menu
    }

    @objc private func showCenter() {
        NSApp.activate()
        openCenter?()
    }

    @objc func showSettings() {
        NSApp.activate()
        openSettings?()
    }

    @objc private func about() {
        NSApp.activate()
        NSApp.orderFrontStandardAboutPanel(nil)
    }

    @objc func checkForUpdates() {
        pane = .updates
        showSettings()
        if let controller { check(source: controller.fleetMode) }
    }

    @discardableResult
    func check(source: FleetSourceMode) -> Task<Void, Never>? {
        guard !checking else { return nil }
        checkedSource = source
        result = nil
        checking = true
        return Task {
            if source.isLive {
                result = await AppReleases.check(installed: Self.version)
            } else {
                try? await Task.sleep(for: .milliseconds(650))
                result = source == .edge ? .failed : .current
            }
            checking = false
        }
    }
}

struct CommandCenterSettings: Scene {
    let controller: CommandCenterWebController
    @Environment(\.openSettings) private var openSettings
    @Environment(\.openWindow) private var openWindow

    var body: some Scene {
        let _ = CommandCenterMenu.shared.install(controller: controller, settings: openSettings, window: openWindow)
        Settings {
            NativePreferencesView(controller: controller)
        }
        .commands {
            CommandGroup(after: .appInfo) {
                Button("Check for Updates…") { CommandCenterMenu.shared.checkForUpdates() }
            }
        }
    }
}

struct NativePreferencesView: View {
    @ObservedObject var controller: CommandCenterWebController
    @ObservedObject var menu = CommandCenterMenu.shared

    var body: some View {
        TabView(selection: $menu.pane) {
            ForEach(CommandCenterMenu.Pane.allCases, id: \.self) { pane in
                Form {
                    switch pane {
                    case .general: general
                    case .sources: sources
                    case .shortcuts: shortcuts
                    case .updates: updates
                    }
                }
                .formStyle(.grouped)
                .frame(width: 530, height: menu.pane.height)
                .tabItem { Label(pane.rawValue, systemImage: pane.icon) }
                .tag(pane)
            }
        }
        .preferredColorScheme(controller.appearance.colorScheme)
        .onAppear { controller.refreshLaunchAtLogin() }
    }

    private var general: some View {
        Group {
            Section("Appearance") {
                Picker("Color scheme", selection: Binding(
                    get: { controller.appearance },
                    set: { mode in
                        controller.setAppearance(mode)
                        menu.companion?.setAppearance(mode)
                        UserDefaults.standard.set(mode.rawValue, forKey: "appAppearance")
                    }
                )) {
                    ForEach(AppearanceMode.allCases) { mode in
                        Text(mode.label).tag(mode)
                    }
                }
                .pickerStyle(.segmented)
            }
            Section("Device View") {
                Picker("Default view", selection: Binding(
                    get: { controller.deviceView },
                    set: { view in
                        controller.setDeviceView(view)
                        menu.companion?.setDeviceView(view)
                    }
                )) {
                    Text("Snapshot Grid").tag("a")
                    Text("Quick Switch").tag("b")
                }
                .pickerStyle(.segmented)
                Toggle("Privacy blur host screens", isOn: Binding(
                    get: { controller.privacyBlur },
                    set: { enabled in
                        controller.setPrivacyBlur(enabled)
                        menu.companion?.setPrivacyBlur(enabled)
                    }
                ))
            }
            Section {
                Toggle("Launch at login", isOn: Binding(
                    get: { controller.launchAtLogin },
                    set: { enabled in
                        controller.setLaunchAtLogin(enabled)
                        menu.companion?.refreshLaunchAtLogin()
                    }
                ))
                LabeledContent("Menu bar icon") {
                    Button("Open System Settings…") {
                        if let url = URL(string: "x-apple.systempreferences:com.apple.ControlCenter-Settings.extension*menubar") {
                            NSWorkspace.shared.open(url)
                        }
                    }
                }
            } header: {
                Text("Startup & Menu Bar")
            } footer: {
                Text("Click the menu bar icon for host and KVM previews. Right-click or Control-click for app commands.")
            }
            Section {
                HStack {
                    Button("About JetKVM Command Center") { NSApp.orderFrontStandardAboutPanel(nil) }
                    Spacer()
                    Button("Quit Command Center") { NSApp.terminate(nil) }
                }
            }
        }
    }

    private var sources: some View {
        Section {
            Toggle("Show offline demo scenarios", isOn: Binding(
                get: { controller.demoScenariosVisible },
                set: { visible in
                    controller.setDemoScenariosVisible(visible)
                    menu.companion?.setDemoScenariosVisible(visible)
                }
            ))
            .disabled(!controller.fleetMode.isLive)
            if controller.demoScenariosVisible {
                Picker("Active source", selection: Binding(
                    get: { controller.fleetMode },
                    set: menu.selectSource
                )) {
                    Text("Live Tailscale network").tag(FleetSourceMode.live)
                    Text("Demo · Online").tag(FleetSourceMode.ideal)
                    Text("Demo · Degraded").tag(FleetSourceMode.edge)
                    Text("Demo · Empty").tag(FleetSourceMode.empty)
                }
            } else {
                LabeledContent("Active source", value: "Live Tailscale network")
            }
            if !controller.fleetMode.isLive {
                HStack {
                    Spacer()
                    Button("Reset Demo Fleet") {
                        controller.resetDemoFleet()
                        menu.companion?.resetDemoFleet()
                    }
                }
            }
        } header: {
            Text("Device Source")
        } footer: {
            Text(controller.fleetMode.isLive
                ? "Live mode uses your local Tailscale connection to find devices. Manage individual devices with D in the grid."
                : "Demo screens and update checks are simulated. Choose the live network before hiding demo scenarios.")
        }
    }

    private var shortcuts: some View {
        Section("From the Device Grid") {
            shortcut("Quick Switch", "⌘F")
            shortcut("Select a device", "← ↑ ↓ →")
            shortcut("Expand paired previews", "Space")
            shortcut("Open console", "Return")
            shortcut("SSH in Terminal", "S")
            shortcut("Send keyboard shortcuts", "K")
            shortcut("Device settings", "D")
            shortcut("Privacy blur", "B")
            shortcut("MCP activity", "M")
        }
    }

    private func shortcut(_ title: String, _ keys: String) -> some View {
        LabeledContent(title) {
            Text(keys).font(.system(.body, design: .rounded).weight(.medium))
        }
    }

    private var updates: some View {
        Section {
            HStack(spacing: 12) {
                Image(nsImage: NSApp.applicationIconImage).resizable().frame(width: 52, height: 52)
                VStack(alignment: .leading, spacing: 3) {
                    Text("JetKVM Command Center").font(.headline)
                    Text("Version \(CommandCenterMenu.version) (\(CommandCenterMenu.build))").foregroundStyle(.secondary)
                }
            }
            if menu.checking {
                HStack {
                    ProgressView().controlSize(.small)
                    Text("Checking for updates…")
                }
            } else if menu.checkedSource == controller.fleetMode, let result = menu.result {
                switch result {
                case .available(let version):
                    Label("Version \(version) is available.", systemImage: "arrow.down.circle")
                case .current:
                    Label("You’re up to date.", systemImage: "checkmark.circle")
                case .unpublished:
                    Label("No published Command Center releases found.", systemImage: "info.circle")
                case .failed:
                    Label("Couldn’t check for updates. Try again later.", systemImage: "exclamationmark.triangle")
                }
            }
            HStack {
                if controller.fleetMode.isLive {
                    Link("GitHub Releases", destination: AppReleases.page)
                } else {
                    Label("Simulated check", systemImage: "play.rectangle")
                        .foregroundStyle(.secondary)
                }
                Spacer()
                Button("Check for Updates…") { menu.check(source: controller.fleetMode) }
                    .disabled(menu.checking)
            }
        } header: {
            Text("App Updates")
        } footer: {
            Text(controller.fleetMode.isLive
                ? "Checks GitHub for Command Center releases on request. Manage JetKVM firmware in Device Settings."
                : "The demo uses an offline result. No update server is contacted.")
        }
    }
}
