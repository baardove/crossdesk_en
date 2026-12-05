/*
 * @Author: DI JUNKUN
 * @Date: 2024-05-29
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _CONFIG_CENTER_H_
#define _CONFIG_CENTER_H_

#include <minirtc.h>

#include <atomic>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <string>
#include <vector>


namespace crossdesk {

class ConfigCenter {
 public:
  enum class LANGUAGE {
    CHINESE = 0, ENGLISH = 1, RUSSIAN = 2, TRADITIONAL_CHINESE = 3,
    JAPANESE = 4, KOREAN = 5, GERMAN = 6, FRENCH = 7, SPANISH = 8,
    BRAZILIAN_PORTUGUESE = 9, TURKISH = 10, HEBREW = 11, NORWEGIAN = 12,
    SYSTEM = 13
  };
  // config.ini and numeric console commands reserve 10 for "follow system".
  static constexpr int kSystemLanguageSetting = 10;
  static LANGUAGE LanguageFromSetting(long value);
  static int LanguageSettingValue(LANGUAGE language);
  enum class CONNECTION_MODE { DEVICE_ID = 0, DIRECT_IP = 1 };
  enum class VIDEO_ENCODE_FORMAT { H264_H265 = 0, AV1 = 1 };
  enum class TURN_MODE {
    DISABLED = 0,
    AUTO_UDP_TCP = 1,
    FORCE_UDP = 2,
    FORCE_TCP = 3
  };

 public:
  explicit ConfigCenter(const std::string& config_path = "config.ini");
  ~ConfigCenter();

  struct StreamWindowSize {
    int width;
    int height;
    bool operator==(const StreamWindowSize& other) const {
      return width == other.width && height == other.height;
    }
  };

  struct BrowserBookmark {
    std::string id;
    std::string name;
    std::string scheme = "http";
    std::string host;
    int port = 0;
    std::string path = "/";
  };

  struct DeviceHostOverride {
    std::string host;
    std::string ssh_user;
    int ssh_port = 0;
  };

  struct AiLlmConfig {
    std::string provider = "openai";  // openai, claude, gemini, grok
    std::string model = "gpt-5.4";
    std::string base_url;
    bool allow_control = true;
    bool show_tool_windows = true;
    int max_tool_steps = 12;
    std::map<std::string, std::string> api_keys;
  };

  struct SavedGateway {
    std::string id;
    std::string name;
    std::string host;
    int port = 9099;
    bool enabled = true;
  };

  // write config
  int SetLanguage(LANGUAGE language);
  int SetConnectionMode(CONNECTION_MODE mode);
  int SetIpDirectEnabled(bool enabled);
  int SetDesktopRealtimeRateControl(bool enabled);
  int SetVideoEncodeFormat(VIDEO_ENCODE_FORMAT video_encode_format);
  int SetTurnMode(TURN_MODE turn_mode);
  int SetForceRelay(bool force_relay);
  int SetServerHost(const std::string& signal_server_host);
  int SetServerPort(int signal_server_port);
  int SetServerEndpoint(const std::string& address, int port);
  int SetSelfHosted(bool enable_self_hosted);
#if defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  bool MigrateAutostart();
  static bool MigrateAutostartWhileRunning(const std::string& config_path);
#endif
  int SetAutostart(bool enabled);
  int SetDaemon(bool enable_daemon);
  int SetPrivacyScreen(bool enable_privacy_screen);
  int SetPrivacyLocalUnlock(bool allowed);
  int SetPrivacyBlackScreen(bool enabled);
#ifdef __APPLE__
  int SetAutoVirtualDisplay(bool enabled);
  bool IsAutoVirtualDisplay() const { return auto_virtual_display_.load(); }
#endif
  int SetLockOnDisconnect(bool enabled);
  int SetTrustedDevicesOnly(bool enabled);
  int SetRequireHostApproval(bool enabled);
  int SetSupportCallHomeUrl(const std::string& url);
  int SetSupportCallHomeToken(const std::string& token);
  int SetSaveRemotePreviews(bool enabled);
  int SetPauseVideoWhenMinimized(bool enabled);
  int SetInputSensitivity(const std::string& device, int mouse_percent, int wheel_percent);
  int SetStreamWindowSize(const std::string& device, StreamWindowSize size);
  int SetPortableServicePromptSuppressed(bool suppressed);
  int SetLastPresentedRelease(const std::string& version);
  int SetFileTransferSavePath(const std::string& path);
  int SetDefaultTerminal(const std::string& terminal_id);
  int SetCustomTerminalCommand(const std::string& command);
  int SetDefaultBrowser(const std::string& browser_id);
  int SetCustomBrowserCommand(const std::string& command);
  int SetSshDefaults(const std::string& user, int port);
  int SetBrowserBookmarks(const std::vector<BrowserBookmark>& bookmarks);
  int SetDeviceHostOverride(const std::string& device,
                            const DeviceHostOverride& host_override);
  int SetAiLlmConfig(const AiLlmConfig& config);
  int SetSavedGateways(const std::vector<SavedGateway>& gateways);
  int SetActiveGatewayId(const std::string& id);
  int SetOfficialGatewayEnabled(bool enabled);

  // read config

  LANGUAGE GetLanguage() const;
  CONNECTION_MODE GetConnectionMode() const;
  bool IsIpDirectEnabled() const;
  VIDEO_ENCODE_FORMAT GetVideoEncodeFormat() const;
  MiniRtcVideoCodec GetPreferredVideoCodec() const;
  bool IsDesktopRealtimeRateControlEnabled() const { return desktop_realtime_rate_control_.load(); }
  MiniRtcDesktopEncodingMode GetDesktopEncodingMode() const {
    return IsDesktopRealtimeRateControlEnabled() ? MiniRtcDesktopEncodingMode::LowLoad
                                                : MiniRtcDesktopEncodingMode::EncoderDefault;
  }
  TURN_MODE GetTurnMode() const;
  int GetDirectStartBitrateBps() const;
  int GetRelayStartBitrateBps() const;
  bool IsReceiverPaddingProbingDisabled() const;
  bool IsForceRelay() const;
  bool IsEnableSrtp() const;
  std::string GetSignalServerHost() const;
  int GetSignalServerPort() const;
  std::string GetDefaultServerHost() const;
  int GetDefaultSignalServerPort() const;
  bool IsSelfHosted() const;
  bool IsEnableAutostart() const;
  bool IsEnableDaemon() const;
  bool IsEnablePrivacyScreen() const;
  bool IsPrivacyLocalUnlockAllowed() const;
  bool IsPrivacyBlackScreen() const { return privacy_black_screen_.load(); }
  bool IsLockOnDisconnect() const;
  bool IsTrustedDevicesOnly() const;
  bool IsRequireHostApproval() const;
  std::string GetSupportCallHomeUrl() const;
  std::string GetSupportCallHomeToken() const;
  bool IsSaveRemotePreviews() const;
  bool IsPauseVideoWhenMinimized() const;
  int GetMouseSensitivityPercent() const { return mouse_sensitivity_percent_.load(); }
  int GetWheelSensitivityPercent(const std::string& device) const;
  std::optional<StreamWindowSize> GetStreamWindowSize(const std::string& device) const;
  bool IsPortableServicePromptSuppressed() const;
  std::string GetLastPresentedRelease() const;
  std::string GetFileTransferSavePath() const;
  std::string GetDefaultTerminal() const;
  std::string GetCustomTerminalCommand() const;
  std::string GetDefaultBrowser() const;
  std::string GetCustomBrowserCommand() const;
  std::string GetSshDefaultUser() const;
  int GetSshDefaultPort() const;
  std::vector<BrowserBookmark> GetBrowserBookmarks() const;
  DeviceHostOverride GetDeviceHostOverride(const std::string& device) const;
  AiLlmConfig GetAiLlmConfig() const;
  std::vector<SavedGateway> GetSavedGateways() const;
  std::string GetActiveGatewayId() const;
  bool IsOfficialGatewayEnabled() const;
  bool HasActiveGateway() const;

  int Load();
  int Save();
  // Only connection/admission preferences cross into the SYSTEM host profile.
  std::string ExportSharedHostConfig() const;
  int ApplySharedHostConfig(const std::string& contents, bool* save_failed = nullptr);

 private:
  int CommitIni(bool warn_only = false);
  int StoreValues(std::initializer_list<std::pair<const char*, std::string>> values);
  mutable std::mutex file_path_mutex_;
  std::string config_path_;
  struct IniStorage;
  std::unique_ptr<IniStorage> ini_;
  const char* section_ = "Settings";

  LANGUAGE language_ = LANGUAGE::ENGLISH;
  CONNECTION_MODE connection_mode_ = CONNECTION_MODE::DEVICE_ID;
  bool enable_ip_direct_ = true;
  std::atomic<bool> desktop_realtime_rate_control_{true};
  VIDEO_ENCODE_FORMAT video_encode_format_ = VIDEO_ENCODE_FORMAT::H264_H265;
  TURN_MODE turn_mode_ = TURN_MODE::AUTO_UDP_TCP;
  static constexpr int kDefaultDirectStartBitrateBps = 2'500'000;
  static constexpr int kDefaultRelayStartBitrateBps = 1'500'000;
  int direct_start_bitrate_bps_ = kDefaultDirectStartBitrateBps;
  int relay_start_bitrate_bps_ = kDefaultRelayStartBitrateBps;
  static constexpr bool kDefaultDisableReceiverPaddingProbing = true;
  bool disable_receiver_padding_probing_ = kDefaultDisableReceiverPaddingProbing;
  std::string signal_server_host_ = "";
  std::string signal_server_host_default_ = "api.crossdesk.cn";
  int signal_server_port_ = 0;
  int server_port_default_ = 9099;
  bool enable_self_hosted_ = false;
  bool enable_autostart_ = false;
  bool enable_daemon_ = false;
  std::atomic<bool> enable_privacy_screen_{false};
  std::atomic<bool> privacy_local_unlock_allowed_{true};
  std::atomic<bool> privacy_black_screen_{false};
#ifdef __APPLE__
  std::atomic<bool> auto_virtual_display_{true};
#endif
  std::atomic<bool> lock_on_disconnect_{false};
  std::atomic<bool> trusted_devices_only_{false};
  std::atomic<bool> require_host_approval_{false};
  std::string support_call_home_url_;
  std::string support_call_home_token_;
  std::atomic<bool> save_remote_previews_{true};
  std::atomic<bool> pause_video_when_minimized_{true};
  std::atomic<int> mouse_sensitivity_percent_{100};
  int legacy_wheel_sensitivity_percent_ = 100;
  std::map<std::string, int> device_wheel_sensitivity_;
  bool portable_service_prompt_suppressed_ = false;
  std::string last_presented_release_;
  std::string file_transfer_save_path_ = "";
  std::string default_terminal_ = "auto";
  std::string custom_terminal_command_;
  std::string default_browser_ = "system";
  std::string custom_browser_command_;
  std::string ssh_default_user_;
  int ssh_default_port_ = 22;
  std::vector<BrowserBookmark> browser_bookmarks_;
  std::map<std::string, DeviceHostOverride> device_host_overrides_;
  AiLlmConfig ai_llm_config_;
  std::vector<SavedGateway> saved_gateways_;
  std::string active_gateway_id_;
  bool official_gateway_enabled_ = true;
};
}  // namespace crossdesk
#endif
