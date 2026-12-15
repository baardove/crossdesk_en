#pragma once

#include <string>
#include <utility>

namespace crossdesk {

// Returns an empty pair when a complete, usable configuration is unavailable.
std::pair<std::string, std::string> ResolveSupportQueueCredentials(
    const std::string& url, const std::string& token);

}  // namespace crossdesk
