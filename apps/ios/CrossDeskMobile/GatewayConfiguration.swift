import Foundation

struct SavedGateway: Codable, Identifiable, Equatable {
    let id: String
    var name: String
    var host: String
    var port: Int
    var enabled: Bool
}

enum ActiveGatewaySelection: Equatable {
    case official
    case custom(SavedGateway)
    case none

    var id: String? {
        switch self {
        case .official: return GatewayManager.officialGatewayID
        case .custom(let gateway): return gateway.id
        case .none: return nil
        }
    }

    var host: String? {
        switch self {
        case .official: return GatewayManager.officialHost
        case .custom(let gateway): return gateway.host
        case .none: return nil
        }
    }

    var port: Int? {
        switch self {
        case .official: return GatewayManager.officialPort
        case .custom(let gateway): return gateway.port
        case .none: return nil
        }
    }
}

final class GatewayManager {
    static let officialGatewayID = "official"
    static let officialHost = "api.crossdesk.cn"
    static let officialPort = 9099

    private static let officialEnabledKey = "crossdesk.mobile.official-gateway-enabled"
    private static let savedGatewaysKey = "crossdesk.mobile.saved-gateways"
    private static let activeGatewayIDKey = "crossdesk.mobile.active-gateway-id"
    private static let legacyCustomServerKey = "crossdesk.mobile.custom-signal-server"

    private let defaults: UserDefaults
    private(set) var officialGatewayEnabled: Bool
    private(set) var savedGateways: [SavedGateway]
    private(set) var activeGatewayID: String

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        if defaults.object(forKey: Self.officialEnabledKey) != nil {
            self.officialGatewayEnabled = defaults.bool(forKey: Self.officialEnabledKey)
        } else {
            self.officialGatewayEnabled = true
        }

        if let data = defaults.data(forKey: Self.savedGatewaysKey),
           let decoded = try? JSONDecoder().decode([SavedGateway].self, from: data) {
            self.savedGateways = decoded.filter { Self.validate(host: $0.host, port: $0.port) }
        } else {
            self.savedGateways = []
        }

        self.activeGatewayID = defaults.string(forKey: Self.activeGatewayIDKey) ?? ""

        // Migrate legacy single custom server configuration if present.
        if let legacy = defaults.dictionary(forKey: Self.legacyCustomServerKey),
           let rawHost = legacy["host"] as? String,
           let port = legacy["port"] as? Int {
            let host = rawHost.trimmingCharacters(in: .whitespacesAndNewlines)
            if Self.validate(host: host, port: port) {
                let existing = savedGateways.first {
                    $0.host.caseInsensitiveCompare(host) == .orderedSame && $0.port == port
                }
                if let existing {
                    activeGatewayID = existing.id
                } else {
                    let migrated = SavedGateway(
                        id: UUID().uuidString,
                        name: host,
                        host: host,
                        port: port,
                        enabled: true
                    )
                    savedGateways.append(migrated)
                    activeGatewayID = migrated.id
                }
            }
            defaults.removeObject(forKey: Self.legacyCustomServerKey)
        } else if activeGatewayID.isEmpty && officialGatewayEnabled &&
                  defaults.object(forKey: Self.activeGatewayIDKey) == nil {
            activeGatewayID = Self.officialGatewayID
        }

        reconcileSelection()
        persist()
    }

    var selection: ActiveGatewaySelection {
        if let custom = savedGateways.first(where: { $0.id == activeGatewayID && $0.enabled }) {
            return .custom(custom)
        }
        if activeGatewayID == Self.officialGatewayID && officialGatewayEnabled {
            return .official
        }
        return .none
    }

    static func validate(host: String, port: Int) -> Bool {
        let trimmed = host.trimmingCharacters(in: .whitespacesAndNewlines)
        return !trimmed.isEmpty && (1...65535).contains(port)
    }

    func setOfficialEnabled(_ enabled: Bool) {
        guard officialGatewayEnabled != enabled else { return }
        officialGatewayEnabled = enabled
        if enabled && activeGatewayID.isEmpty {
            activeGatewayID = Self.officialGatewayID
        }
        reconcileSelection()
        persist()
    }

    @discardableResult
    func addGateway(name: String, host: String, port: Int, activate: Bool = true) -> SavedGateway? {
        let trimmedHost = host.trimmingCharacters(in: .whitespacesAndNewlines)
        guard Self.validate(host: trimmedHost, port: port) else { return nil }
        let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        let gateway = SavedGateway(
            id: UUID().uuidString,
            name: trimmedName.isEmpty ? trimmedHost : trimmedName,
            host: trimmedHost,
            port: port,
            enabled: true
        )
        savedGateways.append(gateway)
        if activate || activeGatewayID.isEmpty {
            activeGatewayID = gateway.id
        }
        reconcileSelection()
        persist()
        return gateway
    }

    @discardableResult
    func updateGateway(id: String, name: String, host: String, port: Int) -> Bool {
        let trimmedHost = host.trimmingCharacters(in: .whitespacesAndNewlines)
        guard Self.validate(host: trimmedHost, port: port),
              let index = savedGateways.firstIndex(where: { $0.id == id }) else {
            return false
        }
        let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        savedGateways[index].name = trimmedName.isEmpty ? trimmedHost : trimmedName
        savedGateways[index].host = trimmedHost
        savedGateways[index].port = port
        reconcileSelection()
        persist()
        return true
    }

    func deleteGateway(id: String) {
        savedGateways.removeAll { $0.id == id }
        if activeGatewayID == id {
            activeGatewayID = ""
        }
        reconcileSelection()
        persist()
    }

    func setGatewayEnabled(id: String, enabled: Bool) {
        guard let index = savedGateways.firstIndex(where: { $0.id == id }) else { return }
        savedGateways[index].enabled = enabled
        if enabled && activeGatewayID.isEmpty {
            activeGatewayID = id
        }
        reconcileSelection()
        persist()
    }

    @discardableResult
    func selectGateway(id: String) -> Bool {
        if id == Self.officialGatewayID {
            guard officialGatewayEnabled else { return false }
            activeGatewayID = id
            persist()
            return true
        }
        guard savedGateways.contains(where: { $0.id == id && $0.enabled }) else { return false }
        activeGatewayID = id
        persist()
        return true
    }

    private func reconcileSelection() {
        if savedGateways.contains(where: { $0.id == activeGatewayID && $0.enabled }) {
            return
        }
        if activeGatewayID == Self.officialGatewayID && officialGatewayEnabled {
            return
        }
        if let firstEnabled = savedGateways.first(where: \.enabled) {
            activeGatewayID = firstEnabled.id
            return
        }
        // Opt-out guarantee: never fall back to Official when Official is disabled.
        if officialGatewayEnabled {
            activeGatewayID = Self.officialGatewayID
        } else {
            activeGatewayID = ""
        }
    }

    private func persist() {
        defaults.set(officialGatewayEnabled, forKey: Self.officialEnabledKey)
        defaults.set(activeGatewayID, forKey: Self.activeGatewayIDKey)
        if let data = try? JSONEncoder().encode(savedGateways) {
            defaults.set(data, forKey: Self.savedGatewaysKey)
        }
    }
}
