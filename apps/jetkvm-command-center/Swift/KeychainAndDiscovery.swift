import Foundation

enum SubprocessRunner {
    struct Output: Sendable {
        var exitCode: Int32
        var stdout: Data
        var stderr: Data
        var timedOut: Bool
    }

    private final class BufferBox: @unchecked Sendable {
        private let lock = NSLock()
        private var outBuf = Data()
        private var errBuf = Data()
        private var timedOut = false

        func appendOut(_ chunk: Data) {
            lock.withLock { outBuf.append(chunk) }
        }

        func appendErr(_ chunk: Data) {
            lock.withLock { errBuf.append(chunk) }
        }

        func markTimedOut() {
            lock.withLock { timedOut = true }
        }

        func snapshot(remOut: Data, remErr: Data) -> (Data, Data, Bool) {
            lock.withLock {
                if !remOut.isEmpty { outBuf.append(remOut) }
                if !remErr.isEmpty { errBuf.append(remErr) }
                return (outBuf, errBuf, timedOut)
            }
        }
    }

    private static func runSync(executable: String, arguments: [String], timeoutSeconds: TimeInterval) throws -> Output {
        let proc = Process()
        proc.executableURL = URL(fileURLWithPath: executable)
        proc.arguments = arguments
        proc.standardInput = FileHandle.nullDevice

        let outPipe = Pipe()
        let errPipe = Pipe()
        proc.standardOutput = outPipe
        proc.standardError = errPipe

        let box = BufferBox()

        outPipe.fileHandleForReading.readabilityHandler = { fh in
            let chunk = fh.availableData
            if !chunk.isEmpty { box.appendOut(chunk) }
        }
        errPipe.fileHandleForReading.readabilityHandler = { fh in
            let chunk = fh.availableData
            if !chunk.isEmpty { box.appendErr(chunk) }
        }

        try proc.run()

        let timer = DispatchSource.makeTimerSource(queue: .global(qos: .utility))
        timer.schedule(deadline: .now() + timeoutSeconds)
        timer.setEventHandler {
            if proc.isRunning {
                box.markTimedOut()
                proc.terminate()
            }
        }
        timer.resume()

        proc.waitUntilExit()
        timer.cancel()

        outPipe.fileHandleForReading.readabilityHandler = nil
        errPipe.fileHandleForReading.readabilityHandler = nil
        let remOut = outPipe.fileHandleForReading.readDataToEndOfFile()
        let remErr = errPipe.fileHandleForReading.readDataToEndOfFile()
        let (finalOut, finalErr, didTimeout) = box.snapshot(remOut: remOut, remErr: remErr)

        return Output(exitCode: proc.terminationStatus, stdout: finalOut, stderr: finalErr, timedOut: didTimeout)
    }

    static func run(executable: String, arguments: [String], timeoutSeconds: TimeInterval) async throws -> Output {
        try await withCheckedThrowingContinuation { cont in
            DispatchQueue.global(qos: .utility).async {
                do {
                    let result = try runSync(executable: executable, arguments: arguments, timeoutSeconds: timeoutSeconds)
                    cont.resume(returning: result)
                } catch {
                    cont.resume(throwing: error)
                }
            }
        }
    }
}

enum KeychainReadOutcome: Sendable {
    case found(String)
    case notFound
    case denied(Int32)
}

enum KeychainTokenStore {
    private static let lock = NSLock()

    private static var vaultFileURL: URL {
        if let envPath = ProcessInfo.processInfo.environment["JETKVM_TOKENS_FILE"]?.trimmingCharacters(in: .whitespacesAndNewlines),
           !envPath.isEmpty {
            return URL(fileURLWithPath: envPath)
        }
        return FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent(".config/jetkvm-command-center/tokens.json")
    }

    private static func readVaultLocked() -> [String: String] {
        let url = vaultFileURL
        guard let data = try? Data(contentsOf: url),
              let decoded = try? JSONDecoder().decode([String: String].self, from: data) else {
            return [:]
        }
        return decoded
    }

    private static func writeVaultLocked(_ dict: [String: String]) -> Bool {
        let url = vaultFileURL
        let dir = url.deletingLastPathComponent()
        do {
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
            try? FileManager.default.setAttributes([.posixPermissions: 0o700], ofItemAtPath: dir.path)
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
            let data = try encoder.encode(dict)
            let tmp = dir.appendingPathComponent(".tokens-\(UUID().uuidString).tmp")
            FileManager.default.createFile(atPath: tmp.path, contents: nil, attributes: [.posixPermissions: 0o600])
            try data.write(to: tmp, options: [])
            try FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: tmp.path)
            if FileManager.default.fileExists(atPath: url.path) {
                _ = try FileManager.default.replaceItemAt(url, withItemAt: tmp)
            } else {
                try FileManager.default.moveItem(at: tmp, to: url)
            }
            try FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: url.path)
            return true
        } catch {
            return false
        }
    }

    static func saveToken(_ token: String, for host: String) -> Bool {
        let trimmed = token.trimmingCharacters(in: .whitespacesAndNewlines)
        let account = host.lowercased()
        guard !trimmed.isEmpty, !account.isEmpty else {
            return false
        }
        return lock.withLock {
            var vault = readVaultLocked()
            vault[account] = trimmed
            return writeVaultLocked(vault)
        }
    }

    static func hasToken(for host: String) -> Bool {
        let account = host.lowercased()
        return lock.withLock {
            let val = readVaultLocked()[account]?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
            return !val.isEmpty
        }
    }

    static func readTokenOutcome(for host: String, allowInteraction: Bool = false) -> KeychainReadOutcome {
        _ = allowInteraction
        let account = host.lowercased()
        return lock.withLock {
            if let val = readVaultLocked()[account]?.trimmingCharacters(in: .whitespacesAndNewlines),
               !val.isEmpty {
                return .found(val)
            }
            return .notFound
        }
    }

    static func readToken(for host: String) -> String? {
        if case .found(let tok) = readTokenOutcome(for: host, allowInteraction: false) {
            return tok
        }
        return nil
    }

    @discardableResult
    static func deleteToken(for host: String) -> Bool {
        let account = host.lowercased()
        return lock.withLock {
            var vault = readVaultLocked()
            if vault.removeValue(forKey: account) == nil {
                return true
            }
            return writeVaultLocked(vault)
        }
    }

    static func resolveOnePasswordReference(_ ref: String) async -> Result<String, Error> {
        let trimmed = ref.trimmingCharacters(in: .whitespacesAndNewlines)
        guard JetKVMHostValidator.isValidOnePasswordRef(trimmed) else {
            return .failure(NSError(
                domain: "1Password",
                code: 2,
                userInfo: [NSLocalizedDescriptionKey: "Invalid op:// reference (expected op://vault/item/field)"]
            ))
        }
        let candidates = ["/opt/homebrew/bin/op", "/usr/local/bin/op"]
        guard let bin = candidates.first(where: { FileManager.default.isExecutableFile(atPath: $0) }) else {
            return .failure(NSError(domain: "1Password", code: 1, userInfo: [NSLocalizedDescriptionKey: "1Password CLI (op) not installed — paste a jk_… token or install op"]))
        }
        do {
            let out = try await SubprocessRunner.run(executable: bin, arguments: ["read", "--no-newline", "--", trimmed], timeoutSeconds: 12.0)
            if out.timedOut {
                return .failure(NSError(domain: "1Password", code: 124, userInfo: [NSLocalizedDescriptionKey: "1Password CLI timed out waiting for unlock — unlock 1Password and click Refresh"]))
            }
            if out.exitCode == 0 {
                let val = String(data: out.stdout, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
                if !val.isEmpty { return .success(val) }
            }
            let errMsg = String(data: out.stderr, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines) ?? "op read failed"
            return .failure(NSError(domain: "1Password", code: Int(out.exitCode), userInfo: [NSLocalizedDescriptionKey: errMsg.isEmpty ? "1Password CLI failed (\(out.exitCode))" : errMsg]))
        } catch {
            return .failure(error)
        }
    }
}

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
        var BackendState: String?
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
        if let state = decoded.BackendState, state != "Running" && !state.isEmpty {
            throw NSError(domain: "Tailscale", code: 3, userInfo: [NSLocalizedDescriptionKey: "Tailscale daemon is \(state) — connect Tailscale.app to discover KVMs"])
        }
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
        let candidates = [
            "/usr/local/bin/tailscale",
            "/opt/homebrew/bin/tailscale",
            "/Applications/Tailscale.app/Contents/MacOS/Tailscale"
        ]
        guard let bin = candidates.first(where: { FileManager.default.isExecutableFile(atPath: $0) }) else {
            throw NSError(domain: "Tailscale", code: 1, userInfo: [NSLocalizedDescriptionKey: "Tailscale CLI not found — start Tailscale.app or add a KVM manually"])
        }
        let out = try await SubprocessRunner.run(executable: bin, arguments: ["status", "--json"], timeoutSeconds: 5.0)
        if out.timedOut {
            throw NSError(domain: "Tailscale", code: 124, userInfo: [NSLocalizedDescriptionKey: "Tailscale status timed out after 5s — check Tailscale.app"])
        }
        guard out.exitCode == 0, !out.stdout.isEmpty else {
            let msg = String(data: out.stderr, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
            let reason = msg.isEmpty ? "Tailscale daemon is not connected — start Tailscale.app" : "Tailscale error: \(msg)"
            throw NSError(domain: "Tailscale", code: Int(out.exitCode), userInfo: [NSLocalizedDescriptionKey: reason])
        }
        return try parseStatusJSON(out.stdout)
    }
}
