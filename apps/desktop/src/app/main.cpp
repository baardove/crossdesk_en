#ifdef _WIN32
#ifdef CROSSDESK_DEBUG
#pragma comment(linker, "/subsystem:\"console\"")
#else
#pragma comment(linker, "/subsystem:\"windows\" /entry:\"mainCRTStartup\"")
#endif
#endif

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "common/credential_cache.h"

#ifdef _WIN32
#include <cstdio>

#include "platform/windows/autostart_task.h"
#include "platform/windows/executable_path.h"
#include "platform/windows/privacy/privacy_display_off.h"
#include "platform/windows/gui/slint_backend.h"
#include "platform/windows/gui/runtime/vb_cable_setup.h"
#include "platform/windows/runtime_daemon.h"
#include "platform/windows/service/autostart_control.h"
#include "platform/windows/virtual_display/usbmmidd_virtual_display.h"
#include "service_host.h"
#include "service_lifetime.h"
#include "shutdown_order.h"
#include "unattended_config.h"
#include "unattended_power.h"
#include "shared_identity.h"
#endif

#include "config_center.h"
#include "path_manager.h"
#include "platform/autostart_backend.h"
#include "platform/instance_activation.h"
#include "platform/single_instance.h"
#include "rd_log.h"
#include "render.h"
#if CROSSDESK_HAS_UPDATER
#include "updater/update_platform.h"
#endif

#ifdef __linux__
#include "SimpleIni.h"
#include "platform/linux/headless/headless_console.h"
#include "platform/linux/headless/headless_session.h"
#include "platform/linux/privacy/privacy_guard.h"
#include "platform/linux/runtime_daemon.h"
#endif

#ifdef __APPLE__
#include <mach-o/dyld.h>
#if !defined(CROSSDESK_SUPPORT_ONLY) || !CROSSDESK_SUPPORT_ONLY
#include "platform/macos/gui/runtime/mac_support_url.h"
#endif
#include "platform/macos/runtime_daemon.h"
#include "platform/macos/privacy/privacy_display_off.h"
#endif

#include "features/support/support_mode.h"

#ifdef _WIN32
namespace {

void EnsureConsoleForCli() {
  static bool console_ready = false;
  if (console_ready) {
    return;
  }

  if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
    DWORD error = GetLastError();
    if (error != ERROR_ACCESS_DENIED) {
      AllocConsole();
    }
  }

  FILE* stream = nullptr;
  freopen_s(&stream, "CONOUT$", "w", stdout);
  freopen_s(&stream, "CONOUT$", "w", stderr);
  freopen_s(&stream, "CONIN$", "r", stdin);
  SetConsoleOutputCP(CP_UTF8);
  console_ready = true;
}

void PrintServiceCliUsage() {
  std::cout
      << "CrossDesk service management commands\n"
      << "  --service-install       Install the sibling crossdesk_service.exe\n"
      << "  --service-repair        Update the service path and restart it\n"
      << "  --service-uninstall     Remove the installed Windows service\n"
      << "  --service-start         Start the Windows service\n"
      << "  --service-stop          Stop the Windows service\n"
      << "  --service-sas           Ask the service to send Secure Attention "
         "Sequence\n"
      << "  --service-ping          Ping the service over named pipe IPC\n"
      << "  --service-status        Query service runtime status\n"
      << "  --service-mode-enable   Enable background Service Mode (no GUI autostart)\n"
      << "  --service-mode-disable  Disable background Service Mode\n"
      << "  --service-mode-repair   Repair Service Mode registration\n"
      << "  --service-mode-uninstall Stop and uninstall CrossDesk Service\n"
      << "  --service-mode-status   Print Service Mode status as JSON\n"
      << "  --service-help          Show this help\n";
  std::cout
      << "  --unattended-enable     Enable the shared device identity before login\n"
      << "  --unattended-disable    Stop the machine host and disable boot "
         "startup\n"
      << "  --unattended-status     Show machine host status and connection "
         "credentials\n";
}

std::filesystem::path GetSiblingServiceExecutablePath() {
  return crossdesk::platform::SiblingExecutablePath(L"crossdesk_service.exe");
}

bool IsServiceCliCommand(const char* arg) {
  if (arg == nullptr) {
    return false;
  }

  return std::strcmp(arg, "--service-install") == 0 ||
         std::strcmp(arg, "--service-repair") == 0 ||
         std::strcmp(arg, "--unattended-enable") == 0 ||
         std::strcmp(arg, "--unattended-disable") == 0 ||
         std::strcmp(arg, "--unattended-status") == 0 ||
         std::strcmp(arg, "--service-mode-enable") == 0 ||
         std::strcmp(arg, "--service-mode-disable") == 0 ||
         std::strcmp(arg, "--service-mode-repair") == 0 ||
         std::strcmp(arg, "--service-mode-uninstall") == 0 ||
         std::strcmp(arg, "--service-mode-status") == 0 ||
         std::strcmp(arg, "--purge-unattended-profile") == 0 ||
         std::strcmp(arg, "--purge-local-data") == 0 ||
         std::strcmp(arg, "--service-uninstall") == 0 ||
         std::strcmp(arg, "--service-start") == 0 ||
         std::strcmp(arg, "--service-stop") == 0 ||
         std::strcmp(arg, "--service-sas") == 0 ||
         std::strcmp(arg, "--service-ping") == 0 ||
         std::strcmp(arg, "--service-status") == 0 ||
         std::strcmp(arg, "--service-help") == 0;
}

void TryStartManagedWindowsService() {
  const auto service_path = GetSiblingServiceExecutablePath();
  const auto registration =
      crossdesk::QueryCrossDeskServiceRegistration(service_path.wstring());
  if (registration != crossdesk::ServiceRegistrationState::current) {
    // The optional portable service can be repaired from its existing prompt.
    // Never start a host belonging to a different copy on ordinary launch.
    return;
  }

  if (crossdesk::SupportsServiceAutostart() && crossdesk::IsUnattendedEnabled() &&
      !crossdesk::IsSharedIdentityServiceConfigured()) {
    if (!crossdesk::RepairCrossDeskService(service_path.wstring()))
      crossdesk::get_logger()->warn("Could not prepare the service for shared-identity migration");
    return;
  }
  crossdesk::StartCrossDeskService();
}

int HandleServiceCliCommand(const std::string& command) {
  EnsureConsoleForCli();

  if (command == "--service-help") {
    PrintServiceCliUsage();
    return 0;
  }

  if (command.rfind("--service-mode-", 0) == 0) {
    if (command == "--service-mode-status") {
      const auto status = crossdesk::QueryWindowsServiceModeStatus();
      std::cout << nlohmann::json{
                       {"supported", status.supported},
                       {"installed", status.installed},
                       {"needs_repair", status.needs_repair},
                       {"running", status.running},
                       {"service_mode_enabled", status.service_mode_enabled},
                       {"host_online", status.host_online},
                       {"gui_autostart_enabled", status.gui_autostart_enabled},
                       {"detail", status.detail}}
                       .dump(2)
                << '\n';
      return 0;
    }
    if (!crossdesk::IsAdministratorProcess()) {
      std::cerr << "Run this command from an administrator terminal.\n";
      return 1;
    }
    std::string error;
    bool ok = false;
    if (command == "--service-mode-enable") {
      ok = crossdesk::SetWindowsServiceMode(true, std::nullopt, error);
    } else if (command == "--service-mode-disable") {
      ok = crossdesk::SetWindowsServiceMode(false, std::nullopt, error);
    } else if (command == "--service-mode-repair") {
      ok = crossdesk::RepairWindowsServiceMode(error);
    } else if (command == "--service-mode-uninstall") {
      ok = crossdesk::UninstallWindowsServiceMode(error);
    } else {
      PrintServiceCliUsage();
      return 1;
    }
    if (!ok) {
      std::cerr << (error.empty() ? "Service Mode operation failed" : error) << '\n';
      return 1;
    }
    std::cout << "ok\n";
    return 0;
  }

  if (command.rfind("--unattended-", 0) == 0) {
    if (!crossdesk::IsAdministratorProcess()) {
      std::cerr << "Run this command from an administrator terminal.\n";
      return 1;
    }
    if (command == "--unattended-status") {
      std::cout << crossdesk::ReadUnattendedStatus() << '\n';
      return 0;
    }
    const bool enabled = command == "--unattended-enable";
    std::string error;
    if (!crossdesk::SetServiceAutostart(enabled, error)) {
      std::cerr << error << '\n';
      return 1;
    }
    std::cout << (enabled
        ? "Unattended host enabled for boot startup with the GUI's device ID and password.\n"
        : "Unattended host disabled.\n");
    return 0;
  }

  if (command == "--service-repair") {
    std::filesystem::path service_path = GetSiblingServiceExecutablePath();
    if (service_path.empty()) {
      std::cerr << "Failed to locate crossdesk_service.exe" << std::endl;
      return 1;
    }
    if (!std::filesystem::exists(service_path)) {
      std::cerr << "Service binary not found: " << service_path.string()
                << std::endl;
      return 1;
    }

    const bool success = crossdesk::RepairCrossDeskService(service_path.wstring());
    std::cout << (success ? "install ok" : "install failed") << std::endl;
    return success ? 0 : 1;
  }

  if (command == "--service-uninstall") {
    bool success = crossdesk::UninstallCrossDeskService();
    std::cout << (success ? "uninstall ok" : "uninstall failed") << std::endl;
    return success ? 0 : 1;
  }

  if (command == "--service-start") {
    bool success = crossdesk::StartCrossDeskService();
    std::cout << (success ? "start ok" : "start failed") << std::endl;
    return success ? 0 : 1;
  }

  if (command == "--service-stop") {
    bool success = crossdesk::StopCrossDeskService();
    std::cout << (success ? "stop ok" : "stop failed") << std::endl;
    return success ? 0 : 1;
  }

  if (command == "--service-sas") {
    std::cout << crossdesk::QueryCrossDeskService("sas") << std::endl;
    return 0;
  }

  if (command == "--service-ping") {
    std::cout << crossdesk::QueryCrossDeskService("ping") << std::endl;
    return 0;
  }

  if (command == "--service-status") {
    std::cout << crossdesk::QueryCrossDeskService("status") << std::endl;
    return 0;
  }

  PrintServiceCliUsage();
  return 1;
}

}  // namespace
#endif

static bool HasArgument(int argc, char* argv[], const char* argument) {
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], argument) == 0) return true;
  }
  return false;
}

static bool ReadCacheFileBytes(const std::filesystem::path& path, void* buf,
                               size_t size) {
#ifdef _WIN32
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  file.read(reinterpret_cast<char*>(buf), static_cast<std::streamsize>(size));
  return file.gcount() == static_cast<std::streamsize>(size);
#else
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return false;
  struct stat info {};
  if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) {
    close(fd);
    return false;
  }
  size_t received = 0;
  while (received < size) {
    const ssize_t count =
        read(fd, static_cast<char*>(buf) + received, size - received);
    if (count < 0) {
      if (errno == EINTR) continue;
      close(fd);
      return false;
    }
    if (count == 0) break;
    received += static_cast<size_t>(count);
  }
  close(fd);
  return received == size;
#endif
}

static int HandlePrintIdentityCli(bool json_output) {
  crossdesk::PathManager path_manager("CrossDesk");
  const auto cache_path = path_manager.GetCachePath();

  crossdesk::credential_cache::CacheV2 v2{};
  crossdesk::credential_cache::CacheV3 v3{};
  bool loaded = false;
  if (ReadCacheFileBytes(cache_path / "secure_cache_v3.enc", &v3, sizeof(v3)) &&
      crossdesk::credential_cache::Valid(v3)) {
    v2 = v3.base;
    loaded = true;
  } else if (ReadCacheFileBytes(cache_path / "secure_cache_v2.enc", &v2,
                                sizeof(v2))) {
    loaded = true;
  } else {
    crossdesk::credential_cache::CacheV1 v1{};
    if (ReadCacheFileBytes(cache_path / "secure_cache.enc", &v1, sizeof(v1))) {
      std::memcpy(v2.client_id_with_password, v1.client_id_with_password,
                  sizeof(v1.client_id_with_password));
      loaded = true;
    }
  }

  v2.client_id_with_password[sizeof(v2.client_id_with_password) - 1] = '\0';
  v2.self_hosted_id[sizeof(v2.self_hosted_id) - 1] = '\0';

  if (!loaded) {
    std::cerr << "No cached device identity found; start CrossDesk once to "
                 "register with the signaling server.\n";
    return 1;
  }

  crossdesk::ConfigCenter config((cache_path / "config.ini").string());
  const bool self_hosted = config.IsSelfHosted();
  const std::string server =
      self_hosted && !config.GetSignalServerHost().empty()
          ? config.GetSignalServerHost()
          : config.GetDefaultServerHost();
  const int port = self_hosted && config.GetSignalServerPort() > 0
                       ? config.GetSignalServerPort()
                       : config.GetDefaultSignalServerPort();

  const std::string raw =
      self_hosted ? v2.self_hosted_id : v2.client_id_with_password;
  const auto at_pos = raw.find('@');
  const std::string device_id =
      at_pos == std::string::npos ? raw : raw.substr(0, at_pos);
  const std::string password =
      at_pos == std::string::npos ? std::string() : raw.substr(at_pos + 1);

  if (device_id.empty()) {
    std::cerr << "No cached device identity found; start CrossDesk once to "
                 "register with the signaling server.\n";
    return 1;
  }

  if (json_output) {
    std::cout << nlohmann::json{{"device_id", device_id},
                                {"password", password},
                                {"server", server},
                                {"port", port},
                                {"self_hosted", self_hosted}}
                     .dump()
              << '\n';
  } else {
    std::cout << "device_id=" << device_id << '\n'
              << "password=" << password << '\n'
              << "server=" << server << '\n'
              << "port=" << port << '\n'
              << "self_hosted=" << (self_hosted ? "true" : "false") << '\n';
  }
  return 0;
}

static crossdesk::platform::InstanceResult AcquireInstance(
    crossdesk::platform::SingleInstanceGuard& guard,
    crossdesk::platform::InstanceRole role) {
  std::string error;
  const auto result = guard.TryAcquire(role, error);
  if (result == crossdesk::platform::InstanceResult::kAlreadyRunning) {
    std::cerr << "CrossDesk is already running for this user.\n";
  } else if (result == crossdesk::platform::InstanceResult::kError) {
    std::cerr << "CrossDesk cannot start: " << error << '\n';
  }
  return result;
}

static std::filesystem::path CurrentExeDirectory(const char* argv0) {
  std::error_code ec;
#ifdef _WIN32
  const auto exe = crossdesk::platform::CurrentExecutablePath();
  if (!exe.empty()) return std::filesystem::path(exe).parent_path();
#elif defined(__APPLE__)
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  if (size > 0) {
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) == 0) {
      std::filesystem::path p(buf.c_str());
      const auto canonical = std::filesystem::weakly_canonical(p, ec);
      return (ec ? p : canonical).parent_path();
    }
  }
#elif defined(__linux__)
  char buf[4096]{};
  const ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (len > 0) {
    return std::filesystem::path(std::string(buf, static_cast<size_t>(len)))
        .parent_path();
  }
#endif
  if (argv0 && argv0[0]) {
    const auto p = std::filesystem::weakly_canonical(argv0, ec);
    if (!ec && p.has_parent_path()) return p.parent_path();
  }
  return {};
}

static int ExitForExistingInstance(
    crossdesk::platform::InstanceResult result, bool interactive_launch,
    const std::string& instance_app) {
  if (interactive_launch &&
      result == crossdesk::platform::InstanceResult::kAlreadyRunning) {
    std::string error;
    if (!crossdesk::platform::RequestInstanceActivation(error, instance_app)) {
      std::cerr << error << '\n';
#ifdef _WIN32
      MessageBoxW(nullptr,
                  L"CrossDesk is already running, but its window could not be "
                  L"activated.\n\nIt may still be starting or be running in "
                  L"another Windows session. Please check the system tray.",
                  L"CrossDesk", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
#endif
    }
  }
  return result == crossdesk::platform::InstanceResult::kAlreadyRunning ? 0 : 1;
}

namespace {
#if defined(CROSSDESK_SUPPORT_ONLY) && CROSSDESK_SUPPORT_ONLY
constexpr bool kDedicatedSupportBuild = true;

// Accept only the desktop launcher and exact helper arguments emitted by the
// application. Legacy child, login-item and daemon launches are full-edition
// modes. The privacy guards independently validate their inherited channels.
bool SupportLaunchAllowed(int argc, char* argv[]) {
  if (argc == 1) return true;
#ifdef _WIN32
  if (argc == 2 && std::strcmp(argv[1], crossdesk::kSlintRendererProbeArgument) == 0)
    return true;
  if (argc == 5 && std::strcmp(argv[1], "--windows-privacy-display-guard") == 0) {
    for (int i = 2; i < argc; ++i) {
      const std::string_view handle = argv[i];
      if (handle.empty() || handle.find_first_not_of("0123456789") != std::string_view::npos)
        return false;
    }
    return true;
  }
#elif defined(__APPLE__)
  if (argc == 2) {
    const std::string_view option = argv[1];
    if (option == "--mac-privacy-display-guard") return true;
    constexpr std::string_view process_serial_prefix = "-psn_0_";
    if (option.compare(0, process_serial_prefix.size(), process_serial_prefix) == 0) {
      const auto serial = option.substr(process_serial_prefix.size());
      return !serial.empty() && serial.find_first_not_of("0123456789") == std::string_view::npos;
    }
  }
#elif defined(__linux__)
  if (argc == 2 && std::strcmp(argv[1], crossdesk::kLinuxPrivacyGuardArgument) == 0)
    return true;
#endif
  return false;
}
#else
constexpr bool kDedicatedSupportBuild = false;
#endif

#if defined(_WIN32) || defined(__APPLE__)
const char* PrivacyGuardProfile() {
  return kDedicatedSupportBuild ? "CrossDeskSupport" : "CrossDesk";
}
#endif
}  // namespace

static int RunApplication(int argc, char* argv[], bool login_launch,
                          const crossdesk::SupportConfig& support_config) {
  const std::string app_profile =
      support_config.enabled ? "CrossDeskSupport" : "CrossDesk";
  // The instance guards are held before any configuration or logger is opened.
  auto path_manager = std::make_unique<crossdesk::PathManager>(app_profile);
  crossdesk::InitLogger(path_manager->GetLogPath());

  // The first configuration save runs before the GUI creates its cache.
  const auto cache_path = path_manager->GetCachePath();
  path_manager->CreateDirectories(cache_path);

#ifdef _WIN32
  crossdesk::get_logger()->info(
      "CrossDesk executable: {}",
      std::filesystem::path(crossdesk::platform::CurrentExecutablePath()).u8string());
#endif

  if (HasArgument(argc, argv, "--child")) {
    // Compatibility with a supervisor from an older, still-running build.
    crossdesk::Render render;
    return render.Run(login_launch, support_config);
  }

#ifdef _WIN32
  if (!support_config.enabled) {
    TryStartManagedWindowsService();
  }
#endif

  // Keep the startup configuration: loading it also repairs invalid settings.
  auto config = std::make_unique<crossdesk::ConfigCenter>(
      cache_path / "config.ini");
  if (support_config.dedicated) {
    crossdesk::Render render(std::move(config));
    return render.Run(login_launch, support_config);
  }
  bool enable_daemon = !support_config.enabled && config->IsEnableDaemon();
#if defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  if (!support_config.enabled && !config->MigrateAutostart()) {
    crossdesk::get_logger()->warn(
        "Could not migrate the legacy autostart entry");
  }
#endif

#ifdef __linux__
  // The headless supervisor owns the display and application lifetime. A
  // detached daemon would outlive its display; systemd can restart the whole
  // session instead.
  if (support_config.enabled || std::getenv("CROSSDESK_HEADLESS_ACTIVE") ||
      crossdesk::HeadlessConsole::Instance().active()) enable_daemon = false;

  auto& runtime_daemon = crossdesk::platform::LinuxRuntimeDaemon::Instance();
  runtime_daemon.Initialize(
      argc, argv, !support_config.enabled &&
                      !std::getenv("CROSSDESK_HEADLESS_ACTIVE") &&
                      !crossdesk::HeadlessConsole::Instance().active());
#elif defined(_WIN32)
  auto& runtime_daemon = crossdesk::platform::WindowsRuntimeDaemon::Instance();
  runtime_daemon.Initialize();
#elif defined(__APPLE__)
  auto& runtime_daemon = crossdesk::platform::MacRuntimeDaemon::Instance();
  runtime_daemon.Initialize(argc, argv);
#endif
#if defined(__linux__) || defined(_WIN32) || defined(__APPLE__)
  std::string daemon_error;
  if (!support_config.enabled &&
      !runtime_daemon.SetEnabled(enable_daemon, daemon_error)) {
    crossdesk::get_logger()->warn("Could not start daemon: {}", daemon_error);
  }
#endif
  crossdesk::Render render(std::move(config));
  const int result = render.Run(login_launch, support_config);
#if defined(__linux__) || defined(_WIN32) || defined(__APPLE__)
  if (!support_config.enabled) {
    runtime_daemon.Shutdown(result != 0);
  }
#endif
  return result;
}

int main(int argc, char* argv[]) {
  if (argc == 2 && std::strcmp(argv[1], "--support-edition") == 0) {
    std::cout << (kDedicatedSupportBuild ? "support\n" : "standard\n");
    return 0;
  }
#if defined(CROSSDESK_SUPPORT_ONLY) && CROSSDESK_SUPPORT_ONLY
  if (!SupportLaunchAllowed(argc, argv)) {
    std::cerr << "This command is unavailable in CrossDesk Support.\n";
    return 2;
  }
#ifdef __linux__
  if (std::getenv("CROSSDESK_HEADLESS_ACTIVE")) {
    std::cerr << "CrossDesk Support requires an interactive desktop.\n";
    return 2;
  }
#endif
#endif
  if (HasArgument(argc, argv, "--print-identity") ||
      HasArgument(argc, argv, "--identity-json")) {
    return HandlePrintIdentityCli(HasArgument(argc, argv, "--json") ||
                                  HasArgument(argc, argv, "--identity-json"));
  }
#ifdef _WIN32
  if (argc > 1 && std::strcmp(argv[1], "--windows-privacy-display-guard") == 0) {
    crossdesk::PathManager paths(PrivacyGuardProfile());
    crossdesk::InitLogger(paths.GetLogPath(), "crossdesk-display-guard");
    return crossdesk::RunWindowsPrivacyDisplayGuard(argc, argv);
  }
#endif
#ifdef __APPLE__
  if (argc == 2 && std::strcmp(argv[1], "--mac-privacy-display-guard") == 0) {
    crossdesk::PathManager paths(PrivacyGuardProfile());
    crossdesk::InitLogger(paths.GetLogPath(), "crossdesk-display-guard");
    return crossdesk::RunMacPrivacyDisplayGuard();
  }
#endif
#if defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  if (argc == 2 && std::strcmp(argv[1], "--autostart-migrate") == 0) {
    crossdesk::PathManager paths("CrossDesk");
    const auto config = paths.GetCachePath() / "config.ini";
    std::error_code error;
    if (!std::filesystem::exists(config, error))
      return !error && crossdesk::platform::MigrateLegacyAutostart("CrossDesk") ? 0 : 1;
    crossdesk::platform::SingleInstanceGuard client;
    std::string reason;
    const auto acquired = client.TryAcquire(crossdesk::platform::InstanceRole::kClient, reason);
    if (acquired == crossdesk::platform::InstanceResult::kError) return 1;
    crossdesk::InitLogger(paths.GetLogPath(), "crossdesk-autostart-cli");
    return crossdesk::ConfigCenter::MigrateAutostartFromFile(
        config.string(), acquired == crossdesk::platform::InstanceResult::kAlreadyRunning) ? 0 : 1;
  }
#endif
#ifdef __APPLE__
  if (argc >= 2 &&
      std::strcmp(argv[1], crossdesk::platform::kMacDaemonArgument) == 0) {
    return crossdesk::platform::RunMacRuntimeDaemon(argc, argv);
  }
#endif
#ifdef _WIN32
  if (argc >= 2 &&
      std::strcmp(argv[1], crossdesk::platform::kWindowsDaemonArgument) == 0) {
    return crossdesk::platform::RunWindowsRuntimeDaemon();
  }
  // Apply in every GUI process, including legacy --child launches. The watcher
  // keeps the default shutdown priority so it ends before this remote host.
  const DWORD shutdown_error = crossdesk::ConfigureWindowsShutdownOrder(
      crossdesk::WindowsShutdownRole::host);
  if (shutdown_error != ERROR_SUCCESS) {
    std::cerr << "Could not configure Windows host shutdown order, error="
              << shutdown_error << '\n';
  }
#endif
#ifdef __linux__
  // Run before GUI, configuration, logging or display initialization.
  if (argc >= 2 &&
      std::strcmp(argv[1], crossdesk::platform::kLinuxDaemonArgument) == 0) {
    return crossdesk::platform::RunLinuxRuntimeDaemon(argc, argv);
  }
  if (argc == 2 &&
      std::strcmp(argv[1], crossdesk::kLinuxPrivacyGuardArgument) == 0) {
    return crossdesk::RunLinuxPrivacyGuard();
  }
  auto& console = crossdesk::HeadlessConsole::Instance();
  if (argc == 2 && std::strcmp(argv[1], "--headless-help") == 0) {
    crossdesk::PathManager paths("CrossDesk");
    CSimpleIniA config;
    config.SetUnicode(true);
    config.LoadFile((paths.GetCachePath() / "config.ini").string().c_str());
    const auto language = config.GetLongValue(
        "Settings", "language",
        crossdesk::ConfigCenter::LanguageSettingValue(
            crossdesk::ConfigCenter::LANGUAGE::ENGLISH));
    console.SetLanguage(static_cast<int>(crossdesk::ConfigCenter::LanguageFromSetting(language)));
    std::cout << console.Text("console_cli_help");
    return 0;
  }
#endif
#ifdef _WIN32
  if (argc > 1 && std::strcmp(argv[1], "--unattended-host") == 0) {
    // Internal service entry point: never elevate an ordinary invocation into
    // a SYSTEM host, and never open the GUI or the per-user daemon here.
    if (argc != 4 || !crossdesk::IsLocalSystemProcess() ||
        !crossdesk::RepairUnattendedDirectory(false) ||
        (!crossdesk::IsUnattendedEnabled() &&
         !crossdesk::SharedHostIdentity::GuiPresent()))
      return 1;
    const std::string name(argv[2]);
    if (name.rfind("Global\\CrossDeskUnattendedStop-", 0) != 0) return 1;
    const std::wstring wide_name(name.begin(), name.end());
    HANDLE stop = OpenEventW(SYNCHRONIZE, FALSE, wide_name.c_str());
    if (!stop) return 1;
    const std::string lifetime_name(argv[3]);
    crossdesk::ServiceLifetimeWatcher lifetime;
    if (!lifetime.Start(
            std::wstring(lifetime_name.begin(), lifetime_name.end()))) {
      CloseHandle(stop);
      return 1;
    }
    // Runtime members can log during construction. Select the protected host
    // log before constructing Render, not after its logger has already opened.
    const auto log_directory = crossdesk::UnattendedLogPath();
    if (log_directory.empty()) {
      CloseHandle(stop);
      return 1;
    }
    crossdesk::InitLogger(log_directory);
    crossdesk::UnattendedPower power(wide_name);
    crossdesk::Render render;
    const int result = render.RunUnattended(stop, power);
    CloseHandle(stop);
    return result;
  }
  // Installer maintenance must not start the GUI or the process supervisor.
  if (argc == 2 && (std::strcmp(argv[1], "--install-display-driver") == 0 ||
                    std::strcmp(argv[1], "--install-audio-driver") == 0)) {
    if (!crossdesk::IsAdministratorProcess()) return ERROR_ELEVATION_REQUIRED;
    crossdesk::PathManager paths("CrossDesk");
    crossdesk::InitLogger(paths.GetLogPath(), "crossdesk-driver-setup");
    if (std::strcmp(argv[1], "--install-audio-driver") == 0)
      return static_cast<int>(crossdesk::InstallVbCableDriver());
    std::string error;
    const auto result = crossdesk::InstallUsbmmiddDriver(crossdesk::LocateUsbmmiddPackage(), &error);
    if (!error.empty()) crossdesk::get_logger()->warn("Virtual display driver setup: {}", error);
    return static_cast<int>(result);
  }
  if (argc == 2 && (std::strcmp(argv[1], "--autostart-migrate") == 0 ||
                    std::strcmp(argv[1], "--autostart-uninstall") == 0)) {
    crossdesk::PathManager paths("CrossDesk");
    crossdesk::InitLogger(paths.GetLogPath(),
                          "crossdesk-autostart-cli");
    std::string migration_error;
    const bool success =
        std::strcmp(argv[1], "--autostart-migrate") == 0
            ? crossdesk::MigrateServiceAutostart(false, migration_error)
            : crossdesk::platform::RemoveInstalledAutostart("CrossDesk");
    return success ? 0 : 1;
  }
  if (argc == 2 &&
      std::strcmp(argv[1], crossdesk::kSlintRendererProbeArgument) == 0) {
    return crossdesk::RunSlintRendererProbe();
  }
  if (argc > 1 && IsServiceCliCommand(argv[1])) {
    EnsureConsoleForCli();
    if (std::strcmp(argv[1], "--service-install") == 0) {
      return crossdesk::RunServiceInstallCommand(GetSiblingServiceExecutablePath().wstring());
    }
    const bool purge_local_data = std::strcmp(argv[1], "--purge-local-data") == 0;
    if (purge_local_data || std::strcmp(argv[1], "--purge-unattended-profile") == 0) {
      return crossdesk::RunServicePurgeCommand(purge_local_data);
    }
    crossdesk::platform::SingleInstanceGuard cli_instance;
    // Unattended and Service Mode changes acquire this lease in the shared GUI/CLI entry point.
    const bool acquires_own_lease =
        std::strcmp(argv[1], "--unattended-enable") == 0 ||
        std::strcmp(argv[1], "--unattended-disable") == 0 ||
        std::strcmp(argv[1], "--service-mode-enable") == 0 ||
        std::strcmp(argv[1], "--service-mode-disable") == 0 ||
        std::strcmp(argv[1], "--service-mode-repair") == 0 ||
        std::strcmp(argv[1], "--service-mode-uninstall") == 0;
    if (!acquires_own_lease &&
        AcquireInstance(cli_instance, crossdesk::platform::InstanceRole::kServiceCli) !=
            crossdesk::platform::InstanceResult::kAcquired) return 1;
    crossdesk::PathManager paths("CrossDesk");
    crossdesk::InitLogger(paths.GetLogPath(), "crossdesk-service-cli");
    return HandleServiceCliCommand(argv[1]);
  }
#endif

  using crossdesk::platform::InstanceResult;
#if CROSSDESK_HAS_UPDATER
  // Installer CLI commands above stay available during maintenance. Ordinary
  // launches (including daemon restarts) must not reopen the installation.
  try {
    if (crossdesk::updater::MaintenanceActive(crossdesk::updater::ExecutablePath()))
      return 0;
  } catch (const std::exception& error) {
    std::cerr << "Cannot check update maintenance: " << error.what() << '\n';
    return 1;
  }
#endif
  const crossdesk::SupportConfig support_config =
      crossdesk::LoadSupportConfig(argc, argv,
                                   CurrentExeDirectory(argc > 0 ? argv[0] : nullptr));
  if (support_config.dedicated) {
    std::string error = support_config.configuration_error;
    const auto gateway = crossdesk::SignalServer::Parse(
        support_config.gateway_host, support_config.gateway_port);
    if (error.empty() && (!gateway || gateway->port != support_config.gateway_port))
      error = "Configure a private Support gateway with a valid host and port.";
    if (!error.empty()) {
      std::cerr << error << '\n';
#ifdef _WIN32
      MessageBoxA(nullptr, error.c_str(), "CrossDesk Support", MB_OK | MB_ICONERROR);
#endif
      return 2;
    }
  }
  const std::string instance_app =
      support_config.enabled ? "CrossDeskSupport" : "CrossDesk";

  using crossdesk::platform::InstanceRole;
  crossdesk::platform::SingleInstanceGuard launcher_instance(instance_app);
  crossdesk::platform::SingleInstanceGuard client_instance(instance_app);
  const bool login_launch = HasArgument(argc, argv, "--autostart");
  const bool child = HasArgument(argc, argv, "--child");
  if (!child) {
    const auto result = AcquireInstance(launcher_instance, InstanceRole::kLauncher);
    if (result != InstanceResult::kAcquired)
      return ExitForExistingInstance(result, !login_launch, instance_app);
  }
  const auto result = AcquireInstance(client_instance, InstanceRole::kClient);
  if (result != InstanceResult::kAcquired)
    return ExitForExistingInstance(result, !child && !login_launch, instance_app);

#if defined(__APPLE__) && (!defined(CROSSDESK_SUPPORT_ONLY) || !CROSSDESK_SUPPORT_ONLY)
  if (!support_config.enabled) crossdesk::platform::InstallMacSupportUrlHandler();
#endif

#ifdef __linux__
  if (support_config.dedicated) {
    char no_headless[] = "--no-headless";
    char* support_argv[] = {argv[0], no_headless, nullptr};
    return crossdesk::RunWithLinuxDisplay(
        2, support_argv, [&] { return RunApplication(argc, argv, login_launch, support_config); }, {});
  }
  const int exit_code = crossdesk::RunWithLinuxDisplay(
      argc, argv, [&] { return RunApplication(argc, argv, login_launch, support_config); }, [&] {
        crossdesk::PathManager paths(instance_app);
        if (console.Enable(paths.GetLogPath(), paths.GetCachePath() / "config.ini")) return true;
        std::cerr << "无法初始化日志或控制台，启动失败。\n";
        return false;
      });
  if (console.active()) {
    console.Notify(exit_code == 0 ? console.Text("console_exited")
        : console.Text("console_stopped") + " " + std::to_string(exit_code) +
          "; " + console.Text("console_log_file") + ": " + console.diagnostic_path());
  }
  return exit_code;
#elif defined(_WIN32)
  try {
    return RunApplication(argc, argv, login_launch, support_config);
  } catch (const std::exception& error) {
    if (!support_config.dedicated)
      crossdesk::platform::WindowsRuntimeDaemon::Instance().Shutdown(false);
    std::string message = "CrossDesk could not continue.\n\n";
    message += error.what();
    if (const auto* system = dynamic_cast<const std::system_error*>(&error)) {
      message += " (" + std::string(system->code().category().name()) + " " +
                 std::to_string(system->code().value()) + ")";
    }
    try {
      crossdesk::get_logger()->error("{}", message);
    } catch (const std::exception&) {
      // The failure itself may have prevented the file logger from opening.
      std::cerr << message << '\n';
    }
    MessageBoxA(nullptr, message.c_str(), "CrossDesk", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 1;
  }
#else
  return RunApplication(argc, argv, login_launch, support_config);
#endif
}
