#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "config_center.h"

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "CHECK FAILED (" << __FILE__ << ":" << __LINE__ << "): "    \
                << #cond << "\n";                                              \
      std::abort();                                                            \
    }                                                                          \
  } while (false)

namespace {

std::filesystem::path MakeTempConfigPath(const std::string& label) {
  const auto suffix = std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count());
  const auto dir = std::filesystem::temp_directory_path() /
                   ("crossdesk_gateway_test_" + label + "_" + suffix);
  std::filesystem::create_directories(dir);
  return dir / "config.ini";
}

void TestDefaultOfficialEnabled() {
  const auto path = MakeTempConfigPath("default");
  crossdesk::ConfigCenter cfg(path.string());
  CHECK(cfg.IsOfficialGatewayEnabled());
  CHECK(!cfg.IsSelfHosted());
  CHECK(cfg.HasActiveGateway());
  std::filesystem::remove_all(path.parent_path());
}

void TestDisableOfficialWithoutCustomGateways() {
  const auto path = MakeTempConfigPath("disable_no_custom");
  {
    crossdesk::ConfigCenter cfg(path.string());
    CHECK(cfg.SetOfficialGatewayEnabled(false) == 0);
    CHECK(!cfg.IsOfficialGatewayEnabled());
    CHECK(!cfg.IsSelfHosted());
    CHECK(!cfg.HasActiveGateway());
  }
  {
    crossdesk::ConfigCenter reloaded(path.string());
    CHECK(!reloaded.IsOfficialGatewayEnabled());
    CHECK(!reloaded.IsSelfHosted());
    CHECK(!reloaded.HasActiveGateway());
  }
  std::filesystem::remove_all(path.parent_path());
}

void TestDisableOfficialAutoSelectsEnabledCustomGatewayOnLoad() {
  const auto path = MakeTempConfigPath("disable_auto_custom");
  {
    crossdesk::ConfigCenter cfg(path.string());
    CHECK(cfg.SetOfficialGatewayEnabled(false) == 0);
    std::vector<crossdesk::ConfigCenter::SavedGateway> gateways;
    gateways.push_back(
        {"gw-1", "Private GW", "gw.example.com", 9099, true});
    CHECK(cfg.SetSavedGateways(gateways) == 0);
    CHECK(cfg.SetSelfHosted(false) == 0);
  }
  {
    crossdesk::ConfigCenter reloaded(path.string());
    CHECK(!reloaded.IsOfficialGatewayEnabled());
    CHECK(reloaded.IsSelfHosted());
    CHECK(reloaded.HasActiveGateway());
    CHECK(reloaded.GetActiveGatewayId() == "gw-1");
    CHECK(reloaded.GetSignalServerHost() == "gw.example.com");
    CHECK(reloaded.GetSignalServerPort() == 9099);
  }
  std::filesystem::remove_all(path.parent_path());
}

void TestDisabledSavedGatewaysDoNotFallBackToDisabledOfficial() {
  const auto path = MakeTempConfigPath("all_disabled");
  {
    crossdesk::ConfigCenter cfg(path.string());
    CHECK(cfg.SetOfficialGatewayEnabled(false) == 0);
    std::vector<crossdesk::ConfigCenter::SavedGateway> gateways;
    gateways.push_back(
        {"gw-1", "Disabled GW", "gw.example.com", 9099, false});
    CHECK(cfg.SetSavedGateways(gateways) == 0);
    CHECK(cfg.SetServerEndpoint("gw.example.com", 9099) == 0);
    CHECK(cfg.SetSelfHosted(true) == 0);
    CHECK(cfg.SetActiveGatewayId("gw-1") == 0);
  }
  {
    crossdesk::ConfigCenter reloaded(path.string());
    CHECK(!reloaded.IsOfficialGatewayEnabled());
    CHECK(!reloaded.IsSelfHosted());
    CHECK(!reloaded.HasActiveGateway());
    CHECK(reloaded.GetActiveGatewayId().empty());
  }
  std::filesystem::remove_all(path.parent_path());
}

void TestLocalDisplayNameRoundTrip() {
  const auto path = MakeTempConfigPath("display_name");
  {
    crossdesk::ConfigCenter cfg(path.string());
    CHECK(cfg.GetLocalDisplayName().empty());
    CHECK(cfg.SetLocalDisplayName("Bård Myhr") == 0);
    CHECK(cfg.GetLocalDisplayName() == "Bård Myhr");
  }
  {
    crossdesk::ConfigCenter reloaded(path.string());
    CHECK(reloaded.GetLocalDisplayName() == "Bård Myhr");
    CHECK(reloaded.SetLocalDisplayName("") == 0);
  }
  {
    crossdesk::ConfigCenter reloaded(path.string());
    CHECK(reloaded.GetLocalDisplayName().empty());
  }
  std::filesystem::remove_all(path.parent_path());
}

void TestAiLiveSettingsRoundTrip() {
  const auto path = MakeTempConfigPath("ai_live");
  {
    crossdesk::ConfigCenter cfg(path.string());
    const auto defaults = cfg.GetAiLlmConfig();
    CHECK(defaults.live_model == "gemini-4-live");
    CHECK(defaults.live_voice.empty());
  }
  {
    std::ofstream config(path, std::ios::trunc);
    CHECK(config.is_open());
    config << "[Settings]\nai_live_model=\nai_live_voice=\n";
    config.close();
    CHECK(config.good());
  }
  {
    crossdesk::ConfigCenter cfg(path.string());
    auto ai = cfg.GetAiLlmConfig();
    CHECK(ai.live_model == "gemini-4-live");
    CHECK(ai.live_voice.empty());
    ai.provider = "openai";
    ai.model = "test-chat-model";
    ai.live_model = "gemini-test-live";
    ai.live_voice = "Kore";
    CHECK(cfg.SetAiLlmConfig(ai) == 0);
  }
  {
    crossdesk::ConfigCenter cfg(path.string());
    auto ai = cfg.GetAiLlmConfig();
    CHECK(ai.provider == "openai");
    CHECK(ai.model == "test-chat-model");
    CHECK(ai.live_model == "gemini-test-live");
    CHECK(ai.live_voice == "Kore");
    CHECK(ai.api_keys.empty());
    ai.live_model.clear();
    ai.live_voice.clear();
    CHECK(cfg.SetAiLlmConfig(ai) == 0);
  }
  {
    crossdesk::ConfigCenter cfg(path.string());
    const auto ai = cfg.GetAiLlmConfig();
    CHECK(ai.model == "test-chat-model");
    CHECK(ai.live_model == "gemini-4-live");
    CHECK(ai.live_voice.empty());
  }
  std::filesystem::remove_all(path.parent_path());
}

void TestSharedHostConfigRoundTrip() {
  const auto src_path = MakeTempConfigPath("shared_src");
  const auto dst_path = MakeTempConfigPath("shared_dst");
  std::string exported;
  {
    crossdesk::ConfigCenter src(src_path.string());
    CHECK(src.SetOfficialGatewayEnabled(false) == 0);
    CHECK(src.SetServerEndpoint("custom.example.com", 9443) == 0);
    CHECK(src.SetSelfHosted(true) == 0);
    exported = src.ExportSharedHostConfig();
    CHECK(!exported.empty());
  }
  {
    crossdesk::ConfigCenter dst(dst_path.string());
    bool save_failed = false;
    CHECK(dst.ApplySharedHostConfig(exported, &save_failed) == 0);
    CHECK(!save_failed);
    CHECK(!dst.IsOfficialGatewayEnabled());
    CHECK(dst.IsSelfHosted());
    CHECK(dst.GetSignalServerHost() == "custom.example.com");
    CHECK(dst.GetSignalServerPort() == 9443);
    CHECK(dst.HasActiveGateway());
  }
  std::filesystem::remove_all(src_path.parent_path());
  std::filesystem::remove_all(dst_path.parent_path());
}

}  // namespace

int main() {
  TestDefaultOfficialEnabled();
  TestDisableOfficialWithoutCustomGateways();
  TestDisableOfficialAutoSelectsEnabledCustomGatewayOnLoad();
  TestDisabledSavedGatewaysDoNotFallBackToDisabledOfficial();
  TestLocalDisplayNameRoundTrip();
  TestSharedHostConfigRoundTrip();
  TestAiLiveSettingsRoundTrip();
  std::cout << "All config_center_gateway_test checks passed.\n";
  return 0;
}
