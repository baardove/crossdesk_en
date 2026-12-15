#ifndef CROSSDESK_GUI_RUNTIME_PEER_DISPLAY_NAME_H_
#define CROSSDESK_GUI_RUNTIME_PEER_DISPLAY_NAME_H_

#include <nlohmann/json.hpp>

#include "gui/features/settings/display_name.h"

namespace crossdesk {

inline std::string ReadPeerDisplayName(const nlohmann::json& message) {
  if (!message.is_object()) return {};
  const auto info = message.find("host_info");
  if (info == message.end() || !info->is_object()) return {};
  const auto name = info->find("display_name");
  if (name == info->end() || !name->is_string()) return {};
  return SanitizeDisplayName(name->get_ref<const std::string&>());
}

}  // namespace crossdesk

#endif
