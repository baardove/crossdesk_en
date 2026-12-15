#ifndef _SUPPORT_MODE_H_
#define _SUPPORT_MODE_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace crossdesk {

struct SupportConfig {
  bool enabled = false;
  bool dedicated = false;
  std::string configuration_error;
  bool lock_gateway = true;
  bool require_host_approval = true;
  std::string title = "CrossDesk Support";
  std::string subtitle = "Share this session with your support technician";
  std::string gateway_host;
  int gateway_port = 9099;
  bool self_hosted = false;
  std::string call_home_url;
  std::string call_home_token;
  std::string default_note;
  int call_home_interval_sec = 10;
};

struct SupportHostIdentity {
  std::string device_id;
  std::string password;
  std::string host_name;
  std::string user_name;
  std::string gateway_host;
  int gateway_port = 9099;
  bool self_hosted = false;
  std::string platform;
  std::string version;
  bool signal_online = false;
  std::string queue_type;  // Empty preserves the older client protocol.
};

struct SupportQueueEntry {
  std::string device_id;
  std::string password;
  std::string host_name;
  std::string user_name;
  std::string note;
  std::string gateway_host;
  int gateway_port = 9099;
  bool self_hosted = false;
  std::string platform;
  std::string version;
  int64_t waiting_seconds = 0;
  std::string queue_type = "general";
  std::string request_ref;
  bool launch_available = false;
  bool require_approval = true;
};

enum class CallHomeState {
  Disabled,
  Connecting,
  Online,
  Error,
};

struct CallHomeStatus {
  CallHomeState state = CallHomeState::Disabled;
  std::string status_text;
  std::string last_error;
  int64_t last_checkin_epoch = 0;
  std::string queue_type;
  int queue_position = 0;
};

std::string_view SupportQueueTypeLabel(std::string_view type);

bool HasSupportCliFlag(int argc, char* argv[]);
bool ParseSupportConfigJson(const std::string& json_text, SupportConfig& config);
bool ParseSupportGatewayEndpoint(const std::string& raw, std::string& host,
                                 int& port);
SupportConfig LoadSupportConfig(int argc, char* argv[],
                                const std::filesystem::path& exe_dir);

// Splits "https://gw.example.com:9100/support/" into origin
// "https://gw.example.com:9100" and base path "/support" (or "").
bool SplitCallHomeUrl(const std::string& full_url, std::string& origin_out,
                      std::string& base_path_out);

class SupportCallHomeClient {
 public:
  using IdentityProvider = std::function<SupportHostIdentity()>;

  SupportCallHomeClient() = default;
  ~SupportCallHomeClient();

  SupportCallHomeClient(const SupportCallHomeClient&) = delete;
  SupportCallHomeClient& operator=(const SupportCallHomeClient&) = delete;

  void StartHostBeacon(const SupportConfig& config,
                       IdentityProvider identity_provider);
  void Stop();
  void SetNote(const std::string& note);
  void TriggerNow();
  CallHomeStatus Status() const;

  static std::string BuildCheckinPayload(const SupportHostIdentity& identity,
                                         const std::string& note,
                                         bool require_approval);
  static CallHomeStatus ParseCheckinResponse(const std::string& body,
                                             int64_t now_epoch);
  static bool ParseQueueResponse(const std::string& body,
                                 std::vector<SupportQueueEntry>& entries_out,
                                 std::string& error_out);
  static bool FetchQueue(const std::string& url, const std::string& token,
                         std::vector<SupportQueueEntry>& entries_out,
                         std::string& error_out);

 private:
  void RunBeaconLoop();
  bool DeleteRequest(const SupportConfig& config, const std::string& device_id,
                     const std::string& request_id);

  mutable std::mutex mutex_;
  std::condition_variable wake_cv_;
  std::thread worker_;
  bool running_ = false;
  bool stop_requested_ = false;
  bool wake_requested_ = false;
  SupportConfig config_;
  IdentityProvider identity_provider_;
  std::string note_;
  std::string request_id_;
  std::string last_checked_in_device_id_;
  CallHomeStatus status_;
};

}  // namespace crossdesk

#endif
