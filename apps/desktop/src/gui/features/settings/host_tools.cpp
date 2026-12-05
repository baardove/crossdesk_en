/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#include "features/settings/host_tools.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "rd_log.h"

#ifdef _WIN32
#include <shellapi.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace crossdesk {
namespace {

std::string Trim(std::string value) {
  auto not_space = [](unsigned char c) { return !std::isspace(c); };
  value.erase(value.begin(),
              std::find_if(value.begin(), value.end(), not_space));
  value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(),
              value.end());
  return value;
}

bool HasControlChars(const std::string& value) {
  return std::any_of(value.begin(), value.end(), [](unsigned char c) {
    return c < 32 || c == 127;
  });
}

bool IsValidHostOrUserToken(const std::string& value) {
  if (value.empty() || value.size() > 255 || HasControlChars(value)) {
    return false;
  }
  if (value.front() == '-') return false;
  for (unsigned char c : value) {
    if (std::isspace(c) || c == ';' || c == '&' || c == '|' || c == '`' ||
        c == '$' || c == '(' || c == ')' || c == '\'' || c == '"' ||
        c == '\\' || c == '<' || c == '>') {
      return false;
    }
  }
  return true;
}

std::string ShellQuoteSingle(const std::string& value) {
  std::string out = "'";
  for (char c : value) {
    if (c == '\'') {
      out += "'\\''";
    } else {
      out += c;
    }
  }
  out += "'";
  return out;
}

std::string AppleScriptEscape(const std::string& value) {
  std::string out;
  out.reserve(value.size() + 16);
  for (unsigned char uc : value) {
    if (uc < 32 || uc == 127) continue;
    const char c = static_cast<char>(uc);
    if (c == '\\' || c == '"') out += '\\';
    out += c;
  }
  return out;
}

#ifdef _WIN32
std::string WindowsQuoteArg(const std::string& arg) {
  if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string::npos) {
    return arg;
  }
  std::string out = "\"";
  size_t backslashes = 0;
  for (char c : arg) {
    if (c == '\\') {
      ++backslashes;
    } else if (c == '"') {
      out.append(backslashes * 2 + 1, '\\');
      out.push_back('"');
      backslashes = 0;
    } else {
      out.append(backslashes, '\\');
      backslashes = 0;
      out.push_back(c);
    }
  }
  out.append(backslashes * 2, '\\');
  out.push_back('"');
  return out;
}

std::string WindowsJoinArgs(const std::vector<std::string>& args) {
  std::string out;
  for (size_t i = 0; i < args.size(); ++i) {
    if (i > 0) out.push_back(' ');
    out += WindowsQuoteArg(args[i]);
  }
  return out;
}
#endif

bool CommandInPath(const std::string& binary) {
  if (binary.empty()) return false;
#ifdef _WIN32
  const char* path_env = std::getenv("PATH");
  const char sep = ';';
#else
  const char* path_env = std::getenv("PATH");
  const char sep = ':';
#endif
  std::vector<std::string> dirs;
  if (path_env) {
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, sep)) {
      if (!dir.empty()) dirs.push_back(dir);
    }
  }
#ifdef __APPLE__
  dirs.push_back("/opt/homebrew/bin");
  dirs.push_back("/usr/local/bin");
  dirs.push_back("/usr/bin");
#elif !defined(_WIN32)
  dirs.push_back("/usr/local/bin");
  dirs.push_back("/usr/bin");
  dirs.push_back("/snap/bin");
  if (const char* home = std::getenv("HOME")) {
    dirs.push_back((std::filesystem::path(home) / ".local/bin").string());
  }
#endif
  std::error_code ec;
  for (const auto& dir : dirs) {
    const auto candidate = std::filesystem::path(dir) / binary;
    if (std::filesystem::exists(candidate, ec) &&
        !std::filesystem::is_directory(candidate, ec)) {
      return true;
    }
  }
  return false;
}

#ifdef __APPLE__
std::filesystem::path FindMacAppBundle(const std::string& app_name) {
  std::vector<std::filesystem::path> roots = {
      "/Applications",
      "/System/Applications",
      "/System/Applications/Utilities",
  };
  if (const char* home = std::getenv("HOME")) {
    roots.push_back(std::filesystem::path(home) / "Applications");
  }
  std::error_code ec;
  const std::string bundle =
      app_name.size() > 4 && app_name.substr(app_name.size() - 4) == ".app"
          ? app_name
          : app_name + ".app";
  for (const auto& root : roots) {
    const auto full = root / bundle;
    if (std::filesystem::exists(full, ec)) {
      return full;
    }
  }
  return {};
}

bool SpawnDetachedPosix(const std::vector<std::string>& args) {
  if (args.empty()) return false;
  pid_t pid = fork();
  if (pid < 0) return false;
  if (pid == 0) {
    setsid();
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > 2) close(devnull);
    }
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
    _exit(127);
  }
  return true;
}
#elif !defined(_WIN32)
bool SpawnDetachedPosix(const std::vector<std::string>& args) {
  if (args.empty()) return false;
  pid_t pid = fork();
  if (pid < 0) return false;
  if (pid == 0) {
    setsid();
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > 2) close(devnull);
    }
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
    _exit(127);
  }
  return true;
}
#endif

std::string FormatSshTarget(const std::string& host, const std::string& user) {
  return user.empty() ? host : (user + "@" + host);
}

std::string BuildSshCommandLine(const std::string& host,
                                const std::string& user,
                                int port,
                                const std::string& remote_command) {
  std::string cmd = "ssh";
  if (port > 0 && port != 22) {
    cmd += " -p " + std::to_string(port);
  }
  if (!remote_command.empty()) {
    cmd += " -t";
  }
  cmd += " " + ShellQuoteSingle(FormatSshTarget(host, user));
  if (!remote_command.empty()) {
    // Run the command and leave an interactive shell open so the user can inspect output.
    const std::string wrapped = remote_command + "; exec ${SHELL:-sh} -l";
    cmd += " " + ShellQuoteSingle(wrapped);
  }
  return cmd;
}

std::string ReplaceAll(std::string text, const std::string& from,
                       const std::string& to) {
  if (from.empty()) return text;
  size_t pos = 0;
  while ((pos = text.find(from, pos)) != std::string::npos) {
    text.replace(pos, from.size(), to);
    pos += to.size();
  }
  return text;
}

void SortOptionsInstalledFirst(std::vector<ExternalAppOption>& options) {
  if (options.size() <= 2) return;
  // Keep index 0 (Auto / System Default) at top and last (Custom) at bottom.
  auto begin_it = options.begin() + 1;
  auto end_it = options.end() - 1;
  std::stable_sort(begin_it, end_it,
                   [](const ExternalAppOption& a, const ExternalAppOption& b) {
                     return a.installed && !b.installed;
                   });
}

}  // namespace

std::vector<ExternalAppOption> DetectTerminalClients() {
  std::vector<ExternalAppOption> options;
  options.push_back({"auto", "CrossDesk Built-in Terminal (AI & MCP)", "", true});
  options.push_back({"builtin", "CrossDesk Built-in Terminal", "", true});
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  options.push_back({"ghostty_vt", "Ghostty (libghostty-vt Embedded)", "", true});
#endif

#ifdef __APPLE__
  struct Spec {
    const char* id;
    const char* name;
    const char* app;
  };
  const Spec specs[] = {
      {"ghostty", "Ghostty", "Ghostty"},
      {"iterm2", "iTerm2", "iTerm"},
      {"terminal", "Terminal (macOS)", "Terminal"},
      {"termius", "Termius", "Termius"},
      {"cmux", "cmux", "cmux"},
      {"warp", "Warp", "Warp"},
      {"wezterm", "WezTerm", "WezTerm"},
      {"kitty", "kitty", "kitty"},
      {"alacritty", "Alacritty", "Alacritty"},
      {"tabby", "Tabby", "Tabby"},
      {"hyper", "Hyper", "Hyper"},
      {"rio", "Rio", "Rio"},
  };
  for (const auto& s : specs) {
    const bool installed = !FindMacAppBundle(s.app).empty();
    options.push_back({s.id, s.name, s.app, installed});
  }
#elif defined(_WIN32)
  struct Spec {
    const char* id;
    const char* name;
    const char* bin;
  };
  const Spec specs[] = {
      {"windows_terminal", "Windows Terminal", "wt.exe"},
      {"pwsh", "PowerShell 7", "pwsh.exe"},
      {"powershell", "Windows PowerShell", "powershell.exe"},
      {"cmd", "Command Prompt", "cmd.exe"},
      {"wezterm", "WezTerm", "wezterm.exe"},
      {"alacritty", "Alacritty", "alacritty.exe"},
      {"termius", "Termius", "Termius.exe"},
  };
  for (const auto& s : specs) {
    const bool installed =
        std::string(s.id) == "cmd" || std::string(s.id) == "powershell" ||
        CommandInPath(s.bin);
    options.push_back({s.id, s.name, s.bin, installed});
  }
#else
  struct Spec {
    const char* id;
    const char* name;
    const char* bin;
  };
  const Spec specs[] = {
      {"ghostty", "Ghostty", "ghostty"},
      {"kitty", "kitty", "kitty"},
      {"alacritty", "Alacritty", "alacritty"},
      {"wezterm", "WezTerm", "wezterm"},
      {"gnome_terminal", "GNOME Terminal", "gnome-terminal"},
      {"konsole", "Konsole", "konsole"},
      {"xfce4_terminal", "XFCE Terminal", "xfce4-terminal"},
      {"xterm", "XTerm", "xterm"},
  };
  for (const auto& s : specs) {
    options.push_back({s.id, s.name, s.bin, CommandInPath(s.bin)});
  }
#endif

  options.push_back({"custom", "Custom Command…", "", true});
  SortOptionsInstalledFirst(options);
  return options;
}

std::vector<ExternalAppOption> DetectBrowsers() {
  std::vector<ExternalAppOption> options;
  options.push_back({"system", "System Default", "", true});

#ifdef __APPLE__
  struct Spec {
    const char* id;
    const char* name;
    const char* app;
  };
  const Spec specs[] = {
      {"safari", "Safari", "Safari"},
      {"chrome", "Google Chrome", "Google Chrome"},
      {"firefox", "Firefox", "Firefox"},
      {"zen", "Zen Browser", "Zen Browser"},
      {"arc", "Arc", "Arc"},
      {"brave", "Brave Browser", "Brave Browser"},
      {"edge", "Microsoft Edge", "Microsoft Edge"},
      {"vivaldi", "Vivaldi", "Vivaldi"},
      {"opera", "Opera", "Opera"},
      {"orion", "Orion", "Orion"},
      {"chromium", "Chromium", "Chromium"},
  };
  for (const auto& s : specs) {
    const bool installed = !FindMacAppBundle(s.app).empty();
    options.push_back({s.id, s.name, s.app, installed});
  }
#elif defined(_WIN32)
  struct Spec {
    const char* id;
    const char* name;
    const char* bin;
  };
  const Spec specs[] = {
      {"chrome", "Google Chrome", "chrome.exe"},
      {"edge", "Microsoft Edge", "msedge.exe"},
      {"firefox", "Firefox", "firefox.exe"},
      {"brave", "Brave Browser", "brave.exe"},
      {"vivaldi", "Vivaldi", "vivaldi.exe"},
      {"zen", "Zen Browser", "zen.exe"},
  };
  for (const auto& s : specs) {
    options.push_back({s.id, s.name, s.bin, CommandInPath(s.bin)});
  }
#else
  struct Spec {
    const char* id;
    const char* name;
    const char* bin;
  };
  const Spec specs[] = {
      {"firefox", "Firefox", "firefox"},
      {"chrome", "Google Chrome", "google-chrome"},
      {"chromium", "Chromium", "chromium"},
      {"brave", "Brave Browser", "brave-browser"},
      {"edge", "Microsoft Edge", "microsoft-edge"},
      {"zen", "Zen Browser", "zen-browser"},
      {"vivaldi", "Vivaldi", "vivaldi"},
  };
  for (const auto& s : specs) {
    options.push_back({s.id, s.name, s.bin, CommandInPath(s.bin)});
  }
#endif

  options.push_back({"custom", "Custom Browser…", "", true});
  SortOptionsInstalledFirst(options);
  return options;
}

std::string ExtractHostFromEndpoint(const std::string& endpoint) {
  std::string raw = Trim(endpoint);
  if (raw.empty()) return "";
  // Handle "dns.local:9099 → 192.168.1.5:9099" by taking the concrete IP/host on the right.
  const auto arrow = raw.find("→");
  if (arrow != std::string::npos) {
    raw = Trim(raw.substr(arrow + std::string("→").size()));
  }
  // Strip scheme if accidentally present.
  const auto scheme_sep = raw.find("://");
  if (scheme_sep != std::string::npos) {
    raw = raw.substr(scheme_sep + 3);
  }
  const auto slash = raw.find('/');
  if (slash != std::string::npos) {
    raw = raw.substr(0, slash);
  }
  if (raw.empty()) return "";
  // IPv6 bracket notation: [::1]:54321
  if (raw.front() == '[') {
    const auto close = raw.find(']');
    if (close != std::string::npos) {
      return raw.substr(1, close - 1);
    }
    return "";
  }
  const auto first_colon = raw.find(':');
  const auto last_colon = raw.rfind(':');
  if (first_colon != std::string::npos && first_colon == last_colon) {
    return raw.substr(0, first_colon);
  }
  return raw;
}

std::string BuildBookmarkUrl(const ConfigCenter::BrowserBookmark& bookmark,
                             const std::string& resolved_host) {
  std::string host = Trim(bookmark.host);
  if (host.empty()) {
    host = Trim(resolved_host);
  } else {
    host = ReplaceAll(host, "{host}", Trim(resolved_host));
  }
  if (host.empty()) return "";

  // If user pasted a full URL in host, respect it after replacing {host}.
  if (host.rfind("http://", 0) == 0 || host.rfind("https://", 0) == 0) {
    return host;
  }

  const std::string scheme =
      (bookmark.scheme == "https") ? "https" : "http";
  const bool is_ipv6 = host.find(':') != std::string::npos &&
                       host.front() != '[';
  std::string url = scheme + "://" + (is_ipv6 ? ("[" + host + "]") : host);
  if (bookmark.port >= 1 && bookmark.port <= 65535) {
    const bool is_default_port =
        (scheme == "http" && bookmark.port == 80) ||
        (scheme == "https" && bookmark.port == 443);
    if (!is_default_port) {
      url += ":" + std::to_string(bookmark.port);
    }
  }
  std::string path = Trim(bookmark.path);
  path = ReplaceAll(path, "{host}", Trim(resolved_host));
  if (path.empty()) {
    url += "/";
  } else {
    if (path.front() != '/' && path.front() != '?' && path.front() != '#') {
      url += "/";
    }
    url += path;
  }
  return url;
}

bool LaunchSshTerminal(const std::string& terminal_id,
                       const std::string& custom_command,
                       const std::string& host,
                       const std::string& user,
                       int port,
                       const std::string& remote_command,
                       std::string* error_out) {
  const std::string clean_host = Trim(host);
  const std::string clean_user = Trim(user);
  const int safe_port = (port >= 1 && port <= 65535) ? port : 22;

  if (!IsValidHostOrUserToken(clean_host)) {
    if (error_out) {
      *error_out = clean_host.empty()
                       ? "No remote host address available. Set a host address in Settings → Tools."
                       : "Invalid remote host address for SSH.";
    }
    return false;
  }
  if (!clean_user.empty() && !IsValidHostOrUserToken(clean_user)) {
    if (error_out) *error_out = "Invalid SSH username.";
    return false;
  }
  if (!remote_command.empty() && HasControlChars(remote_command)) {
    if (error_out) *error_out = "SSH command contains invalid control characters.";
    return false;
  }

  std::string chosen = terminal_id.empty() ? "auto" : terminal_id;
  if (chosen == "auto" || chosen == "builtin" || chosen == "ghostty_vt") {
    const auto detected = DetectTerminalClients();
    for (const auto& opt : detected) {
      if (opt.id != "auto" && opt.id != "builtin" && opt.id != "ghostty_vt" &&
          opt.id != "custom" && opt.installed) {
        chosen = opt.id;
        break;
      }
    }
  }

  const std::string target = FormatSshTarget(clean_host, clean_user);
  const std::string ssh_cmdline =
      BuildSshCommandLine(clean_host, clean_user, safe_port, remote_command);

#ifdef __APPLE__
  if (chosen == "custom" && !Trim(custom_command).empty()) {
    std::string expanded = ReplaceAll(custom_command, "{target}", target);
    expanded = ReplaceAll(expanded, "{host}", clean_host);
    expanded = ReplaceAll(expanded, "{user}", clean_user);
    expanded = ReplaceAll(expanded, "{port}", std::to_string(safe_port));
    expanded = ReplaceAll(expanded, "{ssh}", ssh_cmdline);
    if (SpawnDetachedPosix({"/bin/sh", "-lc", expanded})) return true;
    if (error_out) *error_out = "Failed to execute custom terminal command.";
    return false;
  }

  if (chosen == "iterm2" && !FindMacAppBundle("iTerm").empty()) {
    const std::string script =
        "tell application \"iTerm\"\n"
        "  activate\n"
        "  create window with default profile command \"" +
        AppleScriptEscape(ssh_cmdline) +
        "\"\n"
        "end tell";
    if (SpawnDetachedPosix({"/usr/bin/osascript", "-e", script})) return true;
  }

  if (chosen == "ghostty" && !FindMacAppBundle("Ghostty").empty()) {
    const std::string title_arg = "--title=CrossDesk SSH — " + target;
    std::vector<std::string> args = {"/usr/bin/open",
                                     "-na",
                                     "Ghostty.app",
                                     "--args",
                                     title_arg,
                                     "--window-save-state=never",
                                     "-e",
                                     "/bin/sh",
                                     "-lc",
                                     ssh_cmdline};
    if (SpawnDetachedPosix(args)) return true;
  }

  if (chosen == "wezterm" && !FindMacAppBundle("WezTerm").empty()) {
    std::vector<std::string> args = {"/usr/bin/open", "-na", "WezTerm",
                                     "--args", "start", "--", "/bin/sh", "-lc",
                                     ssh_cmdline};
    if (SpawnDetachedPosix(args)) return true;
  }

  if (chosen == "kitty" && !FindMacAppBundle("kitty").empty()) {
    std::vector<std::string> args = {"/usr/bin/open", "-na", "kitty", "--args",
                                     "/bin/sh", "-lc", ssh_cmdline};
    if (SpawnDetachedPosix(args)) return true;
  }

  if (chosen == "alacritty" && !FindMacAppBundle("Alacritty").empty()) {
    std::vector<std::string> args = {"/usr/bin/open", "-na", "Alacritty",
                                     "--args", "-e", "/bin/sh", "-lc",
                                     ssh_cmdline};
    if (SpawnDetachedPosix(args)) return true;
  }

  if (chosen == "termius" && !FindMacAppBundle("Termius").empty() &&
      remote_command.empty()) {
    std::string uri = "ssh://" + target;
    if (safe_port != 22) uri += ":" + std::to_string(safe_port);
    if (SpawnDetachedPosix({"/usr/bin/open", "-a", "Termius", uri})) {
      return true;
    }
  }

  if (chosen == "cmux" && !FindMacAppBundle("cmux").empty()) {
    std::vector<std::string> args = {"/usr/bin/open", "-a", "cmux", "--args",
                                     "-e", "/bin/sh", "-lc", ssh_cmdline};
    if (SpawnDetachedPosix(args)) return true;
  }

  // Fallback for Terminal.app, Warp, Tabby, Hyper, Rio, or any uninstalled selection:
  // AppleScript into Terminal.app guarantees reliable interactive SSH on macOS.
  const std::string fallback_script =
      "tell application \"Terminal\"\n"
      "  activate\n"
      "  do script \"" +
      AppleScriptEscape(ssh_cmdline) +
      "\"\n"
      "end tell";
  if (SpawnDetachedPosix({"/usr/bin/osascript", "-e", fallback_script})) {
    return true;
  }
  if (error_out) *error_out = "Failed to launch macOS terminal client.";
  return false;

#elif defined(_WIN32)
  std::vector<std::string> ssh_args = {"ssh"};
  if (safe_port != 22) {
    ssh_args.push_back("-p");
    ssh_args.push_back(std::to_string(safe_port));
  }
  if (!remote_command.empty()) {
    ssh_args.push_back("-t");
  }
  ssh_args.push_back(target);
  if (!remote_command.empty()) {
    ssh_args.push_back(remote_command);
  }
  std::string args = WindowsJoinArgs(ssh_args);
  std::string exe = "wt.exe";
  std::string params = args;
  if (chosen == "wezterm") {
    exe = "wezterm.exe";
    params = "start -- " + args;
  } else if (chosen == "alacritty") {
    exe = "alacritty.exe";
    params = "-e " + args;
  } else if (chosen != "windows_terminal" && !CommandInPath("wt.exe")) {
    // Launch ssh directly in a new console window without invoking cmd.exe or
    // PowerShell command parsing on remote_command.
    exe = "ssh.exe";
    std::vector<std::string> direct_args(ssh_args.begin() + 1, ssh_args.end());
    params = WindowsJoinArgs(direct_args);
  }
  HINSTANCE res = ShellExecuteA(nullptr, "open", exe.c_str(), params.c_str(),
                                nullptr, SW_SHOWNORMAL);
  if (reinterpret_cast<intptr_t>(res) > 32) return true;
  if (error_out) *error_out = "Failed to launch terminal client.";
  return false;
#else
  if (chosen == "custom" && !Trim(custom_command).empty()) {
    std::string expanded = ReplaceAll(custom_command, "{target}", target);
    expanded = ReplaceAll(expanded, "{host}", clean_host);
    expanded = ReplaceAll(expanded, "{user}", clean_user);
    expanded = ReplaceAll(expanded, "{port}", std::to_string(safe_port));
    expanded = ReplaceAll(expanded, "{ssh}", ssh_cmdline);
    if (SpawnDetachedPosix({"/bin/sh", "-lc", expanded})) return true;
  }
  if (chosen == "ghostty") {
    const std::string title_arg = "--title=CrossDesk SSH — " + target;
    if (SpawnDetachedPosix({"ghostty", title_arg, "-e", "/bin/sh", "-lc",
                            ssh_cmdline}))
      return true;
  } else if (chosen == "kitty") {
    if (SpawnDetachedPosix({"kitty", "/bin/sh", "-lc", ssh_cmdline}))
      return true;
  } else if (chosen == "alacritty") {
    if (SpawnDetachedPosix({"alacritty", "-e", "/bin/sh", "-lc", ssh_cmdline}))
      return true;
  } else if (chosen == "wezterm") {
    if (SpawnDetachedPosix(
            {"wezterm", "start", "--", "/bin/sh", "-lc", ssh_cmdline}))
      return true;
  } else if (chosen == "konsole") {
    if (SpawnDetachedPosix({"konsole", "-e", "/bin/sh", "-lc", ssh_cmdline}))
      return true;
  } else if (chosen == "gnome_terminal") {
    if (SpawnDetachedPosix(
            {"gnome-terminal", "--", "/bin/sh", "-lc", ssh_cmdline}))
      return true;
  } else if (chosen == "xfce4_terminal") {
    if (SpawnDetachedPosix(
            {"xfce4-terminal", "-e", "/bin/sh -lc " + ShellQuoteSingle(ssh_cmdline)}))
      return true;
  }
  if (SpawnDetachedPosix({"xterm", "-e", "/bin/sh", "-lc", ssh_cmdline})) {
    return true;
  }
  if (error_out) *error_out = "Failed to launch Linux terminal client.";
  return false;
#endif
}

SshCommandResult RunSshCommand(const std::string& host,
                               const std::string& user,
                               int port,
                               const std::string& command,
                               int timeout_seconds) {
  SshCommandResult result;
  const std::string clean_host = Trim(host);
  const std::string clean_user = Trim(user);
  const int safe_port = (port >= 1 && port <= 65535) ? port : 22;

  if (!IsValidHostOrUserToken(clean_host)) {
    result.error = "No valid remote host address available for SSH.";
    return result;
  }
  if (!clean_user.empty() && !IsValidHostOrUserToken(clean_user)) {
    result.error = "Invalid SSH username.";
    return result;
  }
  if (Trim(command).empty()) {
    result.error = "SSH command is empty.";
    return result;
  }

#ifdef _WIN32
  std::vector<std::string> args = {
      "ssh.exe",
      "-o",
      "BatchMode=yes",
      "-o",
      "ConnectTimeout=8",
      "-o",
      "StrictHostKeyChecking=yes",
  };
  if (safe_port != 22) {
    args.push_back("-p");
    args.push_back(std::to_string(safe_port));
  }
  args.push_back(FormatSshTarget(clean_host, clean_user));
  args.push_back(command);
  std::string cmdline = WindowsJoinArgs(args);

  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;
  HANDLE read_pipe = nullptr;
  HANDLE write_pipe = nullptr;
  if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) {
    result.error = "Failed to create pipe for ssh.";
    return result;
  }
  SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

  STARTUPINFOA si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = write_pipe;
  si.hStdError = write_pipe;
  si.hStdInput = INVALID_HANDLE_VALUE;

  PROCESS_INFORMATION pi{};
  std::vector<char> mutable_cmd(cmdline.begin(), cmdline.end());
  mutable_cmd.push_back('\0');
  const BOOL created = CreateProcessA(
      nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
      nullptr, nullptr, &si, &pi);
  CloseHandle(write_pipe);
  if (!created) {
    CloseHandle(read_pipe);
    result.error = "Failed to start ssh process.";
    return result;
  }
  result.started = true;
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::seconds(std::clamp(timeout_seconds, 2, 120));
  std::array<char, 2048> buffer{};
  bool timed_out = false;
  while (true) {
    DWORD available = 0;
    if (PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &available, nullptr) &&
        available > 0) {
      DWORD read_bytes = 0;
      const DWORD to_read =
          static_cast<DWORD>(std::min<size_t>(available, buffer.size()));
      if (ReadFile(read_pipe, buffer.data(), to_read, &read_bytes, nullptr) &&
          read_bytes > 0) {
        if (result.output.size() < 65536) {
          result.output.append(buffer.data(), read_bytes);
          if (result.output.size() >= 65536) {
            result.output.resize(65536);
            result.output += "\n...[truncated]";
          }
        }
        continue;
      }
    }
    if (WaitForSingleObject(pi.hProcess, 25) == WAIT_OBJECT_0) {
      while (PeekNamedPipe(read_pipe, nullptr, 0, nullptr, &available,
                           nullptr) &&
             available > 0) {
        DWORD read_bytes = 0;
        const DWORD to_read =
            static_cast<DWORD>(std::min<size_t>(available, buffer.size()));
        if (!ReadFile(read_pipe, buffer.data(), to_read, &read_bytes,
                      nullptr) ||
            read_bytes == 0) {
          break;
        }
        if (result.output.size() < 65536) {
          result.output.append(buffer.data(), read_bytes);
        }
      }
      break;
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      TerminateProcess(pi.hProcess, 1);
      WaitForSingleObject(pi.hProcess, 2000);
      timed_out = true;
      break;
    }
  }
  DWORD exit_code = 1;
  if (!timed_out && GetExitCodeProcess(pi.hProcess, &exit_code)) {
    result.exit_code = static_cast<int>(exit_code);
  }
  CloseHandle(read_pipe);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (timed_out) {
    result.error = "SSH command timed out.";
  } else if (result.exit_code != 0 &&
             result.output.find("Host key verification failed") !=
                 std::string::npos) {
    result.error =
        "SSH host key is not in known_hosts. Open an interactive SSH terminal "
        "first to verify the host fingerprint.";
  }
  return result;
#else
  int pipefd[2];
  if (pipe(pipefd) != 0) {
    result.error = "Failed to create pipe for ssh.";
    return result;
  }
  pid_t pid = fork();
  if (pid < 0) {
    close(pipefd[0]);
    close(pipefd[1]);
    result.error = "Failed to fork ssh process.";
    return result;
  }
  if (pid == 0) {
    close(pipefd[0]);
    dup2(pipefd[1], STDOUT_FILENO);
    dup2(pipefd[1], STDERR_FILENO);
    close(pipefd[1]);
    int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      if (devnull > 2) close(devnull);
    }
    std::vector<std::string> args = {
        "ssh",
        "-o",
        "BatchMode=yes",
        "-o",
        "ConnectTimeout=8",
        "-o",
        "StrictHostKeyChecking=yes",
    };
    if (safe_port != 22) {
      args.push_back("-p");
      args.push_back(std::to_string(safe_port));
    }
    args.push_back(FormatSshTarget(clean_host, clean_user));
    args.push_back(command);
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    execvp("ssh", argv.data());
    _exit(127);
  }
  close(pipefd[1]);
  result.started = true;
  fcntl(pipefd[0], F_SETFL, O_NONBLOCK);

  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::seconds(std::clamp(timeout_seconds, 2, 120));
  bool exited = false;
  int status = 0;
  std::array<char, 2048> buf{};
  while (true) {
    ssize_t n = read(pipefd[0], buf.data(), buf.size());
    if (n > 0) {
      if (result.output.size() < 65536) {
        result.output.append(buf.data(), static_cast<size_t>(n));
      }
      continue;
    }
    if (n == 0) {
      break;
    }
    if (!exited) {
      pid_t r = waitpid(pid, &status, WNOHANG);
      if (r == pid) {
        exited = true;
        continue;
      }
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      kill(pid, SIGTERM);
      usleep(100000);
      kill(pid, SIGKILL);
      waitpid(pid, &status, 0);
      result.error = "SSH command timed out.";
      close(pipefd[0]);
      return result;
    }
    usleep(25000);
  }
  close(pipefd[0]);
  if (!exited) {
    waitpid(pid, &status, 0);
  }
  if (WIFEXITED(status)) {
    result.exit_code = WEXITSTATUS(status);
  } else {
    result.exit_code = -1;
  }
  if (result.exit_code != 0 &&
      result.output.find("Host key verification failed") !=
          std::string::npos) {
    result.error =
        "SSH host key is not in known_hosts. Open an interactive SSH terminal "
        "first to verify the host fingerprint.";
  }
  return result;
#endif
}

bool LaunchBrowserUrl(const std::string& browser_id,
                      const std::string& custom_command,
                      const std::string& url,
                      std::string* error_out) {
  const std::string clean_url = Trim(url);
  if (clean_url.empty() || HasControlChars(clean_url) ||
      (clean_url.rfind("http://", 0) != 0 &&
       clean_url.rfind("https://", 0) != 0)) {
    if (error_out) {
      *error_out = "URL must start with http:// or https://.";
    }
    return false;
  }

  const std::string chosen = browser_id.empty() ? "system" : browser_id;

#ifdef __APPLE__
  if (chosen == "custom" && !Trim(custom_command).empty()) {
    const std::string cmd = Trim(custom_command);
    if (cmd.find("{url}") != std::string::npos) {
      const std::string expanded =
          ReplaceAll(cmd, "{url}", ShellQuoteSingle(clean_url));
      if (SpawnDetachedPosix({"/bin/sh", "-lc", expanded})) return true;
    } else if (SpawnDetachedPosix({"/usr/bin/open", "-a", cmd, clean_url})) {
      return true;
    }
    if (error_out) *error_out = "Failed to open URL with custom browser.";
    return false;
  }

  if (chosen != "system") {
    const auto browsers = DetectBrowsers();
    for (const auto& b : browsers) {
      if (b.id == chosen && !b.app_name.empty() && b.installed) {
        if (SpawnDetachedPosix({"/usr/bin/open", "-a", b.app_name, clean_url})) {
          return true;
        }
        break;
      }
    }
  }
  if (SpawnDetachedPosix({"/usr/bin/open", clean_url})) return true;
  if (error_out) *error_out = "Failed to open URL in browser.";
  return false;
#elif defined(_WIN32)
  if (chosen != "system") {
    const auto browsers = DetectBrowsers();
    for (const auto& b : browsers) {
      if (b.id == chosen && !b.app_name.empty() && b.installed) {
        HINSTANCE r = ShellExecuteA(nullptr, "open", b.app_name.c_str(),
                                    clean_url.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<intptr_t>(r) > 32) return true;
        break;
      }
    }
  }
  HINSTANCE res = ShellExecuteA(nullptr, "open", clean_url.c_str(), nullptr,
                                nullptr, SW_SHOWNORMAL);
  if (reinterpret_cast<intptr_t>(res) > 32) return true;
  if (error_out) *error_out = "Failed to open URL in browser.";
  return false;
#else
  if (chosen == "custom" && !Trim(custom_command).empty()) {
    std::string expanded = custom_command;
    if (expanded.find("{url}") != std::string::npos) {
      expanded = ReplaceAll(expanded, "{url}", ShellQuoteSingle(clean_url));
    } else {
      expanded += " " + ShellQuoteSingle(clean_url);
    }
    if (SpawnDetachedPosix({"/bin/sh", "-lc", expanded})) return true;
  }
  if (chosen != "system") {
    const auto browsers = DetectBrowsers();
    for (const auto& b : browsers) {
      if (b.id == chosen && !b.app_name.empty() && b.installed) {
        if (SpawnDetachedPosix({b.app_name, clean_url})) return true;
        break;
      }
    }
  }
  if (SpawnDetachedPosix({"xdg-open", clean_url})) return true;
  if (error_out) *error_out = "Failed to open URL in browser.";
  return false;
#endif
}

}  // namespace crossdesk
