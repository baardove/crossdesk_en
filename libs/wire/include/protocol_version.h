#ifndef _CROSSDESK_PROTOCOL_VERSION_H_
#define _CROSSDESK_PROTOCOL_VERSION_H_

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace crossdesk::protocol {

// Baseline version when a peer or gateway exchanges no protocol version.
inline constexpr int kOriginalProtocolVersion = 0;

// Maximum protocol versions supported by this build.
inline constexpr int kControlProtocolVersion = 1;
inline constexpr int kConnectionHandshakeVersion = 1;
inline constexpr int kHostApprovalVersion = 1;
inline constexpr int kLanProtocolExtensionVersion = 1;
inline constexpr int kSupportCallHomeProtocolVersion = 1;

inline constexpr const char* kLanExtensionCapabilityV1 = "lan-ext-v1";

struct NegotiatedProtocols {
  int control = kOriginalProtocolVersion;
  int connection_handshake = kOriginalProtocolVersion;
  int host_approval = kOriginalProtocolVersion;
  int lan = kOriginalProtocolVersion;
};

inline int NegotiateVersion(int local_max, std::optional<int> remote) {
  if (!remote || *remote <= 0 || local_max <= 0) {
    return kOriginalProtocolVersion;
  }
  return std::min(local_max, *remote);
}

inline std::optional<int> ReadOptionalVersion(const nlohmann::json& obj,
                                              const char* key) {
  if (!obj.is_object() || !key) return std::nullopt;
  const auto it = obj.find(key);
  if (it == obj.end() || !it->is_number_integer()) return std::nullopt;
  if (it->is_number_unsigned()) {
    const auto uval = it->get<std::uint64_t>();
    if (uval == 0 ||
        uval > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
      return std::nullopt;
    }
    return static_cast<int>(uval);
  }
  const auto val = it->get<std::int64_t>();
  if (val <= 0 || val > std::numeric_limits<int>::max()) {
    return std::nullopt;
  }
  return static_cast<int>(val);
}

inline nlohmann::json BuildProtocolVersionsJson() {
  return nlohmann::json{
      {"control", kControlProtocolVersion},
      {"connection_handshake", kConnectionHandshakeVersion},
      {"host_approval", kHostApprovalVersion},
  };
}

inline NegotiatedProtocols NegotiateFromHostInfo(
    int host_info_protocol_version, const nlohmann::json& message) {
  NegotiatedProtocols out;
  const nlohmann::json* pv = nullptr;
  if (message.is_object()) {
    const auto it = message.find("protocol_versions");
    if (it != message.end() && it->is_object()) {
      pv = &(*it);
    }
  }

  std::optional<int> remote_control =
      pv ? ReadOptionalVersion(*pv, "control") : std::nullopt;
  if (!remote_control && host_info_protocol_version > 0) {
    remote_control = host_info_protocol_version;
  }
  out.control = NegotiateVersion(kControlProtocolVersion, remote_control);

  std::optional<int> remote_hs =
      pv ? ReadOptionalVersion(*pv, "connection_handshake") : std::nullopt;
  if (!remote_hs && message.is_object()) {
    const auto hs_it = message.find("connection_handshake");
    if (hs_it != message.end() && hs_it->is_object()) {
      remote_hs = ReadOptionalVersion(*hs_it, "version");
    }
  }
  out.connection_handshake =
      NegotiateVersion(kConnectionHandshakeVersion, remote_hs);

  std::optional<int> remote_approval =
      pv ? ReadOptionalVersion(*pv, "host_approval") : std::nullopt;
  out.host_approval = NegotiateVersion(kHostApprovalVersion, remote_approval);
  return out;
}

inline int NegotiateLanExtensionVersion(const nlohmann::json& message) {
  if (const auto explicit_ver =
          ReadOptionalVersion(message, "lan_protocol_version")) {
    return NegotiateVersion(kLanProtocolExtensionVersion, explicit_ver);
  }
  if (message.is_object()) {
    const auto caps_it = message.find("capabilities");
    if (caps_it != message.end() && caps_it->is_array()) {
      for (const auto& cap : *caps_it) {
        if (cap.is_string() &&
            cap.get_ref<const std::string&>() == kLanExtensionCapabilityV1) {
          return NegotiateVersion(kLanProtocolExtensionVersion, 1);
        }
      }
    }
  }
  return kOriginalProtocolVersion;
}

}  // namespace crossdesk::protocol

#endif
