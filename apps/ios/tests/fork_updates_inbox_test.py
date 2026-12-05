"""Regression tests for ForkUpdatesInbox parsing, fallback, and read tracking."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


@unittest.skipUnless(sys.platform == "darwin", "requires the Apple Swift runtime")
class ForkUpdatesInboxTest(unittest.TestCase):
    def test_parsing_fallback_and_read_tracking(self):
        source = Path(__file__).resolve().parents[1] / "CrossDeskMobile/ForkUpdatesInbox.swift"
        with tempfile.TemporaryDirectory(prefix="crossdesk-fork-updates-tests-") as directory:
            harness = Path(directory) / "Tests.swift"
            harness.write_text(r'''
import Foundation

func expect(_ condition: @autoclosure () -> Bool, _ message: String) {
    if !condition() { fatalError(message) }
}

@main
enum Tests {
    static func main() {
        let suiteName = "crossdesk.forkupdates.test.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suiteName)!
        defer { defaults.removePersistentDomain(forName: suiteName) }

        let updatesJSON = """
        {
          "schema": 1,
          "repository": "baardove/crossdesk_en",
          "updates": [
            {
              "id": "fork-1.7.8-bom-0.12",
              "version": "1.7.8-BOM-branch-0.12",
              "title": "1.7.8-BOM-branch-0.12: iOS Fork Parity",
              "date": "2026-12-05",
              "body": "Notes"
            },
            {
              "id": "fork-1.7.8-bom-0.11",
              "version": "1.7.8-BOM-branch-0.11",
              "title": "1.7.8-BOM-branch-0.11: Protocol Versioning",
              "date": "2026-12-05",
              "body": "More notes"
            }
          ]
        }
        """.data(using: .utf8)!

        let releasesJSON = """
        [
          {
            "id": 1,
            "tag_name": "v1.7.8-BOM-branch-0.12",
            "name": "Release 0.12",
            "published_at": "2026-12-05T10:00:00Z",
            "body": "Fallback body",
            "html_url": "https://github.com/baardove/crossdesk_en/releases/tag/v1.7.8-BOM-branch-0.12",
            "draft": false
          },
          {
            "id": 2,
            "tag_name": "draft-tag",
            "name": "Draft",
            "draft": true
          }
        ]
        """.data(using: .utf8)!

        var requestedURLs: [URL] = []
        var replies: [(Data?, Int?) -> Void] = []

        let inbox = ForkUpdatesInbox(defaults: defaults) { url, completion in
            requestedURLs.append(url)
            replies.append(completion)
            return {}
        }

        // Consent gating: refresh does nothing when disabled.
        inbox.refresh()
        expect(requestedURLs.isEmpty, "No network fetch before consent")

        // Enable fetches FORK_UPDATES.json, 404 triggers GitHub Releases fallback.
        inbox.setEnabled(true)
        expect(requestedURLs.count == 1 && requestedURLs[0] == ForkUpdatesInbox.updatesURL,
               "Primary fetch targets FORK_UPDATES.json")
        replies[0](nil, 404)
        expect(requestedURLs.count == 2 && requestedURLs[1] == ForkUpdatesInbox.releasesFallbackURL,
               "404 triggers GitHub Releases fallback")
        replies[1](releasesJSON, 200)
        expect(inbox.state.loaded && !inbox.state.failed, "Fallback loaded cleanly")
        expect(inbox.state.items.count == 1, "Draft releases excluded")
        expect(inbox.state.items[0].date == "2026-12-05", "Date truncated to YYYY-MM-DD")
        expect(inbox.state.items[0].body.contains("https://github.com/baardove/crossdesk_en/releases/tag/v1.7.8-BOM-branch-0.12"),
               "Fallback body includes release link")
        expect(inbox.state.unread == 1, "Unread count reflects loaded items")

        // Refresh with FORK_UPDATES.json.
        inbox.refresh()
        expect(requestedURLs.count == 3, "Manual refresh fetches FORK_UPDATES.json")
        replies[2](updatesJSON, 200)
        expect(inbox.state.items.count == 2 && inbox.state.unread == 2, "Parsed 2 fork updates")

        // Mark one read and verify persistence across instances.
        inbox.markRead(inbox.state.items[0])
        expect(inbox.state.unread == 1 && inbox.isRead(inbox.state.items[0]), "First item marked read")

        let second = ForkUpdatesInbox(defaults: defaults) { url, completion in
            completion(updatesJSON, 200)
            return {}
        }
        second.setEnabled(true)
        expect(second.state.unread == 1 && second.isRead(second.state.items[0]),
               "Read state persisted across reloads")

        second.markAllRead()
        expect(second.state.unread == 0, "Mark all read clears unread count")

        // Withdrawal resets in-memory state.
        second.setEnabled(false)
        expect(second.state.items.isEmpty && !second.state.loaded && second.state.unread == 0,
               "Disabling resets inbox state")
    }
}
''')
            binary = Path(directory) / "fork-updates-tests"
            subprocess.run(["xcrun", "swiftc", str(source), str(harness), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
