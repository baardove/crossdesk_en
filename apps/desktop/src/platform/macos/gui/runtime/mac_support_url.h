#pragma once

namespace crossdesk::platform {

// Install before AppKit launches, and again after SDL initializes its delegate.
void InstallMacSupportUrlHandler();

}  // namespace crossdesk::platform
