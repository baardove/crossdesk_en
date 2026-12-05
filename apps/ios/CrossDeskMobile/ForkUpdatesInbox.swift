import Combine
import Foundation

struct ForkUpdateItem: Codable, Identifiable, Equatable {
    let id: String
    let version: String
    let title: String
    let date: String
    let body: String
}

struct ForkUpdatesSnapshot: Equatable {
    var items: [ForkUpdateItem] = []
    var unread = 0
    var loaded = false
    var loading = false
    var failed = false
}

/// Fetches fork release announcements from baardove/crossdesk_en (FORK_UPDATES.json
/// with GitHub Releases API fallback) and tracks locally read items.
final class ForkUpdatesInbox: ObservableObject {
    typealias Fetch = (URL, @escaping (Data?, Int?) -> Void) -> (() -> Void)

    static let updatesURL = URL(string: "https://raw.githubusercontent.com/baardove/crossdesk_en/mcp/FORK_UPDATES.json")!
    static let releasesFallbackURL = URL(string: "https://api.github.com/repos/baardove/crossdesk_en/releases?per_page=10")!
    private static let readIDsKey = "crossdesk.mobile.fork-updates.read-ids"

    @Published private(set) var state = ForkUpdatesSnapshot()

    private let defaults: UserDefaults
    private let fetch: Fetch
    private var enabled = false
    private var readIDs: Set<String>
    private var cancelRequest: (() -> Void)?
    private var generation = UUID()

    init(defaults: UserDefaults = .standard, fetch: Fetch? = nil) {
        self.defaults = defaults
        self.fetch = fetch ?? { url, completion in
            ForkUpdatesInbox.defaultFetch(url: url, completion: completion)
        }
        let saved = defaults.stringArray(forKey: Self.readIDsKey) ?? []
        self.readIDs = Set(saved)
    }

    deinit {
        cancelRequest?()
    }

    func setEnabled(_ value: Bool) {
        guard enabled != value else { return }
        enabled = value
        if enabled {
            if !state.loaded { refresh() }
            return
        }
        reset()
    }

    func reset() {
        generation = UUID()
        cancelRequest?()
        cancelRequest = nil
        state = ForkUpdatesSnapshot()
    }

    func isRead(_ item: ForkUpdateItem) -> Bool {
        readIDs.contains(item.id)
    }

    func refresh() {
        guard enabled, !state.loading else { return }
        generation = UUID()
        let token = generation
        state.loading = true
        state.failed = false
        cancelRequest?()
        cancelRequest = fetch(Self.updatesURL) { [weak self] data, statusCode in
            guard let self, self.enabled, self.generation == token else { return }
            self.cancelRequest = nil
            if statusCode == 200, let data, let parsed = Self.parseForkUpdatesJSON(data) {
                self.apply(items: parsed)
                return
            }
            if statusCode == 404 || statusCode == 200 {
                self.cancelRequest = self.fetch(Self.releasesFallbackURL) { [weak self] relData, relStatus in
                    guard let self, self.enabled, self.generation == token else { return }
                    self.cancelRequest = nil
                    if relStatus == 200, let relData,
                       let fallbackItems = Self.parseGitHubReleasesJSON(relData) {
                        self.apply(items: fallbackItems)
                    } else {
                        self.state.loading = false
                        self.state.failed = true
                    }
                }
                return
            }
            self.state.loading = false
            self.state.failed = true
        }
    }

    func markRead(_ item: ForkUpdateItem) {
        guard state.items.contains(where: { $0.id == item.id }),
              readIDs.insert(item.id).inserted else { return }
        persistReadIDs()
        updateUnreadCount()
    }

    func markAllRead() {
        guard state.unread > 0 else { return }
        for item in state.items {
            readIDs.insert(item.id)
        }
        persistReadIDs()
        updateUnreadCount()
    }

    private func apply(items: [ForkUpdateItem]) {
        state.items = items
        state.loaded = true
        state.loading = false
        state.failed = false
        updateUnreadCount()
    }

    private func updateUnreadCount() {
        state.unread = state.items.filter { !readIDs.contains($0.id) }.count
    }

    private func persistReadIDs() {
        defaults.set(Array(readIDs).sorted(), forKey: Self.readIDsKey)
    }

    private struct ForkUpdatesFile: Decodable {
        let updates: [RawEntry]
        struct RawEntry: Decodable {
            let id: String?
            let version: String?
            let title: String?
            let date: String?
            let body: String?
        }
    }

    static func parseForkUpdatesJSON(_ data: Data) -> [ForkUpdateItem]? {
        guard data.count <= 1024 * 1024,
              let decoded = try? JSONDecoder().decode(ForkUpdatesFile.self, from: data) else {
            return nil
        }
        var result: [ForkUpdateItem] = []
        for entry in decoded.updates {
            let version = (entry.version ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            var title = (entry.title ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            var id = (entry.id ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            let date = (entry.date ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            let body = entry.body ?? ""
            if id.isEmpty {
                id = !version.isEmpty ? version : title
            }
            if title.isEmpty {
                title = !version.isEmpty ? "CrossDesk \(version)" : id
            }
            if !id.isEmpty {
                result.append(ForkUpdateItem(id: id, version: version, title: title, date: date, body: body))
            }
        }
        return result
    }

    private struct GitHubRelease: Decodable {
        let id: Int64?
        let tag_name: String?
        let name: String?
        let published_at: String?
        let created_at: String?
        let body: String?
        let html_url: String?
        let draft: Bool?
    }

    static func parseGitHubReleasesJSON(_ data: Data) -> [ForkUpdateItem]? {
        guard data.count <= 1024 * 1024,
              let releases = try? JSONDecoder().decode([GitHubRelease].self, from: data) else {
            return nil
        }
        var result: [ForkUpdateItem] = []
        for release in releases where release.draft != true {
            let version = (release.tag_name ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            let id = !version.isEmpty ? "gh-\(version)" : release.id.map(String.init) ?? ""
            guard !id.isEmpty else { continue }
            var title = (release.name ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            if title.isEmpty { title = version }
            let rawDate = (release.published_at ?? "").isEmpty ? (release.created_at ?? "") : (release.published_at ?? "")
            let date = rawDate.count >= 10 ? String(rawDate.prefix(10)) : ""
            var body = release.body ?? ""
            if let html = release.html_url, let url = URL(string: html),
               let scheme = url.scheme?.lowercased(), scheme == "https" || scheme == "http" {
                if !body.isEmpty { body += "\n\n" }
                body += "[View release on GitHub](\(html))"
            }
            result.append(ForkUpdateItem(id: id, version: version, title: title, date: date, body: body))
        }
        return result
    }

    private static func defaultFetch(url: URL, completion: @escaping (Data?, Int?) -> Void) -> (() -> Void) {
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 15)
        request.setValue("CrossDesk-iOS", forHTTPHeaderField: "User-Agent")
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        let task = URLSession.shared.dataTask(with: request) { data, response, error in
            let code = (response as? HTTPURLResponse)?.statusCode
            DispatchQueue.main.async {
                completion(error == nil ? data : nil, code)
            }
        }
        task.resume()
        return { task.cancel() }
    }
}
