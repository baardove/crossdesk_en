#pragma once

#include <optional>
#include <string_view>

#include "support_mode.h"

namespace crossdesk {

bool EnqueueSupportLaunch(std::string_view url);
std::optional<std::string> TakeSupportLaunch();

enum class SupportLaunchError { None, Unavailable, Expired };

struct SupportLaunchResult {
  SupportLaunchError error = SupportLaunchError::Unavailable;
  SupportQueueEntry target;
};

// Production callers supply only the desktop's configured Call-Home URL.
SupportLaunchResult RedeemSupportLaunch(std::string_view ticket,
                                        const std::string& call_home_url,
                                        bool allow_loopback_http = false);

bool FetchSupportLaunchPanel(const std::string& url, const std::string& token,
                             std::vector<SupportQueueEntry>& entries, std::string& error,
                             bool allow_loopback_http = false);
SupportLaunchResult LaunchSupportQueueEntry(const std::string& url, const std::string& token,
                                            const SupportQueueEntry& entry,
                                            bool allow_loopback_http = false);

}  // namespace crossdesk
