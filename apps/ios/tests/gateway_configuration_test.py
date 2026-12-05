"""Regression tests for multi-gateway selection and Official gateway opt-out."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


@unittest.skipUnless(sys.platform == "darwin", "requires the Apple Swift runtime")
class GatewayConfigurationTest(unittest.TestCase):
    def test_multi_gateway_and_official_opt_out(self):
        source = Path(__file__).resolve().parents[1] / "CrossDeskMobile/GatewayConfiguration.swift"
        with tempfile.TemporaryDirectory(prefix="crossdesk-gateway-tests-") as directory:
            harness = Path(directory) / "Tests.swift"
            harness.write_text(r'''
import Foundation

func expect(_ condition: @autoclosure () -> Bool, _ message: String) {
    if !condition() { fatalError(message) }
}

@main
enum Tests {
    static func main() {
        let suiteName = "crossdesk.gateway.test.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suiteName)!
        defer { defaults.removePersistentDomain(forName: suiteName) }

        // Legacy custom server migration.
        defaults.set(["host": "gw1.example.com", "port": 9099],
                     forKey: "crossdesk.mobile.custom-signal-server")
        let migrated = GatewayManager(defaults: defaults)
        expect(migrated.savedGateways.count == 1, "Legacy custom server migrated")
        expect(migrated.savedGateways[0].host == "gw1.example.com", "Migrated host matches")
        if case .custom(let active) = migrated.selection {
            expect(active.host == "gw1.example.com", "Migrated gateway is active")
        } else {
            fatalError("Expected migrated custom gateway to be active")
        }
        expect(defaults.object(forKey: "crossdesk.mobile.custom-signal-server") == nil,
               "Legacy custom server key removed after migration")

        // Adding another gateway and switching.
        let added = migrated.addGateway(name: "Lab", host: "gw2.example.com", port: 9100)
        expect(added != nil, "Valid custom gateway added")
        expect(migrated.savedGateways.count == 2, "Two custom gateways saved")
        if case .custom(let active) = migrated.selection {
            expect(active.id == added?.id, "Newly added gateway selected")
        } else {
            fatalError("Expected new custom gateway to be active")
        }

        // Updating and validating invalid input.
        expect(!migrated.updateGateway(id: added!.id, name: "Bad", host: " ", port: 9099),
               "Empty host rejected")
        expect(!migrated.updateGateway(id: added!.id, name: "Bad", host: "gw2.example.com", port: 70000),
               "Out-of-range port rejected")
        expect(migrated.updateGateway(id: added!.id, name: "Lab 2", host: "gw2-new.example.com", port: 9101),
               "Valid gateway update accepted")
        expect(migrated.savedGateways.first(where: { $0.id == added!.id })?.name == "Lab 2",
               "Gateway name updated")

        // Opt-out security guarantee: disabling Official never falls back to Official.
        migrated.selectGateway(id: GatewayManager.officialGatewayID)
        expect(migrated.selection == .official, "Official selected while enabled")
        migrated.setOfficialEnabled(false)
        if case .custom(let fallback) = migrated.selection {
            expect(fallback.enabled, "Disabling Official switches to an enabled custom gateway")
        } else {
            fatalError("Expected enabled custom gateway when Official disabled")
        }

        // Disabling all custom gateways while Official is disabled produces .none (No Gateway).
        for gw in migrated.savedGateways {
            migrated.setGatewayEnabled(id: gw.id, enabled: false)
        }
        expect(migrated.selection == .none, "No Gateway when Official and all custom gateways are disabled")
        expect(!migrated.selectGateway(id: GatewayManager.officialGatewayID),
               "Cannot select disabled Official gateway")

        // Persistence across reload preserves Official opt-out and No Gateway state.
        let reloaded = GatewayManager(defaults: defaults)
        expect(!reloaded.officialGatewayEnabled, "Official opt-out persisted")
        expect(reloaded.selection == .none, "No Gateway persisted across reload")

        // Re-enabling a custom gateway activates it; deleting it leaves .none while Official is off.
        let firstID = reloaded.savedGateways[0].id
        reloaded.setGatewayEnabled(id: firstID, enabled: true)
        if case .custom(let active) = reloaded.selection {
            expect(active.id == firstID, "Re-enabled custom gateway becomes active")
        } else {
            fatalError("Expected re-enabled custom gateway to activate")
        }
        reloaded.deleteGateway(id: firstID)
        expect(reloaded.selection == .none, "Deleting last enabled custom gateway yields .none when Official is off")

        // Re-enabling Official restores .official when no custom gateway is enabled.
        reloaded.setOfficialEnabled(true)
        expect(reloaded.selection == .official, "Re-enabling Official restores .official")
    }
}
''')
            binary = Path(directory) / "gateway-tests"
            subprocess.run(["xcrun", "swiftc", str(source), str(harness), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
