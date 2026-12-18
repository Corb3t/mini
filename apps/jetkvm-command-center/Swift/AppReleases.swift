import Foundation

enum AppReleases {
    enum Result: Equatable {
        case available(String), current, unpublished, failed
    }

    static let page = URL(string: "https://github.com/Corb3t/mini/releases")!
    private static let endpoint = URL(string: "https://api.github.com/repos/Corb3t/mini/releases?per_page=100")!
    private static let prefix = "command-center-v"

    private struct Release: Decodable {
        let tagName: String
        let draft, prerelease: Bool
    }

    private final class NoRedirect: NSObject, URLSessionTaskDelegate {
        func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                        newRequest request: URLRequest, completionHandler: @escaping @Sendable (URLRequest?) -> Void) {
            completionHandler(nil)
        }
    }

    private static func version(_ text: String) -> [Int]? {
        let parts = text.split(separator: ".").compactMap { Int($0) }
        guard parts.count == 3, parts.allSatisfy({ $0 >= 0 }),
              parts.map(String.init).joined(separator: ".") == text else { return nil }
        return parts
    }

    private static func evaluate(_ data: Data, installed: String, status: Int, paginated: Bool) -> Result {
        let decoder = JSONDecoder()
        decoder.keyDecodingStrategy = .convertFromSnakeCase
        guard status == 200, !paginated, let local = version(installed),
              let releases = try? decoder.decode([Release].self, from: data), releases.count < 100 else { return .failed }
        var latest: [Int]?
        for release in releases where !release.draft && !release.prerelease && release.tagName.hasPrefix(prefix) {
            guard let parsed = version(String(release.tagName.dropFirst(prefix.count))) else { return .failed }
            if (latest ?? []).lexicographicallyPrecedes(parsed) { latest = parsed }
        }
        guard let latest else { return .unpublished }
        return local.lexicographicallyPrecedes(latest) ? .available(latest.map(String.init).joined(separator: ".")) : .current
    }

    static func check(installed: String) async -> Result {
        guard version(installed) != nil else { return .failed }
        let config = URLSessionConfiguration.ephemeral
        config.urlCredentialStorage = nil
        config.httpCookieStorage = nil
        config.urlCache = nil
        config.timeoutIntervalForRequest = 5
        config.timeoutIntervalForResource = 8
        let session = URLSession(configuration: config)
        defer { session.invalidateAndCancel() }
        var request = URLRequest(url: endpoint)
        request.setValue("JetKVM-Command-Center", forHTTPHeaderField: "User-Agent")
        request.setValue("application/vnd.github+json", forHTTPHeaderField: "Accept")
        do {
            let (data, response) = try await session.data(for: request, delegate: NoRedirect())
            guard let http = response as? HTTPURLResponse else { return .failed }
            return evaluate(data, installed: installed, status: http.statusCode,
                            paginated: http.value(forHTTPHeaderField: "Link") != nil)
        } catch {
            return .failed
        }
    }

    static func selfTest() throws {
        let feed = Data("""
        [
          {"tag_name":"v14.0.0","draft":false,"prerelease":false},
          {"tag_name":"command-center-v10.0.0","draft":true,"prerelease":false},
          {"tag_name":"command-center-v9.0.0","draft":false,"prerelease":true},
          {"tag_name":"command-center-v2.10.0","draft":false,"prerelease":false},
          {"tag_name":"command-center-v2.9.1","draft":false,"prerelease":false}
        ]
        """.utf8)
        guard evaluate(feed, installed: "2.9.1", status: 200, paginated: false) == .available("2.10.0"),
              evaluate(feed, installed: "2.10.0", status: 200, paginated: false) == .current,
              evaluate(feed, installed: "unknown", status: 200, paginated: false) == .failed,
              evaluate(feed, installed: "2.10.0", status: 403, paginated: false) == .failed,
              evaluate(feed, installed: "2.10.0", status: 200, paginated: true) == .failed,
              evaluate(Data("[]".utf8), installed: "2.10.0", status: 200, paginated: false) == .unpublished else {
            throw NSError(domain: "AppReleases", code: 1, userInfo: [NSLocalizedDescriptionKey: "App release selection failed"])
        }
    }
}
