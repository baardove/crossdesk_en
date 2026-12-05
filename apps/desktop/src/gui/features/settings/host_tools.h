/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#ifndef CROSSDESK_GUI_FEATURES_SETTINGS_HOST_TOOLS_H_
#define CROSSDESK_GUI_FEATURES_SETTINGS_HOST_TOOLS_H_

#include <string>
#include <vector>

#include "config_center.h"

namespace crossdesk {

struct ExternalAppOption {
  std::string id;
  std::string display_name;
  std::string app_name;     // macOS bundle name or binary name
  bool installed = false;
};

struct SshCommandResult {
  bool started = false;
  int exit_code = -1;
  std::string output;
  std::string error;
};

// Detects popular terminal clients and checks which ones are installed locally.
std::vector<ExternalAppOption> DetectTerminalClients();

// Detects popular browsers and checks which ones are installed locally.
std::vector<ExternalAppOption> DetectBrowsers();

// Extracts an IP or hostname from strings like "192.168.1.5:54321",
// "[::1]:54321", or "host.local:9099 → 192.168.1.5:9099".
std::string ExtractHostFromEndpoint(const std::string& endpoint);

// Builds a full http(s) URL from a bookmark and the active remote host address.
// Returns empty string if no host can be resolved.
std::string BuildBookmarkUrl(const ConfigCenter::BrowserBookmark& bookmark,
                             const std::string& resolved_host);

// Launches an interactive SSH session (optionally executing an initial command)
// in the configured external terminal client.
bool LaunchSshTerminal(const std::string& terminal_id,
                       const std::string& custom_command,
                       const std::string& host,
                       const std::string& user,
                       int port,
                       const std::string& remote_command,
                       std::string* error_out = nullptr);

// Runs a non-interactive SSH command and captures combined stdout/stderr.
SshCommandResult RunSshCommand(const std::string& host,
                               const std::string& user,
                               int port,
                               const std::string& command,
                               int timeout_seconds = 20);

// Opens an HTTP/HTTPS URL in the configured browser (or system default).
bool LaunchBrowserUrl(const std::string& browser_id,
                      const std::string& custom_command,
                      const std::string& url,
                      std::string* error_out = nullptr);

}  // namespace crossdesk

#endif  // CROSSDESK_GUI_FEATURES_SETTINGS_HOST_TOOLS_H_
