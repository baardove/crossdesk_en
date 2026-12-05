/*
 * @Author: DI JUNKUN
 * @Date: 2025-11-11
 * Copyright (c) 2025 by DI JUNKUN, All Rights Reserved.
 */

#include "version_checker.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include "rd_log.h"
#ifndef __OHOS__
#include "updater/update_core.h"
#include "updater/update_platform.h"
#endif

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#ifndef CROSSDESK_UPDATE_REPO
#define CROSSDESK_UPDATE_REPO "baardove/crossdesk_en"
#endif

#ifndef CROSSDESK_FORK_UPDATES_BRANCH
#define CROSSDESK_FORK_UPDATES_BRANCH "mcp"
#endif

#ifndef CROSSDESK_FORK_UPDATES_FILE
#define CROSSDESK_FORK_UPDATES_FILE "FORK_UPDATES.json"
#endif

namespace crossdesk {

namespace {

std::string ForkRepo() { return CROSSDESK_UPDATE_REPO; }

std::string ForkReleasesPageUrl() {
  return "https://github.com/" + ForkRepo() + "/releases";
}

void LogHttpError(const char* label, const httplib::Result& result) {
  LOG_WARN("Failed to fetch {}: error={}, message={}", label,
           static_cast<int>(result.error()), httplib::to_string(result.error()));
#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
  LOG_WARN("{} SSL error={}, OpenSSL error={}", label, result.ssl_error(),
           result.ssl_openssl_error());
#endif
}

std::string ToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value;
}

bool EndsWith(const std::string& value, const std::string& suffix) {
  return value.size() >= suffix.size() &&
         value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool StartsWith(const std::string& value, const std::string& prefix) {
  return value.size() >= prefix.size() &&
         value.compare(0, prefix.size(), prefix) == 0;
}

bool IsSafeGitHubUrl(const std::string& url) {
  return StartsWith(url, "https://github.com/") ||
         StartsWith(url, "https://objects.githubusercontent.com/");
}

std::string ReadJsonString(const nlohmann::json& obj, const char* key) {
  if (!obj.is_object()) return {};
  const auto it = obj.find(key);
  return (it != obj.end() && it->is_string()) ? it->get<std::string>()
                                              : std::string{};
}

int ScoreAssetForPlatform(const std::string& raw_name,
                          const std::string& platform) {
  if (platform.empty()) return 0;
  const std::string name = ToLowerAscii(raw_name);
  if (platform == "macos-arm64") {
    const bool is_mac =
        name.find("macos") != std::string::npos || name.find("darwin") != std::string::npos;
    const bool is_arm =
        name.find("arm64") != std::string::npos || name.find("aarch64") != std::string::npos;
    if (is_mac && is_arm) {
      if (EndsWith(name, ".pkg")) return 100;
      if (EndsWith(name, ".dmg")) return 90;
    }
  } else if (platform == "macos-x64") {
    const bool is_mac =
        name.find("macos") != std::string::npos || name.find("darwin") != std::string::npos;
    const bool is_x64 = name.find("x64") != std::string::npos ||
                        name.find("x86_64") != std::string::npos ||
                        name.find("amd64") != std::string::npos;
    if (is_mac && is_x64) {
      if (EndsWith(name, ".pkg")) return 100;
      if (EndsWith(name, ".dmg")) return 90;
    }
  } else if (platform == "windows-x64") {
    const bool is_win = name.find("win") != std::string::npos;
    const bool is_x64 =
        name.find("x64") != std::string::npos || name.find("x86_64") != std::string::npos;
    const bool is_portable = name.find("portable") != std::string::npos;
    if (is_win && is_x64 && !is_portable) {
      if (EndsWith(name, ".exe")) return 100;
      if (EndsWith(name, ".msi")) return 90;
    }
  } else if (platform == "windows-x64-portable") {
    const bool is_win = name.find("win") != std::string::npos;
    const bool is_portable = name.find("portable") != std::string::npos;
    if (is_win && is_portable && EndsWith(name, ".zip")) return 100;
  } else if (platform == "linux-amd64" || platform == "linux-arm64") {
    const bool is_virtual = name.find("virtual-desktop") != std::string::npos;
    const bool is_arch =
        platform == "linux-arm64"
            ? (name.find("arm64") != std::string::npos ||
               name.find("aarch64") != std::string::npos)
            : (name.find("amd64") != std::string::npos ||
               name.find("x86_64") != std::string::npos ||
               name.find("x64") != std::string::npos);
    if (!is_virtual && name.find("linux") != std::string::npos && is_arch &&
        EndsWith(name, ".deb")) {
      return 100;
    }
  } else if (platform == "linux-amd64-virtual-desktop-xfce" ||
             platform == "linux-arm64-virtual-desktop-xfce") {
    const bool is_virtual = name.find("virtual-desktop") != std::string::npos;
    const bool is_arch =
        platform.find("arm64") != std::string::npos
            ? (name.find("arm64") != std::string::npos ||
               name.find("aarch64") != std::string::npos)
            : (name.find("amd64") != std::string::npos ||
               name.find("x86_64") != std::string::npos ||
               name.find("x64") != std::string::npos);
    if (is_virtual && is_arch && EndsWith(name, ".deb")) return 100;
  }
  return 0;
}

std::string SelectGitHubDownloadUrl(const nlohmann::json& release,
                                    const std::string& platform) {
  int best_score = 0;
  std::string best_url;
  if (release.contains("assets") && release["assets"].is_array()) {
    for (const auto& asset : release["assets"]) {
      if (!asset.is_object()) continue;
      const std::string name = ReadJsonString(asset, "name");
      const std::string url = ReadJsonString(asset, "browser_download_url");
      if (!IsSafeGitHubUrl(url)) continue;
      const int score = ScoreAssetForPlatform(name, platform);
      if (score > best_score) {
        best_score = score;
        best_url = url;
      }
    }
  }
  if (!best_url.empty()) return best_url;
  const std::string html_url = ReadJsonString(release, "html_url");
  if (IsSafeGitHubUrl(html_url)) return html_url;
  return ForkReleasesPageUrl();
}

#if defined(CPPHTTPLIB_OPENSSL_SUPPORT) && defined(__linux__)
bool PathExists(const std::string& path) {
  if (path.empty()) {
    return false;
  }

  std::error_code ec;
  return std::filesystem::exists(path, ec);
}

std::string GetEnvPathIfExists(const char* key) {
  const char* value = std::getenv(key);
  if (!value) {
    return "";
  }

  const std::string path = value;
  return PathExists(path) ? path : "";
}

std::string FindFirstExistingPath(
    const std::vector<std::string>& candidates) {
  for (const auto& candidate : candidates) {
    if (PathExists(candidate)) {
      return candidate;
    }
  }
  return "";
}

void ConfigureLinuxCaCerts(httplib::Client* cli) {
  const std::string ca_file = [&]() {
    const std::string env_path = GetEnvPathIfExists("SSL_CERT_FILE");
    if (!env_path.empty()) {
      return env_path;
    }

    return FindFirstExistingPath({
        "/etc/ssl/certs/ca-certificates.crt",
        "/etc/pki/tls/certs/ca-bundle.crt",
        "/etc/ssl/cert.pem",
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
    });
  }();

  const std::string ca_dir = [&]() {
    const std::string env_path = GetEnvPathIfExists("SSL_CERT_DIR");
    if (!env_path.empty()) {
      return env_path;
    }

    return FindFirstExistingPath({
        "/etc/ssl/certs",
        "/etc/pki/tls/certs",
        "/etc/openssl/certs",
    });
  }();

  if (ca_file.empty() && ca_dir.empty()) {
    LOG_WARN("No Linux CA bundle found for GitHub request; relying on OpenSSL defaults");
    return;
  }

  cli->set_ca_cert_path(ca_file, ca_dir);
  LOG_DEBUG("Configured GitHub TLS CA bundle: file={}, dir={}",
            ca_file.empty() ? "<none>" : ca_file,
            ca_dir.empty() ? "<none>" : ca_dir);
}
#endif

httplib::Headers GitHubHeaders() {
  std::string agent = "CrossDesk";
#ifndef __OHOS__
  const auto ver = updater::BuildVersion();
  if (!ver.empty()) agent += "/" + ver;
#endif
  return {
      {"User-Agent", agent},
      {"Accept", "application/vnd.github+json"},
      {"X-GitHub-Api-Version", "2022-11-28"},
  };
}

void ConfigureClient(httplib::Client* cli) {
  cli->set_connection_timeout(5);
  cli->set_read_timeout(10);
  cli->set_write_timeout(5);
  cli->set_max_timeout(15000);
  cli->set_follow_location(true);
#if defined(CPPHTTPLIB_OPENSSL_SUPPORT) && defined(__linux__)
  ConfigureLinuxCaCerts(cli);
#endif
}

std::string CurrentPlatformKey() {
#ifndef __OHOS__
  return updater::PlatformKey(updater::ExecutablePath(),
#if CROSSDESK_PORTABLE
                              true
#else
                              false
#endif
  );
#else
  return {};
#endif
}

}  // namespace

std::optional<VersionInfo> ParseGitHubReleaseInfo(
    const nlohmann::json& release, const std::string& platform) {
  if (!release.is_object()) return std::nullopt;
  if (release.value("draft", false)) return std::nullopt;

  const std::string tag = ReadJsonString(release, "tag_name");
  if (tag.empty()) return std::nullopt;

  auto info = ParseVersionInfo(nlohmann::json{{"version", tag}});
  if (!info) return std::nullopt;

  const std::string name = ReadJsonString(release, "name");
  info->release_name = name.empty() ? tag : name;
  info->release_notes = ReadJsonString(release, "body");

  std::string published = ReadJsonString(release, "published_at");
  if (published.empty()) published = ReadJsonString(release, "created_at");
  if (published.size() >= 10) {
    info->release_date = published.substr(0, 10);
  }
  info->download_url = SelectGitHubDownloadUrl(release, platform);
  return info;
}

std::optional<VersionInfo> ParseGitHubReleaseList(
    const nlohmann::json& releases, const std::string& platform) {
  if (!releases.is_array()) return std::nullopt;

  std::optional<VersionInfo> prerelease_fallback;
  for (const auto& entry : releases) {
    if (!entry.is_object() || entry.value("draft", false)) continue;
    auto parsed = ParseGitHubReleaseInfo(entry, platform);
    if (!parsed) continue;
    if (!entry.value("prerelease", false)) {
      return parsed;
    }
    if (!prerelease_fallback) {
      prerelease_fallback = std::move(parsed);
    }
  }
  return prerelease_fallback;
}

std::optional<VersionInfo> CheckUpdate() {
  httplib::Client cli("https://api.github.com");
  ConfigureClient(&cli);
  const auto headers = GitHubHeaders();
  const std::string platform = CurrentPlatformKey();
  const std::string latest_path = "/repos/" + ForkRepo() + "/releases/latest";

  auto res = cli.Get(latest_path, headers);
  if (!res) {
    LogHttpError("GitHub latest release", res);
    return std::nullopt;
  }

  if (res->status == 200) {
    try {
      const auto release = nlohmann::json::parse(res->body);
      auto info = ParseGitHubReleaseInfo(release, platform);
      if (info) {
        LOG_INFO("Fetched GitHub release from {}: latest_version={}, releaseDate={}",
                 ForkRepo(), info->version, info->release_date);
      } else {
        LOG_WARN("GitHub release from {} did not contain a valid version tag",
                 ForkRepo());
      }
      return info;
    } catch (const std::exception& e) {
      LOG_WARN("Failed to parse GitHub release JSON: {}", e.what());
      return std::nullopt;
    }
  }

  if (res->status == 404) {
    // Either only prereleases exist or no releases have been published on the fork yet.
    const std::string list_path =
        "/repos/" + ForkRepo() + "/releases?per_page=10";
    auto list_res = cli.Get(list_path, headers);
    if (!list_res) {
      LogHttpError("GitHub releases list", list_res);
      return std::nullopt;
    }
    if (list_res->status != 200) {
      LOG_WARN("Failed to fetch GitHub releases list: HTTP status={}",
               list_res->status);
      return std::nullopt;
    }
    try {
      const auto releases = nlohmann::json::parse(list_res->body);
      if (!releases.is_array()) return std::nullopt;
      if (releases.empty()) {
        LOG_INFO("No GitHub releases published yet for {}", ForkRepo());
#ifndef __OHOS__
        const std::string current = updater::BuildVersion();
        if (IsValidAppVersion(current)) {
          VersionInfo up_to_date;
          up_to_date.version = current;
          up_to_date.download_url = ForkReleasesPageUrl();
          return up_to_date;
        }
#endif
        return std::nullopt;
      }
      auto info = ParseGitHubReleaseList(releases, platform);
      if (info) {
        LOG_INFO("Fetched GitHub release from {} list: latest_version={}, releaseDate={}",
                 ForkRepo(), info->version, info->release_date);
      }
      return info;
    } catch (const std::exception& e) {
      LOG_WARN("Failed to parse GitHub releases list: {}", e.what());
      return std::nullopt;
    }
  }

  LOG_WARN("Failed to fetch GitHub latest release for {}: HTTP status={}",
           ForkRepo(), res->status);
  return std::nullopt;
}

std::optional<std::vector<ForkUpdateMessage>> ParseForkUpdates(
    const nlohmann::json& json) {
  const nlohmann::json* entries = nullptr;
  if (json.is_object() && json.contains("updates") &&
      json["updates"].is_array()) {
    entries = &json["updates"];
  } else if (json.is_array()) {
    entries = &json;
  } else {
    return std::nullopt;
  }

  std::vector<ForkUpdateMessage> result;
  for (const auto& entry : *entries) {
    if (!entry.is_object()) continue;
    ForkUpdateMessage msg;
    msg.id = ReadJsonString(entry, "id");
    msg.version = ReadJsonString(entry, "version");
    msg.title = ReadJsonString(entry, "title");
    msg.date = ReadJsonString(entry, "date");
    msg.body = ReadJsonString(entry, "body");
    if (msg.id.empty()) {
      msg.id = !msg.version.empty() ? msg.version : msg.title;
    }
    if (msg.title.empty()) {
      msg.title = !msg.version.empty() ? ("CrossDesk " + msg.version) : msg.id;
    }
    if (msg.id.empty()) continue;
    result.push_back(std::move(msg));
  }
  return result;
}

std::optional<std::vector<ForkUpdateMessage>> FetchForkUpdates() {
  httplib::Client raw_cli("https://raw.githubusercontent.com");
  ConfigureClient(&raw_cli);
  const std::string raw_path = "/" + ForkRepo() + "/" +
                               std::string(CROSSDESK_FORK_UPDATES_BRANCH) + "/" +
                               std::string(CROSSDESK_FORK_UPDATES_FILE);
  httplib::Headers raw_headers = {
      {"User-Agent", GitHubHeaders().find("User-Agent")->second},
      {"Accept", "application/json"},
  };
  auto res = raw_cli.Get(raw_path, raw_headers);
  if (res && res->status == 200) {
    try {
      const auto json = nlohmann::json::parse(res->body);
      auto parsed = ParseForkUpdates(json);
      if (parsed) {
        LOG_INFO("Fetched {} fork update messages from {}", parsed->size(),
                 raw_path);
        return parsed;
      }
    } catch (const std::exception& e) {
      LOG_WARN("Failed to parse fork updates JSON: {}", e.what());
    }
  } else if (!res) {
    LogHttpError("GitHub fork updates feed", res);
    return std::nullopt;
  } else if (res->status != 404) {
    LOG_WARN("Failed to fetch fork updates from {}: HTTP status={}", raw_path,
             res->status);
    return std::nullopt;
  }

  // Fallback to GitHub Releases list if FORK_UPDATES.json has not been pushed yet.
  httplib::Client api_cli("https://api.github.com");
  ConfigureClient(&api_cli);
  auto rel_res = api_cli.Get("/repos/" + ForkRepo() + "/releases?per_page=10",
                             GitHubHeaders());
  if (!rel_res) {
    LogHttpError("GitHub fork releases fallback", rel_res);
    return std::nullopt;
  }
  if (rel_res->status != 200) {
    LOG_WARN("Failed to fetch GitHub fork releases fallback: HTTP status={}",
             rel_res->status);
    return std::nullopt;
  }
  try {
    const auto releases = nlohmann::json::parse(rel_res->body);
    if (!releases.is_array()) return std::nullopt;
    std::vector<ForkUpdateMessage> result;
    for (const auto& rel : releases) {
      if (!rel.is_object() || rel.value("draft", false)) continue;
      ForkUpdateMessage msg;
      msg.version = ReadJsonString(rel, "tag_name");
      msg.id = !msg.version.empty()
                   ? ("gh-" + msg.version)
                   : std::to_string(rel.value("id", 0LL));
      msg.title = ReadJsonString(rel, "name");
      if (msg.title.empty()) msg.title = msg.version;
      std::string published = ReadJsonString(rel, "published_at");
      if (published.empty()) published = ReadJsonString(rel, "created_at");
      if (published.size() >= 10) msg.date = published.substr(0, 10);
      msg.body = ReadJsonString(rel, "body");
      const std::string url = ReadJsonString(rel, "html_url");
      if (IsSafeGitHubUrl(url)) {
        if (!msg.body.empty()) msg.body += "\n\n";
        msg.body += "[View release on GitHub](" + url + ")";
      }
      if (!msg.id.empty()) result.push_back(std::move(msg));
    }
    return result;
  } catch (const std::exception& e) {
    LOG_WARN("Failed to parse GitHub fork releases fallback: {}", e.what());
    return std::nullopt;
  }
}

}  // namespace crossdesk
