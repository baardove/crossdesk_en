#include <protocol_version.h>
#include <remote_action.h>

#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "CHECK FAILED (" << __FILE__ << ":" << __LINE__ << "): "    \
                << #cond << "\n";                                              \
      std::abort();                                                            \
    }                                                                          \
  } while (false)

namespace {

void TestInvalidOrMissingVersionsDefaultToOriginal() {
  using namespace crossdesk::protocol;
  CHECK(NegotiateVersion(kControlProtocolVersion, std::nullopt) ==
        kOriginalProtocolVersion);
  CHECK(NegotiateVersion(kControlProtocolVersion, 0) ==
        kOriginalProtocolVersion);
  CHECK(NegotiateVersion(kControlProtocolVersion, -5) ==
        kOriginalProtocolVersion);
  CHECK(NegotiateVersion(kControlProtocolVersion, 99) ==
        kControlProtocolVersion);

  const nlohmann::json bad_values = {
      {"missing", nullptr},
      {"zero", 0},
      {"negative", -1},
      {"bool_true", true},
      {"bool_false", false},
      {"string", "1"},
      {"float", 1.5},
      {"overflow", static_cast<std::uint64_t>(std::numeric_limits<int>::max()) + 1ULL},
  };
  for (const char* key : {"missing", "zero", "negative", "bool_true",
                          "bool_false", "string", "float", "overflow"}) {
    CHECK(!ReadOptionalVersion(bad_values, key).has_value());
  }
  const nlohmann::json good = {{"v", 2}};
  CHECK(ReadOptionalVersion(good, "v") == 2);
}

void TestOriginalUpstreamHostInfoNegotiatesToZero() {
  using namespace crossdesk::protocol;
  const nlohmann::json original_msg = {
      {"type", static_cast<int>(crossdesk::ControlType::host_infomation)},
      {"host_info",
       {
           {"host_name", "legacy-host"},
           {"display_num", 1},
           {"displays",
            {{{"name", "Display 1"},
              {"left", 0},
              {"top", 0},
              {"right", 1920},
              {"bottom", 1080}}}},
       }},
  };

  crossdesk::RemoteAction parsed;
  CHECK(parsed.from_json(original_msg.dump()));
  CHECK(parsed.i.protocol_version == kOriginalProtocolVersion);

  const auto negotiated =
      NegotiateFromHostInfo(parsed.i.protocol_version, original_msg);
  CHECK(negotiated.control == kOriginalProtocolVersion);
  CHECK(negotiated.connection_handshake == kOriginalProtocolVersion);
  CHECK(negotiated.host_approval == kOriginalProtocolVersion);
  CHECK(negotiated.lan == kOriginalProtocolVersion);
  crossdesk::FreeRemoteAction(parsed);
}

void TestVersionedHostInfoNegotiatesAndClamps() {
  using namespace crossdesk::protocol;
  const nlohmann::json versioned_msg = {
      {"type", static_cast<int>(crossdesk::ControlType::host_infomation)},
      {"protocol_versions",
       {{"control", 3}, {"connection_handshake", 1}, {"host_approval", 2}}},
      {"connection_handshake", {{"version", 1}}},
      {"host_info",
       {
           {"host_name", "fork-host"},
           {"protocol_version", 3},
           {"display_num", 0},
           {"displays", nlohmann::json::array()},
       }},
  };

  crossdesk::RemoteAction parsed;
  CHECK(parsed.from_json(versioned_msg.dump()));
  CHECK(parsed.i.protocol_version == 3);

  const auto negotiated =
      NegotiateFromHostInfo(parsed.i.protocol_version, versioned_msg);
  CHECK(negotiated.control == kControlProtocolVersion);
  CHECK(negotiated.connection_handshake == kConnectionHandshakeVersion);
  CHECK(negotiated.host_approval == kHostApprovalVersion);
  crossdesk::FreeRemoteAction(parsed);
}

void TestLegacyConnectionHandshakeWithoutProtocolVersionsMap() {
  using namespace crossdesk::protocol;
  const nlohmann::json msg = {
      {"connection_handshake", {{"version", 1}}},
  };
  const auto negotiated = NegotiateFromHostInfo(0, msg);
  CHECK(negotiated.control == kOriginalProtocolVersion);
  CHECK(negotiated.connection_handshake == 1);
  CHECK(negotiated.host_approval == kOriginalProtocolVersion);
}

void TestLanExtensionVersionNegotiation() {
  using namespace crossdesk::protocol;
  const nlohmann::json original_caps = {
      {"capabilities", {"host-only-ipv4", "dtls-srtp-all", "password-auth-v1"}}};
  CHECK(NegotiateLanExtensionVersion(original_caps) == kOriginalProtocolVersion);

  const nlohmann::json original_auth_result = {{"type", "auth_result"},
                                               {"success", true}};
  CHECK(NegotiateLanExtensionVersion(original_auth_result) ==
        kOriginalProtocolVersion);

  const nlohmann::json v1_caps = {
      {"capabilities",
       {"host-only-ipv4", "dtls-srtp-all", "password-auth-v1",
        kLanExtensionCapabilityV1}}};
  CHECK(NegotiateLanExtensionVersion(v1_caps) == kLanProtocolExtensionVersion);

  const nlohmann::json v2_auth_result = {{"type", "auth_result"},
                                         {"success", true},
                                         {"lan_protocol_version", 2}};
  CHECK(NegotiateLanExtensionVersion(v2_auth_result) ==
        kLanProtocolExtensionVersion);
}

void TestRemoteActionHostInfoRoundTripOmitsZeroVersion() {
  std::vector<crossdesk::HostDisplay> displays = {
      {"Display 1", 0, 0, 1920, 1080}};
  auto action_v0 = crossdesk::MakeHostInformation(
      "host-v0", displays, true, "1.7.8", crossdesk::HostPlatform::MacOS);
  CHECK(action_v0.i.protocol_version ==
        crossdesk::protocol::kOriginalProtocolVersion);
  const auto json_v0 = nlohmann::json::parse(action_v0.to_json());
  crossdesk::FreeRemoteAction(action_v0);
  CHECK(!json_v0.at("host_info").contains("protocol_version"));

  auto action_v1 = crossdesk::MakeHostInformation(
      "host-v1", displays, true, "1.7.8", crossdesk::HostPlatform::Linux);
  action_v1.i.protocol_version = crossdesk::protocol::kControlProtocolVersion;
  const auto raw_v1 = action_v1.to_json();
  crossdesk::FreeRemoteAction(action_v1);
  const auto json_v1 = nlohmann::json::parse(raw_v1);
  CHECK(json_v1.at("host_info").at("protocol_version") ==
        crossdesk::protocol::kControlProtocolVersion);

  crossdesk::RemoteAction parsed;
  CHECK(parsed.from_json(raw_v1));
  CHECK(parsed.i.protocol_version ==
        crossdesk::protocol::kControlProtocolVersion);
  crossdesk::FreeRemoteAction(parsed);
}

}  // namespace

int main() {
  TestInvalidOrMissingVersionsDefaultToOriginal();
  TestOriginalUpstreamHostInfoNegotiatesToZero();
  TestVersionedHostInfoNegotiatesAndClamps();
  TestLegacyConnectionHandshakeWithoutProtocolVersionsMap();
  TestLanExtensionVersionNegotiation();
  TestRemoteActionHostInfoRoundTripOmitsZeroVersion();
  std::cout << "All protocol_version_test checks passed.\n";
  return 0;
}
