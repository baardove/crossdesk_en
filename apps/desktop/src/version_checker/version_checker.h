/*
 * @Author: DI JUNKUN
 * @Date: 2025-11-11
 * Copyright (c) 2025 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _VERSION_CHECKER_H_
#define _VERSION_CHECKER_H_

#include <nlohmann/json_fwd.hpp>
#include <app_version.h>
#include <variant>
#include "network/https_proxy.h"

#include <optional>
#include <string>
#include <vector>

namespace crossdesk {

struct ForkUpdateMessage {
  std::string id;
  std::string version;
  std::string title;
  std::string date;
  std::string body;
};

std::optional<VersionInfo> ParseVersionInfo(const nlohmann::json& json);
std::optional<VersionInfo> ParseGitHubReleaseInfo(
    const nlohmann::json& release, const std::string& platform = "");
std::optional<VersionInfo> ParseGitHubReleaseList(
    const nlohmann::json& releases, const std::string& platform = "");
inline constexpr char kUpdateServerHost[] = "api.github.com";
enum class UpdateCheckError { Failed, CertificateVerification };
using UpdateCheckResult = std::variant<UpdateCheckError, VersionInfo>;

UpdateCheckResult CheckUpdate();
UpdateCheckResult CheckUpdateViaProxy(const HttpProxyRoute& proxy);

std::optional<std::vector<ForkUpdateMessage>> ParseForkUpdates(
    const nlohmann::json& json);
std::optional<std::vector<ForkUpdateMessage>> FetchForkUpdates();

}  // namespace crossdesk

#endif
