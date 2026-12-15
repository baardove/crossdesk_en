#if _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include "platform/windows/executable_path.h"
#include <shellapi.h>
#endif

#include "application/gui_application.h"
#include "application/login_launch_policy.h"

#include <SDL3/SDL.h>
#include <display_stream_id.h>
#include <openssl/rand.h>
#include <remote_action.h>
#include <slint.h>
#include <tinyfiledialogs.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <random>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "crossdesk_ui.h"
#include "fa_solid_900.h"
#include "features/about/about_catalog.h"
#include "features/feedback/diagnostic_export.h"
#include "features/file_transfer/transfer_notification_layout.h"
#include "features/file_transfer/transfer_notification_state.h"
#include "features/file_transfer/file_browser_window.h"
#include "features/gallery/gallery_fullscreen_transition.h"
#include "features/gallery/gallery_window_state.h"
#include "features/gallery/gallery_workspace.h"
#include "features/gallery/preview_bandwidth.h"
#include "features/gallery/preview_resolution.h"
#include "features/input/pointer_motion.h"
#include "relative_mouse_motion.h"
#include "features/input/stream_keyboard_focus.h"
#include "features/settings/ai_assistant.h"
#include "features/support/gemini_live_protocol.h"
#include "features/settings/host_tools.h"
#include "features/settings/ssh_terminal_session.h"
#include "features/support/support_credentials.h"
#include "drop_directory.h"
#include "filesystem_utf8.h"
#include "keyboard_layout_mode.h"
#include "localization.h"
#include "platform.h"
#include "private_file.h"
#ifndef __OHOS__
#include "platform/instance_activation.h"
#endif
#include "platform/native_cursor.h"
#include "platform/video_renderer.h"
#include "rendering/slint_video_presenter.h"
#include "rendering/video_geometry.h"
#include "rendering/video_frame_diagnostics.h"
#include "runtime/privacy_control_state.h"
#include "runtime/display_window_frame.h"
#if __has_include("branch_version_generated.h")
#include "branch_version_generated.h"
#endif
#if _WIN32
#include <windows.h>
#include <GL/gl.h>

#include "platform/path_backend.h"
#include "platform/windows/gui/folder_dialog.h"
#include "platform/windows/gui/slint_backend.h"
#include "platform/windows/gui/session_end_observer.h"
#include "platform/windows/gui/stream_file_drop.h"
#include "platform/windows/gui/stream_fullscreen.h"
#include "platform/windows/gui/stream_titlebar.h"
#include "platform/windows/gui/tray/win_tray.h"
#include "platform/windows/gui/window_fullscreen_shortcut.h"
#include "platform/windows/gui/window_icons.h"
#include "platform/windows/gui/window_taskbar.h"
#include "platform/windows/runtime_daemon.h"
#include "platform/windows/service/autostart_control.h"
#include "platform/windows/service/interactive_desktop.h"
#include "platform/windows/service/unattended_config.h"
#include "platform/windows/speaker_capturer/process_audio_loopback.h"
#elif defined(__APPLE__)
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#if !defined(CROSSDESK_SUPPORT_ONLY) || !CROSSDESK_SUPPORT_ONLY
#include "platform/macos/gui/runtime/mac_support_url.h"
#endif
#include "platform/macos/gui/stream_titlebar_toolbar.h"
#include "platform/macos/runtime_daemon.h"
#include "platform/macos/gui/tray/mac_tray.h"
#include "platform/macos/gui/video_frame_scheduler.h"
#include "platform/macos/gui/metal_video_renderer.h"
#include "platform/window_drag.h"
#elif defined(__OHOS__)
#include "platform/harmony/harmony_autostart.h"
#include "platform/harmony/gui/tray/harmony_tray.h"
#include "platform/harmony/gui/window_state.h"
#include "tools/file_transfer.h"
#elif (defined(__linux__) && !defined(__OHOS__))
#include <GL/gl.h>
#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <X11/extensions/Xrandr.h>
#include <unistd.h>

#include "platform/linux/gui/cuda_graphics.h"
#include "platform/linux/gui/tray/linux_tray.h"
#include "platform/linux/gui/wayland_activation.h"
#include "platform/linux/headless/headless_console.h"
// Xlib defines Status as a macro, which collides with UpdateChecker::Status.
#undef Status
#endif
#include "rd_log.h"
#include "server_window_state.h"
#include "signal_server_settings.h"
#include <minirtc.h>
#include "ui/announcement_text.h"
#include "ui/model_update.h"
#include "ui/release_notes_text.h"
#include "ui/ui_localization.h"
#include "ui/ui_theme.h"
#include "update_checker.h"
#if CROSSDESK_HAS_UPDATER
#include "updater/update_controller.h"
#endif
#include "window_geometry.h"
#include "window_presentation.h"

namespace crossdesk {
namespace {
constexpr std::string_view kLanApprovalPrefix = "lan-approval:";
constexpr std::string_view kIdApprovalPrefix = "id-approval:";

using namespace std::chrono_literals;

std::optional<MouseFlag> PointerButtonFlag(int button, bool down) {
  using Button = slint::PointerEventButton;
  switch (static_cast<Button>(button)) {
    case Button::Left: return down ? MouseFlag::left_down : MouseFlag::left_up;
    case Button::Right: return down ? MouseFlag::right_down : MouseFlag::right_up;
    case Button::Middle: return down ? MouseFlag::middle_down : MouseFlag::middle_up;
    case Button::Back: return down ? MouseFlag::back_down : MouseFlag::back_up;
    case Button::Forward: return down ? MouseFlag::forward_down : MouseFlag::forward_up;
    default: return std::nullopt;  // Other has no unique physical button number.
  }
}

void RequestDisplayKeyFrame(gui_detail::RemoteSession& session, int display) {
  {
    std::lock_guard lock(session.remote_version_mutex_);
    if (session.wayland_share_ended_) return;
  }
  const auto& id = session.lan_session_ ? session.lan_session_->remote_id : session.remote_id_;
  const auto stream = MakeDisplayStreamId(display);
  MiniRtcRequestRemoteVideoKeyFrame(session.peer_, id.data(), id.size(), stream.c_str());
}

int PrimaryFrameRefreshTarget(gui_detail::RemoteSession& session, bool expected, bool presented,
                              FirstFrameRetry::Clock::time_point now) {
  if (!expected && session.primary_video_expected_) session.received_display_ = -1;
  session.primary_video_expected_ = expected;
  const auto display = session.display_windows_.Poll(now);
  const int slot = display.pending >= 0 ? display.pending : display.current;
  const bool waiting = expected && (!presented || session.received_display_ != slot);
  return session.first_frame_retry_.Due(waiting, now) ? slot : -1;
}

bool IsPreciseScrollEvent([[maybe_unused]] const slint::Window& window) {
#ifdef __APPLE__
  return window.is_precise_scroll_event();
#else
  return false;
#endif
}

bool SupportsControlHandCursor([[maybe_unused]] const slint::Window& window) {
#if defined(_WIN32)
  return LoadCursorW(nullptr, IDC_HAND) != nullptr;
#elif defined(__linux__) && !defined(__OHOS__)
  // Match winit's pointer aliases, without using any move/grab fallback.
  constexpr const char* names[] = {"pointer", "hand2", "hand1", "hand",
                                  "pointing_hand"};
  if (window.wayland_surface()) {
    const char* theme = std::getenv("XCURSOR_THEME");
    for (const char* name : names) {
      if (auto* images = XcursorLibraryLoadImages(name, theme, 24)) {
        const bool available = images->nimage > 0;
        XcursorImagesDestroy(images);
        if (available) return true;
      }
    }
    return false;
  }
  std::unique_ptr<Display, decltype(&XCloseDisplay)> display{
      XOpenDisplay(nullptr), XCloseDisplay};
  if (!display) return false;
  for (const char* name : names) {
    const Cursor cursor = XcursorLibraryLoadCursor(display.get(), name);
    if (cursor != None) {
      XFreeCursor(display.get(), cursor);
      return true;
    }
  }
  return false;
#else
  // AppKit supplies pointingHandCursor; other adapters resolve pointer.
  return true;
#endif
}

std::optional<std::string> GenerateRandomPassword(std::string_view current) {
  constexpr std::string_view alphabet =
      "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
  constexpr auto unbiased_limit = 256 - 256 % alphabet.size();
  std::string password;
  do {
    password.clear();
    while (password.size() < 6) {
      unsigned char value;
      if (RAND_bytes(&value, sizeof(value)) != 1) {
        return std::nullopt;
      }
      // Reject the incomplete bucket so every character is equally likely.
      if (value < unbiased_limit) {
        password.push_back(alphabet[value % alphabet.size()]);
      }
    }
  } while (password == current ||
           password.find_first_not_of("0123456789") == std::string::npos);
  return password;
}

std::string CreatePasswordChangeRequestId(uint64_t sequence) {
  const auto timestamp = std::chrono::system_clock::now()
                             .time_since_epoch()
                             .count();
  std::random_device random;
  return std::to_string(timestamp) + "-" + std::to_string(random()) + "-" +
         std::to_string(sequence);
}

#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
bool HasNonEmptyEnvironmentVariable(const char* name) {
  const char* value = std::getenv(name);
  return value != nullptr && value[0] != '\0';
}

class ScopedUnsetEnvironmentVariable {
 public:
  explicit ScopedUnsetEnvironmentVariable(const char* name) : name_(name) {
    if (const char* value = std::getenv(name_)) {
      original_value_ = value;
    }
    unsetenv(name_);
  }

  ~ScopedUnsetEnvironmentVariable() {
    if (original_value_) {
      setenv(name_, original_value_->c_str(), 1);
    } else {
      unsetenv(name_);
    }
  }

  ScopedUnsetEnvironmentVariable(const ScopedUnsetEnvironmentVariable&) =
      delete;
  ScopedUnsetEnvironmentVariable& operator=(
      const ScopedUnsetEnvironmentVariable&) = delete;

 private:
  const char* name_;
  std::optional<std::string> original_value_;
};

bool X11SupportsWindowMove(Display* display) {
  if (!display) return false;
  const Atom supported = XInternAtom(display, "_NET_SUPPORTED", True);
  const Atom move_resize = XInternAtom(display, "_NET_WM_MOVERESIZE", True);
  if (supported == None || move_resize == None) return false;

  Atom type = None;
  int format = 0;
  unsigned long count = 0, remaining = 0;
  unsigned char* data = nullptr;
  const int result = XGetWindowProperty(display, DefaultRootWindow(display),
      supported, 0, 1024, False, XA_ATOM, &type, &format, &count, &remaining, &data);
  const auto* atoms = reinterpret_cast<const Atom*>(data);
  const bool found = result == Success && type == XA_ATOM && format == 32 &&
                     atoms && std::find(atoms, atoms + count, move_resize) != atoms + count;
  if (data) XFree(data);
  return found;
}

::Window X11GetActiveWindow(Display* display) {
  if (!display) {
    return 0;
  }

  const ::Window root = DefaultRootWindow(display);
  const Atom active_window_atom =
      XInternAtom(display, "_NET_ACTIVE_WINDOW", True);
  if (active_window_atom != None) {
    Atom actual_type = None;
    int actual_format = 0;
    unsigned long item_count = 0;
    unsigned long bytes_after = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(display, root, active_window_atom, 0, 1, False,
                           XA_WINDOW, &actual_type, &actual_format, &item_count,
                           &bytes_after, &data) == Success &&
        actual_type == XA_WINDOW && actual_format == 32 && item_count == 1 &&
        data) {
      const ::Window active_window = *reinterpret_cast<const ::Window*>(data);
      XFree(data);
      return active_window;
    }
    if (data) {
      XFree(data);
    }
  }

  ::Window focused_window = 0;
  int revert_to = RevertToNone;
  XGetInputFocus(display, &focused_window, &revert_to);
  return focused_window == None || focused_window == PointerRoot
             ? 0
             : focused_window;
}

std::optional<unsigned long> X11GetWindowProcessId(Display* display,
                                                   ::Window x11_window) {
  if (!display || !x11_window) {
    return std::nullopt;
  }

  const Atom process_id_atom = XInternAtom(display, "_NET_WM_PID", True);
  if (process_id_atom == None) {
    return std::nullopt;
  }

  Atom actual_type = None;
  int actual_format = 0;
  unsigned long item_count = 0;
  unsigned long bytes_after = 0;
  unsigned char* data = nullptr;
  const int status = XGetWindowProperty(
      display, x11_window, process_id_atom, 0, 1, False, XA_CARDINAL,
      &actual_type, &actual_format, &item_count, &bytes_after, &data);
  if (status != Success || actual_type != XA_CARDINAL || actual_format != 32 ||
      item_count != 1 || !data) {
    if (data) {
      XFree(data);
    }
    return std::nullopt;
  }

  const auto process_id = *reinterpret_cast<const unsigned long*>(data);
  XFree(data);
  return process_id;
}

bool X11WindowMatches(Display* display, ::Window x11_window,
                      const slint::Window& slint_window) {
  if (!display || !x11_window) {
    return false;
  }

  XWindowAttributes attributes;
  if (!XGetWindowAttributes(display, x11_window, &attributes)) {
    return false;
  }

  int root_x = 0;
  int root_y = 0;
  ::Window child = 0;
  if (!XTranslateCoordinates(display, x11_window, DefaultRootWindow(display), 0,
                             0, &root_x, &root_y, &child)) {
    return false;
  }

  const auto position = slint_window.position();
  const auto size = slint_window.size();
  constexpr int kGeometryTolerance = 4;
  return std::abs(root_x - position.x) <= kGeometryTolerance &&
         std::abs(root_y - position.y) <= kGeometryTolerance &&
         std::abs(attributes.width - static_cast<int>(size.width)) <=
             kGeometryTolerance &&
         std::abs(attributes.height - static_cast<int>(size.height)) <=
             kGeometryTolerance;
}

::Window ActiveX11StreamWindow(Display* display, const slint::Window& window) {
  const auto active = X11GetActiveWindow(display);
  if (!X11WindowMatches(display, active, window) ||
      X11GetWindowProcessId(display, active) != static_cast<unsigned long>(getpid()))
    return 0;
  return active;
}

bool X11PointOnDisplay(Display* display, ::Window root, int x, int y) {
  XWindowAttributes bounds{};
  if (!XGetWindowAttributes(display, root, &bounds) ||
      x < 0 || y < 0 || x >= bounds.width || y >= bounds.height) return false;

  // The X screen can include gaps between outputs that have no physical display.
  std::unique_ptr<XRRScreenResources, decltype(&XRRFreeScreenResources)> resources(
      XRRGetScreenResourcesCurrent(display, root), XRRFreeScreenResources);
  if (!resources) return true;
  bool has_active_output = false;
  for (int i = 0; i < resources->ncrtc; ++i) {
    std::unique_ptr<XRRCrtcInfo, decltype(&XRRFreeCrtcInfo)> info(
        XRRGetCrtcInfo(display, resources.get(), resources->crtcs[i]), XRRFreeCrtcInfo);
    if (!info || !info->mode || !info->width || !info->height) continue;
    has_active_output = true;
    if (x >= info->x && y >= info->y &&
        x - info->x < static_cast<int>(info->width) &&
        y - info->y < static_cast<int>(info->height)) return true;
  }
  return !has_active_output;
}

std::string X11WindowTitle(Display* display, ::Window window) {
  if (!display || !window) return {};
  unsigned char* name = nullptr;
  unsigned long length = 0, remaining = 0;
  Atom type = None;
  int format = 0;
  XGetWindowProperty(display, window, XInternAtom(display, "_NET_WM_NAME", False),
                     0, 1024, False, XInternAtom(display, "UTF8_STRING", False),
                     &type, &format, &length, &remaining, &name);
  const std::string title = name && format == 8
      ? std::string(reinterpret_cast<char*>(name), length) : std::string{};
  if (name) XFree(name);
  return title;
}

bool X11ActivateWindow(Display* display, std::string_view title) {
  if (!display) return false;
  Atom type = None;
  int format = 0;
  unsigned long count = 0, remaining = 0;
  unsigned char* data = nullptr;
  const auto root = DefaultRootWindow(display);
  if (XGetWindowProperty(display, root, XInternAtom(display, "_NET_CLIENT_LIST", False),
                         0, 4096, False, XA_WINDOW, &type, &format, &count,
                         &remaining, &data) != Success || !data) {
    if (data) XFree(data);
    return false;
  }
  bool activated = false;
  if (type == XA_WINDOW && format == 32) {
    const auto* windows = reinterpret_cast<const ::Window*>(data);
    for (unsigned long i = 0; i < count; ++i) {
      if (X11GetWindowProcessId(display, windows[i]) !=
          static_cast<unsigned long>(getpid())) continue;
      if (X11WindowTitle(display, windows[i]) != title) continue;
      XEvent event{};
      event.xclient.type = ClientMessage;
      event.xclient.window = windows[i];
      event.xclient.message_type = XInternAtom(display, "_NET_ACTIVE_WINDOW", False);
      event.xclient.format = 32;
      event.xclient.data.l[0] = 1;
      event.xclient.data.l[1] = CurrentTime;
      activated = XSendEvent(display, root, False,
                             SubstructureRedirectMask | SubstructureNotifyMask,
                             &event) != 0;
      XFlush(display);
      break;
    }
  }
  XFree(data);
  return activated;
}

#endif

#if _WIN32
HICON LoadSlintTrayIcon() {
  HMODULE module = GetModuleHandleW(nullptr);
  HICON icon = reinterpret_cast<HICON>(
      LoadImageW(module, L"IDI_ICON1", IMAGE_ICON, 0, 0, LR_DEFAULTSIZE));
  return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}
#endif

slint::SharedString UiText(std::string_view value) {
  return slint::SharedString(value);
}

void UpdateAiChatRows(slint::VectorModel<ui::AiChatItem>& model,
                      const std::vector<AiChatMessage>& history, bool reset = false) {
  std::vector<ui::AiChatItem> rows;
  rows.reserve(history.size());
  for (auto message = history.begin(); message != history.end();) {
    if (message->role != "tool") {
      rows.push_back({UiText(message->role), UiText(message->content),
                      UiText(message->tool_name)});
      ++message;
      continue;
    }
    std::string details;
    size_t tool_count = 0;
    do {
      if (tool_count++ > 0) details += '\n';
      const auto line = message->tool_name + ": " + message->content;
      for (const auto ch : line) details += ch == '\n' || ch == '\r' ? ' ' : ch;
      ++message;
    } while (message != history.end() && message->role == "tool");
    rows.push_back({UiText("tool"), UiText(details), UiText(std::to_string(tool_count))});
  }

  // Preserve delegates and their expanded state when streaming appends to a
  // group or adds a following message. A shorter transcript replaces the model.
  const auto existing = model.row_count();
  if (reset || rows.size() < existing) {
    model.set_vector(std::move(rows));
    return;
  }
  for (size_t i = 0; i < existing; ++i) {
    if (model.row_data(i) != rows[i]) model.set_row_data(i, rows[i]);
  }
  for (size_t i = existing; i < rows.size(); ++i) model.push_back(std::move(rows[i]));
}

std::string_view GeminiApiKey(const ConfigCenter::AiLlmConfig& config) {
  const auto gemini = config.api_keys.find("gemini");
  return gemini == config.api_keys.end() ? std::string_view{} : std::string_view(gemini->second);
}

slint::SharedString LocalDateTime(int64_t seconds) {
  const auto timestamp = static_cast<std::time_t>(seconds);
  std::tm local{};
#ifdef _WIN32
  if (localtime_s(&local, &timestamp) != 0) return {};
#else
  if (!localtime_r(&timestamp, &local)) return {};
#endif
  char date[32]{};
  std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M", &local);
  return UiText(date);
}

std::vector<std::string> ReservedGroupNames(int language) {
  return {localization::Literal("全部设备", language),
          localization::Literal("未分组", language)};
}

const char* GroupNameErrorMessage(gallery::Workspace::GroupNameError error) {
  using Error = gallery::Workspace::GroupNameError;
  switch (error) {
    case Error::kOk: return nullptr;
    case Error::kEmpty: return "请输入分组名称";
    case Error::kTooLong: return "分组名称过长";
    case Error::kReserved: return "不能使用系统保留分组名称";
    case Error::kDuplicate: return "分组名称已存在";
    case Error::kNotFound: return "此分组已更名或删除，请重新选择。";
  }
  return "保存失败，请重试";
}

slint::SharedString TrustFingerprint(std::string fingerprint) {
  for (size_t i = 8; i < fingerprint.size(); i += 9) fingerprint.insert(i, " ");
  return UiText(fingerprint);
}

ui::TrustedDeviceEntry TrustRow(const TrustedDevices::Device& device,
                               const std::string& remote = {}) {
  auto id = device.device_id;
  if (id.rfind("C-", 0) == 0) id.erase(0, 2);
  return {UiText(remote), UiText(device.public_key),
      UiText(device.name.empty() ? id : device.name), UiText(id), {}};
}

void RegisterFontAwesome(slint::Window& window) {
  if (const auto error = window.window_handle().register_font_from_data(
          fa_solid_900_ttf, fa_solid_900_ttf_len)) {
    LOG_ERROR("Failed to register Font Awesome for Slint window: {}",
              error->data());
  }
}

template <typename Component>
void ConfigurePlatformUiFont(const slint::ComponentHandle<Component>& component) {
#if defined(__linux__) && !defined(__OHOS__)
  component->template global<ui::ImGuiFontStyle>().set_family(
      UiText(ConfigureLinuxSansSerifFont(component->window())));
#else
  (void)component;
#endif
}

bool ProbeTcpPortAlive(const std::string& host, unsigned port,
                       int timeout_ms = 800) {
  if (host.empty() || port == 0 || port > 65535) return false;
#if defined(__OHOS__)
  (void)timeout_ms;
  return false;
#else
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  const std::string port_str = std::to_string(port);
  if (getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res) != 0 || !res) {
    return false;
  }
  bool alive = false;
  for (addrinfo* p = res; p != nullptr && !alive; p = p->ai_next) {
#if _WIN32
    SOCKET fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd == INVALID_SOCKET) continue;
    u_long nb = 1;
    ioctlsocket(fd, FIONBIO, &nb);
    int rc = connect(fd, p->ai_addr, static_cast<int>(p->ai_addrlen));
    if (rc == 0) {
      alive = true;
    } else if (WSAGetLastError() == WSAEWOULDBLOCK) {
      WSAPOLLFD pfd{};
      pfd.fd = fd;
      pfd.events = POLLOUT;
      if (WSAPoll(&pfd, 1, timeout_ms) > 0 && (pfd.revents & POLLOUT)) {
        int err = 0;
        int len = sizeof(err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR,
                       reinterpret_cast<char*>(&err), &len) == 0 &&
            err == 0) {
          alive = true;
        }
      }
    }
    closesocket(fd);
#else
    int fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd < 0) continue;
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int rc = connect(fd, p->ai_addr, p->ai_addrlen);
    if (rc == 0) {
      alive = true;
    } else if (errno == EINPROGRESS) {
      pollfd pfd{};
      pfd.fd = fd;
      pfd.events = POLLOUT;
      if (poll(&pfd, 1, timeout_ms) > 0 && (pfd.revents & POLLOUT)) {
        int err = 0;
        socklen_t len = sizeof(err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) {
          alive = true;
        }
      }
    }
    close(fd);
#endif
  }
  freeaddrinfo(res);
  return alive;
#endif
}

std::string FormatPeerId(const char* id) {
  if (!id) {
    return {};
  }
  std::string compact(id);
  if (compact.size() != 9) {
    return compact;
  }
  compact.insert(3, " ");
  compact.insert(7, " ");
  return compact;
}

std::string RecentConnectionKey(const std::string& record,
                                const Thumbnail::RecentConnection& connection) {
  return record + "@" + connection.gateway.host + ":" + std::to_string(connection.gateway.port);
}

std::string FormatRemotePeerIdInput(std::string_view input) {
  std::string digits = gallery::Workspace::NormalizeId(std::string(input));
  digits.erase(std::remove_if(digits.begin(), digits.end(),
                              [](unsigned char c) {
                                return c < '0' || c > '9';
                              }),
               digits.end());
  if (digits.size() > 9) {
    digits.resize(9);
  }
  if (digits.size() > 3) {
    digits.insert(3, " ");
  }
  if (digits.size() > 7) {
    digits.insert(7, " ");
  }
  return digits;
}

std::string CompactPeerId(std::string id) {
  return gallery::Workspace::NormalizeId(id);
}

std::string Trim(std::string value) {
  const auto first =
      std::find_if_not(value.begin(), value.end(),
                       [](unsigned char ch) { return std::isspace(ch) != 0; });
  const auto last =
      std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
      }).base();
  if (first >= last) {
    return {};
  }
  return std::string(first, last);
}

std::optional<int> ParsePort(const slint::SharedString& text) {
  const std::string value(text);
  int port = 0;
  const auto [end, error] =
      std::from_chars(value.data(), value.data() + value.size(), port);
  if (error != std::errc{} || end != value.data() + value.size() || port <= 0 ||
      port > 65535) {
    return std::nullopt;
  }
  return port;
}

std::string ConnectionStatusText(MiniRtcConnectionStatus status, int language) {
  switch (status) {
    case MiniRtcConnectionConnected:
      return localization::p2p_connected[language];
    case MiniRtcConnectionConnecting:
      return localization::p2p_connecting[language];
    case MiniRtcConnectionGathering:
      return localization::p2p_gathering[language];
    case MiniRtcConnectionDisconnected:
      return localization::p2p_disconnected[language];
    case MiniRtcConnectionNoSuchTransmissionId:
      return localization::no_such_id[language];
    case MiniRtcConnectionIncorrectPassword:
      return localization::reinput_password[language];
    case MiniRtcConnectionClosed:
      return localization::p2p_closed[language];
    case MiniRtcConnectionRemoteUnavailable:
      return localization::device_offline[language];
    case MiniRtcConnectionProxyRelayUnavailable:
      return localization::proxy_relay_unavailable[language];
    case MiniRtcConnectionFailed:
    default:
      return localization::p2p_failed[language];
  }
}

std::string PlatformVersion(HostPlatform platform, const std::string& version) {
  const char* name = "—";
  switch (platform) {
    case HostPlatform::Windows: name = "Windows"; break;
    case HostPlatform::MacOS: name = "macOS"; break;
    case HostPlatform::Linux: name = "Linux"; break;
    case HostPlatform::IOS: name = "iOS"; break;
    case HostPlatform::Android: name = "Android"; break;
    case HostPlatform::HarmonyOS: name = "HarmonyOS"; break;
    default: break;
  }
  if (platform == HostPlatform::Unknown && version.empty()) return "—";
  return std::string(name) + " / " + (version.empty() ? "—" : version);
}

std::string FormatResolution(int width, int height) {
  return std::to_string(width) + " × " + std::to_string(height);
}

std::string FormatBitrate(uint32_t bits_per_second) {
  char text[48];
  if (bits_per_second < 1000) {
    std::snprintf(text, sizeof(text), "%u bps", bits_per_second);
  } else if (bits_per_second < 1000000) {
    std::snprintf(text, sizeof(text), "%u kbps", bits_per_second / 1000);
  } else {
    std::snprintf(text, sizeof(text), "%.1f Mbps", bits_per_second / 1000000.0);
  }
  return text;
}

std::string FormatTransferRate(uint32_t bits_per_second) {
  return bits_per_second == 0 ? std::string{} : FormatBitrate(bits_per_second);
}

std::string FormatLossRate(float loss_rate) {
  if (loss_rate < 0.01f) {
    return "0%";
  }
  char text[24];
  std::snprintf(text, sizeof(text), "%.0f%%", loss_rate * 100.0f);
  return text;
}

std::string FormatFileSize(uint64_t bytes) {
  char text[48];
  if (bytes < 1024) {
    std::snprintf(text, sizeof(text), "%llu B",
                  static_cast<unsigned long long>(bytes));
  } else if (bytes < 1024 * 1024) {
    std::snprintf(text, sizeof(text), "%.2f KB", bytes / 1024.0);
  } else if (bytes < 1024ULL * 1024ULL * 1024ULL) {
    std::snprintf(text, sizeof(text), "%.2f MB", bytes / (1024.0 * 1024.0));
  } else {
    std::snprintf(text, sizeof(text), "%.2f GB",
                  bytes / (1024.0 * 1024.0 * 1024.0));
  }
  return text;
}

uint32_t DecodeFirstUtf8CodePoint(const std::string& text) {
  if (text.empty()) {
    return 0;
  }
  const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
  if (bytes[0] < 0x80) {
    return bytes[0];
  }
  if ((bytes[0] & 0xE0) == 0xC0 && text.size() >= 2) {
    return ((bytes[0] & 0x1F) << 6) | (bytes[1] & 0x3F);
  }
  if ((bytes[0] & 0xF0) == 0xE0 && text.size() >= 3) {
    return ((bytes[0] & 0x0F) << 12) | ((bytes[1] & 0x3F) << 6) |
           (bytes[2] & 0x3F);
  }
  if ((bytes[0] & 0xF8) == 0xF0 && text.size() >= 4) {
    return ((bytes[0] & 0x07) << 18) | ((bytes[1] & 0x3F) << 12) |
           ((bytes[2] & 0x3F) << 6) | (bytes[3] & 0x3F);
  }
  return 0;
}

int SlintKeyToWindowsVk(const std::string& text) {
  const uint32_t key = DecodeFirstUtf8CodePoint(text);
  if (const int vk = UsTypingKey(key).vk) return vk;
  if (key >= 0xF704 && key <= 0xF71B) {
    return 0x70 + static_cast<int>(key - 0xF704);
  }

  switch (key) {
    case 0x08:
      return 0x08;
    case 0x09:
    case 0x19:
      return 0x09;
    case 0x0A:
      return 0x0D;
    case 0x1B:
      return 0x1B;
    case 0x7F:
      return 0x2E;
    case 0x10:
      return 0xA0;
    case 0x15:
      return 0xA1;
#ifdef __APPLE__
    // Slint reports Command as Control and Control as Meta on macOS.
    // Match native capture before the per-session Ctrl/Command swap.
    case 0x11:
      return 0x5B;
    case 0x16:
      return 0x5C;
    case 0x17:
      return 0xA2;
    case 0x18:
      return 0xA3;
#else
    case 0x11:
      return 0xA2;
    case 0x16:
      return 0xA3;
    case 0x17:
      return 0x5B;
    case 0x18:
      return 0x5C;
#endif
    case 0x12:
      return 0xA4;
#if defined(__linux__) && !defined(__OHOS__)
    case 0xF749:  // Right Alt in the Linux Slint runtime.
#endif
    case 0x13:
      return 0xA5;
    case 0x14:
      return 0x14;
    case 0x20:
      return 0x20;
    case 0xF700:
      return 0x26;
    case 0xF701:
      return 0x28;
    case 0xF702:
      return 0x25;
    case 0xF703:
      return 0x27;
    case 0xF727:
      return 0x2D;
    case 0xF729:
      return 0x24;
    case 0xF72B:
      return 0x23;
    case 0xF72C:
      return 0x21;
    case 0xF72D:
      return 0x22;
    case 0xF72F:
      return 0x91;
    case 0xF730:
      return 0x13;
    case 0xF731:
      return 0x2C;
    case 0xF734:
      return 0xB2;
    case 0xF735:
      return 0x5D;
    case 0xF748:
      return 0xA6;
    default:
      return -1;
  }
}

struct WindowDragState {
  bool active = false;
  bool use_global_pointer = false;
  float pointer_start_x = 0;
  float pointer_start_y = 0;
  float last_local_x = 0;
  float last_local_y = 0;
  float global_to_physical_scale = 1;
  slint::PhysicalPosition window_start;
  slint::PhysicalPosition last_target;
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  std::unique_ptr<Display, decltype(&XCloseDisplay)> x11_display{nullptr,
                                                              XCloseDisplay};
  slint::Timer pointer_timer;
#endif

  bool ReadGlobalPointer(float* x, float* y) {
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
    const char* driver = SDL_GetCurrentVideoDriver();
    if (driver && std::strcmp(driver, "x11") == 0) {
      // Slint can dispatch motion before SDL pumps its XInput2 events, and
      // pointer warps do not emit raw motion at all. Query X11 directly so
      // dragging never depends on SDL's cached global pointer position.
      if (!x11_display) {
        x11_display.reset(XOpenDisplay(nullptr));
      }
      if (!x11_display) {
        return false;
      }
      ::Window root, child;
      int root_x, root_y, local_x, local_y;
      unsigned int buttons;
      if (!XQueryPointer(x11_display.get(), DefaultRootWindow(x11_display.get()),
                         &root, &child, &root_x, &root_y, &local_x, &local_y,
                         &buttons)) {
        return false;
      }
      *x = static_cast<float>(root_x);
      *y = static_cast<float>(root_y);
      return true;
    }
#endif
    SDL_GetGlobalMouseState(x, y);
    return true;
  }
};

bool CanUseGlobalPointerPosition() {
  const char* driver = SDL_GetCurrentVideoDriver();
  if (driver == nullptr) {
    return false;
  }
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  // Wayland deliberately does not expose global pointer coordinates or allow
  // clients to position top-level windows.
  return std::strcmp(driver, "wayland") != 0;
#else
  return true;
#endif
}

#ifndef __OHOS__
using ScreenPoint = std::pair<int, int>;

std::optional<ScreenPoint> RemoteFilePoint(gui_detail::RemoteSession& session, VideoPoint position) {
  std::lock_guard lock(session.remote_version_mutex_);
  const int index = session.selected_display_;
  if (index < 0 || index >= static_cast<int>(session.display_info_list_.size())) return {};
  const auto& d = session.display_info_list_[index];
  if (d.width <= 0 || d.height <= 0) return {};
  return ScreenPoint{d.left + std::clamp(static_cast<int>(position.x * d.width), 0, d.width - 1),
                     d.top + std::clamp(static_cast<int>(position.y * d.height), 0, d.height - 1)};
}

std::optional<ScreenPoint> LocalFilePoint(const slint::Window& window, float x, float y) {
  // Winit can deliver a captured release after CursorLeft with (-1, -1)
  // instead of a final CursorMoved. Never treat that sentinel as a folder.
#if defined(__APPLE__)
  int sx, sy;
  if (MacFileDragScreenPoint(window.appkit_view(), x, y, sx, sy)) return ScreenPoint{sx, sy};
#elif defined(_WIN32)
  POINT point{std::lround(x * window.scale_factor()), std::lround(y * window.scale_factor())};
  if ((x == -1 && y == -1) ? GetCursorPos(&point) : ClientToScreen(window.win32_hwnd(), &point))
    return ScreenPoint{point.x, point.y};
#elif defined(__linux__)
  if (window.wayland_surface()) return {};
  std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
  if (!display) return {};
  int sx, sy;
  ::Window child;
  if (x == -1 && y == -1) {
    ::Window root;
    int local_x, local_y;
    unsigned buttons;
    if (XQueryPointer(display.get(), DefaultRootWindow(display.get()), &root, &child,
                      &sx, &sy, &local_x, &local_y, &buttons)) return ScreenPoint{sx, sy};
    return {};
  }
  const auto active = ActiveX11StreamWindow(display.get(), window);
  if (active && XTranslateCoordinates(display.get(), active, DefaultRootWindow(display.get()),
      std::lround(x * window.scale_factor()), std::lround(y * window.scale_factor()), &sx, &sy, &child))
    return ScreenPoint{sx, sy};
#endif
  return {};
}

std::optional<VideoPoint> FileDropPosition(const slint::Window& window) {
  float x = 0, y = 0;
#if defined(_WIN32)
  POINT point{};
  if (!GetCursorPos(&point) || !ScreenToClient(window.win32_hwnd(), &point)) return {};
  x = point.x / window.scale_factor();
  y = point.y / window.scale_factor();
#elif defined(__APPLE__)
  if (!MacFileDropPosition(window.appkit_view(), x, y)) return {};
#elif defined(__linux__)
  if (window.wayland_surface()) return {};
  std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
  if (!display) return {};
  ::Window current = DefaultRootWindow(display.get()), root, child;
  int rx, ry, cx, cy;
  unsigned int buttons;
  for (;;) {
    if (!XQueryPointer(display.get(), current, &root, &child, &rx, &ry, &cx, &cy, &buttons))
      return {};
    if (X11GetWindowProcessId(display.get(), current) == static_cast<unsigned long>(getpid())) break;
    if (!child) return {};
    current = child;
  }
  x = cx / window.scale_factor();
  y = cy / window.scale_factor();
#else
  return {};
#endif
  return VideoPoint{x, y};
}
#endif

#if defined(_WIN32) || defined(__APPLE__)
auto StreamKeyboardTarget(const slint::Window& window) {
#if defined(_WIN32)
  return [hwnd = window.win32_hwnd()] {
    POINT point{};
    return hwnd && GetForegroundWindow() == hwnd && GetCursorPos(&point) &&
           GetAncestor(WindowFromPoint(point), GA_ROOT) == hwnd;
  };
#else
  return [view = window.appkit_view()] { return IsMacStreamKeyboardTarget(view); };
#endif
}
#endif

std::optional<VideoPoint> StreamPointerPosition(const slint::Window& window) {
#if defined(_WIN32)
  const HWND hwnd = window.win32_hwnd();
  POINT point{};
  if (!hwnd || GetForegroundWindow() != hwnd || !GetCursorPos(&point) ||
      !ScreenToClient(hwnd, &point)) return {};
  const float scale = window.scale_factor();
  return VideoPoint{point.x / scale, point.y / scale};
#elif defined(__APPLE__)
  VideoPoint point{};
  if (GetMacStreamPointerPosition(window.appkit_view(), point.x, point.y)) return point;
  return {};
#elif defined(__linux__) && !defined(__OHOS__)
  if (window.wayland_surface()) return {};
  std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
  const auto active = ActiveX11StreamWindow(display.get(), window);
  ::Window root, child;
  int root_x, root_y, client_x, client_y;
  unsigned int buttons;
  if (!active || !XQueryPointer(display.get(), active, &root, &child, &root_x, &root_y,
                               &client_x, &client_y, &buttons)) return {};
  const float scale = window.scale_factor();
  return VideoPoint{client_x / scale, client_y / scale};
#else
  return {};
#endif
}

// Place the native cursor in the stream's client area so Slint hit-tests its
// controls at the same position as the scaled video cursor. A video edge exit
// can also land outside the window if the destination is on a display.
bool PlaceStreamControlPointer(const slint::Window& window, float x, float y,
                               bool edge_exit = false) {
#if defined(_WIN32)
  const HWND hwnd = window.win32_hwnd();
  if (!hwnd || GetForegroundWindow() != hwnd) return false;
  RECT client{};
  POINT current{};
  if (!GetClientRect(hwnd, &client) || IsRectEmpty(&client) || !GetCursorPos(&current) ||
      GetAncestor(WindowFromPoint(current), GA_ROOT) != hwnd ||
      !ScreenToClient(hwnd, &current) || !PtInRect(&client, current)) return false;
  const float scale = window.scale_factor();
  POINT target{std::lround(x * scale), std::lround(y * scale)};
  if (!edge_exit) {
    target.x = std::clamp(target.x, client.left, client.right - 1);
    target.y = std::clamp(target.y, client.top, client.bottom - 1);
  }
  if (!ClientToScreen(hwnd, &target)) return false;
  const bool valid_target = edge_exit ? MonitorFromPoint(target, MONITOR_DEFAULTTONULL) != nullptr
                                     : GetAncestor(WindowFromPoint(target), GA_ROOT) == hwnd;
  return valid_target && SetCursorPos(target.x, target.y) && GetCursorPos(&current) &&
         current.x == target.x && current.y == target.y;
#elif defined(__APPLE__)
  return edge_exit ? PlaceMacStreamEdgePointer(window.appkit_view(), x, y)
                   : PlaceMacStreamControlPointer(window.appkit_view(), x, y);
#elif defined(__linux__) && !defined(__OHOS__)
  if (window.wayland_surface()) return false;
  std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
  const auto active = ActiveX11StreamWindow(display.get(), window);
  if (!active) return false;
  const auto size = window.size();
  if (!size.width || !size.height) return false;
  const float scale = window.scale_factor();
  int px = std::lround(x * scale);
  int py = std::lround(y * scale);
  if (edge_exit) {
    const auto screen_root = DefaultRootWindow(display.get());
    int screen_x, screen_y;
    ::Window child;
    if (!XTranslateCoordinates(display.get(), active, screen_root, px, py,
                               &screen_x, &screen_y, &child) ||
        !X11PointOnDisplay(display.get(), screen_root, screen_x, screen_y)) return false;
    XWarpPointer(display.get(), active, screen_root, 0, 0, 0, 0, screen_x, screen_y);
  } else {
    px = std::clamp(px, 0, static_cast<int>(size.width) - 1);
    py = std::clamp(py, 0, static_cast<int>(size.height) - 1);
    XWarpPointer(display.get(), active, active, 0, 0, 0, 0, px, py);
  }
  ::Window root, child;
  int root_x, root_y, client_x, client_y;
  unsigned int buttons;
  return XQueryPointer(display.get(), active, &root, &child, &root_x, &root_y,
                       &client_x, &client_y, &buttons) && client_x == px && client_y == py;
#else
  return false;
#endif
}

constexpr int kStreamTitlebarLogicalHeight = 32;

SDL_DisplayID DisplayForSlintWindow(const slint::Window& window) {
  const auto position = window.position();
  const auto size = window.size();
#if defined(__APPLE__)
  const float scale = std::max(window.scale_factor(), 0.01f);
  const SDL_Point center{
      static_cast<int>(
          std::lround(position.x / scale + size.width / (2.0f * scale))),
      static_cast<int>(
          std::lround(position.y / scale + size.height / (2.0f * scale)))};
#else
  const SDL_Point center{
      position.x + static_cast<int>(size.width / 2),
      position.y + static_cast<int>(size.height / 2)};
#endif
  const SDL_DisplayID display = SDL_GetDisplayForPoint(&center);
  return display != 0 ? display : SDL_GetPrimaryDisplay();
}

#if !defined(__APPLE__)
window_geometry::PhysicalSize PhysicalWindowSize(const slint::Window& window,
                                                 float logical_width,
                                                 float logical_height) {
  const auto size = window.size();
  if (size.width > 0 && size.height > 0) {
    return {static_cast<int>(size.width), static_cast<int>(size.height)};
  }

  const float scale = std::max(window.scale_factor(), 0.01f);
  return {std::max(1, static_cast<int>(std::lround(logical_width * scale))),
          std::max(1, static_cast<int>(std::lround(logical_height * scale)))};
}

window_geometry::PhysicalRect PhysicalDisplayBounds(const SDL_Rect& bounds) {
  return {bounds.x, bounds.y, bounds.w, bounds.h};
}
#endif

bool PositionWindowAtCenter(slint::Window& window, const slint::Window& anchor,
                            float logical_width, float logical_height) {
#if defined(_WIN32)
  if (PositionWindowsStreamWindow(window, anchor, logical_width, logical_height)) return true;
#endif
  if (!CanUseGlobalPointerPosition()) {
    return false;
  }

  const SDL_DisplayID display = DisplayForSlintWindow(anchor);
  SDL_Rect usable_bounds{};
  if (display == 0 || !SDL_GetDisplayUsableBounds(display, &usable_bounds)) {
    LOG_WARN("Unable to obtain usable display bounds for stream window: {}",
             SDL_GetError());
    return false;
  }

#if defined(__APPLE__)
  const float target_x =
      static_cast<float>(usable_bounds.x) +
      std::max(0.0f, (usable_bounds.w - logical_width) / 2.0f);
  const float target_y =
      static_cast<float>(usable_bounds.y) +
      std::max(0.0f, (usable_bounds.h - logical_height) / 2.0f);
  window.set_position(
      slint::LogicalPosition(slint::Point<float>{target_x, target_y}));
#else
  const auto target = window_geometry::CenteredPosition(
      PhysicalDisplayBounds(usable_bounds),
      PhysicalWindowSize(window, logical_width, logical_height));
  window.set_position(slint::PhysicalPosition(
      slint::Point<int32_t>{target.x, target.y}));
#endif
  return true;
}

template <typename WindowHandle>
void DragWindow(WindowHandle& component, int phase, float mouse_x,
                float mouse_y, WindowDragState& state) {
  if (phase == 1) {
#if defined(__APPLE__)
    // Let AppKit run the native move loop. This preserves macOS window
    // snapping, Spaces, multi-display, and high-DPI behavior without manually
    // updating the window position for every pointer event.
    if (!StartNativeWindowDrag()) {
      LOG_WARN("Unable to start native macOS window drag");
    }
    state.active = false;
    return;
#endif
    auto& window = component->window();
    state.active = true;
    state.last_local_x = mouse_x;
    state.last_local_y = mouse_y;
    state.window_start = window.position();
    state.last_target = state.window_start;
    state.use_global_pointer =
        CanUseGlobalPointerPosition() &&
        state.ReadGlobalPointer(&state.pointer_start_x, &state.pointer_start_y);
    if (state.use_global_pointer) {
#if defined(__APPLE__)
      // Cocoa reports global pointer positions in logical screen points,
      // while Slint/winit accepts physical window positions.
      state.global_to_physical_scale = window.scale_factor();
#else
      state.global_to_physical_scale = 1.0f;
#endif
    }
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
    if (state.use_global_pointer && state.x11_display) {
      // Moving the window can leave consecutive pointer events at identical
      // local coordinates, so Slint need not emit another TouchArea::moved.
      // Follow the global pointer throughout the drag, including those moves.
      state.pointer_timer.start(
          slint::TimerMode::Repeated, std::chrono::milliseconds(16),
          [weak = slint::ComponentWeakHandle(component), &state] {
            if (auto window = weak.lock()) {
              DragWindow(*window, 2, 0, 0, state);
            } else {
              state.active = false;
              state.pointer_timer.stop();
            }
          });
    }
#endif
    return;
  }
  if (phase == 0) {
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
    state.pointer_timer.stop();
    if (state.use_global_pointer && state.x11_display) {
      DragWindow(component, 2, mouse_x, mouse_y, state);
    }
#endif
    state.active = false;
    return;
  }
  if (!state.active || phase != 2) {
    return;
  }

  auto& window = component->window();
  if (state.use_global_pointer) {
    float pointer_x = 0;
    float pointer_y = 0;
    if (!state.ReadGlobalPointer(&pointer_x, &pointer_y)) {
      return;
    }
    const int delta_x = static_cast<int>(std::lround(
        (pointer_x - state.pointer_start_x) * state.global_to_physical_scale));
    const int delta_y = static_cast<int>(std::lround(
        (pointer_y - state.pointer_start_y) * state.global_to_physical_scale));
    const slint::PhysicalPosition target(slint::Point<int32_t>{
        state.window_start.x + delta_x, state.window_start.y + delta_y});
    if (target.x != state.last_target.x || target.y != state.last_target.y) {
      window.set_position(target);
      state.last_target = target;
    }
    return;
  }

  // Retain the previous behavior for backends without global pointer access.
  const float scale = window.scale_factor();
  const auto position = window.position();
  const int delta_x =
      static_cast<int>(std::lround((mouse_x - state.last_local_x) * scale));
  const int delta_y =
      static_cast<int>(std::lround((mouse_y - state.last_local_y) * scale));
  if (delta_x != 0 || delta_y != 0) {
    window.set_position(slint::PhysicalPosition(
        slint::Point<int32_t>{position.x + delta_x, position.y + delta_y}));
  }
  state.last_local_x = mouse_x;
  state.last_local_y = mouse_y;
}

struct CursorTexture {
  std::weak_ptr<const CapturedCursorImage> pixels;
  slint::Image image;
  float bitmap_scale = 1.f;
};

CursorTexture MakeCursorTexture(const std::shared_ptr<const CapturedCursorImage>& bitmap) {
  slint::SharedPixelBuffer<slint::Rgba8Pixel> pixels(bitmap->width, bitmap->height);
  std::memcpy(pixels.begin(), bitmap->rgba.data(), bitmap->rgba.size());
  constexpr float kVisibleEdge = 21.f;  // Logical height of the fallback arrow.
  return {bitmap, slint::Image(std::move(pixels)), 1.f / CursorPixelsPerLogicalUnit(*bitmap, kVisibleEdge)};
}

void* NativeCursorWindow([[maybe_unused]] slint::Window& window) {
#if defined(__APPLE__)
  return window.appkit_view();
#elif defined(_WIN32)
  return window.win32_hwnd();
#else
  return nullptr;
#endif
}

template <class Window>
void SyncWindowCursor(Window& window, void* handle, const CapturedCursorImage* bitmap, uint64_t id) {
  if (!handle) return;
  NativeCursorSpec spec;
  if (window->get_native_cursor_wants_transparent()) {
    spec.mode = NativeCursorMode::Transparent;
  } else if (window->get_native_cursor_wants_bitmap() && bitmap) {
    spec.mode = NativeCursorMode::Bitmap;
    spec.image_id = id;
    spec.bitmap = bitmap;
    spec.scale = window->get_remote_cursor_bitmap_scale();
  }
  if (spec.mode != NativeCursorMode::System) {
    const auto bounds = window->get_remote_cursor_frame();
    spec.bounds = {bounds.x, bounds.y, bounds.width, bounds.height};
  }
  const auto mode = ApplyNativeStreamCursor(handle, spec);
  window->set_native_cursor_active(mode == NativeCursorMode::Bitmap);
  window->set_native_cursor_transparent(mode == NativeCursorMode::Transparent);
}

}  // namespace

  struct AiContinueWaiter {
    std::mutex mutex;
    std::condition_variable cv;
    bool decided = false;
    bool should_continue = false;
  };

  struct TerminalInboxMessage {
    uint64_t id = 0;
    std::string from_tab_id;
    std::string from_title;
    std::string body;
    bool read = false;
  };

  struct TerminalTabSession {
    std::string id;
    std::string title;
    std::string user_override;
    int port_override = 0;
    std::shared_ptr<SshTerminalSession> session =
        std::make_shared<SshTerminalSession>();
    bool ai_control = false;
    bool ai_handover_requested = false;
    std::string ai_handover_reason;
    std::vector<AiChatMessage> ai_history;
    bool ai_busy = false;
    std::string ai_status_text;
    bool ai_continue_prompt_open = false;
    std::string ai_continue_prompt_text;
    std::string ai_draft_text;
    std::shared_ptr<std::atomic<bool>> ai_cancel =
        std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<AiContinueWaiter> ai_continue_waiter;
    std::thread ai_worker;
    std::atomic<bool> worker_finished{false};
    std::string ai_focus_tab_id;

    mutable std::mutex inbox_mutex;
    std::vector<TerminalInboxMessage> inbox;
    uint64_t next_inbox_seq = 1;
  };

struct GuiApplication::StreamView {
  explicit StreamView(std::shared_ptr<RemoteSession> props)
      : session(std::move(props)), renderer(CreateVideoRenderer()),
        presenter(renderer, session->remote_id_) {}

  std::shared_ptr<RemoteSession> session;
  std::shared_ptr<VideoRenderer> renderer;
  SlintVideoPresenter<> presenter;
  std::shared_ptr<slint::VectorModel<slint::SharedString>> display_model =
      std::make_shared<slint::VectorModel<slint::SharedString>>();
  std::shared_ptr<slint::VectorModel<slint::SharedString>> display_tab_model =
      std::make_shared<slint::VectorModel<slint::SharedString>>();
  std::shared_ptr<slint::VectorModel<slint::SharedString>> resolution_model =
      std::make_shared<slint::VectorModel<slint::SharedString>>();
  DisplayResolutionInfo resolution_choices;
  struct DisplayWindow {
    explicit DisplayWindow(std::shared_ptr<gui_detail::DisplayWindowFrame> frame)
        : frame(std::move(frame)), presenter(this->frame->renderer, this->frame->stream) {
      presenter.PrepareWindow(window, [weak = std::weak_ptr(this->frame)] {
        if (auto frame = weak.lock()) frame->MarkDirty();
      });
    }
    slint::ComponentHandle<ui::DisplayWindow> window = ui::DisplayWindow::create();
    std::shared_ptr<gui_detail::DisplayWindowFrame> frame;
    gui_detail::DisplayWindowFrame::Presenter presenter;
    FirstFrameRetry first_frame_retry;
    FirstFrameRetry::Clock::time_point visible_since = FirstFrameRetry::Clock::now();
#if defined(__APPLE__)
    bool titlebar_ready = false;
#elif defined(__linux__) && !defined(__OHOS__)
    WindowDragState drag;
#endif
    std::weak_ptr<const CapturedCursorImage> cursor_pixels;
    void* native_cursor_window = nullptr;
    void DetachCursor() {
      if (auto* handle = std::exchange(native_cursor_window, nullptr)) ClearNativeStreamCursor(handle);
    }
    void Hide() {
      frame->visible = false;
      presenter.Detach();
      DetachCursor();
      window->hide();
    }
  };
  std::map<int, DisplayWindow> display_windows;
  bool HasVisibleVideo() const {
    return Visible() || std::any_of(display_windows.begin(), display_windows.end(),
        [](const auto& entry) { return entry.second.frame->visible.load(); });
  }
  std::vector<int> tab_displays;  // Visible tab index to negotiated display slot.
  std::optional<std::pair<int, int>> detach_after_switch;  // Detached slot and replacement.
  std::vector<int> subscribed_displays;
  std::chrono::steady_clock::time_point retry_display_subscription{};

  CursorImageCache<CursorTexture> cursor_textures;
  std::weak_ptr<const CapturedCursorImage> stream_cursor_pixels;
  std::shared_ptr<const CapturedCursorImage> native_cursor_bitmap;
  uint64_t native_cursor_image_id = 0;
  void* native_cursor_window = nullptr;
  std::optional<int> confirmed_frame_rate;
  std::shared_ptr<slint::VectorModel<ui::NetworkStatsRow>> stats_model =
      std::make_shared<slint::VectorModel<ui::NetworkStatsRow>>();
  std::shared_ptr<slint::VectorModel<ui::BrowserBookmarkItem>> bookmark_model =
      std::make_shared<slint::VectorModel<ui::BrowserBookmarkItem>>();
  std::shared_ptr<slint::VectorModel<slint::SharedString>> terminal_option_model =
      std::make_shared<slint::VectorModel<slint::SharedString>>();
  std::shared_ptr<slint::VectorModel<slint::SharedString>> browser_option_model =
      std::make_shared<slint::VectorModel<slint::SharedString>>();
  std::shared_ptr<slint::VectorModel<slint::SharedString>> ai_model_option_model =
      std::make_shared<slint::VectorModel<slint::SharedString>>();
  std::shared_ptr<slint::VectorModel<ui::AiChatItem>> ai_messages_model =
      std::make_shared<slint::VectorModel<ui::AiChatItem>>();
  std::vector<ExternalAppOption> detected_terminals;
  std::vector<ExternalAppOption> detected_browsers;
  std::vector<std::string> ai_available_models;
  uint64_t ai_model_fetch_gen = 0;
  std::vector<std::string> ai_available_live_models;
  std::vector<AiChatMessage> ai_history;
  ConfigCenter::AiLlmConfig ai_draft_config;
  std::shared_ptr<std::atomic<bool>> ai_cancel =
      std::make_shared<std::atomic<bool>>(false);
  using AiContinueWaiter = crossdesk::AiContinueWaiter;
  std::shared_ptr<AiContinueWaiter> ai_continue_waiter;
  std::thread ai_worker;
  int ai_last_screenshot_width = 0;
  int ai_last_screenshot_height = 0;
  bool last_ai_sidebar_open = false;
  uint64_t chat_generation = 0;
  uint64_t chat_read = 0;
  uint64_t chat_revision = 0;
  std::shared_ptr<slint::VectorModel<ui::StreamChatItem>> chat_messages =
      std::make_shared<slint::VectorModel<ui::StreamChatItem>>();
  std::optional<slint::ComponentHandle<ui::StreamToolsSettingsWindow>>
      tools_settings_window;
  std::optional<slint::ComponentHandle<ui::StreamTerminalWindow>> terminal_window;
  std::shared_ptr<slint::VectorModel<ui::TerminalSpanItem>> terminal_spans_model =
      std::make_shared<slint::VectorModel<ui::TerminalSpanItem>>();
  std::shared_ptr<slint::VectorModel<ui::TerminalTabItem>> terminal_tabs_model =
      std::make_shared<slint::VectorModel<ui::TerminalTabItem>>();
  std::shared_ptr<slint::VectorModel<ui::AiChatItem>> terminal_ai_messages_model =
      std::make_shared<slint::VectorModel<ui::AiChatItem>>();
  std::vector<std::shared_ptr<TerminalTabSession>> terminal_tabs;
  std::vector<std::shared_ptr<TerminalTabSession>> retiring_terminal_tabs;
  std::string human_active_terminal_tab_id;
  std::string stream_ai_focus_tab_id;
  uint64_t next_terminal_tab_seq = 1;
  uint64_t terminal_last_revision = 0;
  bool terminal_last_running = false;
  std::string terminal_last_rendered_tab_id;
  std::string terminal_ai_tab_id;
  WindowDragState drag;
#ifndef __OHOS__
  struct FileDrag {
    ScreenPoint origin;
    VideoPoint press;
    bool requested = false, outside = false, handed_off = false;
    std::optional<std::vector<std::string>> paths;
    FileBrowser::DropTarget drop_target;
    std::chrono::steady_clock::time_point release_deadline;
  };
  std::shared_ptr<FileDrag> file_drag;
#endif
  RelativeMouseMotion game_motion;
  enum class SensitivityCapture { Ready, Active, Unavailable, Handoff, HandoffInside, WarpedEdge };
  SensitivityCapture sensitivity_capture = SensitivityCapture::Ready;
  std::optional<VideoEdge> sensitivity_exit_edge;
  PointerMotion sensitivity_motion;
  std::string endpoint;
  unsigned endpoint_window_number = 1;
  ConfigCenter::StreamWindowSize normal_size{1280, 720};
  int position_attempts = 2;
#if defined(_WIN32)
  WindowsStreamFullscreen windows_fullscreen;
  WindowsFileDrop windows_file_drop;
#endif
#if defined(__APPLE__)
  int chrome_attempts = 30;
  bool titlebar_toolbar_attached = false;
  bool terminal_mac_chrome_configured = false;
  std::vector<slint::SharedString> titlebar_labels;
  std::vector<slint::SharedString> titlebar_full_names;
  slint::SharedString titlebar_open_label;
  slint::SharedString titlebar_open_help;
  bool titlebar_can_open = false;
  int titlebar_selection = -1;
#endif
  std::future<std::shared_ptr<unlock::SavedPassword>> unlock_lookup;
  std::string lookup_nonce;
  std::future<bool> unlock_saved;
  bool was_visible = false;
  bool suppress_desktop_show = false;
  slint::ComponentHandle<ui::StreamWindow> window = ui::StreamWindow::create();

  bool Visible() const {
    return window->window().is_visible() && !window->window().is_minimized();
  }

  enum class PrivacyAction { Toggle, Relock, Restore };
  void SendPrivacy(PrivacyAction request) {
    const bool relock = request == PrivacyAction::Relock;
    const auto& props = session;
    if (!props->peer_ || props->closing_ || props->view_only_ ||
        (!relock && !props->control_mouse_) ||
        props->connection_status_.load() != MiniRtcConnectionConnected) return;
    RemoteAction action{};
    action.type = ControlType::privacy_command;
    {
      std::lock_guard lock(props->privacy_status_mutex_);
      const auto& status = props->privacy_status_;
      auto& command = props->privacy_request_;
      const uint64_t now = SDL_GetTicks();
      const auto controls = GetPrivacyControlState(
          status, props->privacy_status_received_, command.pending,
          now - props->privacy_status_tick_, now - command.tick);
      if (!props->privacy_desktop_available_ ||
          !(relock ? controls.can_lock : controls.can_toggle)) return;
      // A host update can race the UI tick. Restoration must never toggle an
      // already active screen off or override a local unlock.
      if (request == PrivacyAction::Restore &&
          (!props->privacy_restore_pending_ || !controls.can_restore ||
           props->privacy_unlock_notice_ || props->wall_managed_)) return;
      props->privacy_restore_pending_ = false;
      action.pc.flag = relock ? PrivacyCommandFlag::lock
          : controls.active ? PrivacyCommandFlag::disable : PrivacyCommandFlag::enable;
      action.pc.block_local_input = true;
      command = {true, now, status.revision, std::nullopt};
      if (request == PrivacyAction::Toggle) command.preference = !controls.active;
    }
    const auto message = action.to_json();
    if (MiniRtcSendReliableDataFrame(props->peer_, message.data(), message.size(),
                                    props->control_data_label_.c_str()) != 0) {
      std::lock_guard lock(props->privacy_status_mutex_);
      props->privacy_request_ = {};
      if (!relock) props->privacy_status_received_ = false;
      LOG_WARN("Privacy command send failed");
    }
  }

  bool Fullscreen() const {
#if defined(__APPLE__)
    return IsStreamWindowFullscreen(window->window().appkit_view());
#else
    return window->window().is_fullscreen();
#endif
  }

  static std::pair<bool, bool> ApplyMacWindowState(const ui::StreamWindow& stream) {
    const auto& native = stream.window();
#if defined(__APPLE__)
    const bool fullscreen = IsStreamWindowFullscreen(native.appkit_view());
    const bool maximized = !fullscreen && native.is_maximized();
    stream.set_immersive_fullscreen(fullscreen && IsMacStreamImmersiveFullscreen(native.appkit_view()));
#else
    const bool fullscreen = native.is_fullscreen();
    const bool maximized = native.is_maximized();
#endif
    stream.set_fullscreen_enabled(fullscreen);
    stream.set_window_maximized(maximized);
    return {fullscreen, maximized};
  }

  void ObserveWindowState() {
    const auto& native = window->window();
#if defined(__APPLE__)
    if (IsStreamWindowFullscreenTransitioning(native.appkit_view())) return;
    const auto [fullscreen, maximized] = ApplyMacWindowState(*window);
#else
    const bool fullscreen = Fullscreen();
    const bool maximized = native.is_maximized();
#endif
#if defined(_WIN32)
    if (window->get_windows_titlebar() && native.win32_hwnd() &&
        !ConfigureWindowsStreamTitlebar(window))
      window->set_windows_titlebar(false);
    if (!window->get_windows_titlebar()) ConfigureWindowsNativeTitlebar(window);
    window->set_fullscreen_top_padding(
        windows_fullscreen.Update(native.win32_hwnd(), fullscreen));
#endif
#if !defined(__APPLE__)
    window->set_fullscreen_enabled(fullscreen);
    window->set_window_maximized(maximized);
#endif
    if (position_attempts > 0 || !Visible() || fullscreen || maximized) return;
    const auto size = native.size();
    const float scale = native.scale_factor();
    if (!(scale > 0)) return;
    // Save logical client dimensions so moving between displays with different
    // backing scales does not change the apparent size on the next connection.
    const int width = std::lround(size.width / scale);
    const int height = std::lround(size.height / scale);
    if (width >= 640 && height >= 360) normal_size = {width, height};
  }

  void SaveSize(ConfigCenter& config) {
    if (position_attempts > 0) return;  // The window closed before its first show.
    ObserveWindowState();
    if (config.SetStreamWindowSize(session->device_preference_key_, normal_size) != 0)
      LOG_WARN("Could not save control window size");
  }

  void UpdateNativeCursorWindow() {
    if constexpr (!kHasNativeStreamCursor) return;
    void* handle = Visible() ? NativeCursorWindow(window->window()) : nullptr;
    if (native_cursor_window != handle) {
      DetachNativeCursor();
      native_cursor_window = handle;
    }
  }

  void SyncNativeCursor() {
    SyncWindowCursor(window, native_cursor_window, native_cursor_bitmap.get(), native_cursor_image_id);
  }

  std::optional<VideoBounds> VideoFrame() const {
    if (!window->get_has_frame()) return std::nullopt;
    const auto frame = window->get_video_frame();
    if (!(frame.width > 0 && frame.height > 0)) return std::nullopt;
    return VideoBounds{frame.x, frame.y, frame.x + frame.width, frame.y + frame.height};
  }

  bool WaitingForSensitivityReentry() const {
    return sensitivity_capture == SensitivityCapture::Handoff ||
           sensitivity_capture == SensitivityCapture::HandoffInside ||
           sensitivity_capture == SensitivityCapture::WarpedEdge;
  }

  void DetachNativeCursor() {
    if (auto* handle = std::exchange(native_cursor_window, nullptr))
      ClearNativeStreamCursor(handle);
    window->set_native_cursor_active(false);
    window->set_native_cursor_transparent(false);
  }

  ~StreamView() {
    if (ai_cancel) ai_cancel->store(true);
    if (ai_continue_waiter) {
      std::lock_guard lock(ai_continue_waiter->mutex);
      ai_continue_waiter->decided = true;
      ai_continue_waiter->should_continue = false;
      ai_continue_waiter->cv.notify_all();
    }
    if (ai_worker.joinable()) ai_worker.join();
    auto stop_tab = [](const std::shared_ptr<TerminalTabSession>& tab) {
      if (!tab) return;
      if (tab->ai_cancel) tab->ai_cancel->store(true);
      if (tab->ai_continue_waiter) {
        std::lock_guard lock(tab->ai_continue_waiter->mutex);
        tab->ai_continue_waiter->decided = true;
        tab->ai_continue_waiter->should_continue = false;
        tab->ai_continue_waiter->cv.notify_all();
      }
      if (tab->ai_worker.joinable()) tab->ai_worker.join();
      if (tab->session) {
        tab->session->SetOnOutputCallback(nullptr);
        tab->session->Stop();
      }
    };
    for (const auto& tab : terminal_tabs) stop_tab(tab);
    for (const auto& tab : retiring_terminal_tabs) stop_tab(tab);
    if (terminal_window) (*terminal_window)->hide();
    if (tools_settings_window) (*tools_settings_window)->hide();
#if defined(__APPLE__)
    if (titlebar_toolbar_attached) {
      DetachMacStreamTitlebarToolbar(window->window().appkit_view());
      titlebar_toolbar_attached = false;
    }
#endif
#ifndef __OHOS__
    if (sensitivity_capture == SensitivityCapture::Active)
      window->window().set_relative_mouse_capture(false);
#endif
    for (auto& [_, display] : display_windows) display.Hide();
    session->display_windows_.Reset();
    DetachNativeCursor();
    session->SetVideoRenderer(nullptr);
#if defined(__APPLE__)
    ReleaseMacStreamFullscreenPresentation(window->window().appkit_view());
#endif
    presenter.Detach();
    window->hide();
  }
};

struct GuiApplication::SlintUi {
  slint::Timer pointer_timer;
  std::optional<RemoteAction> pending_move;
  std::weak_ptr<RemoteSession> move_session;
  std::chrono::steady_clock::time_point next_pointer_send{};
#if _WIN32
  SessionEndObserver session_end;
  WindowsStreamFullscreen wall_fullscreen;
#endif
  gallery::Workspace gallery;
  std::filesystem::path gallery_path;
  std::vector<std::string> gallery_ids;
  std::set<std::string> gallery_hidden_active_ids;
  std::shared_ptr<std::atomic<bool>> alive =
      std::make_shared<std::atomic<bool>>(true);
  std::unordered_map<std::string, std::vector<std::string>> ai_cached_models;
  std::vector<std::string> ai_cached_live_models;
  struct GroupEditor {
    std::string id;
    std::shared_ptr<slint::VectorModel<ui::DeviceGroupOption>> options =
        std::make_shared<slint::VectorModel<ui::DeviceGroupOption>>();
  };
  GroupEditor group_editors[2];
  // Snapshot while the import picker is open; never includes credentials.
  std::shared_ptr<slint::VectorModel<ui::GalleryRecentDevice>> gallery_recent_model =
      std::make_shared<slint::VectorModel<ui::GalleryRecentDevice>>();
  std::string gallery_focus, gallery_auth_id, gallery_requested_auth,
      gallery_control_id;
  std::chrono::steady_clock::time_point gallery_synced{};
  std::chrono::steady_clock::time_point gallery_network_synced{};
  std::shared_ptr<slint::VectorModel<ui::GalleryNetworkDevice>> gallery_network_model =
      std::make_shared<slint::VectorModel<ui::GalleryNetworkDevice>>();
  gallery::WindowState connection_window, gallery_window;
  gallery::FullscreenTransition gallery_transition;
  int restore_ticks[2] = {};
  bool gallery_shown = false;
  std::optional<slint::PhysicalSize> observed_gallery_size;
  struct Preview {
    std::weak_ptr<RemoteSession> session;
    uint64_t sequence = 0;
    slint::Image image;
    CursorTexture cursor;

    void UpdateCursor(RemoteSession& props, int display, bool use_remote_cursor, ui::GalleryTile& tile) {
      const int legacy = props.legacy_display_input_.Target();
      if (display < 0 || display != props.selected_display_ || (legacy >= 0 && legacy != display)) return;
      CursorState state{};
      std::shared_ptr<const CapturedCursorImage> bitmap;
      {
        std::lock_guard lock(props.remote_cursor_state_mutex_);
        if (!props.remote_cursor_state_received_) return;
        state = props.remote_cursor_state_;
        if (use_remote_cursor && state.image_id) {
          if (const auto* image = props.cursor_images_.Find(state.image_id)) bitmap = *image;
        }
      }
      const auto position = HostCursorPositionFor(state, bool(bitmap));
      if (position.display_id != display) return;
      tile.host_cursor.valid = true;
      tile.host_cursor.x = position.x;
      tile.host_cursor.y = position.y;
      tile.cursor_shape = use_remote_cursor ? static_cast<int>(state.shape) : 0;
      if (!bitmap) return;
      if (cursor.pixels.lock() != bitmap) cursor = MakeCursorTexture(bitmap);
      tile.cursor_image = cursor.image;
      tile.cursor_scale = cursor.bitmap_scale;
      tile.cursor_hotspot_x = bitmap->hotspot_x;
      tile.cursor_hotspot_y = bitmap->hotspot_y;
    }
  };
  std::unordered_map<std::string, Preview> gallery_previews;
  struct PendingPreview {
    std::shared_ptr<RemoteSession> props;
    PreviewSubscription demand;
    bool needs_sync = false;
    bool primary_visible = false;
    bool primary_presented = false;
  };
  std::vector<PendingPreview> gallery_pending_previews;
  std::vector<gallery::PreviewBandwidthDemand> gallery_bandwidth_demands;
  gallery::PreviewBandwidthAllocator gallery_bandwidth_allocator;
  struct BatchOperation {
    std::string id, action, file;
    // Only explicit add-device requests carry credentials; never persisted.
    std::optional<std::string> password;
    bool remember_password = false;
    enum class State { Queued, Running, AwaitingPassword, Finished };
    State state = State::Queued;
    uint32_t file_id = 0;
    std::weak_ptr<RemoteSession> session;
    std::chrono::steady_clock::time_point started{};
  };
  // Transient concurrency control only; completed operations are discarded.
  std::vector<BatchOperation> batch_operations;
  std::string saved_window_signature;
  std::chrono::steady_clock::time_point window_saved{};
  std::shared_ptr<slint::VectorModel<ui::GalleryTile>> gallery_model =
      std::make_shared<slint::VectorModel<ui::GalleryTile>>();
  std::shared_ptr<slint::VectorModel<ui::GalleryActionDevice>> gallery_selected_model =
      std::make_shared<slint::VectorModel<ui::GalleryActionDevice>>();
  std::shared_ptr<slint::VectorModel<ui::SupportQueueItem>> support_queue_model =
      std::make_shared<slint::VectorModel<ui::SupportQueueItem>>();
  std::mutex support_identity_mutex;
  SupportHostIdentity support_identity_snapshot;
  int input_display = -1;  // Detached window owning input, or -1 for the main view.
  int pointer_display = -1;  // Target of the last sent position, also used for forced button-up.
  int PointerDisplay(const RemoteSession& session) const {
    if (!session.display_input_supported_) return -1;
    if (input_display >= 0 || !gallery_control_id.empty() ||
        !session.display_windows_.RoutesByDisplay())
      return input_display;
    const int selected = session.selected_display_.load();
    return selected < kMaxResolutionDisplays ? selected : -1;
  }
  float pointer_x = 0, pointer_y = 0;
  std::set<int> pressed_mouse_buttons;
  PointerMotion pointer_motion;
  uint64_t announcement_version = UINT64_MAX;
  std::string announcement_selected_id, announcement_selected_revision;
  std::future<std::optional<std::vector<ForkUpdateMessage>>>
      fork_updates_pending;
  std::vector<ForkUpdateMessage> fork_updates_items;
  std::unordered_set<std::string> fork_updates_read_ids;
  bool fork_updates_loaded = false;
  bool fork_updates_failed = false;
  bool fork_updates_loading = false;
  std::string fork_update_selected_id;
  struct PendingGatewayConnect {
    std::string remote_id;
    int mode = 0;
    bool view_only = false;
    Thumbnail::GatewayTarget stored_gateway;
    std::filesystem::path source_history_directory;
  };
  std::optional<PendingGatewayConnect> pending_gateway_connect;
  // Share the window shell and dialogs, but keep each component's UI state and
  // native window independent. Only the wall instance ever uses gallery mode.
  slint::ComponentHandle<ui::MainWindow> main = ui::MainWindow::create();
  slint::ComponentHandle<ui::MainWindow> wall = ui::MainWindow::create();
  auto& Window(bool gallery) { return gallery ? wall : main; }
  std::shared_ptr<slint::VectorModel<ui::ReleaseNoteBlock>>
      release_note_blocks_model =
          std::make_shared<slint::VectorModel<ui::ReleaseNoteBlock>>();
  std::string confirming_update;
  std::map<std::string, StreamView> streams;
  bool releasing_input = false;
  bool gallery_video_focused = false;
  bool gallery_previous_mouse_control = false;
  std::shared_ptr<slint::VectorModel<ui::RecentConnection>> recent_model =
      std::make_shared<slint::VectorModel<ui::RecentConnection>>();
  struct TransferNotification {
    std::chrono::steady_clock::time_point completed_at{};
    RemoteSession::FileTransferInfo info;
    transfer_notification::Presentation presentation;
  };
  std::map<uint32_t, TransferNotification> transfer_notifications;
  std::optional<slint::ComponentHandle<ui::FileTransferNotification>> transfer_window;
  std::vector<uint32_t> visible_transfer_ids;
  std::string transfer_details_peer;
  std::chrono::steady_clock::time_point next_transfer_sync{};
  bool transfers_pending = false;
  std::shared_ptr<slint::VectorModel<ui::SupportAiMessage>> support_ai_messages =
      std::make_shared<slint::VectorModel<ui::SupportAiMessage>>();
    std::optional<slint::ComponentHandle<ui::HostVoiceWindow>> host_voice_window;
  std::optional<slint::ComponentHandle<ui::ClipboardFileNotification>> clipboard_notification;
  uint64_t clipboard_notification_id = 0;
  SDL_DisplayID clipboard_notification_display = 0;
  std::map<std::string, std::unique_ptr<FileBrowserWindow>> file_browsers;
  SDL_DisplayID transfer_display = 0;
  std::shared_ptr<slint::VectorModel<ui::ControllerEntry>> controller_model =
      std::make_shared<slint::VectorModel<ui::ControllerEntry>>();
  std::vector<std::string> controller_ids;
  std::optional<slint::ComponentHandle<ui::HostHelpSidebar>> host_help_sidebar;
  struct HostChatPeer {
    std::string id;
    uint64_t generation = 0;
    uint64_t read = 0;
    uint64_t received = 0;
  };
  std::vector<HostChatPeer> host_chat_peers;
  std::optional<HostChatPeer> host_chat_selection;
  uint64_t host_chat_revision = 0;
  std::shared_ptr<slint::VectorModel<slint::SharedString>> host_chat_labels =
      std::make_shared<slint::VectorModel<slint::SharedString>>();
  std::shared_ptr<slint::VectorModel<ui::StreamChatItem>> host_chat_messages =
      std::make_shared<slint::VectorModel<ui::StreamChatItem>>();
  std::shared_ptr<slint::VectorModel<ui::SupportAiMessage>> host_ai_messages =
      std::make_shared<slint::VectorModel<ui::SupportAiMessage>>();
  std::vector<AiChatMessage> host_ai_history;
  std::future<std::vector<AiChatMessage>> host_ai_reply;
  std::shared_ptr<std::atomic<bool>> host_ai_cancel;
  std::chrono::steady_clock::time_point host_help_next_position{};
#ifndef __APPLE__
  std::chrono::steady_clock::time_point host_help_slide_start{};
  float host_help_slide_width = 0;
#endif
  std::optional<std::string> ai_live_owner;
  std::weak_ptr<RemoteSession> ai_live_stream;
  std::optional<std::string> ai_live_error_owner;
  std::string ai_live_error_message;
  std::string trusted_device_signature;
  std::shared_ptr<slint::VectorModel<ui::TrustedDeviceEntry>> trusted_device_model =
      std::make_shared<slint::VectorModel<ui::TrustedDeviceEntry>>();
  std::shared_ptr<slint::VectorModel<ui::TrustedDeviceEntry>> trust_candidate_model =
      std::make_shared<slint::VectorModel<ui::TrustedDeviceEntry>>();
  std::string connection_dialog_remote_id;
  bool connection_password_initialized = false;
  bool connection_dialog_gallery = false;
  bool portable_service_dialog_initialized = false;
  std::string recent_model_signature;
  struct PendingConnectTool {
    int mode;
    Thumbnail::GatewayTarget gateway;
  };
  std::unordered_map<std::string, PendingConnectTool> pending_connect_modes;
  int pending_lan_connect_mode = 0;
  struct LanProbeEntry {
    bool alive = false;
    std::chrono::steady_clock::time_point updated_at{};
  };
  struct LanProbeState {
    std::mutex mutex;
    std::unordered_map<std::string, LanProbeEntry> cache;
    std::atomic<bool> running{false};
    std::atomic<uint64_t> revision{0};
  };
  std::shared_ptr<LanProbeState> lan_probe_state =
      std::make_shared<LanProbeState>();
  uint64_t lan_probe_synced_revision = 0;
  std::chrono::steady_clock::time_point lan_probe_last_kick{};
  std::chrono::steady_clock::time_point connections_io_notice_until{};
  gallery::PreviewResolutionDebouncer recent_preview_resolution;
  gallery::PreviewResolution recent_preview_size;
  std::unordered_map<std::string, slint::Image> recent_preview_images;
  std::optional<std::string> recent_group_filter;
  std::vector<std::string> recent_filter_groups;
  slint::Timer timer;
  std::shared_ptr<void> file_dialog_lifetime = std::make_shared<int>(0);
  bool file_dialog_open = false;
#if _WIN32
  struct ReceiveFolderDialog {
    bool gallery;
    std::stop_source stop;
    std::future<std::string> result;
  };
  std::optional<ReceiveFolderDialog> receive_folder_dialog;
#endif
  std::chrono::steady_clock::time_point system_proxy_checked{};
  std::future<int> proxy_check;
  bool proxy_check_gallery = false;
  int proxy_check_revision = 0;
  std::string proxy_check_target;
  std::future<feedback::ExportResult> diagnostic_export;
  std::string diagnostic_saved_path;
  WindowDragState main_drag, gallery_drag;
  int main_native_titlebar_attempts = 30;
  int gallery_native_titlebar_attempts = 0;
  int localized_language = -1;
  LoginLaunchTrayPolicy login_launch_tray;
  slint::Timer video_timer;
#if defined(__APPLE__)
  bool keychain_preparation_started = false;
  std::future<bool> keychain_preparation;
  MacVideoFrameScheduler video_scheduler;
#endif
#ifndef __OHOS__
  std::unique_ptr<platform::InstanceActivationReceiver> activation_receiver;
#endif
#if _WIN32
  std::unique_ptr<WinTray> tray;
  WindowFullscreenShortcut window_shortcut;
#elif defined(__APPLE__)
  std::unique_ptr<MacTray> tray;
#elif defined(__OHOS__)
  std::unique_ptr<HarmonyTray> tray;
#elif (defined(__linux__) && !defined(__OHOS__))
  std::unique_ptr<LinuxTray> tray;
  Display* x11_focus_display = nullptr;
  bool native_titlebar_move = false;

  void ConfigureLinuxTitlebar(const auto& window, bool custom) const {
    window->set_custom_titlebar(custom);
    window->template global<ui::LinuxTitlebarStyle>().set_native_move(native_titlebar_move);
  }

  int main_activation_attempts = 0;
  std::string main_activation_token;
  std::chrono::steady_clock::time_point last_x11_activation_poll{};
#endif

  ~SlintUi() {
    if (alive) alive->store(false);
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
    if (x11_focus_display) {
      XCloseDisplay(x11_focus_display);
    }
#endif
  }
};

GuiApplication::GuiApplication(std::unique_ptr<ConfigCenter> config) {
  config_center_ = std::move(config);
}
GuiApplication::~GuiApplication() {
#if defined(__linux__) && !defined(__OHOS__)
  crossdesk_set_wayland_keyboard_observer(nullptr, nullptr);
#endif
}

int GuiApplication::Run(bool login_launch, const SupportConfig& support_config) {
  support_config_ = support_config;
  const std::string app_profile =
      support_config_.enabled ? "CrossDeskSupport" : "CrossDesk";
#ifndef __OHOS__
  // Publish the GUI endpoint before configuration/media initialization, so a
  // second launch can queue activation even while this window is starting.
  auto activation_receiver =
      std::make_unique<platform::InstanceActivationReceiver>(app_profile);
  std::string activation_error;
  activation_receiver->Start(activation_error);
#endif
  path_manager_ = std::make_unique<PathManager>(app_profile);
  if (!path_manager_) {
    return -1;
  }
  exec_log_path_ = path_manager_->GetLogPath();
  dll_log_path_ = PathToUtf8(exec_log_path_);
  InitializeLogger();
#ifdef _WIN32
  RecoverVbCablePlaybackDefaults();
  session_microphone_defaults_.Recover();
#endif
#ifndef __OHOS__
  if (!activation_error.empty()) LOG_WARN("{}", activation_error);
#endif
  cache_path_ = PathToUtf8(path_manager_->GetCachePath());
  announcements_.SetStorageDirectory(path_manager_->GetCachePath() /
                                     "announcement_reads");
  if (!config_center_)
    config_center_ = std::make_unique<ConfigCenter>(path_manager_->GetCachePath() / "config.ini");
#if defined(__linux__) && !defined(__OHOS__)
  if (config_center_->IsIpDirectOnly() &&
      (HeadlessConsole::Instance().active() || std::getenv("CROSSDESK_HEADLESS_ACTIVE"))) {
    auto& console = HeadlessConsole::Instance();
    console.SetLanguage(static_cast<int>(config_center_->GetLanguage()));
    const auto message = console.Text("console_ip_only_unsupported");
    console.Notify(message);
    LOG_ERROR("{}", message);
    return -1;
  }
#endif
  if (support_config_.enabled) {
    if (!support_config_.gateway_host.empty()) {
      config_center_->SetServerEndpoint(support_config_.gateway_host,
                                        support_config_.gateway_port);
      config_center_->SetSelfHosted(support_config_.self_hosted);
    } else if (!support_config_.self_hosted) {
      config_center_->SetSelfHosted(false);
    }
    config_center_->SetRequireHostApproval(true);
  }
#ifdef _WIN32
  if (!support_config_.enabled && SupportsServiceAutostart() &&
      SharedHostIdentity::Configured()) {
    // User-session features attach after unlock; the persistent host keeps
    // its transport, capture and input across this transition.
    if (IsUnattendedEnabled() && !IsCurrentSessionUserDesktopActive()) {
      LOG_INFO("Waiting for the unlocked user desktop before attaching GUI features");
      do {
        Sleep(250);
      } while (IsUnattendedEnabled() && !IsCurrentSessionUserDesktopActive());
    }
    std::string identity_error;
    if (!AttachExistingGuiIdentity(!login_launch, identity_error)) {
      // Startup has already retried transient I/O. A new process would reset
      // the retry budget and hide a persistent failure.
      platform::WindowsRuntimeDaemon::Instance().Shutdown(false);
      if (!login_launch) {
        std::wstring text =
            L"CrossDesk could not attach to the shared machine identity.\n\n";
        if (!identity_error.empty()) {
          const int needed = MultiByteToWideChar(
              CP_UTF8, 0, identity_error.data(),
              static_cast<int>(identity_error.size()), nullptr, 0);
          if (needed > 0) {
            std::wstring wide_error(static_cast<size_t>(needed), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, identity_error.data(),
                                static_cast<int>(identity_error.size()),
                                wide_error.data(), needed);
            text += L"Reason: " + wide_error + L"\n\n";
          }
        }
        text += L"Correct the reported problem, then open CrossDesk again.";
        MessageBoxW(nullptr, text.c_str(), L"CrossDesk",
                    MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
      }
      return -1;
    }
  }
#endif
  InitializeTrustedDevices(path_manager_->GetConfigPath() / "trusted-devices");
#ifdef __APPLE__
  StartMacPermissionMigration(false);
#endif

  LOG_INFO("CrossDesk version: {} (Slint UI)", CROSSDESK_VERSION);

  strncpy(signal_server_ip_self_, config_center_->GetSignalServerHost().c_str(),
          sizeof(signal_server_ip_self_) - 1);
  const int signal_port = config_center_->GetSignalServerPort();
  if (signal_port > 0 && signal_port <= 65535) {
    std::snprintf(signal_server_port_self_, sizeof(signal_server_port_self_),
                  "%d", signal_port);
  }

#if defined(__linux__) && !defined(__OHOS__)
  try {
    if (!InitializeSettings()) return -1;
  } catch (const std::system_error&) {
    // Credential I/O errors are logged by SettingsManager. Exit cleanly rather
    // than initializing a new identity or crashing with an uncaught exception.
    return -1;
  }
#elif defined(__APPLE__)
  if (!InitializeSettings()) {
    // Retrying the same inaccessible identity directory would loop on login.
    platform::MacRuntimeDaemon::Instance().Shutdown(false);
    if (!login_launch) {
      const auto message = localization::Literal(
          "无法加载或保存设备身份。请检查以下目录及其读写权限，然后重新打开 CrossDesk。",
          static_cast<int>(config_center_->GetLanguage())) + "\n\n" + cache_path_;
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "CrossDesk", message.c_str(), nullptr);
    }
    return -1;
  }
#else
  if (!InitializeSettings()) return -1;
#endif
#ifdef _WIN32
  // Older credential caches and trust stores are available after settings initialization.
  std::string autostart_migration_error;
  if (!support_config_.enabled) MigrateServiceAutostart(true, autostart_migration_error);
  // Upgrade an already-enabled standalone host before the GUI opens its peer.
  // Until an identity is attached the GUI can still run on its own identity,
  // e.g. before its first connection has obtained a device ID.
  if (!support_config_.enabled && SupportsServiceAutostart() && IsUnattendedEnabled() && !shared_identity_) {
    std::string error;
    if (!SetGuiAutostart(true, error)) {
      LOG_WARN("Could not upgrade the unattended host: {}", error);
      // A pre-existing, armed machine identity still owns the network peer.
      if (IsUnattendedEnabled() && SharedHostIdentity::Configured()) return -1;
    }
  }
#endif
#if defined(__linux__) && !defined(__OHOS__)
  HeadlessConsole::Instance().BindServers([this](const auto& line) { return ServerCommand(line); });
  HeadlessConsole::Instance().BindSettings(
      config_center_.get(), [this] {
        std::lock_guard<std::mutex> lock(password_change_mutex_);
        return server_switching_ || HasActiveSession() || password_change_pending_ || credential_recovery_in_progress_;
      }, [this](SettingEffect effect) {
        ApplySettingsFromConfig(effect == SettingEffect::reconnect);
      });
#endif
#ifdef __APPLE__
  if (login_launch) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
#endif
  if (!InitializeSDL()) {
    return -1;
  }
#if _WIN32
  const auto backend = ConfigureWindowsSlintBackend(config_center_->GetSlintBackend());
  if (!backend.success) {
    LOG_ERROR("{}", backend.diagnostic);
    SDL_Quit();
    return -1;
  }
  LOG_INFO("Slint backend: {}; {}", backend.backend, backend.diagnostic);
#endif
  InitializeModules();
  update_checker_ = std::make_unique<UpdateChecker>(CROSSDESK_VERSION,
      [this] { return CheckUpdateViaProxy(config_center_->GetUpdateProxy()); });
#if CROSSDESK_HAS_UPDATER
  updater_ = std::make_unique<updater::Controller>(path_manager_->GetCachePath());
#endif
  InitializeUi();
  if (support_config_.enabled) {
    support_ai_.Configure(support_config_);
    SyncSupportModeUi();
  }
  LoadForkUpdatesReadIds();
  SyncGatewaysUi();
  SyncForkUpdatesUi();
  StartForkUpdatesFetch();
#ifdef _WIN32
  if (!autostart_migration_error.empty()) {
    const auto& reason = localization::Literal(autostart_migration_error, localization_language_index_);
    const auto& retry = localization::Literal("Startup settings will be retried on the next launch",
                                              localization_language_index_);
    ui_->main->set_autostart_warning(UiText(
        (reason.empty() ? autostart_migration_error : reason) + " " + retry));
  }
#endif
  InitializeLan();
#ifndef __OHOS__
  ui_->activation_receiver = std::move(activation_receiver);
#endif
  // Configure the initial geometry before the native window becomes visible.
  // Subsequent ticks only acknowledge that placement and its resolved DPI.
  RestoreWindowGeometry(true);

  // The native tray icon is managed outside Slint, so Slint cannot count it
  // when deciding whether the last hidden window should stop the event loop.
  // Keep the loop alive until the tray's explicit Exit action requests quit.
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
  const bool tray_supported = ui_->tray != nullptr;
#else
  const bool tray_supported = false;
#endif
  const bool minimized_to_tray =
      login_launch && tray_supported && MinimizeMainWindowToTray();
  if (ui_->login_launch_tray.Begin(login_launch, tray_supported,
                                   minimized_to_tray,
                                   std::chrono::steady_clock::now()) ==
      LoginLaunchTrayPolicy::Action::kShowMainWindow) {
    PresentInitialMainWindow();
  }
  UpdateTickInterval();
  slint::run_event_loop(slint::EventLoopMode::RunUntilQuit);
  Cleanup();
#ifdef _WIN32
  if (stop_service_on_tray_exit_) {
    // A reconnect may have queued a service start. Finish it before the final stop.
    session_cleanup_queue_.Stop();
    while (!StopInstalledServiceForTrayExit()) {
      const auto message = localization::GetTrayServiceStopError(localization_language_index_);
      if (MessageBoxW(nullptr, message, L"CrossDesk",
                      MB_RETRYCANCEL | MB_ICONERROR | MB_SETFOREGROUND) != IDRETRY) break;
    }
  }
#endif
  return 0;
}

void GuiApplication::InitializeLogger() { InitLogger(exec_log_path_); }

bool GuiApplication::InitializeSettings() {
  try {
    settings_.Load();
  } catch (const std::system_error& error) {
    LOG_ERROR("Cannot initialize device identities in '{}': {} ({})",
              cache_path_, error.what(), error.code().value());
    return false;
  } catch (...) {
    LOG_ERROR("Cannot read or initialize device identities in '{}'. Existing credentials were preserved.",
              cache_path_);
    return false;
  }
  settings_.UpgradeHistory();
  settings_.SelectHistoryServer();
  settings_.ApplyPreviewPreference();
  ReloadRecentConnections();
  if (!remote_display_settings_.Load(
          path_manager_->GetCachePath() / "remote_display_resolutions.json"))
    LOG_WARN("Could not load remembered remote display settings");
  localization_language_index_ =
      localization::detail::ClampLanguageIndex(language_button_value_);
  localization_language_ =
      static_cast<ConfigCenter::LANGUAGE>(language_button_value_);
  SyncPrivacyScreenSettings();
  return true;
}

bool GuiApplication::InitializeSDL() {
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  ConfigureLinuxCudaGraphics();
  // Standard Wayland top-level windows cannot choose an absolute screen
  // position. Use the session's XWayland compatibility server for the GUI so
  // auxiliary windows such as the controlled-side status window can be
  // placed deterministically. Capture and input still detect the surrounding
  // Wayland session through XDG_SESSION_TYPE and continue to use the portal.
  const char* requested_video_driver = std::getenv("SDL_VIDEODRIVER");
  const bool video_driver_allows_x11 =
      requested_video_driver == nullptr || requested_video_driver[0] == '\0' ||
      std::strcmp(requested_video_driver, "x11") == 0;
  use_xwayland_gui_ = IsWaylandSession() &&
                      HasNonEmptyEnvironmentVariable("DISPLAY") &&
                      video_driver_allows_x11;
  if (use_xwayland_gui_) {
    setenv("SDL_VIDEODRIVER", "x11", 1);
    LOG_INFO(
        "Wayland session detected; using XWayland for positioned GUI "
        "windows while retaining Wayland portal capture and input");
  }
#endif
  // SDL disables the screensaver by default. A background remote desktop app
  // should leave automatic display sleep under the user's system settings.
#ifndef __OHOS__
  SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
#endif
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
    LOG_ERROR("SDL initialization failed: {}", SDL_GetError());
    return false;
  }
#if defined(__APPLE__) && (!defined(CROSSDESK_SUPPORT_ONLY) || !CROSSDESK_SUPPORT_ONLY)
  if (!support_config_.enabled) platform::InstallMacSupportUrlHandler();
#endif
#ifdef _WIN32
  // Slint owns the visible windows. SDL needs a window of its own to take
  // ownership of the Win32 clipboard. SDL_Quit destroys it with the video driver.
  if (!SDL_CreateWindow("CrossDesk Clipboard", 1, 1, SDL_WINDOW_HIDDEN)) {
    LOG_WARN("Failed to create clipboard owner window: {}", SDL_GetError());
  }
#endif
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  const char* active_video_driver = SDL_GetCurrentVideoDriver();
  // Keep native decorations for windows created directly on Wayland.
  use_x11_custom_titlebar_ =
      active_video_driver != nullptr &&
      std::strcmp(active_video_driver, "x11") == 0;
#endif

  if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(0)) {
    screen_width_ = mode->w;
    screen_height_ = mode->h;
  }
  clipboard_.Initialize(config_center_->IsClipboardSyncEnabled());
  return true;
}

void GuiApplication::InitializeModules() {
  if (modules_inited_) {
    return;
  }
  devices_.Initialize();
  CreateConnectionPeer();
  modules_inited_ = true;
}

void GuiApplication::InitializeUi() {
#if defined(__linux__) && !defined(__OHOS__)
  crossdesk_set_wayland_keyboard_observer(
      [](void* context, uint64_t surface, uint32_t seat, WaylandKeyEvent kind,
         uint32_t value, uint64_t order) {
        static_cast<KeyboardController*>(context)->ObserveWaylandKey(
            surface, seat, kind, value, order);
      },
      &keyboard_);
#endif
#if defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  // The first component fixes the backend for the lifetime of this process.
  const char* requested_slint_backend = std::getenv("SLINT_BACKEND");
  if (requested_slint_backend && *requested_slint_backend) {
    LOG_INFO("Using requested Slint backend: {}", requested_slint_backend);
  } else {
    auto preference = config_center_->GetSlintBackend();
#ifdef __APPLE__
    // Prefer the bundled Skia (Metal) renderer on macOS.
    if (preference == SlintBackendPreference::automatic) preference = SlintBackendPreference::gpu;
#endif
    if (preference != SlintBackendPreference::automatic) {
      const char* backend = SlintBackendName(preference);
      if (setenv("SLINT_BACKEND", backend, 1) == 0) {
        LOG_INFO("Using Slint backend: {}", backend);
      } else {
        LOG_WARN("Unable to select Slint backend: {}", backend);
      }
    }
  }
#endif
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  // Detect the desktop session before temporarily hiding Wayland variables
  // for the XWayland GUI backend below.
  const bool is_wayland_session = IsWaylandSession();
  // Winit prefers Wayland whenever WAYLAND_DISPLAY/WAYLAND_SOCKET is present.
  // Hide them only while Slint selects its process-wide window backend, then
  // restore the environment before the rest of the application starts.
  std::optional<ScopedUnsetEnvironmentVariable> wayland_display_guard;
  std::optional<ScopedUnsetEnvironmentVariable> wayland_socket_guard;
  if (use_xwayland_gui_) {
    wayland_display_guard.emplace("WAYLAND_DISPLAY");
    wayland_socket_guard.emplace("WAYLAND_SOCKET");
  }
  // Match crossdesk.desktop even when the Debian launcher runs crossdesk-bin.
  // Set this before creating any windows so X11 and Wayland share the same id.
  slint::set_xdg_app_id("crossdesk");
#endif
  ui_ = std::make_unique<SlintUi>();
#ifdef _WIN32
  // The probe runs in a different process. Identify the actual main window's
  // GL renderer on its first draw after Windows has shown the HWND.
  ui_->main->window().set_rendering_notifier(
      [weak = slint::ComponentWeakHandle(ui_->main), logged = false](
          slint::RenderingState state, slint::GraphicsAPI api) mutable {
        if (logged || state != slint::RenderingState::AfterRendering ||
            api != slint::GraphicsAPI::NativeOpenGL) return;
        const auto main = weak.lock();
        if (!main || !IsWindowVisible((*main)->window().win32_hwnd())) return;
        logged = true;
        const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        LOG_INFO("Slint main window first draw after show: renderer={}, OpenGL={}",
                 renderer ? renderer : "unknown", version ? version : "unknown");
      });
#endif
  ApplyWindowThemes();
  drain_keyboard_ = std::make_shared<std::function<void()>>([this] {
    if (exit_ || !start_keyboard_capturer_ || !keyboard_capturer_is_started_) return;
#if defined(__linux__) && !defined(__OHOS__)
    SyncXWaylandWindowActivation();
#else
    if (ui_->gallery_control_id.empty()) {
      if (auto* stream = FindStreamView(controlled_remote_id_))
        SetStreamKeyboardFocus(*stream, true, ui_->input_display);
    } else {
      SyncStreamKeyboardFocus();
    }
#endif
    if (start_keyboard_capturer_ && focus_on_stream_window_)
      devices_.DrainCapturedKeyboardInput();
  });
  auto wake_keyboard = [weak = std::weak_ptr(drain_keyboard_)] {
    slint::invoke_from_event_loop([weak] {
      if (const auto drain = weak.lock()) (*drain)();
    });
  };
#ifdef _WIN32
  ui_->window_shortcut.SetKeyboardWakeup(std::move(wake_keyboard));
#else
  devices_.SetKeyboardWakeup(std::move(wake_keyboard));
#endif
#if defined(__linux__) && !defined(__OHOS__)
  // Headless sessions already report the corrections in the log.
  if (!HeadlessConsole::Instance().active() && !std::getenv("CROSSDESK_HEADLESS_ACTIVE"))
#endif
  {
    std::string details;
    for (const auto& correction : config_center_->TakeInvalidStartingBitrates()) {
      if (!details.empty()) details += "\n";
      details += correction.key + " = ";
      if (!correction.entered.empty()) details += correction.entered + " → ";
      details += std::to_string(correction.fallback_bps) + " bps";
    }
    ui_->main->set_config_warning(UiText(details));
  }
  for (const auto& window : {ui_->main, ui_->wall}) {
    window->set_ip_direct_enabled(config_center_->IsIpDirectEnabled());
    window->set_update_server_host(kUpdateServerHost);
  }
  ui_->main->set_lan_mode(config_center_->GetConnectionMode() ==
                          ConfigCenter::CONNECTION_MODE::DIRECT_IP);
#if _WIN32
  ui_->session_end.Start();
  ui_->window_shortcut.SetDeskHubCapsLockHandler(
      [this](HWND target, bool down, bool repeat) {
        if (!ui_ || exit_ || ui_->gallery_control_id.empty() || controlled_remote_id_.empty() ||
            ui_->gallery_transition.Active() || privacy_.Snapshot().input_blocked ||
            target != GetForegroundWindow() ||
            target != ui_->wall->window().win32_hwnd())
          return false;
        if (!repeat) keyboard_.SendKeyCommand(VK_CAPITAL, down);
        return true;
      });
  if (!ui_->window_shortcut.Start([this](HWND target) {
        if (!ui_ || exit_ || !target || target != GetForegroundWindow()) return false;
        for (auto& [_, view] : ui_->streams) {
          if (view.Visible() && target == view.window->window().win32_hwnd())
            return RequestWindowFullscreen(view);
        }
        return false;
      }, [this](const MSG& release) { devices_.ObserveWindowKeyRelease(release); })) {
    LOG_WARN("Could not install the window keyboard message hook");
  }
#endif
  const auto last_presented = config_center_->GetLastPresentedRelease();
  ui_->main->set_release_welcome_pending(
      last_presented.empty() || IsNewerVersion(last_presented, CROSSDESK_VERSION));
#if defined(__APPLE__)
  SetMacStreamImmersiveFullscreen(config_center_->IsMacosImmersiveFullscreenEnabled());
  ui_->video_scheduler.Start([this](double queued_ms) {
    for (auto& [_, view] : ui_->streams)
      if (view.Visible() && view.session->frame_dirty_)
        view.session->video_latency_->RecordFrameWake(queued_ms);
    PresentPendingVideoFrame();
  });
  std::atomic_store_explicit(&video_frame_wakeup_,
      std::make_shared<const std::function<void()>>(
          ui_->video_scheduler.Notifier()), std::memory_order_release);
#else
  // Wake the event loop as decoded frames arrive, including on high-rate
  // streams. The timer also handles redraws when no new frames arrive.
  std::atomic_store_explicit(&video_frame_wakeup_,
      std::make_shared<const std::function<void()>>(
          [this] { RequestVideoPresent(); }), std::memory_order_release);
#endif
  // Keep the native Windows frame. On some OpenGL drivers winit's undecorated
  // window draws at the caption inset while mouse events use the client origin.
#if defined(__linux__) && !defined(__OHOS__)
  // COSMIC ignores position changes on mapped XWayland windows. Let winit
  // initiate the move on its own X connection so it can release the grab.
  if (use_xwayland_gui_) {
    if (!ui_->x11_focus_display) ui_->x11_focus_display = XOpenDisplay(nullptr);
    ui_->native_titlebar_move = X11SupportsWindowMove(ui_->x11_focus_display);
  }
  ui_->ConfigureLinuxTitlebar(ui_->main, use_x11_custom_titlebar_);
  ui_->ConfigureLinuxTitlebar(ui_->wall, use_x11_custom_titlebar_);
  // Set this only at startup so dismissing the notice lasts until exit.
  ui_->main->set_wayland_notice_open(is_wayland_session);
#endif
  ui_->main->set_release_note_blocks(ui_->release_note_blocks_model);
  RegisterFontAwesome(ui_->main->window());
  ConfigurePlatformUiFont(ui_->main);
  ui_->main->set_recent_connections(ui_->recent_model);
  ui_->main->set_support_mode(support_config_.enabled);
  const auto default_name = SettingsManager::DefaultDisplayName();
  const auto name_placeholder = UiText(default_name.empty() ? "Optional" : "Default: " + default_name);
  ui_->main->set_display_name_placeholder(name_placeholder);
  ui_->wall->set_display_name_placeholder(name_placeholder);
  ui_->main->set_support_display_name(UiText(settings_.ConfiguredDisplayName()));
  ui_->main->set_support_ai_messages(ui_->support_ai_messages);
  ui_->main->set_support_queue_enabled(!support_config_.call_home_url.empty());
  ui_->main->set_support_dedicated(support_config_.dedicated);
  ui_->main->set_support_title(UiText(support_config_.title));
  ui_->main->set_support_subtitle(UiText(support_config_.subtitle));
  ui_->main->set_support_note(UiText(support_config_.default_note));
  ui_->main->set_support_description_nonblank(!Trim(support_config_.default_note).empty());
#ifdef _WIN32
  ui_->main->set_windows_service_panel_visible(!support_config_.enabled);
  ui_->wall->set_windows_service_panel_visible(!support_config_.enabled);
  if (!support_config_.enabled) {
    RefreshWindowsServiceModeUi(true);
  }
#endif
  LoadHistoryWorkspace();
  ui_->wall->set_gallery_tiles(ui_->gallery_model);
  ui_->wall->set_gallery_selected_devices(ui_->gallery_selected_model);
  ui_->wall->set_gallery_network_devices(ui_->gallery_network_model);
  ui_->wall->set_support_queue(ui_->support_queue_model);
  ui_->wall->set_gallery_mode(true);
  ui_->wall->set_release_note_blocks(ui_->release_note_blocks_model);
  ui_->wall->set_update_open(false);
  RegisterFontAwesome(ui_->wall->window());
  ConfigurePlatformUiFont(ui_->wall);
  // The first DeskHub window is 960 x 720 logical pixels including its titlebar.
  // Slint sizes the client area, which excludes native window decorations.
  auto default_gallery_size =
      slint::LogicalSize(slint::Size<float>{960.0f, 720.0f});
#if defined(_WIN32)
  default_gallery_size =
      WindowsGalleryClientSize(ui_->wall->window(), default_gallery_size);
#elif defined(__APPLE__)
  default_gallery_size.height -= MainWindowInitialPositionYOffset();
#endif
  ui_->gallery_window.wall_size = default_gallery_size;
  try {
    std::ifstream file(std::filesystem::path(cache_path_) / "deskhub.json.window");
    if (file) {
      const auto saved = nlohmann::json::parse(file);
      const int width = std::clamp(
          saved.value("width", int(default_gallery_size.width)), 640, 7680);
      const int height = std::clamp(
          saved.value("height", int(default_gallery_size.height)), 486, 4320);
      ui_->gallery_window.wall_size =
          slint::LogicalSize(slint::Size<float>{float(width), float(height)});
      ui_->gallery_window.wall_fullscreen = saved.value("fullscreen", false);
      ui_->gallery_window.wall_maximized = saved.value("maximized", false);
#if defined(__APPLE__)
      // Older state used Slint's cached zoom flag, which could misclassify the
      // fixed-size connection window as maximized. Keep its geometry/fullscreen
      // state, but only trust the maximized flag written by the native check.
      if (saved.value("version", 1) < 2)
        ui_->gallery_window.wall_maximized = false;
#endif
      if (saved.contains("wall_x"))
        ui_->gallery_window.wall_position =
            slint::LogicalPosition({saved.at("wall_x").get<float>(),
                                    saved.at("wall_y").get<float>()});
      if (saved.contains("connection_x"))
        ui_->connection_window.connection_position =
            slint::LogicalPosition({saved.at("connection_x").get<float>(),
                                    saved.at("connection_y").get<float>()});
      const float tile_width = saved.value("tile_width", 216.0f);
      if (std::isfinite(tile_width))
        // The rendered grid constrains the restored width to available space.
        ui_->wall->set_gallery_tile_width(std::max(tile_width, 184.0f));
      const float focus_rail_height = saved.value("focus_rail_height", 70.875f);
      if (std::isfinite(focus_rail_height))
        ui_->wall->set_gallery_focus_rail_height(std::max(focus_rail_height, 54.0f));
      ui_->connection_window.BeginRestore();
    }
  } catch (...) {
    LOG_WARN("Could not restore DeskHub window state");
  }
  ResetSettingsUi();
  ResetSettingsUi(true);
  ui_->main->set_controllers(ui_->controller_model);
  ui_->main->on_controller_selected([this](int index) {
    if (index >= 0 && index < static_cast<int>(ui_->controller_ids.size()))
      selected_server_remote_id_ = ui_->controller_ids[index];
  });
  ui_->main->on_send_controller_file([this](slint::SharedString id) {
    OpenFileManager(std::string(id));
  });
  ui_->main->on_disconnect_controller([this](slint::SharedString id) {
    CloseServerController(std::string(id));
  });
  ui_->main->on_disconnect_all_controllers([this] {
    const auto ids = ui_->controller_ids;
    for (const auto& id : ids) CloseServerController(id);
  });
  BindMainCallbacks();
  BindMainCallbacks(true);
  InitializeSystemTray();
  UpdateLocalization();
  SyncMainWindow();
}

void GuiApplication::PresentInitialMainWindow() {
  if (!ui_) {
    return;
  }
  ui_->login_launch_tray.Cancel();
  ui_->main->show();
#if _WIN32
  ConfigureWindowsWindowIcons(ui_->main->window().win32_hwnd());
#elif defined(__APPLE__)
  ConfigureMainWindowChrome(ui_->main->window().appkit_view(), false, !support_config_.enabled);
  PrepareNativeFileDialog();
#endif
}

void GuiApplication::ShowMainWindow(const std::string& activation_token) {
#if !defined(__linux__) || defined(__OHOS__)
  (void)activation_token;
#endif
  if (!ui_) {
    return;
  }
  ui_->login_launch_tray.Cancel();
  if (!support_config_.enabled && !ui_->main->window().is_visible() &&
      ui_->connection_window.connection_height) {
    ui_->connection_window.BeginRestore();
    RestoreWindowGeometry(true);
  }
  ui_->main->show();
  ui_->main->window().set_minimized(false);
#if _WIN32
  const HWND window = ui_->main->window().win32_hwnd();
  ConfigureWindowsWindowIcons(window);
  ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
  SetForegroundWindow(window);
#endif
#if defined(__APPLE__)
  ConfigureMainWindowChrome(ui_->main->window().appkit_view(), false, !support_config_.enabled);
  MacActivateWindow(ui_->main->window().appkit_view());
  // A window restored from the tray may only obtain its NSWindow after the
  // callback returns, so let the regular UI tick configure it.
  ui_->main_native_titlebar_attempts = 30;
#elif defined(__linux__) && !defined(__OHOS__)
  // Mapping/unminimizing through Slint is asynchronous. Retry native lookup
  // after the window manager has updated its client list and geometry.
  ui_->main_activation_attempts = 30;
  ui_->main_activation_token = activation_token;
#endif
}

void GuiApplication::InitializeSystemTray() {
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
  if (!ui_ || support_config_.enabled) {
    return;
  }
  auto show_window = [this] { ShowMainWindow(); };
  auto hide_window = [this] {
    if (ui_) {
      SyncWindowGeometry(false);
      ui_->main->hide();
    }
  };
  auto open_settings = [this, show_window] {
    if (!ui_) {
      return;
    }
    show_window();
    ui_->main->set_settings_open(true);
  };
  auto exit_app = [this] {
#if _WIN32
    stop_service_on_tray_exit_ = SupportsServiceAutostart();
    platform::WindowsRuntimeDaemon::Instance().Shutdown(false);
#endif
    exit_ = true;
  };
#if _WIN32
  ui_->tray = std::make_unique<WinTray>(
      std::move(show_window), std::move(hide_window),
      std::move(open_settings), std::move(exit_app), LoadSlintTrayIcon(),
      L"CrossDesk", localization_language_index_);
#elif defined(__APPLE__)
  ui_->tray = std::make_unique<MacTray>(
      std::move(show_window), std::move(hide_window), std::move(open_settings),
      std::move(exit_app), "CrossDesk", localization_language_index_);
#elif defined(__OHOS__)
  ui_->tray = std::make_unique<HarmonyTray>(
      std::move(show_window), std::move(hide_window), std::move(open_settings),
      std::move(exit_app), "CrossDesk", localization_language_index_);
#elif (defined(__linux__) && !defined(__OHOS__))
  ui_->tray = std::make_unique<LinuxTray>(
      std::move(show_window), std::move(hide_window),
      std::move(open_settings), std::move(exit_app), "CrossDesk",
      localization_language_index_);
#endif
#endif
}

bool GuiApplication::MinimizeMainWindowToTray() {
  if (!ui_) {
    return false;
  }
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
  if (!ui_->tray) return false;
  SyncWindowGeometry(false);
  return ui_->tray->MinimizeToTray();
#else
  return false;
#endif
}

void GuiApplication::ApplyWindowThemes() {
  const auto preference = config_center_->GetThemePreference();
#if defined(__APPLE__)
  SetMacApplicationTheme(preference);
#endif
  ui_theme::Apply(ui_->main, preference);
  ui_theme::Apply(ui_->wall, preference);
  for (const auto& [_, stream] : ui_->streams) {
    ui_theme::Apply(stream.window, preference);
    for (const auto& [_, display] : stream.display_windows)
      ui_theme::Apply(display.window, preference);
  }
  for (const auto& [_, browser] : ui_->file_browsers)
    browser->SetTheme(preference);
  if (ui_->transfer_window) ui_theme::Apply(*ui_->transfer_window, preference);
  if (ui_->clipboard_notification) ui_theme::Apply(*ui_->clipboard_notification, preference);
  if (ui_->host_voice_window) ui_theme::Apply(*ui_->host_voice_window, preference);
  if (ui_->host_help_sidebar) ui_theme::Apply(*ui_->host_help_sidebar, preference);
}

void GuiApplication::ResetSettingsUi(bool gallery_window) {
  if (!ui_) {
    return;
  }
#if _WIN32
  if (ui_->receive_folder_dialog &&
      ui_->receive_folder_dialog->gallery == gallery_window) {
    CancelReceiveFolderDialog();
  }
#endif
  auto& main = ui_->Window(gallery_window);
  main->set_language_index(language_button_value_);
  main->set_local_display_name_draft(UiText(settings_.ConfiguredDisplayName()));
  main->set_local_display_name_edited(false);
  {
    bool ghostty_installed = false;
    for (const auto& opt : DetectTerminalClients()) {
      if (opt.id == "ghostty" && opt.installed) {
        ghostty_installed = true;
        break;
      }
    }
    auto term_opts = std::make_shared<slint::VectorModel<slint::SharedString>>();
    term_opts->push_back("Internal (Built-in)");
    term_opts->push_back(SshTerminalSession::HasGhosttyVtSupport()
                             ? "Ghostty (libghostty-vt)"
                             : "Ghostty VT (Unavailable)");
    term_opts->push_back(ghostty_installed ? "Ghostty (External App)"
                                           : "Ghostty App (Not installed)");
    main->set_terminal_engine_options(term_opts);
    const std::string cur_term =
        config_center_ ? config_center_->GetDefaultTerminal() : "builtin";
    main->set_terminal_engine_index(
        cur_term == "ghostty_vt" ? 1 : (cur_term == "ghostty" ? 2 : 0));
  }
  main->set_theme_index(static_cast<int>(config_center_->GetThemePreference()));
  main->set_slint_backend_index(static_cast<int>(config_center_->GetSlintBackend()));
  main->set_codec_index(video_encode_format_button_value_);
  main->set_network_mode_index(config_center_->IsIpDirectOnly() ? 1 :
                               config_center_->IsIpDirectEnabled() ? 2 : 0);
  main->set_can_change_ip_only(CanChangeIpOnlyPolicy());
  main->set_settings_save_error("");
  try {
    const bool listen_all = lan_ ? lan_->identity().listen_all()
                                 : lan::Identity::ReadListenAll(LanDirectory());
    main->set_lan_listen_all(listen_all);
    main->set_lan_listen_all_draft(listen_all);
  } catch (const std::exception& error) {
    main->set_settings_save_error(
        main->global<ui::LanStrings>().invoke_error_message(UiText(error.what())));
  }
  main->set_roughtime_enabled(config_center_->IsRoughtimeEnabled());
  main->set_force_relay_enabled(config_center_->IsForceRelay());
  ResetServerDraft(gallery_window);
#ifdef _WIN32
  // The machine setting can also be changed by the CLI or another admin.
  enable_autostart_ = config_center_->IsEnableAutostart();
  main->set_vb_cable_setup_visible(true);
  main->set_capture_all_audio_outputs_available(ProcessAudioLoopback::IsSupported());
  main->set_capture_all_audio_outputs(config_center_->IsCaptureAllAudioOutputsEnabled());
  RefreshVbCableEndpoint();
#endif
  main->set_autostart_enabled(enable_autostart_);
  main->set_keep_awake_index(static_cast<int>(config_center_->GetKeepAwakeMode()));
#if defined(__OHOS__)
  main->set_autostart_system_managed(true);
#endif
  main->set_daemon_enabled(enable_daemon_);
  main->set_save_remote_previews(config_center_->IsSaveRemotePreviews());
#if CROSSDESK_HAS_UPDATER
  const bool updates_supported = updater_ && updater_->Supported();
  main->set_auto_download_updates_supported(updates_supported);
  main->set_auto_install_updates_supported(updates_supported && updater::Controller::kSupportsIdleInstall);
  main->set_auto_download_updates(config_center_->AutoDownloadUpdates());
  main->set_auto_install_updates(main->get_auto_install_updates_supported() &&
                                 config_center_->AutoInstallUpdates());
#endif
  main->set_desktop_realtime_rate_control(config_center_->IsDesktopRealtimeRateControlEnabled());
  main->set_clipboard_sync_enabled(config_center_->IsClipboardSyncEnabled());
  main->set_use_remote_cursor(config_center_->UseRemoteCursor());
  main->set_pause_video_when_minimized(config_center_->IsPauseVideoWhenMinimized());
  main->set_mute_local_audio_available(SpeakerCapturer::SupportsMutedOutput());
  main->set_mute_local_audio(config_center_->IsMuteLocalAudio());
  main->set_privacy_on_connect_enabled(
      config_center_->IsEnablePrivacyScreen());
  main->set_privacy_local_unlock_allowed(config_center_->IsPrivacyLocalUnlockAllowed());
#ifdef __APPLE__
  main->set_auto_virtual_display_available(true);
  main->set_auto_virtual_display(config_center_->IsAutoVirtualDisplay());
  main->set_immersive_fullscreen_available(true);
  main->set_immersive_fullscreen(config_center_->IsMacosImmersiveFullscreenEnabled());
#endif
  main->set_lock_on_disconnect_enabled(config_center_->IsLockOnDisconnect());
  main->set_trusted_devices_only(config_center_->IsTrustedDevicesOnly());
  main->set_require_host_approval(config_center_->IsRequireHostApproval());
  main->set_support_call_home_url(UiText(config_center_->GetSupportCallHomeUrl()));
  main->set_support_call_home_token(UiText(config_center_->GetSupportCallHomeToken()));
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  main->set_privacy_setting_available(true);
  main->set_lock_on_disconnect_available(true);
#else
  main->set_privacy_setting_available(false);
  main->set_lock_on_disconnect_available(false);
#endif
#if defined(_WIN32) || defined(__APPLE__)
  const auto mode = config_center_->GetPrivacyScreenMode();
  const auto& modes = kPrivacyScreenModes;
  const auto selected = std::find(std::begin(modes), std::end(modes), mode);
  main->set_privacy_mode_index(selected == std::end(modes) ? 0 : static_cast<int>(selected - modes));
#endif
#if defined(__OHOS__)
  // The sandbox default is not the system desktop. Show the actual receive
  // location until a public directory has been selected and authorized.
  main->set_file_save_path(UiText(file_transfer_save_path_buf_[0]
      ? std::string(file_transfer_save_path_buf_)
      : FileReceiver().OutputDir().string()));
#else
  main->set_file_save_path(file_transfer_save_path_buf_);
#endif
  const auto proxy = config_center_->GetProxySettings();
  main->set_proxy_mode_index(static_cast<int>(proxy.mode));
  main->set_system_proxy_display(UiText(proxy.mode == ProxyMode::System ? proxy.url : ""));
  main->set_legacy_proxy_available(proxy.mode == ProxyMode::SignalingOnly);
  main->set_signaling_proxy(UiText(proxy.url));
  main->set_proxy_username(UiText(proxy.username));
  main->set_proxy_password("");
  main->set_proxy_has_password(!proxy.credential.empty());

  main->set_self_host_settings_error("");
  main->set_gallery_resolution_index(ui_->gallery.stream_settings.resolution);
  main->set_gallery_frame_rate_index(ui_->gallery.stream_settings.FrameRateIndex());
  main->set_gallery_resolution_draft(ui_->gallery.stream_settings.resolution);
  main->set_gallery_frame_rate_draft(ui_->gallery.stream_settings.FrameRateIndex());
  main->set_gallery_bandwidth_index(ui_->gallery.stream_settings.BandwidthIndex());
  main->set_gallery_bandwidth_draft(ui_->gallery.stream_settings.BandwidthIndex());
  main->set_gallery_settings_error("");
}

void GuiApplication::BindMainCallbacks(bool gallery_window) {
  auto* main = ui_->Window(gallery_window).operator->();
  main->on_gallery_pointer([this, main](slint::PointerEventButton button,
                                 slint::PointerEventKind kind, float x,
                                 float y) {
    if (SyncGalleryInputFocus())
      SendPointerInput(static_cast<int>(button), static_cast<int>(kind), x, y,
                       main->get_gallery_pointer_shift());
  });
  main->on_gallery_scroll([this, main](float dx, float dy, float x, float y) {
    if (SyncGalleryInputFocus())
      SendScrollInput(dx, dy, x, y, main->get_gallery_pointer_shift(),
                      IsPreciseScrollEvent(main->window()));
  });
  main->on_gallery_key([this](slint::SharedString text, bool pressed,
                             bool ctrl, bool alt, bool shift, bool meta) {
    if (SyncGalleryInputFocus())
      SendKeyInput(std::string(text), pressed, ctrl, alt, shift, meta);
  });
  main->on_open_gallery([this] { ShowGalleryWindow(); });
  main->on_respond_host_approval([this](slint::SharedString id, bool accept) {
    const std::string key(id);
    if (key.starts_with(kLanApprovalPrefix)) {
      if (lan_) lan_->RespondApproval(key.substr(kLanApprovalPrefix.size()), accept);
      SyncHostApprovalUi();
      return;
    }
    if (key.starts_with(kIdApprovalPrefix)) {
      RespondIdApproval(key.substr(kIdApprovalPrefix.size()), accept);
      SyncHostApprovalUi();
      return;
    }
    if (accept && support_config_.enabled) {
      StopLocalAiLive("");
      SetSupportHelpRequested(false);
    }
    RespondToHostApproval(key, accept);
    SyncHostApprovalUi();
  });
  main->on_save_support_display_name([this, main] {
    const bool saved = settings_.SetLocalDisplayName(std::string(main->get_support_display_name()));
    main->set_support_display_name_save_failed(!saved);
  });
  main->on_support_help_request([this, main](bool requested) {
    if (requested) {
      const bool saved = settings_.SetLocalDisplayName(std::string(main->get_support_display_name()));
      main->set_support_display_name_save_failed(!saved);
      if (!saved) return;
      main->set_support_display_name(UiText(settings_.ConfiguredDisplayName()));
    }
    SetSupportHelpRequested(requested);
  });
  main->on_support_ai_toggle([this](bool open) { SetSupportAiOpen(open); });
  main->on_host_help_open_requested([this](bool chat) { OpenHostHelpSidebar(chat); });
  main->on_support_ai_send([this](slint::SharedString text) {
    return support_config_.enabled && ui_->main->get_support_ai_open() &&
           !HasActiveSession() && !CurrentPendingApproval() &&
           support_ai_.Send(std::string(text));
  });
  main->on_support_ai_start_live([this] {
    if (support_config_.enabled && ui_->main->get_support_ai_open() &&
        !HasActiveSession() && !CurrentPendingApproval() &&
        !voice_audio_active_.load() && !microphone_target_) support_ai_.StartLive();
  });
  main->on_support_ai_stop_live([this] { support_ai_.StopLive(); });
  main->on_support_ai_toggle_mute([this] { support_ai_.ToggleMute(); });
  main->on_support_note_changed([main](slint::SharedString note) {
    main->set_support_description_nonblank(!Trim(std::string(note)).empty());
  });
  if (gallery_window && !support_config_.enabled) {
    main->on_connect_support_device([this](slint::SharedString id) {
      ConnectSupportQueueDevice(std::string(id));
    });
    main->on_refresh_support_queue([this] { PollSupportQueue(true); });
  }
#ifdef _WIN32
  main->on_windows_service_action([this](slint::SharedString action) {
    HandleWindowsServiceAction(std::string(action));
  });
#endif
  main->on_connection_mode_changed([this, main](bool lan_mode) {
    if (!IdConnectionsAllowed()) return;
    const auto mode = lan_mode ? ConfigCenter::CONNECTION_MODE::DIRECT_IP
                               : ConfigCenter::CONNECTION_MODE::DEVICE_ID;
    if (config_center_->SetConnectionMode(mode) != 0) {
      LOG_WARN("Could not save connection mode preference");
      main->set_offline_warning(UiText(
          localization::Literal("无法保存连接模式，下次启动可能不会恢复当前模式。", localization_language_index_)));
    }
  });
  main->on_toggle_gallery_fullscreen(
      [this] { ToggleGalleryFullscreen(); });
  main->on_gallery_action(
      [this, main](slint::SharedString action, slint::SharedString value) {
        GalleryAction(std::string(action), std::string(value),
                      main->get_gallery_mode());
      });
  main->on_gallery_swap([this, main](slint::SharedString source,
                                     slint::SharedString target) {
    if (!main->get_gallery_mode()) return true;
    auto updated = ui_->gallery;
    if (!updated.SwapPositions(std::string(source), std::string(target),
                               ui_->gallery_ids))
      return true;
    if (!updated.Save(ui_->gallery_path)) return false;
    ui_->gallery = std::move(updated);
    ui_->gallery_synced = {};
    SyncGallery();
    return true;
  });
  main->on_gallery_add_device(
      [this](slint::SharedString id, slint::SharedString password,
             slint::SharedString group, bool remember) {
        return AddGalleryDevice(std::string(id), std::string(password),
                                std::string(group), remember);
      });
  main->on_gallery_add_ip(
      [this](slint::SharedString endpoint, slint::SharedString password,
             slint::SharedString group, bool remember) {
        return AddGalleryDevice(std::string(endpoint), std::string(password),
                                std::string(group), remember, true);
      });
  main->on_gallery_import_recent([this](slint::SharedString group) {
    return ImportGalleryRecent(std::string(group));
  });
  main->on_device_group_action(
      [this, main](slint::SharedString action, slint::SharedString value) {
        DeviceGroupAction(std::string(action), std::string(value),
                          main->get_gallery_mode());
      });
  main->on_device_group_save([this, main](slint::SharedString group) {
    return SaveDeviceGroups(std::string(group), main->get_gallery_mode());
  });
  main->on_recent_group_selected([this](int index) {
    if (index == 1) ui_->recent_group_filter = "";
    else if (index >= 2 && index - 2 < int(ui_->recent_filter_groups.size()))
      ui_->recent_group_filter = ui_->recent_filter_groups[index - 2];
    else ui_->recent_group_filter.reset();
    SyncMainWindow();
  });
  main->on_recent_direction_selected([this] { SyncMainWindow(); });
  main->on_rename_group(
      [this, main](slint::SharedString old_name, slint::SharedString new_name) {
        return RenameGroup(std::string(old_name), std::string(new_name),
                           main->get_gallery_mode());
      });
  main->on_delete_group([this](slint::SharedString name) {
    return DeleteGroup(std::string(name));
  });
  main->on_delete_announcement([this](slint::SharedString id,
                                          slint::SharedString revision) {
    const auto parse = [](const slint::SharedString& value)
        -> std::optional<int64_t> {
      const std::string_view text(value.data());
      int64_t number = 0;
      const auto result =
          std::from_chars(text.data(), text.data() + text.size(), number);
      if (result.ec != std::errc{} ||
          result.ptr != text.data() + text.size() || number <= 0)
        return std::nullopt;
      return number;
    };
    const auto announcement_id = parse(id);
    const auto announcement_revision = parse(revision);
    if (!announcement_id || !announcement_revision) return;
    announcements_.Dismiss(*announcement_id, *announcement_revision);
    SyncAnnouncements();
  });
  main->on_refresh_announcements([this] { announcements_.Refresh(); });
  main->on_read_all_announcements([this] {
    announcements_.ReadAll();
    SyncAnnouncements();
  });
  main->on_open_announcement_link([this](slint::SharedString link) {
    const std::string url(link);
    if (announcement_text::IsWebUrl(url)) OpenUrl(url);
  });
  main->on_open_fork_update([this](slint::SharedString id) {
    OpenForkUpdate(std::string(id));
  });
  main->on_refresh_fork_updates([this] { StartForkUpdatesFetch(); });
  main->on_read_all_fork_updates([this] { ReadAllForkUpdates(); });
  main->on_load_more_announcements([this] {
    announcements_.LoadMore();
    SyncAnnouncements();
  });
  main->on_open_announcement([this](slint::SharedString id,
                                         slint::SharedString revision) {
    const auto snapshot = announcements_.Get();
    for (const auto& item : snapshot.items) {
      if (std::to_string(item["id"].get<int64_t>()) != id.data() ||
          std::to_string(item["revision"].get<int64_t>()) != revision.data())
        continue;
      ui_->announcement_selected_id = id.data();
      ui_->announcement_selected_revision = revision.data();
      ui_->announcement_version = UINT64_MAX;
      announcements_.Read(item["id"], item["revision"]);
      SyncAnnouncements();
      break;
    }
  });
  main->window().on_close_requested([this, main] {
    // Closing DeskHub disconnects its remote sessions. The connection window
    // still minimizes to the tray without terminating the application.
    if (main->get_gallery_mode()) CloseGalleryWindow();
    else if (support_config_.enabled) {
      SetSupportAiOpen(false);
      SetSupportHelpRequested(false);
      exit_ = true;
    } else MinimizeMainWindowToTray();
    return slint::CloseRequestResponse::HideWindow;
  });
  main->on_main_title_drag([this, main](int phase, float x, float y) {
    if (ui_) {
      DragWindow(ui_->Window(main->get_gallery_mode()), phase, x, y,
                 main->get_gallery_mode() ? ui_->gallery_drag : ui_->main_drag);
    }
  });
  main->on_minimize_main_window([this, main] {
    if (ui_) {
      main->window().set_minimized(true);
    }
  });
  main->on_close_main_window([this, main] {
    if (!ui_) {
      return;
    }
    if (main->get_gallery_mode()) CloseGalleryWindow();
    else if (support_config_.enabled) {
      SetSupportAiOpen(false);
      SetSupportHelpRequested(false);
      exit_ = true;
    } else MinimizeMainWindowToTray();
    main->hide();
  });
  main->on_copy_local_id([this] {
    if (server_switching_ || !client_id_[0]) return false;
    if (!SDL_SetClipboardText(client_id_)) {
      LOG_WARN("Copy local id failed: {}", SDL_GetError());
      return false;
    }
    return true;
  });
  main->on_is_invite([](slint::SharedString input) {
    return !TemporaryPassword::Normalize(std::string_view(input)).empty();
  });
  main->on_parse_invite_uses([](slint::SharedString value) {
    const std::string_view text(value);
    int uses = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, uses);
    return result.ec == std::errc{} && result.ptr == end && uses > 0 &&
           uses <= TemporaryPassword::max_uses ? uses : 0;
  });
  main->on_manage_invite([this, main](slint::SharedString action, int minutes, int uses) {
    ManageInvite(main->get_lan_mode(), std::string(action), minutes, uses);
    SyncTemporaryPassword();
  });
  main->on_copy_password([this](slint::SharedString password) {
    return !server_switching_ && !password.empty() && clipboard_.SetLocalTextWithoutSync(std::string(password));
  });
  main->on_signal_reconnect_requested([this](bool register_device) {
    if (!config_center_->HasActiveGateway()) {
      offline_warning_text_ =
          "No gateway is enabled. Open Gateways to enable Official or a custom gateway.";
      show_offline_warning_window_ = true;
      return;
    }
    if (!server_switching_ && (!HasRegistration() ||
        (managed_host_frontend_ && config_center_->IsSelfHosted() && !client_id_[0]))) {
      SwitchServer(config_center_->ActiveServer());
      return;
    }
#ifdef _WIN32
    if (DetachedHostFrontend() && service_host_in_other_session_) {
      offline_warning_text_ = localization::host_other_session[localization_language_index_];
      show_offline_warning_window_ = true;
      return;
    }
#endif
    LOG_INFO("Signal reconnect requested from the status bar");
    if (ForceSignalReconnect(register_device) != 0) {
      LOG_WARN("Signal reconnect could not be started");
      offline_warning_text_ = localization::host_reconnect_failed[localization_language_index_];
      show_offline_warning_window_ = true;
    }
  });
  main->on_toggle_password_visibility([this, main] {
    show_password_ = !show_password_;
    main->set_password_visible(show_password_);
  });
  main->on_reset_password([this, main](slint::SharedString value) {
    const std::string password(value);
    if (!main->get_lan_mode()) return RequestPasswordChange(password);
    if (!lan::ValidPassword(password)) return false;
    if (!LanAvailable()) return true;  // The initialization error is shown on the main view.
    try {
      lan_error_.clear();
      lan_->SetPassword(password);
      main->set_lan_password_pending(lan_->password_pending());
    } catch (const std::exception& error) {
      lan_error_ = error.what();
    }
    return true;
  });
  main->on_refresh_password([this] {
    const auto password = GenerateRandomPassword(password_saved_);
    if (!password) {
      LOG_ERROR("Could not generate a random password");
      offline_warning_text_ = localization::failed[localization_language_index_];
      show_offline_warning_window_ = true;
      return;
    }
    RequestPasswordChange(*password);
  });
  main->on_lan_select_address([this, main](slint::SharedString address) {
    if (!LanAvailable()) {
      main->set_lan_endpoint_error(UiText(lan_error_.empty() ? "Busy" : lan_error_));
      return false;
    }
    try {
      lan_->identity().SelectAddress(std::string(address));
      const auto port =
          UiText(std::to_string(lan_->PortFor(std::string(address))));
      main->set_lan_listener_ip(address);
      main->set_lan_listener_ipv6(std::string(address).find(':') !=
                                  std::string::npos);
      main->set_lan_listener_port(port);
      main->set_lan_local_port(port);
      main->set_lan_port_dirty(false);
      main->set_lan_endpoint_error("");
      return true;
    } catch (const std::exception& error) {
      main->set_lan_endpoint_error(UiText(error.what()));
      return false;
    }
  });
  main->on_lan_configure([this, main](slint::SharedString address,
                                      slint::SharedString port) {
    if (!LanAvailable()) {
      main->set_lan_endpoint_error(UiText(lan_error_.empty() ? "Busy" : lan_error_));
      return false;
    }
    try {
      const auto port_number = lan::ParsePort(std::string(port));
      lan_->Configure(std::string(address), port_number);
      const auto normalized_port = UiText(std::to_string(port_number));
      main->set_lan_listener_ip(address);
      main->set_lan_listener_ipv6(std::string(address).find(':') !=
                                  std::string::npos);
      main->set_lan_listener_port(normalized_port);
      main->set_lan_local_port(normalized_port);
      main->set_lan_port_dirty(false);
      lan_error_.clear();
      main->set_lan_endpoint_error("");
      return true;
    } catch (const std::exception& error) {
      main->set_lan_endpoint_error(UiText(error.what()));
      return false;
    }
  });
  main->on_lan_reset_password([this] {
    if (LanAvailable()) {
      lan_error_.clear();
      lan_->ResetPassword();
    }
  });
  main->on_lan_copy_text([this](slint::SharedString value) {
    if (!SDL_SetClipboardText(std::string(value).c_str())) {
      lan_error_ = "Cannot copy text";
      return false;
    }
    return true;
  });
  main->on_lan_prepare_connect([this, main, gallery_window](slint::SharedString endpoint, bool use_saved_password) {
    if (ui_->Window(!gallery_window)->get_lan_open() || lan_connecting_)
      return UiText("Busy");
    try {
      const auto [address, port] = lan::ParseEndpoint(Trim(std::string(endpoint)), 52888);
      if (!LanAvailable()) return UiText(lan_error_.empty() ? "Busy" : lan_error_);
      lan_expected_key_.clear();
      lan_saved_password_ = false;
      main->set_lan_key_change("");
      main->set_lan_prompt_endpoint(UiText(lan::FormatEndpoint(address, port)));
      main->set_lan_remote_address(UiText(address));
      main->set_lan_remote_port(UiText(std::to_string(port)));
      main->set_lan_retry_after(lan_->RetryAfter(address, port));
      // History is newest first. Match both address and port, and only use
      // the latest matching record when an endpoint has been reused.
      for (const auto& [_, recent] : recent_connections_) {
        if (recent.lan.address != address ||
            recent.lan.port != port)
          continue;
        lan_expected_key_ = recent.lan.fingerprint;
        const auto origin = gallery_window ? Thumbnail::ConnectionOrigin::Background
                                           : Thumbnail::ConnectionOrigin::Foreground;
        const auto password = use_saved_password && recent.remember_password
            ? thumbnail_->LoadConnectionPassword(recent.remote_id, origin, lan_expected_key_) : "";
        if (!password.empty()) {
          lan_saved_password_ = true;
          main->set_lan_access_password(UiText(password));
          main->set_lan_remember_password(true);
        }
        break;
      }
      lan_error_.clear();
      main->set_lan_message("");
      return slint::SharedString{};
    } catch (const std::exception& error) {
      return UiText(error.what());
    }
  });
  main->on_lan_cancel_connect([this, main] {
    ui_->pending_lan_connect_mode = 0;
    if (lan_ && lan_connecting_) lan_->Close(lan_connecting_);
    lan_connecting_.reset();
    main->set_lan_connecting(false);
    main->set_lan_password_required(false);
    lan_error_.clear();
    main->set_lan_message("");
  });
  main->on_lan_probe([this, main](slint::SharedString address,
                                  slint::SharedString port) {
    try {
      ProbeLan(std::string(address), lan::ParsePort(std::string(port)));
    } catch (const std::exception& error) {
      lan_error_ = error.what();
    }
    main->set_lan_connecting(lan_connecting_ != nullptr);
    main->set_lan_message(UiText(lan_error_));
  });
  main->on_lan_connect([this, main](slint::SharedString address,
                              slint::SharedString port,
                              slint::SharedString password, bool remember, bool view_only,
                              bool request_approval) {
    if (request_approval &&
        (!main->get_lan_open() || !main->get_lan_password_required() ||
         main->get_lan_retry_after() > 0 || !main->get_lan_key_change().empty())) return;
    try {
      const bool temporary = !TemporaryPassword::Normalize(std::string_view(password)).empty();
      ConnectLan(std::string(address), lan::ParsePort(std::string(port)),
                 std::string(password), remember,
                 {.background = main->get_gallery_mode(),
                  .view_only = view_only, .temporary_password = temporary,
                  .request_approval = request_approval});
      if (lan_connecting_) {
        main->set_lan_key_change("");
        const int mode = std::exchange(ui_->pending_lan_connect_mode, 0);
        if (mode != 0) {
          ui_->pending_connect_modes[lan_connecting_->key] = {mode, {}};
          if (auto props = FindRemoteSession(lan_connecting_->key))
            props->stream_window_open_ = false;
        }
      }
    } catch (const std::exception& error) {
      lan_error_ = error.what();
    }
    main->set_lan_connecting(lan_connecting_ != nullptr);
    main->set_lan_approval_requested(lan_connecting_ && lan_connecting_->request_approval);
    main->set_lan_message(UiText(lan_error_));
  });
  const auto connect = [this, main](slint::SharedString id) {
    ConnectFromUi(std::string(id), 0, main->get_connect_view_only());
  };
  main->on_connect_requested(connect);
  main->on_connect_requested_mode(
      [this, main](slint::SharedString id, int mode) {
        ConnectFromUi(std::string(id), mode, mode == 0 && main->get_connect_view_only());
      });
  main->on_set_pending_lan_connect_mode([this](int mode) {
    ui_->pending_lan_connect_mode = mode;
  });
  main->on_format_remote_id([](slint::SharedString value) {
    return UiText(FormatRemotePeerIdInput(std::string_view(value)));
  });
  main->on_recent_connect([this, main](slint::SharedString key) {
    ConnectFromUi({}, 0, main->get_connect_view_only(), std::string(key));
  });
  main->on_recent_view_only([this](slint::SharedString key) {
    ConnectFromUi({}, 0, true, std::string(key));
  });
  main->on_recent_connect_mode([this](slint::SharedString key, int mode) {
    ConnectFromUi({}, mode, false, std::string(key));
  });
  main->on_export_connections([this] { ExportConnectionsWithPasswords(); });
  main->on_import_connections([this] { ImportConnectionsWithPasswords(); });
  main->on_apply_quick_gateway([this, main] {
    return ApplyQuickGatewayFromUi(main->get_gallery_mode());
  });
  main->on_select_gateway([this](slint::SharedString id) {
    SelectGatewayFromUi(std::string(id));
  });
  main->on_toggle_official_gateway_enabled([this](bool enabled) {
    ToggleOfficialGatewayEnabledFromUi(enabled);
  });
  main->on_toggle_gateway_enabled(
      [this](slint::SharedString id, bool enabled) {
        ToggleGatewayEnabledFromUi(std::string(id), enabled);
      });
  main->on_save_gateway([this, main](slint::SharedString edit_id,
                                     slint::SharedString name,
                                     slint::SharedString host,
                                     slint::SharedString port) {
    return SaveGatewayFromUi(std::string(edit_id), std::string(name),
                             std::string(host), std::string(port),
                             main->get_gallery_mode());
  });
  main->on_delete_gateway([this](slint::SharedString id) {
    DeleteGatewayFromUi(std::string(id));
  });
  main->on_confirm_connect_gateway(
      [this](slint::SharedString host, int port, bool self_hosted) {
        ConfirmConnectGateway(std::string(host), port, self_hosted);
      });
  main->on_cancel_connect_gateway([this] { CancelConnectGateway(); });
  main->on_recent_disconnect([this](slint::SharedString id) {
    const std::string remote_id(id);
    if (auto props = FindRemoteSession(remote_id);
        props && props->connection_status_ == MiniRtcConnectionConnected &&
        !props->closing_) {
      DisconnectSession(props->remote_id_);
      SyncMainWindow();
    }
  });
  main->on_recent_edit_alias(
      [this](slint::SharedString id, slint::SharedString alias) {
        const std::string remote_id(id);
        const std::string trimmed = Trim(std::string(alias));
        if (trimmed.empty()) {
          settings_.EraseRecentConnectionAlias(remote_id);
        } else {
          settings_.SetRecentConnectionAlias(remote_id, trimmed);
        }
        settings_.SaveRecentConnectionAliases();
        reload_recent_connections_ = true;
        ui_->gallery_synced = {};
      });
  main->on_save_recent_password([this](slint::SharedString id, bool lock_screen,
                                       slint::SharedString input, bool blank) -> slint::SharedString {
    const auto error = [this](const char* message) {
      return UiText(localization::Literal(message, localization_language_index_));
    };
    const std::string key(id);
    const auto row = std::find_if(recent_connections_.begin(), recent_connections_.end(),
        [&](const auto& entry) {
          return entry.second.controller_id.empty() &&
                 RecentConnectionKey(entry.first, entry.second) == key;
        });
    if (!thumbnail_ || row == recent_connections_.end())
      return error("无法保存密码，请检查系统凭据库后重试。");
    const auto& remote_id = row->second.remote_id;
    const auto history = row->second.source_history_directory.empty() ? thumbnail_
        : settings_.HistoryForDirectory(row->second.source_history_directory);
    if (blank && (!lock_screen || row->second.platform != HostPlatform::Windows))
      return error("此设备暂不支持自动解锁。");
    unlock::Password password;
    password.blank = blank;
    password.text.assign(input.data(), input.size());
    if (lock_screen) {
      if ((row->second.platform != HostPlatform::Windows && row->second.platform != HostPlatform::Linux &&
           row->second.platform != HostPlatform::Unknown) ||
          !unlock::EditPassword(history->UnlockHistoryKey(remote_id), password))
        return error("无法保存密码，请检查系统凭据库后重试。");
    } else {
      if (!lan::ValidPassword(password.text))
        return error("访问密码必须为 6 位英文字母或数字，区分大小写。");
      const auto result = history->EditConnectionPassword(remote_id, password.text);
      if (result == Thumbnail::PasswordEditResult::MissingFingerprint)
        return error("请先通过此域名连接并勾选「保存密码」，以确认设备身份。");
      if (result != Thumbnail::PasswordEditResult::Saved)
        return error("无法保存密码，请检查系统凭据库后重试。");
      ReloadRecentConnections();
    }
    return {};
  });
  main->on_recent_delete([this](slint::SharedString selected) {
    const std::string key(selected);
    const auto row = std::find_if(recent_connections_.begin(), recent_connections_.end(),
        [&](const auto& entry) { return RecentConnectionKey(entry.first, entry.second) == key; });
    if (row == recent_connections_.end()) return;
    const auto& connection = row->second;
    const auto history = connection.source_history_directory.empty() ? thumbnail_
        : settings_.HistoryForDirectory(connection.source_history_directory);
    if (history->DeleteThumbnail(row->first) != 0) return;
    const auto& remote_id = connection.remote_id;
    const auto other_row = std::find_if(recent_connections_.begin(), recent_connections_.end(),
        [&](const auto& entry) { return &entry != &*row && entry.second.remote_id == remote_id; });
    if (other_row == recent_connections_.end()) {
      if (ui_->gallery.HasAssignments(remote_id) && !ui_->gallery.Contains(remote_id)) {
        auto updated = ui_->gallery;
        updated.Forget(remote_id);
        if (updated.Save(ui_->gallery_path)) ui_->gallery = std::move(updated);
      }
      settings_.EraseRecentConnectionAlias(remote_id);
      settings_.SaveRecentConnectionAliases();
    }
    reload_recent_connections_ = true;
  });
  main->on_browse_save_path([this, main, gallery_window] {
    const auto& title =
        localization::file_transfer_save_path[localization_language_index_];
#if _WIN32
    if (exit_ || ui_->file_dialog_open) return;
    const HWND owner = main->window().win32_hwnd();
    if (!owner) return;
    try {
      std::stop_source stop;
      std::packaged_task<std::string()> select(
          [owner, title, initial_folder = std::string(main->get_file_save_path()),
           token = stop.get_token()] {
            return ChooseWindowsFolder(owner, title, initial_folder, token);
          });
      auto result = select.get_future();
      std::thread(std::move(select)).detach();
      ui_->receive_folder_dialog.emplace(gallery_window, std::move(stop),
                                         std::move(result));
      main->set_receive_folder_pending(true);
      ui_->file_dialog_open = true;
    } catch (const std::system_error& error) {
      LOG_WARN("Failed to start the Windows folder picker: {}", error.what());
    }
#else
    (void)gallery_window;
    const char* folder = tinyfd_selectFolderDialog(
        title.c_str(),
        file_transfer_save_path_buf_[0] ? file_transfer_save_path_buf_
                                        : nullptr);
    if (folder) {
      main->set_file_save_path(folder);
    }
#endif
  });
  BindTrustedDeviceCallbacks(gallery_window);
  main->on_check_proxy([this, main] {
    if (ui_->proxy_check.valid()) return;
    const auto mode = static_cast<ProxyMode>(main->get_proxy_mode_index());
    auto endpoint = mode == ProxyMode::System ? FixedSystemProxy() :
        ConfigCenter::NormalizeNetworkProxy(std::string(main->get_signaling_proxy()));
    if (!endpoint || endpoint->empty()) {
      main->set_proxy_check_result(UiText((mode == ProxyMode::System ? localization::proxy_system_missing :
          localization::network_proxy_invalid)[localization_language_index_]));
      return;
    }
    const auto current = config_center_->GetProxySettings();
    const std::string user = mode == ProxyMode::Manual ? std::string(main->get_proxy_username()) : "";
    std::string password = mode == ProxyMode::Manual ? std::string(main->get_proxy_password()) : "";
    if (!user.empty() && password.empty() && current.username == user && current.url == *endpoint &&
        !config_center_->GetProxyPassword(current, password)) {
      main->set_proxy_check_result(UiText(localization::network_proxy_invalid[localization_language_index_]));
      return;
    }
    const bool self_hosted = main->get_self_hosted_enabled();
    const auto host = self_hosted ? std::string(main->get_server_host()) : config_center_->GetDefaultServerHost();
    const int port = self_hosted ? ParsePort(main->get_server_port()).value_or(0) :
        mode == ProxyMode::SignalingOnly ? config_center_->GetDefaultSignalServerPort() : ConfigCenter::PublicProxySignalPort();
    if (mode == ProxyMode::System) main->set_system_proxy_display(UiText(*endpoint));
    MiniRtcSignalServerAddress parsed{};
    if (MiniRtcParseSignalServerAddress(host.data(), host.size(), &parsed) != 0 || port < 1 || port > 65535) {
      main->set_proxy_check_result(UiText(localization::proxy_unreachable[localization_language_index_]));
      return;
    }
    ui_->proxy_check_target = std::string(parsed.host) + ":" + std::to_string(parsed.port ? parsed.port : port);
    ui_->proxy_check_gallery = main->get_gallery_mode();
    ui_->proxy_check_revision = main->get_proxy_draft_version();
    ui_->main->set_proxy_check_pending(true);
    ui_->Window(true)->set_proxy_check_pending(true);
    main->set_proxy_check_result("");
    ui_->proxy_check = std::async(std::launch::async, [url = *endpoint, user, password = std::move(password), host, port] {
      const MiniRtcNetworkProxy proxy{sizeof(proxy), MiniRtcNetworkProxyVersion, url.c_str(), user.c_str(), password.c_str()};
      return MiniRtcCheckNetworkProxy(&proxy, host.c_str(), port);
    });
  });
  main->on_save_settings([this, main] {
    return SaveSettingsFromUi(main->get_gallery_mode());
  });
  main->on_cancel_settings([this, main] {
    ResetSettingsUi(main->get_gallery_mode());
  });
#if defined(__OHOS__)
  main->on_refresh_autostart_status([] { RefreshHarmonyAutostartStatus(); });
#endif
  main->on_select_server([this, gallery_window](int index) {
    SelectDraftServer(gallery_window, index);
  });
  main->on_edit_server([this, gallery_window](int index) {
    EditDraftServer(gallery_window, index);
  });
  main->on_save_self_hosted_settings([this, gallery_window] {
    return ValidateSelfHostedSettingsFromUi(gallery_window);
  });
  main->on_remove_server([this, main, gallery_window] {
    auto& draft = server_drafts_[gallery_window];
    const int index = main->get_server_edit_index();
    if (index <= 0 || index >= static_cast<int>(draft.size()) ||
        draft[index].Key() == config_center_->ActiveServer().Key()) return;
    const int selected = main->get_server_index();
    draft.erase(draft.begin() + index);
    server_draft_dirty_[gallery_window] = true;
    RefreshServerDraft(gallery_window, selected == index ? -1 : selected - (selected > index));
  });
  main->on_cancel_self_hosted_settings([this, main, gallery_window] {
    if (!main->get_gateway_quick_apply()) {
      SelectDraftServer(gallery_window, main->get_server_index());
      return;
    }
    main->set_self_host_settings_error("");
    if (main->get_gateway_quick_apply()) {
      main->set_self_hosted_enabled(config_center_->IsSelfHosted());
    }
    const std::string host = config_center_->GetSignalServerHost();
    main->set_server_host(UiText(host));
    const int signal_port = config_center_->GetSignalServerPort();
    main->set_server_port(signal_port > 0
                                   ? UiText(std::to_string(signal_port))
                                   : slint::SharedString{});
  });
  main->on_server_action([this](int action) {
    const auto& change = server_switch_;
    if (!action) return CancelServerSwitch();
    if (change.state != SwitchState::Confirm && change.state != SwitchState::Rejected) return;
    const auto choice = action == 2 ? SwitchAction::Register :
        change.state == SwitchState::Confirm || change.action == SwitchAction::Reuse
            ? SwitchAction::Reuse : SwitchAction::Select;
    SwitchServer(change.target, choice, change.expected_id);
  });
  main->on_cancel_update([this] {
#if CROSSDESK_HAS_UPDATER
    const auto& latest = update_checker_->latest();
    if (updater_ && latest) updater_->Defer(latest->update_envelope);
    if (updater_ && updater_->busy() && !updater_->downloading_in_background()) updater_->Cancel();
#endif
  });
  main->on_open_manual_download([this] {
    const auto& latest = update_checker_->latest();
    OpenUrl(latest && !latest->download_url.empty()
                ? latest->download_url
                : "https://github.com/baardove/crossdesk_en/releases");
  });
  main->on_open_download([this, main] {
#if CROSSDESK_HAS_UPDATER
    const auto& latest = update_checker_->latest();
    if (updater_ && updater_->busy()) return;
    if (updater_ && latest && updater_->Available(latest->update_envelope, latest->version)) {
      // A manual choice, including dismissing the confirmation, takes
      // precedence over this launch's idle timer.
      updater_->Defer(latest->update_envelope);
      ui_->confirming_update = latest->update_envelope;
      main->set_about_open(false);
      main->set_update_open(true);
      main->set_update_confirm_open(true);
      return;
    }
#endif
    main->invoke_open_manual_download();
  });
  main->on_confirm_update([this, main] {
    if (!main->get_update_confirm_open()) return;
    for (const auto& window : {ui_->main, ui_->wall})
      window->set_update_confirm_open(false);
#if CROSSDESK_HAS_UPDATER
    const auto& latest = update_checker_->latest();
    if (!updater_ || updater_->busy() || !latest || !update_checker_->update_available() ||
        ui_->confirming_update != latest->update_envelope ||
        !updater_->Available(latest->update_envelope, latest->version)) return;
    updater_->Start(latest->update_envelope, config_center_->GetUpdateProxy());
    // Disable both windows immediately, before the next polling tick.
    for (const auto& window : {ui_->main, ui_->wall}) {
      window->set_update_download_state(ui::UpdateDownloadState::Idle);
      window->set_update_install_busy(updater_->busy());
      window->set_update_install_failed(
          updater_->state() == updater::Controller::State::Failed);
      window->set_update_install_status("");
    }
#endif
  });
  about::Populate(ui_->Window(gallery_window));
  main->on_open_about_link([this](slint::SharedString url) {
    const std::string link(url);
    if (link.starts_with("https://")) OpenUrl(link);
  });
  main->on_open_website([this] { OpenUrl("https://crossdesk.cn"); });
  main->on_prepare_vb_cable([this] {
#ifdef _WIN32
    std::lock_guard lock(incoming_microphone_mutex_);
    StartVbCableSetupLocked();
#endif
  });
  main->on_open_feedback_github([this, main] {
    if (!OpenUrl("https://github.com/kunkundi/crossdesk/issues/new/choose")) {
      main->set_feedback_succeeded(false);
      main->set_feedback_status(UiText(localization::Literal(
          "无法打开浏览器，请访问 GitHub 项目页面。", localization_language_index_)));
    }
  });
  main->on_copy_diagnostics([this](bool failure) {
    const auto text = DiagnosticReport(failure);
    if (text.empty()) return false;
    return SDL_SetClipboardText(text.c_str());
  });
  main->on_export_diagnostic_logs([this] { ExportDiagnosticLogs(); });
  main->on_open_afdian_sponsor([this] {
    OpenUrl("https://afdian.com/a/kunkundi");
  });
  main->on_open_github_sponsor([this] {
    OpenUrl("https://github.com/sponsors/kunkundi");
  });
  main->on_open_kofi_sponsor([this] {
    OpenUrl("https://ko-fi.com/kunkundi");
  });
  main->on_dismiss_release_welcome([this] {
    ui_->main->set_release_welcome_open(false);
    // Retry if the initial write failed while the dialog was on screen.
    if (config_center_->GetLastPresentedRelease() != CROSSDESK_VERSION &&
        config_center_->SetLastPresentedRelease(CROSSDESK_VERSION) != 0) {
      LOG_WARN("Could not persist the displayed release version");
    }
  });
  main->on_check_for_updates([this] {
    update_checker_->RequestCheck();
    SyncMainWindow();
  });
  main->on_connection_cancel([this] {
    ui_->pending_connect_modes.erase(ui_->connection_dialog_remote_id);
    DisconnectSession(ui_->connection_dialog_remote_id);
    re_enter_remote_id_ = true;
    show_connection_status_window_ = false;
  });
  main->on_connection_retry([this] {
    const auto id = ui_->connection_dialog_remote_id;
    const auto props = FindRemoteSession(id);
    const auto error = reconnect_errors_.find(id);
    if (error == reconnect_errors_.end() && (!props || !props->join_error_)) return;
    auto mode = error != reconnect_errors_.end() ? error->second.mode
        : RemoteSession::StartMode{ui_->connection_dialog_gallery, props->view_only_.load(),
                                   props->used_temporary_password_, props->support_queue_};
    if (props) {
      ConnectTo(id, props->remote_password_, props->remember_password_, true, mode,
                props->gateway_host_, props->gateway_port_, props->gateway_self_hosted_);
    } else {
      mode.temporary_password = false;
      const auto gateway = error->second.gateway;
      ConnectTo(id, "", false, true, mode, gateway.host, gateway.port, gateway.self_hosted);
    }
    SyncConnectionDialog();
  });
  main->on_connection_acknowledge([this] {
    const auto& id = ui_->connection_dialog_remote_id;
    const auto props = FindRemoteSession(id);
    if (reconnect_errors_.count(id) ||
        (props && (props->join_error_ || props->connection_status_ == MiniRtcConnectionNoSuchTransmissionId ||
                   props->connection_status_ == MiniRtcConnectionRemoteUnavailable))) {
      DisconnectSession(id);
      re_enter_remote_id_ = true;
    }
    show_connection_status_window_ = false;
  });
  main->on_connection_submit_password([this](slint::SharedString value,
                                             bool remember) {
    const auto props = FindRemoteSession(ui_->connection_dialog_remote_id);
    auto password = TemporaryPassword::Normalize(std::string_view(value));
    const bool temporary = !password.empty();
    if (!temporary) password = std::string(value);
    if (!props || (!temporary && !lan::ValidPassword(password))) return;
    if (!props->connection_auth_.Begin(password)) return;
    std::memset(props->remote_password_, 0, sizeof(props->remote_password_));
    std::memcpy(props->remote_password_, password.data(), password.size());
    props->used_temporary_password_ = temporary;
    props->remember_password_ = remember && !temporary;
    props->rejoin_ = true;
    need_to_rejoin_ = true;
  });
  main->on_connection_request_approval([this, main] {
    if (!main->get_connection_dialog_open() || !main->get_connection_approval_available()) return;
    const auto props = FindRemoteSession(ui_->connection_dialog_remote_id);
    if (props && !props->support_queue_ && RequestIdApproval(props)) SyncConnectionDialog();
  });
  main->on_open_permissions([this, main] {
#ifdef __APPLE__
    mac_permission_dialog_dismissed_ = false;
    mac_permission_dialog_requested_ = true;
    show_request_permission_window_ = true;
    if (main->get_gallery_mode()) ShowMainWindow();
#endif
  });
  main->on_dismiss_permissions([this] {
#ifdef __APPLE__
    mac_permission_dialog_dismissed_ = true;
    mac_permission_dialog_requested_ = false;
    show_request_permission_window_ = false;
#endif
  });
  main->on_retry_permission_migration([this] {
#ifdef __APPLE__
    StartMacPermissionMigration(true);
#endif
  });
  main->on_request_screen_recording_permission([this] {
#ifdef __APPLE__
    OpenScreenRecordingPreferences();
    mac_screen_recording_permission_requested_ = true;
    RefreshMacPermissionStatus(true);
#endif
  });
  main->on_install_virtual_microphone([this] {
#ifdef __APPLE__
    OpenMacMicrophoneInstaller();
#endif
  });
  main->on_request_accessibility_permission([this] {
#ifdef __APPLE__
    OpenAccessibilityPreferences();
    mac_accessibility_permission_requested_ = true;
    RefreshMacPermissionStatus(true);
#endif
  });
  main->on_open_portable_service([this] {
#if _WIN32 && CROSSDESK_PORTABLE
    if (portable_service_install_state_.load(std::memory_order_acquire) ==
        PortableServiceInstallState::installing) return;
    JoinPortableWindowsServiceInstallThread();
    portable_service_prompt_checked_ = false;
    CheckPortableWindowsService();
    portable_service_needs_repair_ =
        portable_service_needs_repair_ || portable_service_installed_;
    portable_service_install_state_.store(PortableServiceInstallState::idle,
                                          std::memory_order_release);
    show_portable_service_install_window_ = true;
    ShowMainWindow();
#endif
  });
  main->on_install_portable_service([this, main] {
#if _WIN32 && CROSSDESK_PORTABLE
    portable_service_do_not_remind_ = false;
    main->set_portable_service_do_not_remind(false);
    if (main->get_gallery_mode()) ui_->main->show();
    StartPortableWindowsServiceInstall();
#endif
  });
  main->on_cancel_portable_service([this, main] {
#if _WIN32 && CROSSDESK_PORTABLE
    if (portable_service_install_state_.load(std::memory_order_acquire) ==
        PortableServiceInstallState::installing) {
      return;
    }
    portable_service_do_not_remind_ =
        main->get_portable_service_do_not_remind();
    if (portable_service_do_not_remind_ && !portable_service_needs_repair_) {
      portable_service_prompt_suppressed_ = true;
      config_center_->SetPortableServicePromptSuppressed(true);
      show_portable_service_prompt_suppressed_window_ = true;
    }
    show_portable_service_install_window_ = false;
#endif
  });
  main->on_acknowledge_portable_service([this] {
#if _WIN32 && CROSSDESK_PORTABLE
    show_portable_service_install_window_ = false;
    portable_service_installed_ =
        portable_service_install_state_.load(std::memory_order_acquire) ==
        PortableServiceInstallState::succeeded;
    JoinPortableWindowsServiceInstallThread();
#endif
  });
  main->on_acknowledge_portable_service_suppressed([this] {
#if _WIN32 && CROSSDESK_PORTABLE
    show_portable_service_prompt_suppressed_window_ = false;
#endif
  });
}

bool GuiApplication::SaveClipboardSyncSetting(bool enabled) {
  if (config_center_->IsClipboardSyncEnabled() == enabled) return true;
  if (config_center_->SetClipboardSyncEnabled(enabled) != 0) return false;
  clipboard_.SetSyncEnabled(enabled);
  RefreshHostCapabilities();
  for (const auto& window : {ui_->main, ui_->wall})
    window->set_clipboard_sync_enabled(enabled);
  for (auto& [_, view] : ui_->streams) {
    view.window->set_clipboard_globally_enabled(enabled);
    view.window->set_clipboard_save_error("");
  }
  return true;
}

void GuiApplication::BindStreamCallbacks(StreamView& view) {
  auto& stream = view.window;
  stream->set_session_unlock_can_save(unlock::VaultAvailable());
  stream->on_submit_session_unlock([this, &view](slint::SharedString text, bool remember, bool blank) {
    if (text.size() > 1024) return;
    auto password = std::make_shared<unlock::Password>();
    password->blank = blank;
    password->text.assign(text.data(), text.size());
    SubmitSessionUnlock(view.session, std::move(password), remember);
  });
  stream->on_cancel_session_unlock([&view] {
    auto& state = view.session->unlock_;
    std::lock_guard lock(state.mutex);
    state.to_save.reset();
    state.saved.reset();
    state.step = unlock::Step::done;
    state.notice.clear();
  });
#if defined(__APPLE__)
  stream->on_fullscreen_video_inset([&view](float width, float height) {
    return StreamWindowVideoTransitionInset(view.window->window().appkit_view(), width, height);
  });
#endif
#ifndef __OHOS__
  stream->set_sensitivity_capture_enabled(true);
  stream->on_toggle_game_mode([this, &view] {
    if (view.window->get_game_mode_enabled()) {
      EndGameMouse(view);
      return;
    }
    if (!view.session->relative_mouse_supported_ || !AcceptStreamInput(view)) return;
    ReleasePressedMouseButtons();
    view.window->invoke_reset_pressed_input();
    keyboard_.TakeEscapePress();
    ResetPointerMotion();
    view.window->set_game_mode_enabled(true);
  });
  stream->on_capture_game_mouse([this, &view](float x, float y) {
    if (!AcceptStreamInput(view) || !view.window->get_game_mode_enabled() ||
        !view.session->relative_mouse_supported_) return;
    // Capture begins over the actual video, even with custom desktop pointer gain.
    if (!MapRemotePointer(*view.session, x, y, false)) return;
    FlushPointerMove();
    if (!view.window->window().set_relative_mouse_capture(true)) {
      EndGameMouse(view);
      view.window->invoke_show_drop_error(UiText(localization::Literal(
          "无法捕获游戏鼠标", localization_language_index_)));
      return;
    }
    view.game_motion = {};
    view.window->set_game_mouse_active(true);
  });
#endif
  stream->on_pointer_left_video([&view] {
    using Capture = StreamView::SensitivityCapture;
    if (view.sensitivity_capture == Capture::Unavailable ||
        view.sensitivity_capture == Capture::HandoffInside) {
      view.sensitivity_capture = Capture::Ready;
      view.sensitivity_motion = {};
    }
  });
  stream->on_native_cursor_changed([&view] { view.SyncNativeCursor(); });
  stream->on_place_control_pointer([&view](float x, float y) {
    return PlaceStreamControlPointer(view.window->window(), x, y);
  });
  stream->set_clipboard_globally_enabled(config_center_->IsClipboardSyncEnabled());
  stream->set_clipboard_enabled(view.session->clipboard_sync_enabled_.load());
  stream->on_toggle_clipboard([this, &view] {
    if (view.session->view_only_ || !config_center_->IsClipboardSyncEnabled()) return;
    const auto& device = view.session->device_preference_key_;
    const bool enabled = !view.session->clipboard_sync_enabled_.load();
    if (config_center_->SetDeviceClipboardSyncEnabled(device, enabled) != 0) {
      view.window->set_clipboard_save_error(UiText(
          localization::Literal("保存失败，请重试", localization_language_index_)));
      return;
    }
    clipboard_.SetDeviceSyncEnabled(device, enabled);
    for (auto& [_, other] : ui_->streams) {
      if (other.session->device_preference_key_ == device) {
        other.window->set_clipboard_enabled(enabled);
        other.window->set_clipboard_save_error("");
      }
    }
  });
  stream->set_mouse_sensitivity_percent(config_center_->GetMouseSensitivityPercent());
  stream->set_wheel_sensitivity_percent(
      config_center_->GetWheelSensitivityPercent(view.session->device_preference_key_));
  stream->on_save_input_sensitivity([this, &view](int mouse, int wheel) {
    auto& window = view.window;
    const int old_mouse = config_center_->GetMouseSensitivityPercent();
    const auto& device = view.session->device_preference_key_;
    const int old_wheel = config_center_->GetWheelSensitivityPercent(device);
    if (mouse == old_mouse && wheel == old_wheel) return;
    if (config_center_->SetInputSensitivity(device, mouse, wheel) != 0) {
      window->set_mouse_sensitivity_percent(old_mouse);
      window->set_wheel_sensitivity_percent(old_wheel);
      window->set_sensitivity_error(UiText(localization::Literal(
          "保存失败，请重试", localization_language_index_)));
      return;
    }
    for (auto& [_, other] : ui_->streams) {
      if (mouse != old_mouse) other.window->set_mouse_sensitivity_percent(mouse);
      if (other.session->device_preference_key_ == device) {
        other.window->set_wheel_sensitivity_percent(wheel);
        other.window->set_sensitivity_error("");
      }
    }
    if (mouse != old_mouse) ResetPointerMotion();
  });
  stream->set_invert_wheel(config_center_->IsWheelInverted(view.session->device_preference_key_));
  stream->on_save_invert_wheel([this, &view](bool inverted) {
    const auto& device = view.session->device_preference_key_;
    if (config_center_->SetWheelInverted(device, inverted) != 0) {
      view.window->set_invert_wheel(config_center_->IsWheelInverted(device));
      view.window->set_sensitivity_error(UiText(localization::Literal(
          "保存失败，请重试", localization_language_index_)));
      return;
    }
    for (auto& [_, other] : ui_->streams) {
      if (other.session->device_preference_key_ != device) continue;
      other.window->set_invert_wheel(inverted);
      other.window->set_sensitivity_error("");
    }
  });
#ifdef _WIN32
  stream->set_global_keyboard_hook_visible(true);
  stream->set_global_keyboard_hook(config_center_->IsGlobalKeyboardHookEnabled());
  stream->on_save_global_keyboard_hook([this, &view](bool enabled) {
    if (config_center_->SetGlobalKeyboardHook(enabled) != 0) {
      view.window->set_global_keyboard_hook(config_center_->IsGlobalKeyboardHookEnabled());
      view.window->set_sensitivity_error(UiText(localization::Literal(
          "保存失败，请重试", localization_language_index_)));
      return;
    }
    for (auto& [_, other] : ui_->streams) {
      other.window->set_global_keyboard_hook(enabled);
      other.window->set_sensitivity_error("");
    }
  });
#endif
  stream->set_swap_macos_ctrl_cmd(config_center_->IsSwapMacosCtrlCmd());
  stream->on_save_swap_macos_ctrl_cmd([this, &view](bool enabled) {
    auto& window = view.window;
    const bool previous = config_center_->IsSwapMacosCtrlCmd();
    if (enabled == previous) return;
    if (config_center_->SetSwapMacosCtrlCmd(enabled) != 0) {
      window->set_swap_macos_ctrl_cmd(previous);
      window->set_sensitivity_error(UiText(localization::Literal(
          "保存失败，请重试", localization_language_index_)));
      return;
    }
    window->set_sensitivity_error("");
    for (auto& [_, other] : ui_->streams)
      other.window->set_swap_macos_ctrl_cmd(enabled);
  });
  stream->on_dismiss_remote_update([&view] {
    std::lock_guard lock(view.session->remote_version_mutex_);
    view.session->remote_update_dismissed_ = true;
  });
  const auto close_window = [this, &view] {
    const auto& props = view.session;
    if (props->wall_managed_) {
      if (ui_->gallery_control_id.empty() && controlled_remote_id_ == props->remote_id_)
        ReleaseControl();
      if (microphone_target_ == props) StopMicrophone();
      props->stream_window_open_ = false;
    } else if (FindRemoteSession(props->remote_id_) == props) {
      if (view.window->get_disconnect_lock_pending()) return;
      if (view.window->invoke_load_disconnect_lock() && TryRequestDisconnectLock(view)) return;
      DisconnectSession(props->remote_id_);
    }
  };
  stream->window().on_close_requested([close_window] {
    close_window();
    // The next UI tick detaches the renderer and native chrome before hiding.
    return slint::CloseRequestResponse::KeepWindowShown;
  });
  stream->on_close_stream_window(close_window);
  stream->on_stream_title_drag([&view](int phase, float x, float y) {
    DragWindow(view.window, phase, x, y, view.drag);
  });
  stream->on_minimize_stream_window([&view] {
    view.ObserveWindowState();
#if defined(__APPLE__)
    MinimizeMacStreamWindow(view.window->window().appkit_view());
#else
    view.window->window().set_minimized(true);
#endif
  });
  stream->on_toggle_maximize_stream_window([&view] {
    view.ObserveWindowState();
    auto& window = view.window->window();
    const bool maximize = !window.is_maximized();
    view.window->set_window_maximized(maximize);
    window.set_maximized(maximize);
  });
  stream->on_open_display_window([this, &view](int tab) {
    const auto& session = view.session;
    if (tab < 0 || size_t(tab) >= view.tab_displays.size() || view.tab_displays.size() < 2 ||
        !session->display_windows_supported_ || session->closing_ ||
        session->connection_status_ != MiniRtcConnectionConnected) return;
    const int slot = view.tab_displays[tab];
    if (slot >= kMaxResolutionDisplays || view.display_windows.contains(slot)) return;
    if (slot == session->selected_display_) {
      const int next = view.tab_displays[tab == 0 ? 1 : tab - 1];
      // Keep the current tab until the replacement actually delivers video.
      if (SwitchStreamDisplay(view, next)) view.detach_after_switch.emplace(slot, next);
      return;
    }
    auto frame = session->display_windows_.Open(
        slot, std::atomic_load_explicit(&video_frame_wakeup_, std::memory_order_acquire));
    if (!frame) return;
    auto& display = view.display_windows.try_emplace(slot, std::move(frame)).first->second;
    BindDisplayWindowInput(view, slot);
    SyncStreamDisplayTabs(view, true);
    display.window->window().set_minimized(false);
    display.window->show();
#if defined(__APPLE__)
    MacActivateWindow(display.window->window().appkit_view());
#elif defined(_WIN32)
    SetForegroundWindow(display.window->window().win32_hwnd());
#elif defined(__linux__) && !defined(__OHOS__)
    auto& native = display.window->window();
    if (native.wayland_surface()) {
      platform::ActivateWaylandWindow(native.wayland_display(), native.wayland_surface(), {});
    }
#endif
  });
  stream->on_switch_display([this, &view](int tab) {
    if (tab >= 0 && size_t(tab) < view.tab_displays.size())
      SwitchStreamDisplay(view, view.tab_displays[tab]);
  });
  stream->on_send_shortcut([this, &view](slint::SharedString shortcut) {
    const auto& props = view.session;
    if (!props->peer_ || props->closing_ || props->view_only_ || !props->control_mouse_ ||
        view.window->get_modal_visible() || props->connection_status_ != MiniRtcConnectionConnected)
      return;
    const std::string_view name(shortcut.data(), shortcut.size());
    {
      std::lock_guard lock(props->remote_version_mutex_);
      if (props->remote_platform_ != HostPlatform::Windows ||
          (name == "Ctrl+Alt+Del" && props->remote_service_available_ != true))
        return;
    }
    const auto send = [&](const RemoteAction& action, const std::string& channel) {
      const auto message = action.to_json();
      if (MiniRtcSendReliableDataFrame(props->peer_, message.data(), message.size(),
                                      channel.c_str()) == 0) return true;
      view.window->invoke_show_drop_error(UiText(localization::Literal(
          "指令发送失败，请重试", localization_language_index_)));
      return false;
    };
    RemoteAction action{};
    if (name == "Win") {
      if (privacy_.Snapshot().input_blocked || !AcceptStreamInput(view)) return;
      // This is an explicit remote Windows key, independent of local modifier swapping.
      action.type = ControlType::keyboard;
      action.k = {0x5B, 0x5B, true, KeyFlag::key_down};
      if (send(action, props->keyboard_label_)) {
        action.k.flag = KeyFlag::key_up;
        send(action, props->keyboard_label_);
      }
    } else if (name == "Ctrl+Alt+Del" || name == "Win+L") {
      action.type = ControlType::service_command;
      action.c.flag = name == "Ctrl+Alt+Del" ? ServiceCommandFlag::send_sas
                                              : ServiceCommandFlag::lock_workstation;
      send(action, props->control_data_label_);
    }
  });
  stream->on_toggle_privacy([&view] { view.SendPrivacy(StreamView::PrivacyAction::Toggle); });
  stream->on_lock_privacy([&view] { view.SendPrivacy(StreamView::PrivacyAction::Relock); });
  stream->on_dismiss_privacy_unlock([&view] {
    std::lock_guard lock(view.session->privacy_status_mutex_);
    view.session->privacy_unlock_notice_ = false;
  });
  stream->on_toggle_mouse_control([this, &view] {
    const auto& props = view.session;
    if (!props->connection_established_) {
      return;
    }
    SetSessionViewOnly(props, props->control_mouse_);
    SetStreamKeyboardFocus(view, true);
  });
  stream->on_change_video_settings([&view](int quality, int frame_rate_index,
                                          int preference) {
    const auto& props = view.session;
    if (!props->peer_ ||
        props->connection_status_.load() != MiniRtcConnectionConnected)
      return;
    RemoteAction action{};
    action.type = ControlType::video_settings;
    if (frame_rate_index < 0 || frame_rate_index >= int(kVideoFrameRates.size())) return;
    action.vs = {quality, kVideoFrameRates[frame_rate_index], preference};
    if (!ValidVideoSettings(action.vs) ||
        (action.vs.frame_rate > 60 && !props->high_frame_rate_supported_))
      return;
    {
      std::lock_guard lock(props->video_settings_mutex_);
      if (!props->video_settings_supported_) return;
      action.vs.request_id = props->video_settings_.request_id + 1;
      const auto message = action.to_json();
      if (MiniRtcSendReliableDataFrame(props->peer_, message.data(), message.size(),
                                props->control_data_label_.c_str()) != 0)
        return;
      props->video_settings_ = action.vs;
      props->video_settings_pending_ = true;
      props->video_settings_failed_ = false;
      props->video_settings_request_tick_ = SDL_GetTicks();
    }
  });
  stream->on_change_remote_resolution([this, &view](int index) {
    const auto& props = view.session;
    if (!props->peer_ || props->closing_ || props->view_only_ || index < 0 ||
        props->connection_status_ != MiniRtcConnectionConnected ||
        view.resolution_choices.display_id != props->selected_display_ ||
        index >= int(view.resolution_choices.modes.size())) return;
    RemoteAction action;
    action.type = ControlType::display_resolution;
    {
      std::lock_guard lock(props->display_resolution_mutex_);
      auto& state = props->display_resolution_;
      const DisplayResolutionChange selection{props->selected_display_,
          view.resolution_choices.display_key, view.resolution_choices.modes[index]};
      // Explicitly choosing the current mode also establishes a preference.
      const auto current = std::find_if(state.displays.begin(), state.displays.end(),
          [&](const auto& display) {
            return SupportsDisplayResolution(display, selection) &&
                   display.current == selection.resolution;
          });
      if (!state.pending && current != state.displays.end()) {
        if (!remote_display_settings_.RememberResolution(props->device_preference_key_,
                current->CurrentPreference()))
          LOG_WARN("Could not save remote display resolution");
        return;
      }
      if (!state.Begin(selection, SDL_GetTicks())) return;
      action.resolution_change = state.requested;
    }
    const auto message = action.to_json();
    if (MiniRtcSendReliableDataFrame(props->peer_, message.data(), message.size(),
                                    props->control_data_label_.c_str()) != 0) {
      std::lock_guard lock(props->display_resolution_mutex_);
      if (props->display_resolution_.requested.request_id == action.resolution_change.request_id) {
        props->display_resolution_.pending = false;
        props->display_resolution_.failed = true;
      }
    }
  });
  stream->on_toggle_audio([this, &view] {
    const auto& props = view.session;
    if (!props->connection_established_) {
      return;
    }
    if (props->audio_capture_button_pressed_)
      MuteRemoteAudio(props);
    else
      UnmuteRemoteAudio(props);
    SyncAudioPlayback();
    SaveToolbarPreference(*props, &ToolbarPreferences::audio, props->audio_capture_button_pressed_);
  });
  stream->on_toggle_microphone([this, &view] {
    if (ui_->ai_live_owner) StopLocalAiLive(*ui_->ai_live_owner);
    ToggleMicrophone(view.session);
  });
  stream->on_start_voice_call([this, &view] {
    if (ui_->ai_live_owner) StopLocalAiLive(*ui_->ai_live_owner);
    StartVoiceCall(view.session->remote_id_);
  });
  stream->on_end_voice_call([this] { EndVoiceCall(); });
  stream->on_toggle_voice_mute([this] { ToggleVoiceMute(); });
  stream->on_select_file([this, &view] {
    OpenFileManager(view.session->remote_id_);
  });
#ifndef __OHOS__
  struct DropBatch {
    int x, y;
    std::vector<std::string> paths;
  };
  auto drop = [this, window = slint::ComponentWeakHandle(stream), session = view.session,
               pending = std::weak_ptr<DropBatch>{}]
      (std::optional<VideoPoint> position, std::vector<std::string> paths) mutable {
        const auto target = window.lock();
        if (!target || (*target)->get_modal_visible() || (*target)->get_fullscreen_transitioning() ||
            !session->stream_window_open_ || session->view_only_ ||
            session->closing_ ||
            session->connection_status_ != MiniRtcConnectionConnected)
          return;
        const auto& stream = *target;
        const auto local = position ? position : FileDropPosition(stream->window());
        if (!local) return;
        const float y = local->y - stream->get_video_area_top();
        if (stream->invoke_is_local_control_area(local->x, y)) return;
        std::optional<VideoPoint> point;
        {
          std::lock_guard lock(session->video_frame_mutex_);
          point = MapVideoPoint(local->x, y, stream->get_video_area_width(),
              stream->get_video_area_height(), session->video_width_, session->video_height_,
              stream->window().scale_factor());
        }
        if (!point) return;
        const auto message = UiText(localization::Literal(
            "无法发送到此位置，请在文件管理器中选择目标目录。", localization_language_index_));
        const auto remote = RemoteFilePoint(*session, *point);
        if (!remote) { stream->invoke_show_drop_error(message); return; }
        const auto [screen_x, screen_y] = *remote;
        // Winit delivers one event per path. Resolve the destination once for
        // all paths in this native drop, independent of later pointer motion.
        auto batch = pending.lock();
        if (position || !batch || batch->x != screen_x || batch->y != screen_y) {
          batch = std::make_shared<DropBatch>(DropBatch{screen_x, screen_y, {}});
          if (!position) pending = batch;
          slint::invoke_from_event_loop([this, window, session, batch, message, position] {
            if (session->closing_ || session->view_only_ || !session->stream_window_open_ || !window.lock() ||
                FindRemoteSession(session->remote_id_) != session) return;
#ifdef _WIN32
            if (position) {
              const auto target = window.lock();
              if (!target || !ConfirmWindowsFileDrop((*target)->window().win32_hwnd(),
                      localization::Literal("发送到远端", localization_language_index_), batch->paths) ||
                  session->closing_ || session->view_only_ || !session->stream_window_open_ ||
                  session->connection_status_ != MiniRtcConnectionConnected ||
                  FindRemoteSession(session->remote_id_) != session) return;
            }
#endif
            const auto error = [window, message] {
              slint::invoke_from_event_loop([window, message] {
                if (const auto target = window.lock()) (*target)->invoke_show_drop_error(message);
              });
            };
            if (!transfers_.CopyToPoint(session->remote_id_, std::move(batch->paths),
                                        batch->x, batch->y, error)) error();
          });
        }
        for (auto& path : paths) batch->paths.emplace_back(std::move(path));
      };
  stream->window().on_file_dropped([drop](const slint::SharedString& path) mutable {
    drop(std::nullopt, {std::string(path)});
  });
#ifdef _WIN32
  view.windows_file_drop = [window = slint::ComponentWeakHandle(stream), drop]
      (POINT point, std::vector<std::string> paths) mutable {
    if (const auto target = window.lock()) {
      const auto scale = (*target)->window().scale_factor();
      if (scale > 0) drop(VideoPoint{point.x / scale, point.y / scale}, std::move(paths));
    }
  };
#endif
#endif
  stream->on_toggle_stats([&view] {
    view.session->net_traffic_stats_button_pressed_ =
        !view.session->net_traffic_stats_button_pressed_;
  });
  stream->on_toggle_fullscreen([this, &view] {
#if defined(__APPLE__)
    if (IsStreamWindowFullscreenTransitioning(view.window->window().appkit_view())) return;
#endif
    EndSensitivityCapture(view);
    view.sensitivity_capture = StreamView::SensitivityCapture::Ready;
    view.ObserveWindowState();
    const bool fullscreen = !view.window->get_fullscreen_enabled();
    SetStreamFullscreen(view, fullscreen);
    SaveToolbarPreference(*view.session, &ToolbarPreferences::fullscreen, fullscreen);
  });
  stream->on_load_disconnect_lock([this, &view] {
    return remote_display_settings_.GetToolbarPreferences(view.session->device_preference_key_).lock_remote;
  });
  stream->on_save_disconnect_lock([this, &view](bool enabled) {
    SaveToolbarPreference(*view.session, &ToolbarPreferences::lock_remote, enabled);
  });
  stream->on_lock_and_disconnect([this, &view] { TryRequestDisconnectLock(view); });
  stream->on_disconnect([this, &view] {
    if (FindRemoteSession(view.session->remote_id_) == view.session)
      DisconnectSession(view.session->remote_id_);
  });
  stream->on_pointer_input([this, &view](slint::PointerEventButton button,
                                        slint::PointerEventKind kind, float x,
                                        float y) {
    if (kind == slint::PointerEventKind::Cancel) {
#ifndef __OHOS__
      view.file_drag.reset();
#endif
      // Pointer capture can end while the same window still owns the keyboard.
      if (ui_->input_display < 0 && ui_->gallery_control_id.empty() &&
          controlled_remote_id_ == view.session->remote_id_) {
        ReleasePressedMouseButtons(view.window->get_game_mouse_active());
      }
      return;
    }
    const auto mouse_button = static_cast<int>(button);
    const bool relative = view.window->get_game_mouse_active();
    const bool accepted = AcceptStreamInput(view);
#ifndef __OHOS__
    const auto drag_position = view.sensitivity_capture == StreamView::SensitivityCapture::Active
        ? view.sensitivity_motion.Position() : VideoPoint{x, y};
    if (accepted && HandleFileDrag(view, mouse_button, static_cast<int>(kind), drag_position)) return;
#endif
    bool send = false;
    if (accepted && relative) {
      send = kind != slint::PointerEventKind::Move && FlushGameMouseMotion(view);
    } else if (accepted && view.sensitivity_capture == StreamView::SensitivityCapture::Active) {
      send = kind != slint::PointerEventKind::Move && FlushSensitivityCapture(view);
    } else if (accepted) {
      send = kind == slint::PointerEventKind::Up ||
          PrepareSensitivityCapture(view, {x, y}, kind == slint::PointerEventKind::Down);
    }
    if (send) {
      SendPointerInput(mouse_button, static_cast<int>(kind), x, y,
                       view.window->get_pointer_shift(), relative);
#ifndef __OHOS__
      if (kind == slint::PointerEventKind::Down && button == slint::PointerEventButton::Left &&
          !relative && !view.window->get_game_mode_enabled() && ui_->pressed_mouse_buttons.size() == 1 &&
          ui_->pressed_mouse_buttons.count(mouse_button) && transfers_.SupportsDragSources(view.session->remote_id_) &&
          SupportsFolderHitTesting() && CanUseGlobalPointerPosition()) {
        if (auto origin = RemoteFilePoint(*view.session, {ui_->pointer_x, ui_->pointer_y})) {
          view.file_drag = std::make_shared<StreamView::FileDrag>();
          view.file_drag->origin = *origin;
          view.file_drag->press = drag_position;
          keyboard_.TakeEscapePress();
        }
      }
#endif
    }
    // A down over a letterbox or an inactive window never starts a remote drag.
    if (kind == slint::PointerEventKind::Down &&
        (!accepted || !ui_->pressed_mouse_buttons.count(mouse_button))) {
      view.window->invoke_set_remote_button(button, false);
    }
  });
  stream->on_scroll_input([this, &view](float dx, float dy, float x, float y) {
    const bool relative = view.window->get_game_mouse_active();
    if (!AcceptStreamInput(view)) return;
    const bool send = relative ? FlushGameMouseMotion(view)
        : view.sensitivity_capture == StreamView::SensitivityCapture::Active
            ? FlushSensitivityCapture(view)
            : !view.WaitingForSensitivityReentry();
    if (send)
      SendScrollInput(dx, dy, x, y, view.window->get_pointer_shift(),
                      IsPreciseScrollEvent(view.window->window()), relative);
  });
  stream->on_key_input([this, &view](slint::SharedString text, bool pressed,
                              bool control, bool alt, bool shift, bool meta) {
#ifndef __OHOS__
    if (pressed && text == slint::platform::key_codes::Escape) CancelFileDrag(view, true);
#endif
    if (!AcceptStreamInput(view) || !UpdateStreamKeyboardCapture(view)) return;
    SendKeyInput(std::string(text), pressed, control, alt, shift, meta);
  });
  stream->on_keyboard_focus_changed([this, &view](bool focused) {
    SetStreamKeyboardFocus(view, focused);
  });
  stream->on_open_ssh_terminal([this, &view] { OpenStreamSshTerminal(view); });
  stream->on_open_browser_bookmark(
      [this, &view](int index) { OpenStreamBrowserBookmark(view, index); });
  stream->on_prepare_tools_settings([this, &view](int tab) {
    OpenStreamToolsSettings(view, tab);
  });
  stream->on_terminal_option_changed([&view](int index) {
    if (index >= 0 && index < static_cast<int>(view.detected_terminals.size())) {
      view.window->set_show_custom_terminal(
          view.detected_terminals[index].id == "custom");
    }
  });
  stream->on_browser_option_changed([&view](int index) {
    if (index >= 0 && index < static_cast<int>(view.detected_browsers.size())) {
      view.window->set_show_custom_browser(
          view.detected_browsers[index].id == "custom");
    }
  });
  stream->on_ai_provider_changed([this, &view](int index) {
    const auto providers = GetAiProviders();
    if (index < 0 || index >= static_cast<int>(providers.size())) return;
    // Save current edited key into the previous provider slot before switching.
    const std::string prev_provider = view.ai_draft_config.provider;
    const std::string prev_key(view.window->get_ai_api_key());
    if (!prev_provider.empty()) {
      view.ai_draft_config.api_keys[prev_provider] = prev_key;
    }
    const auto& next = providers[index];
    view.ai_draft_config.provider = next.id;
    const auto it = view.ai_draft_config.api_keys.find(next.id);
    view.window->set_ai_api_key(
        UiText(it != view.ai_draft_config.api_keys.end() ? it->second : ""));
    ApplyAiModelList(view, next.models, next.models.empty() ? "" : next.models[0]);
    FetchStreamAiModels(view, false);
  });
  stream->on_ai_model_changed([&view](int index) {
    if (index >= 0 && index < static_cast<int>(view.ai_available_models.size())) {
      view.window->set_ai_custom_model(UiText(view.ai_available_models[index]));
    }
  });
  stream->on_ai_refresh_models([this, &view] {
    FetchStreamAiModels(view, true);
  });
  stream->on_add_browser_bookmark(
      [this, &view](slint::SharedString name, slint::SharedString scheme,
                    slint::SharedString host, slint::SharedString port_str,
                    slint::SharedString path) {
        if (!config_center_) return;
        auto bookmarks = config_center_->GetBrowserBookmarks();
        ConfigCenter::BrowserBookmark bm;
        bm.name = std::string(name);
        bm.id = bm.name + "_" + std::to_string(bookmarks.size() + 1);
        bm.scheme = std::string(scheme) == "https" ? "https" : "http";
        bm.host = std::string(host);
        int parsed_port = 0;
        try {
          const std::string ps(port_str);
          if (!ps.empty()) parsed_port = std::stoi(ps);
        } catch (...) {
          parsed_port = 0;
        }
        bm.port = (parsed_port >= 1 && parsed_port <= 65535) ? parsed_port : 0;
        bm.path = std::string(path);
        if (bm.path.empty()) bm.path = "/";
        bookmarks.push_back(std::move(bm));
        config_center_->SetBrowserBookmarks(bookmarks);
        for (auto& [_, other] : ui_->streams) SyncStreamToolsState(other);
      });
  stream->on_delete_browser_bookmark([this, &view](int index) {
    if (!config_center_) return;
    auto bookmarks = config_center_->GetBrowserBookmarks();
    if (index < 0 || index >= static_cast<int>(bookmarks.size())) return;
    bookmarks.erase(bookmarks.begin() + index);
    config_center_->SetBrowserBookmarks(bookmarks);
    for (auto& [_, other] : ui_->streams) SyncStreamToolsState(other);
  });
  stream->on_save_tools_settings([this, &view] {
    SaveStreamToolsSettings(view);
  });
  stream->on_ai_send_message([this, &view](slint::SharedString text) {
    StartAiChatTurn(view, std::string(text));
  });
  stream->on_chat_send([this, &view](slint::SharedString text) {
    if (FindRemoteSession(view.session->remote_id_) != view.session) return false;
    return SendSessionChat(view.session->remote_id_, false, std::string_view(text),
                           view.chat_generation);
  });
  stream->on_chat_opened([this, &view] { SyncStreamChat(view); });
  stream->on_ai_start_live([this, &view] { StartLocalAiLive(view.session->remote_id_); });
  stream->on_ai_stop_live([this, &view] { StopLocalAiLive(view.session->remote_id_); });
  stream->on_ai_toggle_mute([this, &view] { ToggleLocalAiMute(view.session->remote_id_); });
  stream->on_ai_stop_generation([this, &view] { StopAiChatTurn(view); });
  stream->on_ai_respond_continue([this, &view](bool accepted) {
    view.window->set_ai_continue_prompt_open(false);
    if (view.ai_continue_waiter) {
      std::lock_guard lock(view.ai_continue_waiter->mutex);
      view.ai_continue_waiter->decided = true;
      view.ai_continue_waiter->should_continue = accepted;
      view.ai_continue_waiter->cv.notify_all();
    }
    if (accepted) {
      view.window->set_ai_status_text("Continuing…");
    }
  });
  stream->on_ai_clear_chat([&view] {
    if (view.window->get_ai_busy()) return;
    view.ai_history.clear();
    ui::UpdateModelRows(*view.ai_messages_model, std::vector<ui::AiChatItem>{});
    view.window->set_ai_status_text("");
  });
  stream->on_keyboard_pointer_changed([this, &view] { UpdateStreamKeyboardCapture(view); });
}

void GuiApplication::UpdateTickInterval() {
  const auto visible = [](const auto& window) {
    return window->window().is_visible() && !window->window().is_minimized();
  };
  const bool active = exit_ || visible(ui_->main) || visible(ui_->wall) ||
      !ui_->streams.empty() || !ui_->file_browsers.empty() ||
      !ui_->batch_operations.empty() || show_connection_status_window_ ||
      !session_cleanup_tasks_.empty() || !controller_cleanup_tasks_.empty() ||
      connection_peer_cleanup_.valid() || HasActiveSession();
  // Tray actions, instance activation and incoming LAN requests are polled here.
  const auto interval = active ? 16ms : 100ms;
  if (ui_->timer.interval() != interval)
    ui_->timer.start(slint::TimerMode::Repeated, interval, [this] { Tick(); });
}

void GuiApplication::Tick() {
#if _WIN32
  if (ui_) {
    ui_->session_end.Start();  // Retry a transient native-window creation failure.
    if (ui_->session_end.Ending()) exit_ = true;
    if (ui_->session_end.ConsumeResume()) devices_.OnSystemResume();
  }
#endif
  if (exit_) {
    UpdateTickInterval();
    BeginShutdown();
    if (ShutdownDrained()) slint::quit_event_loop();
    return;
  }
  if (ui_->proxy_check.valid() && ui_->proxy_check.wait_for(0ms) == std::future_status::ready) {
    const int code = ui_->proxy_check.get();
    auto& window = ui_->Window(ui_->proxy_check_gallery);
    ui_->main->set_proxy_check_pending(false);
    ui_->Window(true)->set_proxy_check_pending(false);
    if (window->get_settings_open() && window->get_proxy_draft_version() == ui_->proxy_check_revision) {
      std::string result = (code == MiniRtcProxyWssReady ? localization::proxy_ready :
          localization::proxy_unreachable)[localization_language_index_];
      if (code > 0) result += " (CONNECT HTTP " + std::to_string(code) + ")";
      if (code == MiniRtcProxyCertificateFailed) result += " (TLS)";
      if (code == MiniRtcProxyTimeout) result += " (15 s)";
      if (code <= -1000) result += " (SOCKS5 " + std::to_string(-1000 - code) + ")";
      window->set_proxy_check_result(UiText(result + " · " + ui_->proxy_check_target));
    }
  }
  PollDiagnosticExport();
#ifdef _WIN32
  PollReceiveFolderDialog();
  TickLocalHost();
#endif
  TickLan();
  TickControllerTrust();
  SyncHostApprovalUi();
  SyncSupportModeUi();
  PollSupportQueue(false);
  PollSupportLaunch();
#ifdef _WIN32
  if (!support_config_.enabled &&
      (ui_->main->get_settings_open() || ui_->wall->get_settings_open())) {
    RefreshWindowsServiceModeUi(false);
  }
#endif
  TickMicrophone();
  TickVoiceCall();
  SyncHostVoiceWindow();
  auto& lan_dialog = ui_->Window(ui_->wall->get_lan_open());
  if (LanAvailable()) {
    const auto address = lan_->identity().settings().value("address", "");
    ui_->main->set_lan_listen_all(lan_->identity().listen_all());
    ui_->main->set_lan_password_pending(lan_->password_pending());
    ui_->main->set_lan_listening(lan_->listening());
    if (lan_connecting_ && lan_connecting_->authorized) {
      lan_dialog->set_lan_open(false);
      lan_dialog->set_lan_password_required(false);
      lan_connecting_.reset();
    } else if (lan_connecting_ && lan_connecting_->closing) {
      if (lan_connecting_->request_approval &&
          (lan_connecting_->error == "ApprovalUnavailable" ||
           lan_connecting_->error == "ApprovalDeclined" ||
           lan_connecting_->error == "ApprovalTimeout")) {
        lan_error_ = lan_connecting_->error;
        lan_dialog->set_lan_password_required(true);
      } else if (lan_connecting_->handshake_verified) {
        if (lan_expected_key_.empty() && lan_connecting_->channel &&
            lan::ValidFingerprint(lan_connecting_->channel->peer_fingerprint)) {
          lan_expected_key_ = lan_connecting_->channel->peer_fingerprint;
        }
        lan_error_.clear();
        lan_dialog->set_lan_message("");
        lan_dialog->set_lan_password_required(true);
      } else {
        const auto& observed = lan_connecting_->observed_host_key;
        if (!observed.empty()) {
          lan_dialog->set_lan_key_change(
              UiText(lan_expected_key_ + "\n↓\n" + observed));
          lan_dialog->set_lan_access_password("");
          lan_expected_key_ = observed;
          lan_saved_password_ = false;
          lan_error_ = "HostKeyChanged";
          lan_dialog->set_lan_password_required(true);
        } else if (lan_connecting_->error == "InvalidCredentials" ||
                   lan_connecting_->error == "AuthenticationRateLimited") {
          lan_dialog->set_lan_password_required(true);
        } else {
          lan_dialog->set_lan_password_required(false);
        }
      }
      lan_connecting_.reset();
    }
    lan_dialog->set_lan_connecting(lan_connecting_ != nullptr);
    lan_dialog->set_lan_approval_requested(lan_connecting_ && lan_connecting_->request_approval);
    int retry_after = 0;
    if (lan_dialog->get_lan_open()) {
      try {
        retry_after = lan_->RetryAfter(
            std::string(lan_dialog->get_lan_remote_address()),
            lan::ParsePort(std::string(lan_dialog->get_lan_remote_port())));
      } catch (const std::exception&) {
        // An incomplete address has no cooldown; input validation handles it.
      }
    }
    lan_dialog->set_lan_retry_after(retry_after);
    if (auto password = lan_->TakeNewPassword(); !password.empty())
      ui_->main->set_lan_new_password(UiText(password));
    const auto& available_interfaces = lan_->interfaces();
    const auto previous = ui_->main->get_lan_interfaces();
    bool changed = !previous || previous->row_count() != available_interfaces.size();
    for (size_t i = 0; !changed && i < available_interfaces.size(); ++i)
      changed = std::string_view(previous->row_data(i).value()) !=
                available_interfaces[i].address;
    if (changed) {
      std::vector<slint::SharedString> addresses;
      addresses.reserve(available_interfaces.size());
      std::vector<slint::SharedString> labels;
      labels.reserve(available_interfaces.size());
      for (const auto& network_interface : available_interfaces) {
        const auto& ip = network_interface.address;
        addresses.push_back(UiText(ip));
        labels.push_back(
            UiText(ip.find(':') == std::string::npos ? ip : "[" + ip + "]"));
      }
      ui_->main->set_lan_interface_labels(
          std::make_shared<slint::VectorModel<slint::SharedString>>(
              std::move(labels)));
      ui_->main->set_lan_interfaces(
          std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(addresses)));
    }
    // Keep the current displayed address while it remains available, including
    // when a previously missing preferred address returns during a port edit.
    const auto previous_address = std::string(ui_->main->get_lan_listener_ip());
    auto display_address = previous_address.empty() ? address : previous_address;
    int interface_index = -1;
    for (size_t i = 0; i < available_interfaces.size(); ++i)
      if (available_interfaces[i].address == display_address) {
        interface_index = static_cast<int>(i);
        break;
      }
    if (interface_index < 0) {
      interface_index = available_interfaces.empty() ? -1 : 0;
      display_address = interface_index == 0
          ? available_interfaces.front().address : "";
    }
    const auto port =
        UiText(std::to_string(lan_->PortFor(display_address)));
    if (previous_address != display_address) {
      // A disappearing address must not transfer its unfinished port edit to
      // another interface. Explicit selection commits the old edit first.
      if (!previous_address.empty() && ui_->main->get_lan_port_dirty()) {
        ui_->main->set_lan_access_warning_endpoint(UiText(previous_address));
        ui_->main->set_lan_access_warning("Selected LAN interface is unavailable");
      }
      ui_->main->set_lan_port_dirty(false);
      ui_->main->set_lan_endpoint_error("");
      ui_->main->set_lan_local_port(port);
    }
    ui_->main->set_lan_listener_ip(UiText(display_address));
    ui_->main->set_lan_listener_ipv6(display_address.find(':') !=
                                     std::string::npos);
    ui_->main->set_lan_listener_port(port);
    ui_->main->set_lan_interface_index(interface_index);
    ui_->main->set_lan_interface_draft_index(interface_index);
    if (!ui_->main->get_lan_port_editing() && !ui_->main->get_lan_port_dirty())
      ui_->main->set_lan_local_port(port);
    ui_->main->set_lan_listener_error(UiText(
        display_address.empty() && !lan_->identity().listen_all()
                                ? "Selected LAN interface is unavailable"
                                : lan_->ListenerError(display_address)));
    // Show failures one address at a time, without interrupting edits or another
    // dialog. A working listener must not clear another address's error.
    if (ui_->main->get_lan_mode() && ui_->main->get_can_show_release_welcome() &&
        !ui_->main->get_lan_port_editing() && !ui_->main->get_lan_port_dirty()) {
      if (auto issue = lan_->TakeListenerWarning()) {
        ui_->main->set_lan_access_warning_endpoint(
            UiText(lan::FormatEndpoint(issue->address, issue->port)));
        ui_->main->set_lan_access_warning(UiText(issue->error));
      }
    }
  }
  const auto lan_message = lan_error_.rfind("ConnectionFailed", 0) == 0
                               ? std::string("ConnectionFailed")
                               : lan_error_;
  lan_dialog->set_lan_message(UiText(lan_message));
  HandleSessionCleanup();
  HandlePasswordChangeResult();
  HandleCredentialRecovery();
  TickServerSwitch();
  if (!HasRegistration() && (managed_host_frontend_ || (IdConnectionsAllowed() && config_center_->HasActiveGateway()))) {
    signal_connection_indicator_.Reset();
    CreateConnectionPeer();
  } else if (peer_ && !config_center_->HasActiveGateway()) {
    CloseConnectionPeer();
  }
  TickSignalReconnect();
#if defined(__linux__) && !defined(__OHOS__)
  HeadlessConsole::Instance().Poll(
      signal_connected_.load(),
      [this](const std::string& password) { RequestPasswordChange(password); },
      [this] {
        const auto password = GenerateRandomPassword(password_saved_);
        if (password) RequestPasswordChange(*password);
        else HeadlessConsole::Instance().NotifyKey("console_random_failed");
      },
      [this] { exit_ = true; });
#endif

  auto clipboard_update = ClipboardController::LocalUpdate::Poll;
  SDL_Event event;
#if defined(__APPLE__)
  // Slint's winit backend owns the macOS AppKit event loop. SDL_PollEvent()
  // implicitly pumps Cocoa events, so calling it from this Slint timer would
  // re-enter winit's event handler and abort the process. Only drain events
  // that are already in SDL's queue; clipboard changes are polled below and
  // tray/window actions use direct Slint callbacks on macOS.
  while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST,
                        SDL_EVENT_LAST) > 0) {
#else
  while (SDL_PollEvent(&event)) {
#endif
    if (event.type == SDL_EVENT_QUIT) {
      exit_ = true;
#ifndef __OHOS__
#ifdef _WIN32
    } else if (event.type == SDL_EVENT_AUDIO_DEVICE_ADDED) {
      RefreshVbCableEndpoint();
      if (event.adevice.recording) session_microphone_defaults_.Refresh();
      else RecoverVbCablePlaybackDefaults();
#endif
    } else if (event.type == SDL_EVENT_AUDIO_DEVICE_REMOVED) {
#ifdef _WIN32
      RefreshVbCableEndpoint();
#endif
      HandleMicrophoneDeviceRemoved(event.adevice.which);
#endif
    } else if (event.type == SDL_EVENT_CLIPBOARD_UPDATE) {
#ifdef __OHOS__
      // Harmony's pasteboard reports content changes without an SDL owner.
      clipboard_update = ClipboardController::LocalUpdate::ExternalChange;
#else
      if (!event.clipboard.owner)
        clipboard_update = ClipboardController::LocalUpdate::ExternalChange;
      else if (clipboard_update == ClipboardController::LocalUpdate::Poll)
        clipboard_update = ClipboardController::LocalUpdate::Check;
#endif
    }
  }
  // Focus can change before the clipboard notification from the other app.
  SyncGalleryInputFocus();
  clipboard_.HandleLocalUpdate(clipboard_update);
  clipboard_.ApplyPendingRemoteText();
  ProcessAutomationRequests();
#ifndef __OHOS__
  std::string activation_token;
  bool activation_requested =
      ui_->activation_receiver && ui_->activation_receiver->TakeRequest(&activation_token);
#ifdef __APPLE__
  if (ui_->tray) {
    // Winit has finished ordering pre-existing windows by the first Slint tick.
    ui_->tray->CreatePendingStatusItem();
    const auto reopen = ui_->tray->TakeReopenRequest();
    if (reopen == MacTray::ReopenRequest::MainWindow) activation_requested = true;
    if (reopen == MacTray::ReopenRequest::Dock && !activation_requested)
      ShowWindowForDockReopen();
  }
#endif
  if (activation_requested) ShowMainWindow(activation_token);
#endif
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  if (ui_->main_activation_attempts > 0) {
    --ui_->main_activation_attempts;
    const auto& window = ui_->main->window();
    if (window.wayland_surface()) {
      if (platform::ActivateWaylandWindow(window.wayland_display(),
              window.wayland_surface(), ui_->main_activation_token))
        ui_->main_activation_attempts = 0;
    } else {
      if (!ui_->x11_focus_display) ui_->x11_focus_display = XOpenDisplay(nullptr);
      if (X11ActivateWindow(ui_->x11_focus_display, "CrossDesk"))
        ui_->main_activation_attempts = 0;
    }
    if (ui_->main_activation_attempts == 0) ui_->main_activation_token.clear();
  }
  if (ui_->tray) {
    ui_->tray->ProcessEvents();
  }
#elif defined(_WIN32)
  if (ui_->tray) {
    ui_->tray->ProcessEvents();
  }
#endif
  if (ui_->login_launch_tray.pending()) {
    bool tray_ready_now = false;
#if defined(_WIN32) || defined(__APPLE__)
    tray_ready_now = ui_->tray && ui_->tray->IsReady();
#endif
    const auto poll_time = std::chrono::steady_clock::now();
    if (ui_->login_launch_tray.Poll(poll_time, tray_ready_now) ==
        LoginLaunchTrayPolicy::Action::kRetryMinimizeToTray) {
      if (ui_->login_launch_tray.CompleteRetry(MinimizeMainWindowToTray(),
                                               poll_time) ==
          LoginLaunchTrayPolicy::Action::kShowMainWindow) {
        LOG_WARN(
            "System tray did not become ready during login startup; showing "
            "main window");
        PresentInitialMainWindow();
      }
    }
  }
  const auto now = std::chrono::steady_clock::now();

  if (!unattended_host_ && now - ui_->system_proxy_checked >= 30s) {
    ui_->system_proxy_checked = now;
    const auto active = config_center_->GetProxySettings();
    if (active.mode == ProxyMode::System && !HasActiveSession() && !config_center_->IsIpDirectOnly()
#ifdef _WIN32
        && (!managed_host_frontend_ || (pending_local_config_.is_null() && !local_host_status_.config_dirty))
#endif
        ) {
      const auto current = FixedSystemProxy();
      if (current && *current != active.url &&
          config_center_->SetProxySettings({ProxyMode::System, *current}) == 0) {
        if (PublishSharedIdentity(true)) ApplySettingsFromConfig(true);
        else config_center_->SetProxySettings(active);
      }
    }
  }
  if (now - last_rejoin_check_time_ >= 1s) {
    last_rejoin_check_time_ = now;
    PollPendingIdJoins();
    if (need_to_rejoin_) HandlePendingRejoins();
  }

#ifdef __APPLE__
  if (!ui_->keychain_preparation_started && ui_->main->window().is_visible() &&
      !ui_->main->window().is_minimized()) {
    ui_->keychain_preparation_started = true;
    std::vector<std::string> remembered;
    for (const auto& [_, record] : recent_connections_)
      if (record.remember_password && record.controller_id.empty()) remembered.push_back(record.remote_id);
    ui_->keychain_preparation = std::async(std::launch::async,
        [store = thumbnail_, cache = cache_path_, ids = std::move(remembered)] {
          return store->PrepareMacKeychain(cache, ids);
        });
  }
  if (ui_->keychain_preparation.valid() && ui_->keychain_preparation.wait_for(0ms) ==
      std::future_status::ready && ui_->keychain_preparation.get())
    reload_recent_connections_ = true;
#endif
  const bool was_reloading_recent_connections = reload_recent_connections_;
  HandleRecentConnections();
  if (was_reloading_recent_connections && !reload_recent_connections_) {
    ui_->recent_model_signature.clear();
    ui_->recent_preview_images.clear();
  }
  HandleConnectionStatusChange();
  HandlePendingPresenceProbe();
  HandlePresenceProbeTimeout();
  HandlePrivacy();
  if (privacy_settings_changed_) {
    for (const auto& window : {ui_->main, ui_->wall})
      window->set_privacy_local_unlock_allowed(config_center_->IsPrivacyLocalUnlockAllowed());
    privacy_settings_changed_ = false;
  }
  HandleScreenLock();
  HandleWindowsServiceIntegration();
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  SyncXWaylandWindowActivation();
#else
  SyncStreamKeyboardFocus();
#endif
  auto* focused_stream = focus_on_stream_window_ ? FindStreamView(controlled_remote_id_) : nullptr;
#ifdef _WIN32
  // Another window may receive the up after taking mouse capture without
  // changing keyboard focus. Repair only buttons confirmed physically up.
  using Button = slint::PointerEventButton;
  const auto recover_release = [&](Button button, int vk) {
    const int id = static_cast<int>(button);
    if (!ui_->pressed_mouse_buttons.count(id) || GetCapture() ||
        GetAsyncKeyState(vk) < 0 || !IsDesktopReceivingInput(GetThreadDesktop(GetCurrentThreadId())))
      return;
    const bool main_stream = focused_stream && ui_->input_display < 0;
    FlushPointerMove();
    ReleasePressedMouseButtons(main_stream && focused_stream->window->get_game_mouse_active(), id);
    if (main_stream) focused_stream->window->invoke_set_remote_button(button, false);
  };
  if (!ui_->pressed_mouse_buttons.empty()) {
    recover_release(Button::Right, GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON);
    recover_release(Button::Back, VK_XBUTTON1);
    recover_release(Button::Forward, VK_XBUTTON2);
  }
#endif
  if (focused_stream) {
    UpdateStreamKeyboardCapture(*focused_stream);
#ifndef __OHOS__
    const auto& drag = focused_stream->file_drag;
    if (drag && ((drag->drop_target.valid() && now >= drag->release_deadline) ||
        (focused_stream->sensitivity_capture != StreamView::SensitivityCapture::Active &&
         keyboard_.TakeEscapePress()))) CancelFileDrag(*focused_stream, true);
#endif
  }
  if (devices_.TakeFullscreenToggle() && focused_stream && ui_->gallery_control_id.empty()) {
    if (ui_->input_display < 0) {
      focused_stream->window->invoke_toggle_fullscreen();
    } else {
      focused_stream->display_windows.at(ui_->input_display).window->invoke_toggle_fullscreen();
    }
  }
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  devices_.SetKeyboardLayoutMode(start_keyboard_capturer_ ? CurrentKeyboardLayoutMode()
                                                         : KeyboardLayoutMode::Physical);
#endif
  keyboard_.FlushPendingPaste();
  devices_.UpdateInteractions(WindowFullscreenKeyDown(),
                              !ui_->gallery_control_id.empty() && !controlled_remote_id_.empty() &&
                                  !ui_->gallery_transition.Active());
  if (devices_.TakeLocalMuteFailure())
    ui_->main->set_offline_warning(UiText(localization::mute_local_audio_failed[localization_language_index_]));
  ShareLocalCursorState();

  CloseDisconnectedSessions();
  UpdateLocalization();
  SyncMainWindow();
  SyncGallery();
  SyncConnectionDialog();
  SyncPlatformDialogs();
  // A background or obstructed launch must not consume the first presentation.
  if (ui_->main->get_release_welcome_pending() &&
      ui_->main->window().is_visible() &&
      !ui_->main->window().is_minimized() &&
      ui_->main->get_can_show_release_welcome() &&
      !ui_->file_dialog_open && !HasActiveSession()) {
    ui_->main->set_release_welcome_open(true);
    ui_->main->set_release_welcome_pending(false);
    if (config_center_->SetLastPresentedRelease(CROSSDESK_VERSION) != 0) {
      LOG_WARN("Could not persist the displayed release version");
    }
  }
  SyncStreamWindows();
  SyncSessionVideoStats();
  UpdateVideoFrameScheduler();
  SyncIncomingControllers();
  SyncHostHelpSidebar();
  SyncTrustedDevices();
  for (auto it = ui_->file_browsers.begin(); it != ui_->file_browsers.end();) {
    if (!it->second->Tick()) it = ui_->file_browsers.erase(it);
    else {
      if (it->second->Visible())
        it->second->SetPeerName(SessionDisplayName(it->first));
      ++it;
    }
  }
  SyncClipboardNotification();
  SyncFileTransferNotifications();
  // Process queued connection requests and transfer updates before deciding
  // whether an automatic installation can start or commit on this tick.
  PollUpdateCheck();
#if defined(__APPLE__)
  // Native hide/show may complete after its callback. Re-evaluate after all
  // session windows have been synchronized, including the last session close.
  if (ui_->tray) ui_->tray->SyncDockVisibility();
#endif
  UpdateTickInterval();
}

#if CROSSDESK_HAS_UPDATER
bool GuiApplication::IdleForUpdate() {
  if (exit_ || server_switching_ || lan_connecting_ || show_connection_status_window_ ||
      !ui_->batch_operations.empty() || ui_->transfers_pending || ui_->file_dialog_open ||
      ui_->diagnostic_export.valid() || !session_cleanup_tasks_.empty() ||
      !controller_cleanup_tasks_.empty() || connection_peer_cleanup_.valid() ||
      SessionWorkPending()) return false;
  for (const auto& window : {ui_->main, ui_->wall}) {
    if (window->get_settings_open() || window->get_update_confirm_open() ||
        window->get_connection_dialog_open() || window->get_lan_open()) return false;
  }
  {
    std::shared_lock lock(connection_status_mutex_);
    for (const auto& [_, status] : connection_status_)
      if (status == MiniRtcConnectionGathering) return false;
  }
#ifdef _WIN32
  // The background host can own a connection that has no GUI mirror yet.
  if (managed_host_frontend_ &&
      (!local_host_ || !local_host_->Connected() || !local_status_deadline_ ||
       !local_host_status_.values.value("update_idle", false))) return false;
#endif
  const auto clipboard = clipboard_.NotificationSnapshot();
  return !clipboard || clipboard->transfer.status != file_transfer::ReceiveStatus::Receiving;
}
#endif

void GuiApplication::PollUpdateCheck() {
  PollForkUpdates();
  const bool checked = update_checker_->Poll();
#if CROSSDESK_HAS_UPDATER
  if (updater_) {
    // The event loop is running and initialization has completed.
    static bool startup_confirmed = false;
    if (!startup_confirmed) {
      updater_->ConfirmStartup();
      startup_confirmed = true;
    }
    const auto& latest = update_checker_->latest();
    const bool can_install = update_checker_->update_available() && latest &&
        updater_->Available(latest->update_envelope, latest->version);
    const bool install = updater::Controller::kSupportsIdleInstall && can_install &&
        config_center_->AutoInstallUpdates() &&
        (update_checker_->status() == UpdateChecker::Status::Available ||
         updater_->installing_when_idle());
    const bool scheduled = updater_->ScheduleAutomatic(
        can_install ? &latest->update_envelope : nullptr,
        {config_center_->AutoDownloadUpdates(), install, install && IdleForUpdate(),
         ui_->main->get_update_confirm_open() || ui_->wall->get_update_confirm_open()},
        [this] { return config_center_->GetUpdateProxy(); });
    bool allow_commit = true;
#ifdef _WIN32
    // Wait for the service host to observe the maintenance lock. It cannot
    // take new connections while the GUI exits and Windows requests UAC.
    if (updater_->installing_when_idle() && managed_host_frontend_)
      allow_commit = local_host_status_.values.value("update_maintenance", false);
#endif
    if (updater_->Poll(allow_commit)) {
      exit_ = true;
      BeginShutdown();
      return;
    }
    const bool retrying = updater_->state() == updater::Controller::State::WaitingToRetry;
    const bool failed = updater_->state() == updater::Controller::State::Failed;
    const int language = localization::detail::ClampLanguageIndex(localization_language_index_);
    const int progress = updater_->progress();
    auto download_state = ui::UpdateDownloadState::Idle;
    std::string status;
    if (updater_->downloading_in_background() ||
        (updater_->installing_when_idle() && updater_->state() == updater::Controller::State::Downloading)) {
      download_state = ui::UpdateDownloadState::Downloading;
      status = localization::update_downloading[language] + " " + std::to_string(progress) + "%";
    } else if (updater_->busy()) {
      status = localization::update_preparing[language];
      if (updater_->state() == updater::Controller::State::Downloading)
        status += " " + std::to_string(progress) + "%";
    } else if (updater_->state() == updater::Controller::State::Downloaded && can_install) {
      // Receiving 100% of the bytes is not sufficient. The worker must have
      // verified and published the package before offering installation.
      download_state = ui::UpdateDownloadState::Downloaded;
      status = localization::update_downloaded[language];
      if (scheduled) status += " " + localization::auto_install_updates_hint[language];
    } else if (scheduled) {
      status = localization::auto_install_updates_hint[language];
    } else if (retrying) {
      status = localization::update_download_retry[language] + "\n" + updater_->error();
    } else if (failed) {
      status = (can_install ? localization::update_install_failed[language]
                            : localization::update_install_failed_manual[language]) +
               "\n" + updater_->error();
    }
    for (const auto& main : {ui_->main, ui_->wall}) {
      if (checked && (!can_install || ui_->confirming_update != latest->update_envelope))
        main->set_update_confirm_open(false);
      main->set_update_download_progress(progress);
      main->set_update_download_state(download_state);
      main->set_update_install_available(can_install);
      main->set_update_install_busy(updater_->busy());
      main->set_update_install_failed(failed || retrying);
      main->set_update_install_status(UiText(status));
    }
  }
#endif
  // The first tick runs after show()/event-loop startup. Poll never waits for
  // networking and all application/model changes remain on this UI thread.
  if (!checked ||
      (update_checker_->status() != UpdateChecker::Status::Available &&
       update_checker_->status() != UpdateChecker::Status::UpToDate)) {
    return;
  }
  const auto& info = *update_checker_->latest();
  latest_version_ = "v" + info.version;
  release_name_ = info.release_name;
  release_notes_ = info.release_notes;
  release_date_ = info.release_date;
  update_available_ = update_checker_->update_available();
  std::vector<ui::ReleaseNoteBlock> blocks;
  for (const auto& parsed : release_notes_text::Parse(release_notes_)) {
    ui::ReleaseNoteBlock block;
    block.content = parsed.content;
    block.section_gap = parsed.section_gap;
    blocks.push_back(std::move(block));
  }
  ui_->release_note_blocks_model->set_vector(std::move(blocks));
}

void GuiApplication::ShareLocalCursorState() {
  constexpr auto kCursorEchoSuppressionInterval = 300ms;
  constexpr auto kCursorStateHeartbeatInterval = 500ms;
  constexpr auto kCursorPositionShareInterval = 16ms;
  constexpr float kCursorPositionEpsilon = 0.00005f;

  struct Controller {
    std::string id;
    uint64_t epoch;
    bool supports_bitmap;
  };
  std::vector<Controller> connected_controllers;
  {
    std::shared_lock lock(connection_status_mutex_);
    connected_controllers.reserve(connection_status_.size());
    for (const auto& [remote_id, status] : connection_status_) {
      if (UsesHostMirror(remote_id)) continue;
      if (status == MiniRtcConnectionConnected) {
        const auto epoch = controller_connection_epochs_.find(remote_id);
        if (epoch != controller_connection_epochs_.end())
          connected_controllers.push_back({remote_id, epoch->second,
                                           cursor_image_controllers_.contains(remote_id)});
      }
    }
  }
  if (!is_server_mode_ || connected_controllers.empty()) {
    cursor_delivery_states_.clear();
    return;
  }

  CursorState sampled{};
  std::shared_ptr<const CapturedCursorImage> bitmap;
  const bool needs_bitmap = std::any_of(connected_controllers.begin(), connected_controllers.end(),
                                       [](const auto& controller) { return controller.supports_bitmap; });
  const bool sample_ok = cursor_state_provider_.Sample(
      devices_.display_info_list(), selected_display_, &sampled, needs_bitmap ? &bitmap : nullptr);
  if (!sample_ok) {
    sampled.render_mode = CursorRenderMode::unknown;
    if (sampled.hidden_reason == CursorHiddenReason::unspecified) {
      sampled.hidden_reason = CursorHiddenReason::sampling_failed;
    }
  } else if (sampled.render_mode == CursorRenderMode::legacy) {
    // Providers without platform-specific presentation metadata only need to
    // sample visible/shape; normalize that common case once for every peer.
    sampled.render_mode = sampled.visible ? CursorRenderMode::separate
                                          : CursorRenderMode::hidden;
    sampled.hidden_reason = sampled.visible ? CursorHiddenReason::unspecified
                                            : CursorHiddenReason::system_hidden;
  }

  const std::string* encoded_image = nullptr;
  if (sample_ok && sampled.visible && sampled.render_mode == CursorRenderMode::separate && bitmap) {
    if (last_captured_cursor_image_ != bitmap) {
      last_captured_cursor_image_ = bitmap;
      last_captured_cursor_image_id_ = CursorImageId(*bitmap);
    }
    const auto id = last_captured_cursor_image_id_;
    if (!encoded_cursor_images_.Touch(id))
      encoded_cursor_images_.Insert(id, EncodeCursorImage(*bitmap, id));
    encoded_image = encoded_cursor_images_.Find(id);
    if (!encoded_image->empty()) sampled.image_id = id;
  }

  const auto now = std::chrono::steady_clock::now();

  std::unordered_map<std::string, std::chrono::steady_clock::time_point>
      last_input_times;
  {
    std::lock_guard lock(remote_pointer_input_mutex_);
    for (const auto& controller : connected_controllers) {
      const auto& remote_id = controller.id;
      const auto input_it = last_remote_pointer_input_time_.find(remote_id);
      if (input_it != last_remote_pointer_input_time_.end()) {
        last_input_times.emplace(remote_id, input_it->second);
      }
    }
  }

  std::unordered_set<std::string> connected_ids;
  for (const auto& controller : connected_controllers) connected_ids.insert(controller.id);
  std::erase_if(cursor_delivery_states_, [&](const auto& entry) {
    return connected_ids.find(entry.first) == connected_ids.end();
  });

  struct CursorRecipient {
    std::string remote_id;
    bool include_position = true;
    uint64_t image_id = 0;
  };
  std::vector<CursorRecipient> recipients;
  for (const auto& [remote_id, epoch, supports_bitmap] : connected_controllers) {
    auto& delivery = cursor_delivery_states_[remote_id];
    if (delivery.connection_epoch != epoch) {
      delivery = {};
      delivery.connection_epoch = epoch;
    }
    const auto input_it = last_input_times.find(remote_id);
    const bool suppress_position =
        input_it != last_input_times.end() &&
        input_it->second != std::chrono::steady_clock::time_point{} &&
        now - input_it->second < kCursorEchoSuppressionInterval;
    delivery.feedback_pending =
        delivery.feedback_pending || suppress_position;

    const auto image_id = supports_bitmap ? sampled.image_id : 0;
    const CursorState& previous = delivery.last_sent;
    const bool shape_changed =
        image_id != previous.image_id ||
        !delivery.has_sent || sampled.render_mode != previous.render_mode ||
        sampled.hidden_reason != previous.hidden_reason ||
        (sample_ok &&
         (sampled.visible != previous.visible || sampled.shape != previous.shape ||
          std::abs(sampled.visual_offset_x - previous.visual_offset_x) >
              kCursorPositionEpsilon ||
          std::abs(sampled.visual_offset_y - previous.visual_offset_y) >
              kCursorPositionEpsilon));
    // Preserve sub-point cursor motion. At 10x client zoom, the old roughly
    // one-logical-pixel threshold became several visible phone points.
    const bool position_changed =
        sample_ok &&
        (!delivery.has_sent || sampled.position_valid != previous.position_valid ||
         sampled.display_id != previous.display_id ||
         (sampled.position_valid && previous.position_valid &&
          (std::abs(sampled.x - previous.x) > kCursorPositionEpsilon ||
           std::abs(sampled.y - previous.y) > kCursorPositionEpsilon)));
    const bool position_update_due =
        position_changed &&
        (delivery.last_sent_time.time_since_epoch().count() == 0 ||
         now - delivery.last_sent_time >= kCursorPositionShareInterval);
    const bool heartbeat_due =
        delivery.last_sent_time.time_since_epoch().count() == 0 ||
        now - delivery.last_sent_time >= kCursorStateHeartbeatInterval;
    // Position feedback waits for a good sample and the echo-suppression
    // interval. Appearance changes and heartbeats are independent of both.
    const bool include_position = sample_ok && !suppress_position;
    if (shape_changed || heartbeat_due ||
        (include_position && (delivery.feedback_pending || position_update_due))) {
      recipients.push_back({remote_id, include_position, image_id});
    }
  }
  if (recipients.empty()) return;

  sampled.seq = ++cursor_state_sequence_;
  for (const auto& recipient : recipients) {
    auto& delivery = cursor_delivery_states_[recipient.remote_id];
    CursorState outgoing = sampled;
    outgoing.image_id = recipient.image_id;
    if (!sample_ok) {
      // Explicitly report unknown to new receivers, but retain the last
      // presentation for peers that only understand visible/shape.
      outgoing = delivery.has_sent ? delivery.last_sent : CursorState{};
      if (!delivery.has_sent) {
        outgoing.visible = true;
        outgoing.shape = RemoteCursorShape::default_cursor;
      }
      outgoing.seq = sampled.seq;
      outgoing.image_id = 0;
      outgoing.render_mode = sampled.render_mode;
      outgoing.hidden_reason = sampled.hidden_reason;
    }
    outgoing.position_update = recipient.include_position;
    if (!recipient.include_position) {
      // Keep legacy receivers at their last acknowledged position as well.
      // New receivers honor position_update=false and leave their optimistic
      // local position untouched.
      outgoing.position_valid =
          delivery.has_sent && delivery.last_sent.position_valid;
      outgoing.x = delivery.has_sent ? delivery.last_sent.x : 0.5f;
      outgoing.y = delivery.has_sent ? delivery.last_sent.y : 0.5f;
      outgoing.display_id = delivery.has_sent
                                ? delivery.last_sent.display_id
                                : -1;
    }

    if (outgoing.image_id != 0 && !delivery.sent_images.Find(outgoing.image_id)) {
      const int result = SendControllerData(recipient.remote_id, encoded_image->data(),
                                            encoded_image->size(), kCursorImageStream);
      if (result == 0) {
        delivery.sent_images.Insert(outgoing.image_id, true);
        LOG_DEBUG("Sent cursor image: id={}, bytes={}", outgoing.image_id, encoded_image->size());
      } else {
        LOG_WARN("Send cursor image failed, ret={}", result);
        outgoing.image_id = 0;
      }
    }

    RemoteAction action{};
    action.type = ControlType::cursor_state;
    action.cs = outgoing;
    const std::string message = action.to_json();
    const int result = SendControllerData(recipient.remote_id, message.c_str(),
                                          message.size(), mouse_label_.c_str());
    if (result != 0) {
      LOG_WARN("Send cursor state failed, ret={}", result);
      continue;
    }

    if (!delivery.has_sent ||
        delivery.last_sent.render_mode != outgoing.render_mode ||
        delivery.last_sent.hidden_reason != outgoing.hidden_reason) {
      LOG_INFO("Send cursor presentation: mode={}, reason={}",
               static_cast<int>(outgoing.render_mode),
               static_cast<int>(outgoing.hidden_reason));
    }
    delivery.last_sent = outgoing;
    delivery.has_sent = true;
    if (recipient.include_position) {
      delivery.feedback_pending = false;
    }
    delivery.last_sent_time = now;
  }
}

void GuiApplication::ManageInvite(bool direct, const std::string& operation, int minutes, int uses) {
  if (operation == "issue" &&
      (!TemporaryPassword::ValidDuration(minutes) || !TemporaryPassword::ValidUses(uses))) return;
  if (operation != "issue" && operation != "revoke" && operation != "status") return;
  if (direct) {
    if (!LanAvailable()) return;
    try {
      if (operation == "revoke") lan_->RevokeInvite();
      else if (operation == "issue") lan_->IssueInvite(minutes, uses);
    } catch (const std::exception&) {
      ui_->main->set_invite_dialog_open(false);
      offline_warning_text_ = localization::Literal("临时密码操作失败，请确认连接正常且服务支持临时密码。",
                                                    localization_language_index_);
      show_offline_warning_window_ = true;
    }
    return;
  }
  if (!IdConnectionsAllowed() || !HasRegistration() || !signal_connected_) return;
  auto& state = cloud_invite_;
  const auto& action = operation;
  nlohmann::json request{{"type", "device_invite"}, {"action", action}};
  {
    std::lock_guard lock(state.mutex);
    if (!state.request.empty() && state.action != "status") return;
    if (state.device != client_id_ || state.host != params_.signal_server_ip ||
        state.port != params_.signal_server_port) return;
    state.action = action;
    state.request = CreatePasswordChangeRequestId(++state.sequence);
    state.sent = TemporaryPassword::Clock::now();
    state.wall_sent = TemporaryPassword::WallClock::now();
    request["request_id"] = state.request;
    if (action == "revoke") request["invite_id"] = state.active.id;
    if (action == "issue") {
      // Older servers already support these two reusable durations.
      if (uses == 1 && minutes == 10) {
        request["mode"] = "once";
      } else if (uses != TemporaryPassword::unlimited) {
        // A distinct mode makes older servers reject unsupported quotas.
        request["mode"] = "limited";
        request["max_uses"] = uses;
        request["duration_minutes"] = minutes;
      } else if (minutes == 5 || minutes == 10)
        request["mode"] = minutes == 5 ? "five" : "ten";
      else {
        request["mode"] = "timed";
        request["duration_minutes"] = minutes;
      }
    }
  }
  const auto wire = request.dump();
  if (SendRegistrationMessage(wire.data(), wire.size()) != 0) {
    std::lock_guard lock(state.mutex);
    state.request.clear();
    state.error = action != "status";
  }
}

void GuiApplication::SyncTemporaryPassword() {
  const auto& main = ui_->main;
  const bool online = IdConnectionsAllowed() && HasRegistration() && signal_connected_ && client_id_[0];
  const bool direct = main->get_lan_mode();
  TemporaryPassword invite;
  bool pending = false;
  bool query_status = false;
  if (online && !invite_was_online_) refresh_cloud_invite_ = true;
  invite_was_online_ = online;
  {
    auto& state = cloud_invite_;
    std::lock_guard lock(state.mutex);
    if (state.device != client_id_ || state.host != params_.signal_server_ip ||
        state.port != params_.signal_server_port) {
      state.device = client_id_;
      state.host = params_.signal_server_ip;
      state.port = params_.signal_server_port;
      state.active = {};
      state.request.clear();
      state.error = false;
      refresh_cloud_invite_ = true;
    }
    if (!state.request.empty() && (!online || TemporaryPassword::Clock::now() - state.sent > std::chrono::seconds(10))) {
      state.error = state.action != "status";
      if (state.error) refresh_cloud_invite_ = true;
      state.request.clear();
    }
    if (state.error) {
      main->set_invite_dialog_open(false);
      offline_warning_text_ = localization::Literal("临时密码操作失败，请确认连接正常且服务支持临时密码。",
                                                    localization_language_index_);
      show_offline_warning_window_ = true;
      state.error = false;
    }
    if (!state.active.Remaining()) state.active = {};
    // Keep a reconnect refresh queued until any issue or revoke has finished.
    query_status = online && state.request.empty() && refresh_cloud_invite_.exchange(false);
    if (!online || query_status) state.confirmed = false;
    if (!direct) {
      invite = state.active;
      pending = !state.request.empty() && state.action != "status";
      if (!state.confirmed) invite.code.clear();
    }
  }
  if (query_status) ManageInvite(false, "status");
  if (direct && lan_) invite = lan_->invite();
  const int seconds = invite.Remaining();
  const bool available = direct ? LanAvailable() && lan_->listening() : online;
  main->set_invite_available(available);
  if (!available) main->set_invite_dialog_open(false);
  main->set_invite_pending(pending);
  main->set_invite_id(UiText(seconds ? invite.id : ""));
  const std::string display = seconds && invite.code.size() == 8
      ? invite.code.substr(0, 4) + "-" + invite.code.substr(4) : "";
  main->set_invite_code(UiText(display));
  if (seconds) {
    const auto tr = [this](const char* key) { return localization::Literal(key, localization_language_index_); };
    auto status = tr("可重复");
    if (invite.remaining_uses > 0) {
      status = tr("剩余 {0} 次");
      const auto placeholder = status.find("{0}");
      if (placeholder != std::string::npos)
        status.replace(placeholder, 3, std::to_string(invite.remaining_uses));
    }
    main->set_invite_status(UiText(status));
    char time[24];
    if (seconds >= 3600)
      std::snprintf(time, sizeof(time), "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
      std::snprintf(time, sizeof(time), "%02d:%02d", seconds / 60, seconds % 60);
    main->set_invite_countdown(UiText(time));
  }
}

bool GuiApplication::RequestPasswordChange(const std::string &password) {
  if (server_switching_) return false;
  if (!IdConnectionsAllowed()) return false;
#ifdef _WIN32
  if (managed_host_frontend_) {
    if (!lan::ValidPassword(password))
      return false;
    if (!SendLocalHostCommand({{"op", "password"}, {"password", password}})) {
      offline_warning_text_ = service_host_in_other_session_
          ? localization::host_other_session[localization_language_index_]
          : localization::signal_disconnected[localization_language_index_];
      show_offline_warning_window_ = true;
    }
    return true;
  }
#endif
  const auto notify = [](const std::string& message) {
#if defined(__linux__) && !defined(__OHOS__)
    HeadlessConsole::Instance().NotifyKey(message.c_str());
#else
    (void)message;
#endif
  };
  if (!lan::ValidPassword(password)) {
    notify("console_password_invalid");
    return false;
  }

  if (!HasRegistration() || !signal_connected_) {
    offline_warning_text_ =
        localization::signal_disconnected[localization_language_index_];
    show_offline_warning_window_ = true;
    notify("console_password_offline");
    return true;
  }

  std::string request_id;
  {
    std::lock_guard<std::mutex> lock(password_change_mutex_);
    if (password_change_pending_) {
      notify("console_password_pending");
      return true;
    }
    request_id =
        CreatePasswordChangeRequestId(++next_password_change_request_id_);
    password_change_pending_ = true;
    password_change_result_ready_ = false;
    password_change_succeeded_ = false;
    password_change_result_uncertain_ = false;
    password_change_recovery_ = false;
    password_change_requested_at_ = std::chrono::steady_clock::now();
    pending_password_change_request_id_ = request_id;
    pending_local_password_ = password;
    password_change_error_.clear();
  }

  const bool self_hosted = config_center_->IsSelfHosted();
  const std::string server_host =
      self_hosted ? config_center_->GetSignalServerHost()
                  : config_center_->GetDefaultServerHost();
  const int server_port =
      self_hosted ? config_center_->GetSignalServerPort()
                  : config_center_->GetDefaultSignalServerPort();
  const std::string pending_identity = std::string(client_id_) + "@" + password;
  if (!settings_.StagePendingPasswordChange(
          pending_identity, self_hosted, server_host, server_port, request_id)) {
    std::lock_guard<std::mutex> lock(password_change_mutex_);
    password_change_pending_ = false;
    pending_password_change_request_id_.clear();
    pending_local_password_.clear();
    password_change_error_.clear();
    offline_warning_text_ = localization::failed[localization_language_index_];
    show_offline_warning_window_ = true;
    LOG_ERROR("Could not durably stage password change");
    notify("console_password_stage_failed");
    return true;
  }

  const nlohmann::json request = {{"type", "change_password"},
                                {"request_id", request_id},
                                {"new_password", password}};
  const std::string message = request.dump();
  if (SendRegistrationMessage(message.data(), message.size()) != 0) {
    {
      std::lock_guard<std::mutex> lock(password_change_mutex_);
      password_change_pending_ = false;
      pending_password_change_request_id_.clear();
      pending_local_password_.clear();
      offline_warning_text_ =
          localization::signal_disconnected[localization_language_index_];
      show_offline_warning_window_ = true;
    }
    if (!settings_.ClearPendingPasswordChange()) {
      LOG_WARN("Could not clear unsent pending password change");
    }
    notify("console_password_send_failed");
  } else {
    notify("console_password_submitted");
  }
  return true;
}

void GuiApplication::HandlePasswordChangeResult() {
  if (managed_host_frontend_ || !IdConnectionsAllowed()) return;
  bool succeeded = false;
  bool uncertain = false;
  std::string error;

  {
    std::lock_guard<std::mutex> lock(password_change_mutex_);
    if (password_change_pending_ && !password_change_result_ready_ &&
        std::chrono::steady_clock::now() - password_change_requested_at_ >=
            std::chrono::seconds(10)) {
      password_change_result_ready_ = true;
      password_change_succeeded_ = false;
      password_change_result_uncertain_ = true;
      password_change_error_ = "Server did not respond";
    }

    if (!password_change_result_ready_) {
      return;
    }

    succeeded = password_change_succeeded_;
    uncertain = password_change_result_uncertain_;
    error = password_change_error_;
    password_change_pending_ = false;
    password_change_result_ready_ = false;
    password_change_succeeded_ = false;
    password_change_result_uncertain_ = false;
    password_change_recovery_ = false;
    pending_password_change_request_id_.clear();
    pending_local_password_.clear();
    password_change_error_.clear();
  }

  if (!succeeded) {
#if defined(__linux__) && !defined(__OHOS__)
    HeadlessConsole::Instance().NotifyKey(
        uncertain ? "console_password_uncertain" : "console_password_rejected");
#endif
    if (uncertain) {
      LOG_WARN("Password change outcome is unknown; re-authenticating");
    } else {
      LOG_WARN("Password change failed");
      if (!settings_.ClearPendingPasswordChange()) {
        LOG_WARN("Could not clear rejected pending password change");
      }
    }
    offline_warning_text_ = localization::failed[localization_language_index_];
    if (!error.empty()) {
      offline_warning_text_ += ": " + error;
    }
    show_offline_warning_window_ = true;
    if (uncertain && HasRegistration()) {
      CloseConnectionPeer();
    }
    return;
  }

  if (!settings_.PromotePendingPasswordChange()) {
    // The pending credential was persisted before the request was sent, so it
    // remains sufficient for recovery even when promotion cannot be written.
    LOG_WARN("Password changed on server; pending recovery record retained");
  }

  LOG_INFO("Password changed successfully");
#if defined(__linux__) && !defined(__OHOS__)
  HeadlessConsole::Instance().NotifyKey("console_password_confirmed");
#endif
  if (HasRegistration()) {
    CloseConnectionPeer();
  }
}

void GuiApplication::HandleCredentialRecovery() {
  if (managed_host_frontend_ || !IdConnectionsAllowed()) return;
  CredentialRecoveryAction action;
  {
    std::lock_guard<std::mutex> lock(password_change_mutex_);
    action = std::exchange(credential_recovery_action_, CredentialRecoveryAction::Idle);
    if (action == CredentialRecoveryAction::RetryActive) {
      credential_recovery_attempt_pending_ = false;
    }
  }

  if (action == CredentialRecoveryAction::ResumePending) {
    // Key authentication proves device ownership, not which password committed.
    // Replay the durable request and promote only its successful server reply.
    const bool self_hosted = config_center_->IsSelfHosted();
    std::string request_id;
    const auto identity = settings_.PendingPasswordChangeIdentity(self_hosted,
        self_hosted ? config_center_->GetSignalServerHost() : config_center_->GetDefaultServerHost(),
        self_hosted ? config_center_->GetSignalServerPort() : config_center_->GetDefaultSignalServerPort(),
        &request_id);
    const auto at = identity.find('@');
    if (!HasRegistration() || !signal_connected_ || at == std::string::npos || request_id.empty() ||
        identity.substr(0, at) != client_id_) return;
    const auto password = identity.substr(at + 1);
    {
      std::lock_guard lock(password_change_mutex_);
      if (password_change_pending_) return;
      password_change_pending_ = true;
      password_change_result_ready_ = false;
      password_change_succeeded_ = false;
      password_change_result_uncertain_ = false;
      password_change_recovery_ = true;
      password_change_requested_at_ = std::chrono::steady_clock::now();
      pending_password_change_request_id_ = request_id;
      pending_local_password_ = password;
      password_change_error_.clear();
    }
    const auto message = nlohmann::json{{"type", "change_password"},
        {"request_id", request_id}, {"new_password", password}}.dump();
    if (SendRegistrationMessage(message.data(), message.size()) != 0) {
      std::lock_guard lock(password_change_mutex_);
      password_change_result_ready_ = true;
      password_change_result_uncertain_ = true;
      password_change_error_ = "Password recovery connection unavailable";
    }
    return;
  }

  if (action == CredentialRecoveryAction::RetryActive) {
    LOG_INFO("Pending credential was not accepted; retrying active credential");
    if (HasRegistration()) {
      CloseConnectionPeer();
    }
    return;
  }

  if (action == CredentialRecoveryAction::PromotePending) {
#if defined(__linux__) && !defined(__OHOS__)
    HeadlessConsole::Instance().NotifyKey("console_password_recovered");
#endif
    if (!settings_.PromotePendingPasswordChange()) {
      LOG_WARN("Recovered credential is active but promotion remains pending");
    } else {
      LOG_INFO("Recovered password change with pending credential");
    }
  } else if (action == CredentialRecoveryAction::ClearPending) {
#if defined(__linux__) && !defined(__OHOS__)
    HeadlessConsole::Instance().NotifyKey("console_password_retained");
#endif
    if (!settings_.ClearPendingPasswordChange()) {
      LOG_WARN("Active credential recovered but pending record could not be "
               "cleared");
    } else {
      LOG_INFO("Password change was not committed; retained active credential");
    }
  } else {
    return;
  }

  std::lock_guard<std::mutex> lock(password_change_mutex_);
  credential_recovery_in_progress_ = false;
  credential_recovery_attempt_pending_ = false;
}

namespace {
template <typename Phase>
ui::VoicePhase ToUiVoicePhase(Phase phase) {
  switch (phase) {
    case Phase::outgoing: return ui::VoicePhase::Outgoing;
    case Phase::incoming: return ui::VoicePhase::Incoming;
    case Phase::active: return ui::VoicePhase::Active;
    case Phase::idle: return ui::VoicePhase::Idle;
  }
  return ui::VoicePhase::Idle;
}

template <typename Component>
void LocalizeVoice(const Component& component, int language) {
  const auto& strings = component->template global<ui::VoiceStrings>();
  strings.set_heading(UiText(localization::voice_heading[language]));
  strings.set_ready(UiText(localization::voice_ready[language]));
  strings.set_unavailable(UiText(localization::voice_unavailable[language]));
  strings.set_ringing(UiText(localization::voice_ringing[language]));
  strings.set_incoming(UiText(localization::voice_incoming[language]));
  strings.set_active(UiText(localization::voice_active[language]));
  strings.set_muted(UiText(localization::voice_muted[language]));
  strings.set_start(UiText(localization::voice_start[language]));
  strings.set_accept_label(UiText(localization::voice_accept[language]));
  strings.set_decline(UiText(localization::voice_decline[language]));
  strings.set_mute(UiText(localization::voice_mute[language]));
  strings.set_unmute(UiText(localization::voice_unmute[language]));
  strings.set_end(UiText(localization::voice_end[language]));
  strings.set_cancel(UiText(localization::voice_cancel[language]));
  strings.set_collapse(UiText(localization::voice_collapse[language]));
}
}  // namespace

void GuiApplication::UpdateLocalization() {
  const int language =
      localization::detail::ClampLanguageIndex(localization_language_index_);
  if (!ui_ || ui_->localized_language == language) {
    return;
  }
  const auto& locale = localization::GetSupportedLanguages()[language].code;
#if _WIN32
  ConfigureWindowsSlintFontFallback(locale);
  const bool available = SupportsServiceAutostart();
  for (const auto& main : {ui_->main, ui_->wall}) {
    main->set_service_autostart_platform(true);
    main->set_autostart_available(available);
    main->set_service_autostart_hint(UiText(localization::Literal(available
        ? "开机后无需登录即可连接；登录后继续使用同一 ID、密码和完整功能。建议为无人值守设备开启“连接断开后锁屏”。"
        : "开机自启需要安装版 Release；便携版和 Debug 不支持无人值守服务。", language)));
  }
#endif
  about::SetInstalledReleaseNotes(ui_->main, locale);
  ui_localization::ApplyMainWindowStrings(ui_->main, language);
  ui_localization::ApplyServerStrings(ui_->main, language);
  ui_localization::ApplyStreamWindowStrings(ui_->main, language);
  ui_localization::ApplyMainWindowStrings(ui_->wall, language);
  ui_localization::ApplyStreamWindowStrings(ui_->wall, language);
  for (auto& [_, view] : ui_->streams) {
    ui_localization::ApplyStreamWindowStrings(view.window, language);
    LocalizeVoice(view.window, language);
    for (auto& [slot, display] : view.display_windows) {
      ui_localization::ApplyStreamWindowStrings(display.window, language);
#if defined(__APPLE__)
      display.titlebar_ready = false;
#endif
    }
  }
  for (auto& [_, browser] : ui_->file_browsers)
    browser->UpdateActionLabels(language);
  if (ui_->host_voice_window) LocalizeVoice(*ui_->host_voice_window, language);
  ui_->localized_language = language;
}

void GuiApplication::SyncAnnouncements() {
  if (IdConnectionsAllowed() && signal_connected_) {
    announcements_.Configure(params_.signal_server_ip,
                             params_.signal_server_port, client_id_);
  }
  const auto request = announcements_.TakePendingRequest();
  if (!request.is_null()) {
    const auto payload = request.dump();
    if (!IdConnectionsAllowed() || !HasRegistration() ||
        SendRegistrationMessage(payload.data(), payload.size()) != 0)
      announcements_.Failed(request["request_id"]);
  }
  if (ui_->announcement_version == announcements_.Version()) return;
  const auto state = announcements_.Get();
  ui_->announcement_version = state.version;
  for (const auto& main : {ui_->main, ui_->wall}) {
    main->set_announcement_unread(state.unread);
    main->set_announcement_total(state.total);
    main->set_announcement_loading(state.loading);
    main->set_announcement_failed(state.failed);
    main->set_announcement_read_save_failed(state.read_save_failed);
    main->set_announcement_delete_failed(state.delete_failed);
    main->set_announcement_loaded(state.loaded);
    std::vector<ui::AnnouncementItem> rows;
    bool selected_found = false;
    for (const auto& item : state.items) {
      ui::AnnouncementItem row;
      const auto id = std::to_string(item["id"].get<int64_t>());
      const auto revision = std::to_string(item["revision"].get<int64_t>());
      row.id = UiText(id);
      row.revision = UiText(revision);
      row.title = UiText(item["title"].get<std::string>());
      row.date = LocalDateTime(item["updated_at"].get<int64_t>());
      row.read = item["read"].get<bool>();
      if (id == ui_->announcement_selected_id &&
          revision == ui_->announcement_selected_revision) {
        selected_found = true;
        main->set_announcement_selected_id(row.id);
        main->set_announcement_selected_revision(row.revision);
        main->set_announcement_selected_title(row.title);
        main->set_announcement_selected_body(
            announcement_text::Format(item["body"].get<std::string>()));
        main->set_announcement_selected_date(row.date);
        main->set_announcement_selected_read(row.read);
      }
      rows.push_back(std::move(row));
    }
    if (!selected_found) {
      ui_->announcement_selected_id.clear();
      main->set_announcement_selected_id("");
      main->set_announcement_selected_revision("");
      main->set_announcement_selected_body(slint::StyledText{});
    }
    main->set_announcements(
        std::make_shared<slint::VectorModel<ui::AnnouncementItem>>(
            std::move(rows)));
  }
}

void GuiApplication::SyncMainWindow() {
  if (!ui_) {
    return;
  }
  SyncTemporaryPassword();
  SyncAnnouncements();
#if _WIN32
  ConfigureWindowsWindowIcons(ui_->main->window().win32_hwnd());
  ConfigureWindowsNativeTitlebar(ui_->main);
  ConfigureWindowsNativeTitlebar(ui_->wall);
#endif
#if defined(__APPLE__)
  if (ui_->main_native_titlebar_attempts > 0) {
    if (ConfigureMainWindowChrome(ui_->main->window().appkit_view(), false, !support_config_.enabled)) {
      ui_->main_native_titlebar_attempts = 0;
    } else {
      --ui_->main_native_titlebar_attempts;
    }
  }
  if (ui_->gallery_native_titlebar_attempts > 0) {
    if (ConfigureMainWindowChrome(ui_->wall->window().appkit_view(), true))
      ui_->gallery_native_titlebar_attempts = 0;
    else
      --ui_->gallery_native_titlebar_attempts;
  }
#endif
  if (re_enter_remote_id_) {
    ui_->main->invoke_reset_remote_id();
    re_enter_remote_id_ = false;
  }
  SyncServerControls();
  ui_->main->set_local_id(server_switching_ ? slint::SharedString{} : UiText(FormatPeerId(client_id_)));
  ui_->main->set_local_password(server_switching_ ? "" : password_saved_);
  ui_->main->set_password_visible(show_password_);
  {
    std::lock_guard<std::mutex> lock(password_change_mutex_);
    ui_->main->set_password_change_pending(password_change_pending_);
  }
  SyncIpOnlyPolicyUi();
  const bool signal_online = IdConnectionsAllowed() && signal_connected_.load();
  auto time_status = network_time_;
  bool server_restarting = signal_status_ == MiniRtcSignalServerRestarting;
#ifdef _WIN32
  auto host_presence = ui::HostPresence::Unused;
  if (managed_host_frontend_) {
    const bool host_attached = local_host_ && local_host_->Connected() && local_host_status_.values.contains("online");
    const auto online = host_attached ? std::optional<bool>(signal_online) : service_host_online_;
    if (host_attached && !signal_online) {
      const auto host_time = static_cast<NetworkTimeStatus>(local_host_status_.values.value("network_time", 0));
      if (host_time == NetworkTimeStatus::Pending || host_time == NetworkTimeStatus::Retry)
        time_status = host_time;
    }
    if (!host_attached) server_restarting = online && !*online && service_host_restarting_;
    host_presence = !online ? ui::HostPresence::Checking
                            : *online ? ui::HostPresence::Online : ui::HostPresence::Offline;
  }
#endif
  const bool identity_rejected = CanRegisterDevice();
  const bool signal_reconnecting = signal_connection_indicator_.Update(signal_online);
  slint::SharedString time_message;
  if (time_status == NetworkTimeStatus::Pending)
    time_message = UiText(localization::roughtime_pending[localization_language_index_]);
  else if (time_status == NetworkTimeStatus::Retry)
    time_message = UiText(localization::roughtime_retry[localization_language_index_]);
  for (const auto& main : {ui_->main, ui_->wall}) {
#if defined(__OHOS__)
    // Only the operating system owns this setting. Never bind it to the local
    // saved checkbox or wait for an ArkTS request in this 16 ms GUI tick.
    switch (GetHarmonyAutostartStatus()) {
      case HarmonyAutostartStatus::checking: main->set_autostart_status(ui::AutostartStatus::Checking); break;
      case HarmonyAutostartStatus::enabled: main->set_autostart_status(ui::AutostartStatus::Enabled); break;
      case HarmonyAutostartStatus::disabled: main->set_autostart_status(ui::AutostartStatus::Disabled); break;
      case HarmonyAutostartStatus::unsupported: main->set_autostart_status(ui::AutostartStatus::Unsupported); break;
      case HarmonyAutostartStatus::failed: main->set_autostart_status(ui::AutostartStatus::Failed); break;
    }
#endif
#ifdef _WIN32
    main->set_host_presence(host_presence);
#endif
    main->set_network_time_status(time_message);
    main->set_signal_connected(signal_online);
    main->set_identity_rejected(identity_rejected);
    main->set_signal_reconnecting(signal_reconnecting);
    main->set_server_restarting(IdConnectionsAllowed() && server_restarting);
    main->set_signal_tls_error(signal_status_ ==
                                    MiniRtcSignalTlsCertError);
    main->set_update_available(update_available_);
    switch (update_checker_->status()) {
      case UpdateChecker::Status::Idle:
        main->set_update_check_status(ui::UpdateCheckStatus::Idle);
        break;
      case UpdateChecker::Status::Checking:
        main->set_update_check_status(ui::UpdateCheckStatus::Checking);
        break;
      case UpdateChecker::Status::UpToDate:
        main->set_update_check_status(ui::UpdateCheckStatus::UpToDate);
        break;
      case UpdateChecker::Status::Available:
        main->set_update_check_status(ui::UpdateCheckStatus::Available);
        break;
      case UpdateChecker::Status::Failed:
        main->set_update_check_status(ui::UpdateCheckStatus::Failed);
        break;
      case UpdateChecker::Status::CertificateError:
        main->set_update_check_status(ui::UpdateCheckStatus::CertificateError);
        break;
    }
    main->set_current_version(CROSSDESK_VERSION);
    main->set_latest_version(UiText(latest_version_));
    main->set_release_name(UiText(release_name_));
    main->set_release_date(UiText(release_date_));
    main->set_settings_session_active(HasActiveSession() || server_switching_);
    const bool official_enabled = config_center_->IsOfficialGatewayEnabled();
    const bool gateway_active = config_center_->HasActiveGateway();
    main->set_official_gateway_enabled(official_enabled);
    main->set_gateway_active(gateway_active);
    const bool self_hosted = config_center_->IsSelfHosted();
    std::string gw_name;
    std::string gw_endpoint;
    std::string gw_label;
    if (!gateway_active) {
      gw_name = "No Gateway";
      gw_endpoint = "";
      gw_label = "Disabled (no active gateway)";
    } else {
      const std::string gw_host = self_hosted
                                      ? config_center_->GetSignalServerHost()
                                      : config_center_->GetDefaultServerHost();
      const int gw_port = self_hosted
                              ? config_center_->GetSignalServerPort()
                              : config_center_->GetDefaultSignalServerPort();
      gw_name = "Official";
      if (self_hosted) {
        gw_name = gw_host;
        const auto active_id = config_center_->GetActiveGatewayId();
        for (const auto& gw : config_center_->GetSavedGateways()) {
          if ((!active_id.empty() && gw.id == active_id) ||
              (gw.host == gw_host && gw.port == gw_port)) {
            gw_name = gw.name;
            break;
          }
        }
      }
      gw_endpoint = gw_host + ":" + std::to_string(gw_port);
      gw_label =
          self_hosted ? (gw_name == gw_host ? gw_endpoint : (gw_name + " (" + gw_endpoint + ")"))
                      : ("Official (" + gw_endpoint + ")");
    }
    main->set_active_gateway_name(UiText(gw_name));
    main->set_active_gateway_endpoint(UiText(gw_endpoint));
    main->set_active_gateway_label(UiText(gw_label));
  }
  if (ui_->connections_io_notice_until.time_since_epoch().count() != 0 &&
      std::chrono::steady_clock::now() >= ui_->connections_io_notice_until) {
    ui_->connections_io_notice_until = {};
    ui_->main->set_connections_io_notice("");
  }
  if (show_offline_warning_window_) {
    ui_->main->set_offline_warning(UiText(offline_warning_text_));
    show_offline_warning_window_ = false;
  }
  if (password_save_warning_) {
    const auto window = ui_->Window(ui_->wall->window().is_visible());
    if (window->get_offline_warning().empty() && password_save_warning_.exchange(false))
      window->set_offline_warning(UiText(localization::Literal(
          "无法保存密码，请检查系统凭据库后重试。", localization_language_index_)));
  }

  // Keep this filter separate from DeskHub's current group, keyed by name so
  // adding/removing groups does not silently select a different one by index.
  const auto tr_group = [this](const char* zh) {
    return UiText(localization::Literal(zh, localization_language_index_).c_str());
  };
  std::vector<slint::SharedString> recent_groups{
      tr_group("全部设备"),
      tr_group("未分组")};
  const bool lan_mode = ui_->main->get_lan_mode();
  const bool incoming = ui_->main->get_recent_incoming();
  int recent_group_index = 0;
  if (ui_->recent_group_filter) {
    if (ui_->recent_group_filter->empty()) recent_group_index = 1;
    else {
      const auto found = std::find(ui_->gallery.groups.begin(),
                                  ui_->gallery.groups.end(), *ui_->recent_group_filter);
      if (found == ui_->gallery.groups.end()) ui_->recent_group_filter.reset();
      else recent_group_index = int(found - ui_->gallery.groups.begin()) + 2;
    }
  }
  ui_->recent_filter_groups = ui_->gallery.groups;
  for (const auto& group : ui_->recent_filter_groups)
    recent_groups.push_back(UiText(group));
  const auto old_recent_groups = ui_->main->get_recent_groups();
  bool recent_groups_changed = !old_recent_groups ||
      old_recent_groups->row_count() != recent_groups.size();
  if (!recent_groups_changed)
    for (size_t i = 0; i < recent_groups.size(); ++i)
      recent_groups_changed |= old_recent_groups->row_data(i) != recent_groups[i];
  if (recent_groups_changed) {
    ui_->main->set_recent_groups(
        std::make_shared<slint::VectorModel<slint::SharedString>>(recent_groups));
    for (const auto& window : {ui_->main, ui_->wall}) {
      if (!window->get_rename_group_open()) continue;
      const std::string target(window->get_rename_group_target());
      if (!target.empty() && !ui_->gallery.HasGroup(target)) {
        window->invoke_invalidate_group_rename(tr_group(
            GroupNameErrorMessage(gallery::Workspace::GroupNameError::kNotFound)));
      }
    }
  }
  ui_->main->set_recent_group_index(recent_group_index);

  // Derive group labels from the shared workspace, including devices with
  // multiple memberships. No separate grouping metadata is stored in history.
  std::unordered_map<std::string, std::string> group_labels;
  for (const auto& member : ui_->gallery.members) {
    if (member.group.empty()) continue;
    auto& label = group_labels[member.id];
    if (!label.empty()) label += " · ";
    label += member.group;
  }
  const auto is_connected = [this](const Thumbnail::RecentConnection& connection) {
    const auto props = FindRemoteSession(connection.remote_id);
    const auto& gateway = connection.gateway;
    return props && props->connection_status_ == MiniRtcConnectionStatus::MiniRtcConnectionConnected &&
        !props->closing_ && (gateway.host.empty() ||
          (gateway.host == props->gateway_host_ && gateway.port == props->gateway_port_ &&
           gateway.self_hosted == props->gateway_self_hosted_));
  };
  const auto preview_size = ui_->recent_preview_resolution.Update(
      gallery::PreviewResolution::Viewport(
          ui_->main->get_recent_preview_width(),
          ui_->main->get_recent_preview_height(),
          ui_->main->window().scale_factor()),
      gallery::PreviewResolutionDebouncer::Clock::now());
  const bool save_previews = config_center_->IsSaveRemotePreviews();
  if (!(preview_size == ui_->recent_preview_size) || !save_previews) {
    ui_->recent_preview_size = preview_size;
    ui_->recent_preview_images.clear();
  }
  const bool direct_ip_enabled = config_center_->IsIpDirectEnabled();
  const bool id_connections_allowed = IdConnectionsAllowed();
  const auto is_lan_record = [](const Thumbnail::RecentConnection& connection) {
    return connection.incoming_lan || !connection.lan.address.empty();
  };
  const auto matches_view = [&](const Thumbnail::RecentConnection& connection) {
    if (incoming != !connection.controller_id.empty()) return false;
    const bool is_lan = is_lan_record(connection);
    if (incoming) return lan_mode == is_lan;
    if (is_lan ? !direct_ip_enabled : !id_connections_allowed) return false;
    // All devices includes both permitted routes. Named and ungrouped views
    // continue to show the selected connection mode.
    return !ui_->recent_group_filter ||
           (lan_mode == is_lan &&
            ui_->gallery.MatchesGroup(connection.remote_id, ui_->recent_group_filter));
  };
  const bool has_active_gateway = config_center_->HasActiveGateway();
  const std::string active_gw_host = config_center_->IsSelfHosted()
                                         ? config_center_->GetSignalServerHost()
                                         : config_center_->GetDefaultServerHost();
  const int active_gw_port = config_center_->IsSelfHosted()
                                 ? config_center_->GetSignalServerPort()
                                 : config_center_->GetDefaultSignalServerPort();
  std::ostringstream signature_builder;
  signature_builder << save_previews << '\n'
                    << preview_size.width << ':' << preview_size.height << '\n'
                    << lan_mode << ':' << incoming << '\n'
                    << direct_ip_enabled << ':' << id_connections_allowed << '\n'
                    << has_active_gateway << ':' << active_gw_host << ':' << active_gw_port << '\n'
                    << bool(ui_->recent_group_filter) << '\0'
                    << ui_->recent_group_filter.value_or("") << '\n';
  const auto is_online = [&](const Thumbnail::RecentConnection& connection) {
    const auto& gateway = connection.gateway;
    return connection.lan.address.empty() && has_active_gateway &&
        (gateway.host.empty() ||
         (gateway.host == active_gw_host && gateway.port == active_gw_port)) &&
        device_presence_cache_.IsOnline(connection.remote_id);
  };
  for (const auto& [key, connection] : recent_connections_) {
    if (!matches_view(connection)) continue;
    signature_builder << key << '\0' << connection.remote_id << '\0'
                      << connection.lan.address << ':' << connection.lan.port << '\0'
                      << connection.gateway.host << ':' << connection.gateway.port << ':'
                      << connection.gateway.self_hosted << '\0'
                      << connection.remote_host_name << '\0'
                      << static_cast<int>(connection.platform) << '\0'
                      << settings_.RecentConnectionDisplayName(connection) << '\0';
    if (incoming) {
      signature_builder << connection.controller_id << '\0' << connection.connected_at << '\n';
      continue;
    }
    signature_builder << group_labels[connection.remote_id] << '\0'
                      << is_online(connection)
                      << '\0' << is_connected(connection)
                      << '\n';
  }
  const std::string signature = signature_builder.str();
  if (ui_->recent_model_signature == signature) {
    return;
  }
  ui_->recent_model_signature = signature;

  std::vector<ui::RecentConnection> model;
  model.reserve(recent_connections_.size());
  for (const auto& [key, connection] : recent_connections_) {
    if (!matches_view(connection)) continue;
    // Slint-generated scalar fields have no defaults. With no image,
    // has_thumbnail must remain false so the remote platform is rendered.
    ui::RecentConnection item{};
    item.remote_id = UiText(connection.remote_id);
    item.record_key = UiText(RecentConnectionKey(key, connection));
    item.host_name = UiText(connection.remote_host_name);
    item.display_name = UiText(settings_.RecentConnectionDisplayName(connection));
    // Count UTF-8 leading bytes to keep the last eight code points of a long name.
    const char* const name_begin = item.display_name.begin();
    const char* suffix = item.display_name.end();
    int suffix_length = 0;
    while (suffix != name_begin && suffix_length < 8) {
      --suffix;
      if ((static_cast<unsigned char>(*suffix) & 0xC0) != 0x80) ++suffix_length;
    }
    if (suffix != name_begin) item.name_suffix = suffix;
    item.platform = UiText(HostPlatformName(connection.platform));
    item.lan = is_lan_record(connection);
    item.incoming = incoming;
    if (incoming) {
      item.source = UiText(connection.controller_id);
      item.last_connected = LocalDateTime(connection.connected_at);
      model.push_back(std::move(item));
      continue;
    }
    item.group_names = UiText(group_labels[connection.remote_id]);
    item.endpoint =
        UiText(item.lan ? lan::FormatEndpoint(connection.lan.address,
                                              connection.lan.port)
                        : "");
    if (!item.lan && !connection.gateway.host.empty() &&
        connection.gateway.port > 0 &&
        (connection.gateway.self_hosted ||
         connection.gateway.host != active_gw_host ||
         connection.gateway.port != active_gw_port)) {
      item.gateway_label = UiText(connection.gateway.host + ":" +
                                  std::to_string(connection.gateway.port));
    }
    item.online = is_online(connection);
    item.connected = is_connected(connection);
    if (save_previews && !connection.image_path.empty()) {
      const auto path = connection.image_path.string();
      auto cached = ui_->recent_preview_images.find(path);
      if (cached == ui_->recent_preview_images.end()) {
        std::vector<unsigned char> rgba;
        int image_width = 0, image_height = 0;
        if (thumbnail_->DecodeImage(connection.image_path, preview_size.width,
                                    preview_size.height, &rgba, &image_width,
                                    &image_height)) {
          slint::SharedPixelBuffer<slint::Rgba8Pixel> pixels(image_width,
                                                           image_height);
          std::memcpy(pixels.begin(), rgba.data(), rgba.size());
          cached = ui_->recent_preview_images.emplace(
              path, slint::Image(std::move(pixels))).first;
        }
      }
      if (cached != ui_->recent_preview_images.end()) {
        item.thumbnail = cached->second;
        item.has_thumbnail = true;
      }
    }
    model.push_back(std::move(item));
  }
  // LoadThumbnail already orders connections by last update time. Keep that
  // order within each presence group while placing online devices first.
  std::stable_partition(
      model.begin(), model.end(),
      [](const ui::RecentConnection& connection) { return connection.online; });
  ui_->recent_model->set_vector(std::move(model));
}

void GuiApplication::SyncConnectionDialog() {
  const bool gallery_dialog = !ui_->gallery_auth_id.empty();
  const auto& id = gallery_dialog ? ui_->gallery_auth_id : connection_dialog_target_;
  const auto props = FindRemoteSession(id);
  const bool waiting_cleanup = pending_reconnects_.count(id);
  const auto cleanup_error = reconnect_errors_.find(id);
  const char* error = cleanup_error != reconnect_errors_.end() ? cleanup_error->second.message
                                                              : props ? props->join_error_ : nullptr;
  if (!show_connection_status_window_ || (!props && !waiting_cleanup && !error) ||
      (props && props->connection_status_ == MiniRtcConnectionConnected)) {
    if (props && props->connection_status_ == MiniRtcConnectionConnected) ui_->gallery_auth_id.clear();
    show_connection_status_window_ = false;
    for (const auto& window : {ui_->main, ui_->wall}) {
      window->set_connection_pending(false);
      window->set_connection_dialog_open(false);
    }
    ui_->connection_password_initialized = false;
    return;
  }

  if (ui_->connection_dialog_gallery != gallery_dialog || ui_->connection_dialog_remote_id != id)
    ui_->connection_password_initialized = false;
  ui_->connection_dialog_gallery = gallery_dialog;
  ui_->connection_dialog_remote_id = id;
  auto& dialog = ui_->Window(gallery_dialog);
  auto& other = ui_->Window(!gallery_dialog);
  other->set_connection_pending(false);
  other->set_connection_dialog_open(false);
  const auto status = props ? props->connection_status_.load() : MiniRtcConnectionClosed;
  const auto auth = props ? props->connection_auth_.Get() : ConnectionAuthState::Snapshot{};
  const bool password_required = !waiting_cleanup && !error && (auth.password_required ||
      (status == MiniRtcConnectionIncorrectPassword && auth.validating));
  const bool pending = waiting_cleanup || (!error && !password_required &&
      (status == MiniRtcConnectionConnecting || status == MiniRtcConnectionGathering));
  std::string text;
  if (waiting_cleanup) {
    text = localization::Literal("正在清理上一次连接…", localization_language_index_);
  } else if (error) {
    text = localization::Literal(error, localization_language_index_);
  } else if (password_required) {
    text = auth.validating
               ? localization::validate_password[localization_language_index_]
           : auth.incorrect_password
               ? localization::reinput_password[localization_language_index_]
               : localization::Literal("请输入对方的固定密码或临时密码", localization_language_index_);
  } else if (auth.approval_error) {
    text = auth.approval_error;
  } else if (auth.unresponsive) {
    text = localization::join_unresponsive[localization_language_index_];
  } else if (pending && props->join_handed_off_) {
    text = localization::p2p_connecting[localization_language_index_];
  } else if (pending && props->request_approval_) {
    text = "Waiting for the remote user to accept your connection...";
  } else if (pending && auth.checking_delivery) {
    text = localization::join_checking[localization_language_index_];
  } else if (pending && auth.received) {
    text = localization::join_received[localization_language_index_];
  } else if (auth.error == MiniRtcJoinFailureKindThrottled) {
    text = localization::connection_auth_throttled[localization_language_index_];
  } else if (auth.error == MiniRtcJoinFailureKindBusy) {
    text = localization::connection_service_busy[localization_language_index_];
  } else if (auth.error == MiniRtcJoinFailureKindNotAuthenticated) {
    text = localization::connection_not_authenticated[localization_language_index_];
  } else {
    text = props->lan_session_ && !props->lan_session_->error.empty()
               ? props->lan_session_->error
               : ConnectionStatusText(status, localization_language_index_);
  }
  if (auth.retry_after > 0) {
    char retry_text[256];
    std::snprintf(retry_text, sizeof(retry_text),
        localization::connection_retry_after[localization_language_index_].c_str(),
        auth.retry_after);
    text += "\n" + std::string(retry_text);
  }

  dialog->set_connection_dialog_open(true);
  dialog->set_connection_status_text(UiText(text));
  dialog->set_connection_pending(pending);
  dialog->set_connection_password_required(password_required);
  dialog->set_connection_validating(password_required && auth.validating);
  dialog->set_connection_approval_available(password_required && auth.approval_available &&
      !auth.validating && auth.retry_after == 0 && props && !props->support_queue_);
  dialog->set_connection_retry_label(error && !waiting_cleanup
      ? UiText(localization::Literal("重试", localization_language_index_)) : slint::SharedString{});
  if (password_required && !auth.validating &&
      !ui_->connection_password_initialized) {
    dialog->set_connection_password(props->remote_password_);
    dialog->set_connection_remember_password(props->remember_password_);
    ui_->connection_password_initialized = true;
  } else if (!password_required) {
    ui_->connection_password_initialized = false;
  }
}

void GuiApplication::SyncPlatformDialogs() {
#ifdef _WIN32
  for (const auto& window : {ui_->main, ui_->wall}) {
    if (!window->get_settings_open()) continue;
    const auto state = vb_cable_state_.load();
    const auto& label = state == VbCableSetup::ready ? localization::windows_service_installed :
        state == VbCableSetup::installing ? localization::vb_cable_installing :
        state == VbCableSetup::restart_required ? localization::vb_cable_restart :
        state == VbCableSetup::check_device ? localization::vb_cable_check_device :
        state == VbCableSetup::failed ? localization::vb_cable_retry : localization::install_vb_cable;
    window->set_vb_cable_action(UiText(label[localization_language_index_]));
    window->set_vb_cable_action_enabled(state != VbCableSetup::ready &&
        state != VbCableSetup::installing && state != VbCableSetup::restart_required);
  }
#endif
#if _WIN32 && CROSSDESK_PORTABLE
  if (support_config_.enabled) return;
  CheckPortableWindowsService();
  const PortableServiceInstallState state =
      portable_service_install_state_.load(std::memory_order_acquire);
  if (state == PortableServiceInstallState::succeeded) {
    portable_service_installed_ = true;
  }
  ui_->main->set_portable_service_settings_visible(true);
  ui_->main->set_portable_service_dialog_open(
      show_portable_service_install_window_);
  ui_->main->set_portable_service_suppressed_notice_open(
      show_portable_service_prompt_suppressed_window_);
  ui_->main->set_portable_service_installed(portable_service_installed_);
  ui_->wall->set_portable_service_settings_visible(true);
  ui_->wall->set_portable_service_installed(portable_service_installed_);
  ui_->main->set_portable_service_needs_repair(portable_service_needs_repair_);
  ui_->wall->set_portable_service_needs_repair(portable_service_needs_repair_);
  ui_->wall->set_portable_service_installing(
      state == PortableServiceInstallState::installing);
  ui_->main->set_portable_service_installing(
      state == PortableServiceInstallState::installing);
  ui_->main->set_portable_service_succeeded(
      state == PortableServiceInstallState::succeeded);
  const std::string* status = nullptr;
  if (state == PortableServiceInstallState::installing) {
    status = &(portable_service_needs_repair_
                   ? localization::windows_service_repairing
                   : localization::installing_windows_service)[localization_language_index_];
  } else if (state == PortableServiceInstallState::succeeded) {
    status = &(portable_service_needs_repair_
                   ? localization::windows_service_repair_success
                   : localization::windows_service_install_success)[localization_language_index_];
  } else if (state == PortableServiceInstallState::failed) {
    status = &(portable_service_needs_repair_
                   ? localization::windows_service_repair_failed
                   : localization::windows_service_install_failed)[localization_language_index_];
  }
  ui_->main->set_portable_service_status(status ? UiText(*status)
                                                : slint::SharedString{});
  if (show_portable_service_install_window_) {
    if (!ui_->portable_service_dialog_initialized) {
      ui_->main->set_portable_service_do_not_remind(
          portable_service_do_not_remind_);
      ui_->portable_service_dialog_initialized = true;
    }
  } else {
    ui_->portable_service_dialog_initialized = false;
  }
#else
  ui_->main->set_portable_service_settings_visible(false);
  ui_->main->set_portable_service_dialog_open(false);
  ui_->main->set_portable_service_suppressed_notice_open(false);
#endif
#ifdef __APPLE__
  RefreshMacPermissionStatus(false);
  const bool permissions_missing = !mac_screen_recording_permission_granted_ ||
                                   !mac_accessibility_permission_granted_;
  show_request_permission_window_ = !mac_permission_dialog_dismissed_ &&
      (mac_permission_dialog_requested_ || permissions_missing ||
       mac_microphone_state_ != MacMicrophoneState::ready);
  ui_->main->set_microphone_installer_available(mac_microphone_installer_available_);
  ui_->main->set_microphone_installed(mac_microphone_state_ != MacMicrophoneState::missing);
  ui_->main->set_microphone_restart_required(mac_microphone_state_ == MacMicrophoneState::restart_required);
  ui_->main->set_mac_permission_settings_visible(true);
  ui_->wall->set_mac_permission_settings_visible(true);
  ui_->main->set_permission_migration_running(permissions_missing && mac_permission_migration_task_.valid());
  ui_->main->set_permission_migration_failed(permissions_missing && mac_permission_migration_failed_);
  ui_->main->set_permission_dialog_open(show_request_permission_window_);
  ui_->main->set_screen_recording_granted(
      mac_screen_recording_permission_granted_);
  ui_->main->set_accessibility_granted(mac_accessibility_permission_granted_);
#else
  ui_->main->set_permission_dialog_open(false);
#endif
}

#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
void GuiApplication::SyncXWaylandWindowActivation() {
  if (!use_xwayland_gui_) {
    SyncStreamKeyboardFocus();
    return;
  }

  const auto now = std::chrono::steady_clock::now();
  if (now - ui_->last_x11_activation_poll < 100ms) {
    return;
  }
  ui_->last_x11_activation_poll = now;

  if (!ui_->x11_focus_display) {
    ui_->x11_focus_display = XOpenDisplay(nullptr);
  }
  Display* display = ui_->x11_focus_display;
  const ::Window active_window = X11GetActiveWindow(display);
  const auto pid = active_window ? X11GetWindowProcessId(display, active_window) : std::nullopt;
  const auto title = active_window && (!pid || *pid == static_cast<unsigned long>(getpid()))
                         ? X11WindowTitle(display, active_window) : std::string{};
  ui_->main->set_window_active(title == "CrossDesk");
  const bool wall_active = title == std::string(ui_->wall->get_window_title());
  ui_->wall->set_window_active(wall_active);
  SyncGalleryInputFocus();
  for (auto& [_, view] : ui_->streams) {
    const bool active = view.Visible() && title == std::string(view.window->get_session_title());
    view.window->set_window_active(active);
    SetStreamKeyboardFocus(view, active);
    for (auto& [slot, display] : view.display_windows) {
      const bool active_display = title == std::string(display.window->get_display_title());
      display.window->set_window_active(active_display);
      SetStreamKeyboardFocus(view, active_display, slot);
    }
  }
}
#endif

void GuiApplication::SetStreamKeyboardFocus(StreamView& view, bool focused, int slot) {
  if (ui_->releasing_input) return;
  const auto& props = view.session;
  const auto& id = props->remote_id_;
  ui::DisplayWindow* display = nullptr;
  if (slot >= 0) {
    const auto it = view.display_windows.find(slot);
    if (it == view.display_windows.end()) return;
    display = &*it->second.window;
  }
  auto& window = display ? display->window() : view.window->window();
  const bool visible = window.is_visible() && !window.is_minimized();
  const bool local_ui = !display && view.window->get_local_input_active();
  focused = focused && visible && props->stream_window_open_ && !props->closing_ && !local_ui &&
      props->connection_status_ == MiniRtcConnectionConnected &&
      (!display || (display->get_control_enabled() &&
                    props->control_mouse_ && !props->view_only_));
#if defined(__APPLE__)
  const bool active = visible && IsStreamWindowActive(window.appkit_view());
#elif defined(_WIN32)
  const auto hwnd = visible ? window.win32_hwnd() : nullptr;
  const bool active = hwnd && GetForegroundWindow() == hwnd;
#endif
#if defined(__APPLE__) || defined(_WIN32)
  if (display) display->set_window_active(active);
  else view.window->set_window_active(active);
  focused = focused && active;
#elif defined(__OHOS__)
  focused = focused && IsHarmonyWindowActive(window);
#else
  focused = focused && (display
      ? display->get_window_active() && display->get_video_input_focused()
      : view.window->get_window_active() && view.window->get_video_input_focused());
#endif
  const bool owns_input = ui_->gallery_control_id.empty() && controlled_remote_id_ == id &&
                          ui_->input_display == slot;
  if (!focused) {
    if (owns_input) {
      UpdateStreamKeyboardFocus(false, local_ui, focus_on_stream_window_,
          [this](bool preserve_local_ui) { ReleaseControl(preserve_local_ui); });
    }
    return;
  }
  if (focus_on_stream_window_ && owns_input) {
    RestoreClipboardFocus(*props);
    return;
  }
  if (!controlled_remote_id_.empty() || !ui_->gallery_control_id.empty()) ReleaseControl();
  if (!props->display_input_supported_ && props->peer_ &&
      (display || props->legacy_display_input_.Target() >= 0) &&
      !props->legacy_display_input_.Select(props->peer_, display ? slot : props->selected_display_.load()))
    return;
  controlled_remote_id_ = id;
  ui_->input_display = slot;
  focus_on_stream_window_ = true;
#if defined(_WIN32) || defined(__APPLE__)
  // The hook may see the next shortcut before Slint dispatches a pointer leave.
  const auto target = StreamKeyboardTarget(window);
  devices_.SetKeyboardCaptureFilter(target);
  if (display) display->on_keyboard_pointer_inside(target);
  else view.window->on_keyboard_pointer_inside(target);
#ifdef _WIN32
  // A repeat or release can reach Slint before the first native capture tick.
  const auto inherited = [this](slint::SharedString text) {
    if (keyboard_capturer_is_started_) return false;
    const int key = SlintKeyToWindowsVk(std::string(text));
    return !IsKeyboardModifier(key) && !keyboard_.HasWindowPress(key);
  };
  if (display) display->on_ignore_inherited_key(inherited);
  else view.window->on_ignore_inherited_key(inherited);
#endif
#endif
  UpdateStreamKeyboardCapture(view);
#if defined(__linux__) && !defined(__OHOS__)
  keyboard_.SetWaylandSurface(window.wayland_surface());
  if (!keyboard_.UsesWaylandWindow() && IsWaylandSession()) {
    if (!ui_->x11_focus_display) ui_->x11_focus_display = XOpenDisplay(nullptr);
    const auto xid = ActiveX11StreamWindow(ui_->x11_focus_display, window);
    if (xid && X11WindowTitle(ui_->x11_focus_display, xid) ==
                   std::string(display ? display->get_display_title() : view.window->get_session_title())) {
      devices_.SetXWaylandKeyboardWindow(xid);
    }
  }
#endif
  CaptureClipboard(props, RemoteSession::ClipboardTarget::Stream);
}

void GuiApplication::CaptureClipboard(const std::shared_ptr<RemoteSession>& viewer,
                                      RemoteSession::ClipboardTarget target) {
  {
    std::unique_lock lock(remote_sessions_mutex_);
    for (const auto& [_, session] : remote_sessions_)
      session->clipboard_target_ = session == viewer ? target : RemoteSession::ClipboardTarget::Inactive;
    viewer->clipboard_focused_ = viewer->control_mouse_;
  }
  clipboard_.SetInputCaptured(viewer->control_mouse_ ? viewer : nullptr);
  if (viewer->control_mouse_) clipboard_.HandleLocalUpdate();
}

void GuiApplication::RestoreClipboardFocus(RemoteSession& session) {
  // A disconnect can clear clipboard focus between two UI ticks without
  // changing which window owns input.
  if (!session.control_mouse_ || session.view_only_ || session.clipboard_focused_) return;
  {
    std::unique_lock lock(remote_sessions_mutex_);
    if (session.closing_ || session.connection_status_ != MiniRtcConnectionConnected) return;
    session.clipboard_focused_ = true;
  }
  clipboard_.HandleLocalUpdate();
}

bool GuiApplication::UpdateStreamKeyboardCapture(StreamView& view) {
  if (!focus_on_stream_window_ || controlled_remote_id_ != view.session->remote_id_)
    return false;
  const bool inside = ui_->input_display < 0 ? view.window->invoke_keyboard_pointer_inside()
      : view.display_windows.at(ui_->input_display).window->invoke_keyboard_pointer_inside();
  const bool capture = view.session->control_mouse_ && inside;
  if (std::exchange(start_keyboard_capturer_, capture) && !capture) {
    devices_.StopKeyboardCapturer();
    keyboard_.ForceReleasePressedKeys();
  }
#ifdef __APPLE__
  if (capture && !keyboard_.MacRelayActive()) devices_.UpdateMacRelayTarget(true);
#endif
  return capture;
}

bool GuiApplication::AcceptStreamInput(StreamView& view, int slot) {
  SetStreamKeyboardFocus(view, true, slot);
  return !ui_->releasing_input && focus_on_stream_window_ && ui_->input_display == slot &&
         view.session->control_mouse_ && !view.session->view_only_ &&
         controlled_remote_id_ == view.session->remote_id_;
}

bool GuiApplication::RequestWindowFullscreen(StreamView& view) {
  // A shortcut can be the first input after switching between session windows.
  SetStreamKeyboardFocus(view, true);
  if (ui_->releasing_input || !focus_on_stream_window_ || ui_->input_display >= 0 || !ui_->gallery_control_id.empty() ||
      controlled_remote_id_ != view.session->remote_id_ || view.window->get_local_input_active() ||
      !view.window->invoke_keyboard_pointer_inside() ||
      (keyboard_capturer_is_started_ && !keyboard_capturer_uses_window_events_)) return false;
  devices_.RequestFullscreenToggle();
  return true;
}

bool GuiApplication::WindowFullscreenKeyDown() {
#if defined(_WIN32) || defined(__APPLE__)
  auto* view = FindStreamView(controlled_remote_id_);
  if (!view || !ui_->gallery_control_id.empty()) return false;
#if defined(_WIN32)
  return ui_->window_shortcut.InProgress(view->window->window().win32_hwnd());
#else
  return IsStreamWindowFullscreenKeyDown(view->window->window().appkit_view());
#endif
#else
  return false;
#endif
}

bool GuiApplication::SyncGalleryInputFocus() {
  if (ui_->gallery_control_id.empty() || ui_->releasing_input) return false;
  if (!ui_->wall->window().is_visible() || ui_->wall->get_support_queue_open()) {
    ReleaseControl();
    return false;
  }
  bool focused = ui_->gallery_video_focused;
#if defined(__APPLE__)
  focused = focused && IsGalleryWindowActive();
#elif defined(_WIN32)
  focused = focused && GetForegroundWindow() == ui_->wall->window().win32_hwnd();
#elif defined(__OHOS__)
  focused = focused && IsHarmonyWindowActive(ui_->wall->window());
#elif defined(__linux__)
  focused = focused && ui_->wall->get_window_active();
#endif
  // The selection survives an app switch. Only the foreground video owns
  // input, and group control always requires an explicit new takeover.
  if (!focused) {
    if (!gallery_group_control_id_.empty()) ReleaseControl();
    else if (!controlled_remote_id_.empty()) ReleaseInput();
    return false;
  }
  if (ui_->gallery_transition.Active()) return false;
  if (controlled_remote_id_.empty()) {
    auto viewer = FindRemoteSession(ui_->gallery_control_id);
    if (!viewer || viewer->closing_ || viewer->view_only_ || !viewer->control_mouse_ ||
        viewer->clipboard_target_ != RemoteSession::ClipboardTarget::Gallery ||
        viewer->connection_status_ != MiniRtcConnectionConnected) {
      ReleaseControl();
      return false;
    }
    controlled_remote_id_ = viewer->remote_id_;
#if defined(__linux__) && !defined(__OHOS__)
    keyboard_.SetWaylandSurface(ui_->wall->window().wayland_surface());
#endif
    clipboard_.SetInputCaptured(viewer);
    RestoreClipboardFocus(*viewer);
  }
  return !controlled_remote_id_.empty() && controlled_remote_id_ == ui_->gallery_control_id;
}

void GuiApplication::SyncStreamKeyboardFocus() {
#if defined(__OHOS__)
  ui_->main->set_window_active(IsHarmonyWindowActive(ui_->main->window()));
  ui_->wall->set_window_active(IsHarmonyWindowActive(ui_->wall->window()));
#endif
  for (auto& [_, view] : ui_->streams) {
#if defined(__OHOS__)
    view.window->set_window_active(IsHarmonyWindowActive(view.window->window()));
#endif
    SetStreamKeyboardFocus(view, true);
    for (auto& [slot, display] : view.display_windows) SetStreamKeyboardFocus(view, true, slot);
  }
}

GuiApplication::StreamView* GuiApplication::FindStreamView(const std::string& id) {
  if (!ui_) return nullptr;
  auto it = ui_->streams.find(id);
  return it == ui_->streams.end() ? nullptr : &it->second;
}

void GuiApplication::ProcessPendingConnectModes() {
  if (!ui_ || ui_->pending_connect_modes.empty()) return;
  for (auto it = ui_->pending_connect_modes.begin();
       it != ui_->pending_connect_modes.end();) {
    const std::string id = it->first;
    const auto& [mode, gateway] = it->second;
    auto session = FindRemoteSession(id);
    if (!session || session->closing_ ||
        (!gateway.host.empty() &&
           (session->gateway_host_ != gateway.host || session->gateway_port_ != gateway.port ||
            session->gateway_self_hosted_ != gateway.self_hosted))) {
      std::lock_guard lock(pending_presence_probe_mutex_);
      if (pending_reconnects_.count(id) ||
          (pending_presence_probe_ && pending_presence_remote_id_ == id)) {
        ++it;
      } else {
        it = ui_->pending_connect_modes.erase(it);
      }
      continue;
    }
    session->stream_window_open_ = false;
    if (!session->was_connected_) {
      ++it;
      continue;
    }
    if (mode == 1) {
      // File Transfer mode: keep desktop window closed and launch File Browser.
      if (!transfers_.BrowserConnected(session->remote_id_)) {
        ++it;
        continue;
      }
      const std::string target_id = session->remote_id_;
      it = ui_->pending_connect_modes.erase(it);
      OpenFileManager(target_id);
      continue;
    }
    if (mode == 2) {
      // Wait briefly for host info or P2P endpoint so SSH has a resolved address.
      if (ResolveRemoteHostAddress(*session).empty()) {
        std::lock_guard lock(session->remote_version_mutex_);
        if (!session->remote_host_info_received_) {
          ++it;
          continue;
        }
      }
      // Terminal mode: create StreamView silently (no desktop popup) and open Terminal.
      session->stream_window_open_ = true;
      auto [view_it, created] = ui_->streams.try_emplace(session->remote_id_, session);
      if (created) {
        view_it->second.suppress_desktop_show = true;
        InitializeStreamWindow(view_it->second);
      }
      it = ui_->pending_connect_modes.erase(it);
      OpenStreamSshTerminal(view_it->second);
      continue;
    }
    it = ui_->pending_connect_modes.erase(it);
  }
}

void GuiApplication::SyncStreamCursor(StreamView& view) {
  auto& stream = view.window;
  const auto& props = view.session;
  HostPlatform platform;
  {
    std::lock_guard lock(props->remote_version_mutex_);
    platform = props->remote_platform_;
  }
  const bool use_remote_cursor = config_center_->UseRemoteCursor();
  auto shape = RemoteCursorShape::default_cursor;
  bool active = false;
  bool suppressed = false;
  CursorState state{};
  uint64_t id = 0;
  std::shared_ptr<const CapturedCursorImage> bitmap;
  {
    std::lock_guard lock(props->remote_cursor_state_mutex_);
    if (props->connection_status_ == MiniRtcConnectionConnected && props->remote_cursor_state_received_) {
      state = props->remote_cursor_state_;
      active = use_remote_cursor;
      if (active) shape = props->cursor_presentation_.Resolve(SDL_GetTicks(), platform);
      suppressed = CursorPresentation::SuppressCursor(state, shape);
      if (active && !suppressed && state.visible &&
          (state.render_mode == CursorRenderMode::separate ||
           state.render_mode == CursorRenderMode::legacy)) {
        id = state.image_id;
        if (const auto* image = props->cursor_images_.Find(id)) bitmap = *image;
      }
    }
  }
  view.native_cursor_bitmap = bitmap;
  view.native_cursor_image_id = id;
  if (props->connection_status_ == MiniRtcConnectionConnected) {
    view.UpdateNativeCursorWindow();
  } else {
    view.DetachNativeCursor();
  }
  stream->set_use_remote_cursor(use_remote_cursor);
  stream->set_remote_cursor_active(active && props->control_mouse_);
  stream->set_remote_cursor_shape(static_cast<int>(shape));
  stream->set_remote_cursor_suppressed(suppressed && props->control_mouse_);
  const bool was_bitmap = stream->get_remote_cursor_use_bitmap();

  int frame_width, frame_height;
  {
    std::lock_guard lock(props->video_frame_mutex_);
    frame_width = props->video_width_;
    frame_height = props->video_height_;
  }
  stream->set_remote_cursor_frame_width(frame_width);
  stream->set_remote_cursor_frame_height(frame_height);

  if (bitmap && bitmap != view.stream_cursor_pixels.lock()) {
    const auto* texture = view.cursor_textures.Find(id);
    if (!texture || texture->pixels.lock() != bitmap) {
      view.cursor_textures.Insert(id, MakeCursorTexture(bitmap));
      texture = view.cursor_textures.Find(id);
    } else {
      view.cursor_textures.Touch(id);
    }
    stream->set_remote_cursor_image(texture->image);
    stream->set_remote_cursor_bitmap_scale(texture->bitmap_scale);
    stream->set_remote_cursor_image_width(bitmap->width);
    stream->set_remote_cursor_image_height(bitmap->height);
    stream->set_remote_cursor_hotspot_x(bitmap->hotspot_x);
    stream->set_remote_cursor_hotspot_y(bitmap->hotspot_y);
    view.stream_cursor_pixels = bitmap;
  } else if (!bitmap && was_bitmap) {
    stream->set_remote_cursor_image({});
    view.stream_cursor_pixels.reset();
  }
  stream->set_remote_cursor_use_bitmap(bool(bitmap));
  const auto host = HostCursorPositionFor(state, bool(bitmap));
  const auto host_position = [&](int slot, bool separate) {
    ui::HostCursorPosition position{};
    position.valid = separate && !suppressed && slot >= 0 && host.display_id == slot;
    position.x = host.x;
    position.y = host.y;
    return position;
  };
  const auto& legacy = props->legacy_display_input_;
  const int main_slot = props->selected_display_.load();
  stream->set_host_cursor(host_position(main_slot, legacy.Target() < 0 || legacy.Target() == main_slot));
  view.SyncNativeCursor();

  for (auto& [slot, display] : view.display_windows) {
    auto& window = display.window;
    const bool legacy_primary = legacy.Target() == slot && legacy.Ready();
    const bool separate = props->separate_display_cursor_supported_ || legacy_primary;
    // Old hosts compose the independent stream. A focus-driven legacy primary
    // instead follows the cursor mode reported on the session's mouse channel.
    window->set_suppress_local_cursor(separate ? suppressed : props->display_input_supported_.load());
    window->set_remote_cursor_shape(separate ? static_cast<int>(shape) : 0);
    window->set_host_cursor(host_position(slot, separate));
    if (separate && bitmap) {
      if (display.cursor_pixels.lock() != bitmap) {
        window->set_remote_cursor_image(stream->get_remote_cursor_image());
        window->set_remote_cursor_bitmap_scale(stream->get_remote_cursor_bitmap_scale());
        window->set_remote_cursor_hotspot_x(bitmap->hotspot_x);
        window->set_remote_cursor_hotspot_y(bitmap->hotspot_y);
        display.cursor_pixels = bitmap;
      }
    } else if (window->get_remote_cursor_image().size().width > 0) {
      window->set_remote_cursor_image({});
      display.cursor_pixels.reset();
    }
    SyncWindowCursor(window, display.native_cursor_window, bitmap.get(), id);
  }
}

void GuiApplication::SyncStreamWindows() {
  ProcessPendingConnectModes();
  std::map<std::string, std::shared_ptr<RemoteSession>> open;
  {
    std::shared_lock lock(remote_sessions_mutex_);
    for (const auto& [id, session] : remote_sessions_)
      if (!session->closing_ && session->stream_window_open_ && session->was_connected_)
        open.emplace(id, session);
  }
  for (auto it = ui_->streams.begin(); it != ui_->streams.end();) {
    auto session = open.find(it->first);
    if (session != open.end() && session->second == it->second.session) {
      ++it;
      continue;
    }
    if (ui_->gallery_control_id.empty() && controlled_remote_id_ == it->first)
      ReleaseControl();
    if (!it->second.display_windows.empty()) {
      for (auto& [_, display] : it->second.display_windows) display.Hide();
      SyncDisplayWindows(it->second);
    }
    it->second.SaveSize(*config_center_);
    it = ui_->streams.erase(it);
  }
  for (const auto& [id, session] : open) {
    auto [it, created] = ui_->streams.try_emplace(id, session);
    if (created) InitializeStreamWindow(it->second);
    SyncStreamWindow(it->second);
  }
}

void GuiApplication::InitializeStreamWindow(StreamView& view) {
  auto& stream = view.window;
  ui_theme::Apply(stream, config_center_->GetThemePreference());
  // A DeskHub preview starts without input. Opening its control window
  // promotes it to interactive use unless the user chose view-only mode.
  if (view.session->wall_managed_ && !view.session->view_only_) {
    view.session->control_mouse_ = true;
    view.session->enable_mouse_control_ = true;
    if (ui_->gallery_control_id == view.session->remote_id_)
      ui_->gallery_previous_mouse_control = true;
  }
  if (const auto& direct = view.session->lan_session_) {
    view.endpoint = lan::FormatEndpoint(direct->target.address, direct->target.port);
    // LAN permits simultaneous connections to the same address. Give each
    // window a stable title even when the other connection closes first.
    for (const auto& [_, other] : ui_->streams)
      if (&view != &other && other.endpoint == view.endpoint)
        view.endpoint_window_number = std::max(view.endpoint_window_number,
                                               other.endpoint_window_number + 1);
  } else {
    view.endpoint = FormatPeerId(view.session->remote_id_.c_str());
  }
#if defined(__linux__) && !defined(__OHOS__)
  stream->window().set_xdg_app_id("crossdesk-remote-control");
  ui_->ConfigureLinuxTitlebar(stream, use_x11_custom_titlebar_);
#endif
#if defined(_WIN32)
  InitializeWindowsStreamTitlebar(stream);
  stream->set_fullscreen_shortcut_label("Ctrl+Alt+F");
#elif defined(__APPLE__)
  stream->set_fullscreen_shortcut_label("Globe+F");
#endif
  stream->set_control_hand_cursor_supported(SupportsControlHandCursor(ui_->main->window()));
  RegisterFontAwesome(stream->window());
  ConfigurePlatformUiFont(stream);
  ui_localization::ApplyStreamWindowStrings(stream, localization_language_index_);
  LocalizeVoice(stream, localization_language_index_);
  stream->set_display_full_names(view.display_model);
  stream->set_displays(view.display_tab_model);
  stream->set_remote_resolutions(view.resolution_model);
  stream->set_stats_rows(view.stats_model);
  stream->set_browser_bookmarks(view.bookmark_model);
  stream->set_terminal_options(view.terminal_option_model);
  stream->set_browser_options(view.browser_option_model);
  stream->set_ai_model_options(view.ai_model_option_model);
  stream->set_ai_messages(view.ai_messages_model);
  stream->set_chat_messages(view.chat_messages);
  SyncStreamToolsState(view);
  stream->set_native_cursor_supported(kHasNativeStreamCursor);
  BindStreamCallbacks(view);
  {
    std::lock_guard lock(view.session->remote_cursor_state_mutex_);
    view.session->refresh_cursor_image_ =
        [this, weak = slint::ComponentWeakHandle(stream), id = view.session->remote_id_] {
          slint::invoke_from_event_loop([this, weak, id] {
            if (auto handle = weak.lock()) {
              if (auto* stream_view = FindStreamView(id);
                  stream_view && &*stream_view->window == &**handle)
                SyncStreamCursor(*stream_view);
            }
          });
        };
  }
  view.presenter.PrepareWindow(stream, [this, &view] {
    NotifyVideoFrameReady(*view.session);
  });
  view.session->SetVideoRenderer(view.renderer);
  if (stream->get_custom_titlebar()) view.normal_size.height += kStreamTitlebarLogicalHeight;
  if (auto saved = config_center_->GetStreamWindowSize(view.session->device_preference_key_))
    view.normal_size = *saved;
  // Windows waits for the native frame to fit the saved size to the monitor's work area.
#if !defined(_WIN32)
  stream->window().set_size(slint::LogicalSize({
      static_cast<float>(view.normal_size.width), static_cast<float>(view.normal_size.height)}));
#endif
}

void GuiApplication::SetStreamFullscreen(StreamView& view, bool fullscreen) {
  auto& stream = view.window;
#if !defined(__APPLE__)
  stream->set_fullscreen_enabled(fullscreen);
#endif
  auto& window = stream->window();
  window.request_redraw();
#if defined(_WIN32)
  view.windows_fullscreen.Set(*stream, fullscreen);
#else
  window.set_fullscreen(fullscreen);
#endif
#if defined(__APPLE__)
  NotifyVideoFrameReady(*view.session);
#endif
}

void GuiApplication::SyncSessionUnlock(StreamView& view) {
  using unlock::Step;
  auto& state = view.session->unlock_;
  std::shared_ptr<unlock::Password> automatic;
  bool prompt = false, linux_host = false, allow_blank = false, confirm_blank = false;
  std::string confirm_account, notice;
  {
    std::lock_guard lock(state.mutex);
    linux_host = state.offer.IsLinux();
    allow_blank = state.offer.allow_blank;
    if (!view.session->CanPromptForSessionUnlock() ||
        ((state.step == Step::loading || state.step == Step::prompt || state.step == Step::submitted) &&
          unlock::Clock::now() >= state.deadline)) {
      if (state.step != Step::idle) state.step = Step::done;
      state.to_save.reset();
    }
    if (state.step == Step::offered && !view.unlock_lookup.valid()) {
      state.step = Step::loading;
      view.lookup_nonce = state.offer.nonce;
      const auto history = view.session->history_store_->UnlockHistoryKey(view.session->DeviceRecordId());
      std::packaged_task<std::shared_ptr<unlock::SavedPassword>()> task([history, target = state.target, allow_blank] {
        return unlock::LookupPassword(history, target, allow_blank);
      });
      view.unlock_lookup = task.get_future();
      std::thread(std::move(task)).detach();
    }
    if (view.unlock_lookup.valid() && view.unlock_lookup.wait_for(0ms) == std::future_status::ready) {
      auto value = view.unlock_lookup.get();
      if (state.step == Step::loading && state.offer.nonce == view.lookup_nonce) {
        state.step = Step::prompt;
        state.saved = std::move(value);
        if (!state.saved->confirm && state.saved->password.HasValue()) {
          automatic = std::make_shared<unlock::Password>();
          automatic->text = state.saved->password.text;
          automatic->blank = state.saved->password.blank;
        }
      }
    }
    if (state.step == Step::accepted || state.step == Step::rejected) {
      const bool accepted = state.step == Step::accepted;
      if (state.saved && (state.to_save || state.saved->password.HasValue())) {
        std::packaged_task<bool()> task([saved = state.saved, value = std::move(state.to_save), accepted] {
          return unlock::FinishPassword(*saved, accepted, value.get());
        });
        view.unlock_saved = task.get_future();
        std::thread(std::move(task)).detach();
      }
      state.to_save.reset();
      if (!accepted) state.notice = linux_host ? "Linux 拒绝了密码，请在远端登录界面重试。"
                                             : "Windows 拒绝了账号密码。请关闭此提示，在远端登录界面重试或选择 PIN。";
      state.step = Step::done;
    }
    if (view.unlock_saved.valid() && view.unlock_saved.wait_for(0ms) == std::future_status::ready &&
        !view.unlock_saved.get()) state.notice = "无法保存密码，请检查系统凭据库后重试。";
    prompt = state.step == Step::prompt && !automatic;
    if (prompt && state.saved && state.saved->confirm) {
      confirm_blank = state.saved->password.blank;
      const auto& account = state.offer.account;
      confirm_account = linux_host ? account.substr(account.find(':', 6) + 1) : account;
    }
    if (state.step == Step::done) state.saved.reset();
    notice = state.notice;
  }
  if (automatic) SubmitSessionUnlock(view.session, std::move(automatic), false);
  auto window = view.window;
  if (prompt || !notice.empty()) {
    window->set_session_unlock_confirm_label(UiText(localization::Literal(linux_host ? "确认使用已填写的密码解锁此 Linux 账号" : "确认使用已填写的密码解锁此 Windows 账号", localization_language_index_)));
    window->set_session_unlock_password_label(UiText(localization::Literal(linux_host ? "Linux 账号密码" : "Windows 账号密码", localization_language_index_)));
    window->set_session_unlock_blank_label(allow_blank ?
        UiText(localization::Literal("此账号未设置密码", localization_language_index_)) : slint::SharedString{});
    window->set_session_unlock_pin_label(linux_host ? slint::SharedString{} :
        UiText(localization::Literal("在 Windows 登录界面使用 PIN", localization_language_index_)));
    window->set_session_unlock_title(UiText(localization::Literal(linux_host ? "远端 Linux 已锁屏" : "远端 Windows 已锁屏", localization_language_index_)));
    window->set_session_unlock_remember_label(UiText(localization::Literal("下次直接登录", localization_language_index_)));
    window->set_session_unlock_submit_label(UiText(localization::Literal("解锁", localization_language_index_)));
  }
  window->set_session_unlock_notice(notice.empty() ? slint::SharedString{} :
      UiText(localization::Literal(notice.c_str(), localization_language_index_)));
  window->set_session_unlock_confirm_account(UiText(confirm_account));
  window->set_session_unlock_confirm_blank(confirm_blank);
  window->set_session_unlock_prompt(prompt);
}

void GuiApplication::BindDisplayWindowInput(StreamView& view, int slot) {
  auto& display = view.display_windows.at(slot);
  auto& window = display.window;
  ui_theme::Apply(window, config_center_->GetThemePreference());
  RegisterFontAwesome(window->window());
  window->set_show_display_tab(true);
  ui_localization::ApplyStreamWindowStrings(window, localization_language_index_);
  window->on_toggle_fullscreen([&display] {
    auto& native = display.window->window();
#if defined(__APPLE__)
    ToggleMacDisplayWindowFullscreen(native.appkit_view());
#else
    native.set_fullscreen(!native.is_fullscreen());
#endif
  });
#if defined(_WIN32)
  InitializeWindowsStreamTitlebar(window);
#elif defined(__linux__) && !defined(__OHOS__)
  window->window().set_xdg_app_id("crossdesk-remote-control");
  ui_->ConfigureLinuxTitlebar(window, use_x11_custom_titlebar_);
  window->on_stream_title_drag([&display](int phase, float x, float y) {
    DragWindow(display.window, phase, x, y, display.drag);
  });
#endif
#if defined(_WIN32) || (defined(__linux__) && !defined(__OHOS__))
  window->on_minimize_stream_window([&display] { display.window->window().set_minimized(true); });
  window->on_toggle_maximize_stream_window([&display] {
    auto& native = display.window->window();
    native.set_maximized(!native.is_maximized());
  });
  window->on_close_stream_window([&display] { display.Hide(); });
#endif
  window->window().on_close_requested([&display] {
    display.DetachCursor();
    return slint::CloseRequestResponse::HideWindow;
  });
  window->on_native_cursor_changed([&view, &display] {
    SyncWindowCursor(display.window, display.native_cursor_window,
                     view.native_cursor_bitmap.get(), view.native_cursor_image_id);
  });
  window->on_keyboard_focus_changed([this, &view, slot](bool focused) {
    SetStreamKeyboardFocus(view, focused, slot);
  });
  window->on_pointer_input([this, &view, slot](slint::PointerEventButton button,
      slint::PointerEventKind kind, float x, float y, bool shift) {
    if (kind == slint::PointerEventKind::Cancel) {
      if (controlled_remote_id_ == view.session->remote_id_ && ui_->input_display == slot)
        ReleasePressedMouseButtons();
    } else if (AcceptStreamInput(view, slot)) {
      SendPointerInput(static_cast<int>(button), static_cast<int>(kind), x, y, shift);
    }
  });
  window->on_scroll_input([this, &view, slot](float dx, float dy, float x, float y, bool shift) {
    if (AcceptStreamInput(view, slot))
      SendScrollInput(dx, dy, x, y, shift,
                      IsPreciseScrollEvent(view.display_windows.at(slot).window->window()));
  });
  window->on_key_input([this, &view, slot](slint::SharedString text, bool pressed,
      bool control, bool alt, bool shift, bool meta) {
    if (AcceptStreamInput(view, slot) && UpdateStreamKeyboardCapture(view))
      SendKeyInput(std::string(text), pressed, control, alt, shift, meta);
  });
}

bool GuiApplication::SwitchStreamDisplay(StreamView& view, int slot) {
  const auto& props = view.session;
  if (!props->peer_ || props->closing_ ||
      props->connection_status_ != MiniRtcConnectionConnected || slot < 0) return false;
  bool reliable;
  {
    std::lock_guard lock(props->remote_version_mutex_);
    if (slot >= static_cast<int>(props->display_info_list_.size()) || view.display_windows.contains(slot)) return false;
    // Legacy hosts announce their displays and receive display_id on "data".
    reliable = props->remote_host_info_received_;
  }
  if (controlled_remote_id_ == props->remote_id_) ReleasePressedInput();
  RemoteAction action{};
  action.type = ControlType::display_id;
  action.d = slot;
  const auto& channel = reliable ? props->control_data_label_ : props->data_label_;
  const auto send = reliable ? MiniRtcSendReliableDataFrame : MiniRtcSendDataFrame;
  if (!props->display_input_supported_ && props->legacy_display_input_.Target() >= 0) {
    if (!props->legacy_display_input_.Select(props->peer_, slot)) return false;
  } else {
    const auto message = action.to_json();
    if (send(props->peer_, message.data(), message.size(), channel.c_str()) != 0) return false;
  }
  LOG_DEBUG("Requested display {} for {} on {}", slot + 1, props->remote_id_, channel);
  view.detach_after_switch.reset();
  props->display_windows_.Request(slot);
  props->first_frame_retry_ = {};
  return true;
}

void GuiApplication::SyncDisplayWindows(StreamView& view) {
  auto& session = *view.session;
  const bool available = session.display_windows_supported_ && !session.closing_ &&
      session.connection_status_ == MiniRtcConnectionConnected;
  auto& legacy_input = session.legacy_display_input_;
  const bool reset = session.display_subscription_reset_.exchange(false);
  if (legacy_input.Target() >= 0 && (!available || session.display_input_supported_ || reset))
    legacy_input.Reset();
  if (reset) {
    view.subscribed_displays.clear();
    view.detach_after_switch.reset();
    if (view.display_windows.empty()) session.display_windows_.Reset();
  }
  const auto now = std::chrono::steady_clock::now();
  const auto selection = session.display_windows_.Poll(now);
  if (session.selected_display_ != selection.current) {
    if (controlled_remote_id_ == session.remote_id_ && ui_->input_display < 0)
      ReleasePressedInput();
    session.selected_display_ = selection.current;
    view.resolution_choices = {};
    view.window->global<ui::RemoteCursor>().invoke_reset();
    std::lock_guard lock(session.remote_cursor_state_mutex_);
    session.cursor_presentation_ = {};
  }
  if (view.detach_after_switch && selection.pending < 0) {
    const auto [slot, replacement] = *view.detach_after_switch;
    view.detach_after_switch.reset();
    const auto tab = std::find(view.tab_displays.begin(), view.tab_displays.end(), slot);
    if (available && replacement == selection.current && tab != view.tab_displays.end())
      view.window->invoke_open_display_window(int(tab - view.tab_displays.begin()));
  }
  if (view.display_windows.empty() && view.subscribed_displays.empty() && legacy_input.Target() < 0) return;
  bool physical_displays_off;
  {
    std::lock_guard lock(session.privacy_status_mutex_);
    physical_displays_off = session.privacy_status_received_ &&
        session.privacy_status_.physical_displays_off && SDL_GetTicks() - session.privacy_status_tick_ <= 5000;
  }
  size_t count;
  {
    std::lock_guard lock(session.remote_version_mutex_);
    count = session.display_info_list_.size();
  }
  const int active = session.selected_display_.load();
  const int selected = active < int(count) ? active : 0;
  std::vector<int> requested;
  for (auto it = view.display_windows.begin(); it != view.display_windows.end();) {
    const auto slot = it->first;
    auto& display = it->second;
    if (!available || size_t(slot) >= count || slot == selected ||
        !display.window->window().is_visible()) {
      if (controlled_remote_id_ == session.remote_id_ && ui_->input_display == slot)
        ReleaseControl();
      display.Hide();
      session.display_windows_.Close(slot);
      it = view.display_windows.erase(it);
      continue;
    }
    ++it;
    auto& native = display.window->window();
#if defined(__APPLE__)
    display.window->set_fullscreen_enabled(IsStreamWindowFullscreen(native.appkit_view()));
#else
    display.window->set_fullscreen_enabled(native.is_fullscreen());
    display.window->set_window_maximized(native.is_maximized());
#endif
#if defined(_WIN32)
    if (display.window->get_windows_titlebar() && native.win32_hwnd() &&
        !ConfigureWindowsStreamTitlebar(display.window))
      display.window->set_windows_titlebar(false);
    if (!display.window->get_windows_titlebar()) ConfigureWindowsNativeTitlebar(display.window);
#endif
    auto& frame = *display.frame;
    const bool visible = !display.window->window().is_minimized();
    const bool was_visible = frame.visible.exchange(visible);
    if (visible && !was_visible) {
      display.presenter.Invalidate();
      display.visible_since = now;
      display.first_frame_retry = {};
    }
    if (visible && (display.presenter.EnsureAttached() || !was_visible)) frame.MarkDirty();
    if (!physical_displays_off && !display.window->get_display_off_text().empty()) {
      display.visible_since = now;
      display.first_frame_retry = {};
      display.window->set_status(UiText(localization::receiving_screen[localization_language_index_]));
    }
    display.window->set_display_off_text(physical_displays_off
        ? UiText(localization::Literal("隐私屏已关闭实体显示器，请在主窗口查看桌面。", localization_language_index_))
        : slint::SharedString{});
    display.window->set_control_enabled(visible &&
        session.control_mouse_ && !session.view_only_ && display.window->get_display_status().empty() &&
        display.window->get_has_frame());
    const bool owns_input = controlled_remote_id_ == session.remote_id_ &&
        ui_->gallery_control_id.empty() && ui_->input_display == slot && focus_on_stream_window_;
    display.window->set_owns_pointer(owns_input);
    auto handle = visible ? NativeCursorWindow(display.window->window()) : nullptr;
    if (handle != display.native_cursor_window) {
      if (display.native_cursor_window) ClearNativeStreamCursor(display.native_cursor_window);
      display.native_cursor_window = handle;
      display.window->set_native_cursor_active(false);
      display.window->set_native_cursor_transparent(false);
    }
    if (!visible) continue;
    requested.push_back(slot);
    std::unique_lock lock(frame.mutex, std::try_to_lock);
    if (!lock) continue;
    const auto updated = frame.updated;
    lock.unlock();
    const bool stalled = now - updated > std::chrono::seconds(4);
    const bool waiting = updated < display.visible_since || !display.window->get_has_frame() || stalled;
    const bool paused = session.preview_subscription_supported_ && session.preview_requested_.fps == 0;
    if (display.first_frame_retry.Due(waiting && !physical_displays_off && !paused, now))
      RequestDisplayKeyFrame(session, slot);
    if (stalled) {
      display.window->set_status(UiText(localization::receiving_screen[localization_language_index_]));
    }
  }
  if (legacy_input.Target() >= 0 && session.peer_) {
    const bool owns_input = controlled_remote_id_ == session.remote_id_ && ui_->gallery_control_id.empty();
    const int target = owns_input && ui_->input_display >= 0 && session.control_mouse_ && !session.view_only_
        ? ui_->input_display : selection.pending >= 0 ? selection.pending : selected;
    legacy_input.Select(session.peer_, target);
    if (!session.control_mouse_ || session.view_only_) legacy_input.DiscardPending();
    legacy_input.Flush(session.peer_);
    if (view.display_windows.empty() && legacy_input.Ready()) legacy_input.Reset();
  }
  // Another controller can move the shared capture at any time. Pin our
  // visible main view even if every detached window is minimized. The host
  // skips independent capture of whichever slot it is already broadcasting.
  if (!view.display_windows.empty() && view.Visible() &&
      selected >= 0 && selected < int(count) && selected < kMaxResolutionDisplays)
    requested.insert(std::lower_bound(requested.begin(), requested.end(), selected), selected);
  if (!available) {
    view.subscribed_displays.clear();
    session.display_windows_.Reset();
  } else if (requested != view.subscribed_displays && session.peer_ &&
             now >= view.retry_display_subscription) {
    RemoteAction action{};
    action.type = ControlType::display_windows;
    action.window_displays = requested;
    action.separate_display_cursor = true;
    const auto message = action.to_json();
    if (MiniRtcSendReliableDataFrame(session.peer_, message.data(), message.size(),
                                     session.control_data_label_.c_str()) == 0)
      view.subscribed_displays = std::move(requested);
    else
      view.retry_display_subscription = now + std::chrono::milliseconds(250);
  }
  if (view.display_windows.empty() && view.subscribed_displays.empty())
    session.display_windows_.Unsubscribed();
}

void GuiApplication::SyncStreamDisplayTabs(StreamView& view, bool connected) {
  auto& stream = view.window;
  const auto& props = view.session;
  std::vector<slint::SharedString> displays;
  std::vector<slint::SharedString> tab_labels;
  view.tab_displays.clear();
  int selected = -1;
  std::vector<DisplayInfo> display_info;
  {
    std::lock_guard lock(props->remote_version_mutex_);
    const char* reason = props->display_windows_reported_ ? "设备不支持" : "被控端版本过低，请升级到最新版本。";
    if (!connected || props->closing_) reason = "未连接";
    stream->set_display_window_disabled_hint(UiText(localization::Literal(reason, localization_language_index_)));
    display_info = props->display_info_list_;
  }
  displays.reserve(display_info.size());
  tab_labels.reserve(display_info.size());
  for (size_t index = 0; index < display_info.size(); ++index) {
    const auto& name = display_info[index].name;
    auto full_name = UiText(localization::FormatDisplayLabel(index, name, localization_language_index_));
    const auto& type = name == kCrossDeskVirtualDisplayName
        ? localization::Literal("虚拟屏", localization_language_index_)
        : localization::display_screen[localization_language_index_];
    auto tab_label = UiText(type + " " + std::to_string(index + 1));
    if (auto detached = view.display_windows.find(int(index)); detached != view.display_windows.end()) {
      auto& window = detached->second.window;
      auto title = full_name + " — " + stream->get_session_title();
      if (!props->control_mouse_ || props->view_only_)
        title = title + " · " + stream->global<ui::StreamStrings>().get_view_only();
#if defined(__APPLE__)
      if (!detached->second.titlebar_ready || window->get_display_title() != title) {
        detached->second.titlebar_ready = ConfigureDetachedDisplayTab(
            window->window().appkit_view(), std::string(tab_label), std::string(full_name),
            std::string(window->global<ui::StreamStrings>().get_fullscreen_window()));
        window->set_show_display_tab(!detached->second.titlebar_ready);
      }
#endif
      window->set_display_label(tab_label);
      window->set_display_full_name(full_name);
      window->set_display_title(title);
      continue;
    }
    if (props->selected_display_ == int(index)) selected = int(view.tab_displays.size());
    view.tab_displays.push_back(int(index));
    tab_labels.emplace_back(std::move(tab_label));
    displays.emplace_back(std::move(full_name));
  }
  const bool can_open = connected && !props->closing_ && props->display_windows_supported_ &&
                        view.tab_displays.size() > 1;
  stream->set_display_windows_supported(can_open);
#if defined(__APPLE__)
  auto* metal = dynamic_cast<MacMetalVideoRenderer*>(view.renderer.get());
  const bool native_tabs = metal && metal->IsAttached();
  const auto& strings = stream->global<ui::StreamStrings>();
  const auto open_label = strings.get_open_display_window();
  const auto open_help = can_open ? strings.get_display_window_quality_hint() : stream->get_display_window_tooltip();
  if (native_tabs &&
      (stream->get_native_display_tabs() != native_tabs || view.titlebar_labels != tab_labels ||
       view.titlebar_full_names != displays ||
       view.titlebar_open_label != open_label ||
       view.titlebar_open_help != open_help || view.titlebar_can_open != can_open)) {
    view.titlebar_labels = tab_labels;
    view.titlebar_full_names = displays;
    view.titlebar_selection = selected;
    view.titlebar_open_label = open_label;
    view.titlebar_open_help = open_help;
    view.titlebar_can_open = can_open;
    metal->SetDisplayTabs(std::vector<std::string>(tab_labels.begin(), tab_labels.end()),
        std::vector<std::string>(displays.begin(), displays.end()),
        selected, can_open, std::string(open_label), std::string(open_help),
        [weak = slint::ComponentWeakHandle(stream)](int index, bool open) {
          if (auto window = weak.lock()) (*window)->invoke_activate_display_tab(index, open);
        });
  } else if (native_tabs && view.titlebar_selection != selected) {
    view.titlebar_selection = selected;
    metal->SetSelectedDisplayTab(selected);
  }
  const auto hover = native_tabs && view.Visible() && !stream->get_fullscreen_transitioning()
      ? metal->HoveredDisplayTab() : MacMetalVideoRenderer::DisplayTabHover{};
  stream->set_native_display_hint_x(hover.x);
  stream->set_native_display_hint_y(hover.y);
  stream->set_native_display_hint_label(hover.label_index);
  stream->set_native_display_tabs(native_tabs);
#endif
  ui::UpdateModelRows(*view.display_model, std::move(displays));
  ui::UpdateModelRows(*view.display_tab_model, std::move(tab_labels));
  stream->set_selected_display(selected);
}

void GuiApplication::SyncStreamChat(StreamView& view) {
  auto& stream = view.window;
  const bool reading = view.Visible() && stream->get_window_active() &&
                       stream->get_ai_sidebar_open() && stream->get_chat_tab_selected();
  auto chat = SessionChat(view.session->remote_id_, false, false);
  if (view.chat_generation != chat.generation) {
    view.chat_generation = chat.generation;
    view.chat_read = 0;
    view.chat_revision = 0;
    stream->set_chat_draft_text("");
    ui::UpdateModelRows(*view.chat_messages, std::vector<ui::StreamChatItem>{});
  }
  if (reading && chat.generation == view.chat_generation) {
    if (chat.revision != view.chat_revision) {
      chat = SessionChat(view.session->remote_id_, false);
      if (chat.generation == view.chat_generation) {
        std::vector<ui::StreamChatItem> rows;
        rows.reserve(chat.messages.size());
        for (const auto& message : chat.messages)
          rows.push_back({UiText(message.text), !message.outgoing});
        ui::UpdateModelRows(*view.chat_messages, std::move(rows));
        view.chat_revision = chat.revision;
      }
    }
    if (chat.generation == view.chat_generation) view.chat_read = chat.received;
  }
  stream->set_chat_available(chat.available);
  stream->set_chat_unread(chat.received > view.chat_read);
  if (ui_->ai_live_owner == view.session->remote_id_ &&
      (!stream->get_ai_sidebar_open() || stream->get_chat_tab_selected() || !view.Visible()))
    StopLocalAiLive(view.session->remote_id_);
  const bool owns_live = ui_->ai_live_owner == view.session->remote_id_;
  const bool show_live_error = ui_->ai_live_error_owner == view.session->remote_id_;
  const auto ai = owns_live ? support_ai_.Get() : SupportAi::Snapshot{};
  stream->set_ai_live_available(!support_config_.enabled && support_ai_.LiveAvailable());
  stream->set_ai_live(owns_live && ai.live);
  stream->set_ai_muted(owns_live && ai.muted);
  stream->set_ai_live_error(show_live_error ? UiText(ui_->ai_live_error_message)
                                           : slint::SharedString{});
}

void GuiApplication::SyncStreamWindow(StreamView& view) {
  SyncSessionUnlock(view);
  SyncStreamChat(view);
  auto& stream = view.window;
  const auto& props = view.session;
  const auto voice = VoiceFor(props->remote_id_);
  stream->set_voice_available(voice.available);
  stream->set_voice_phase(ToUiVoicePhase(voice.phase));
  stream->set_voice_muted(voice.muted);
  const auto name = SessionDisplayName(props->remote_id_);
  auto title = "CrossDesk — " + (name.empty() ? view.endpoint : name + " (" + view.endpoint + ")");
  if (view.endpoint_window_number > 1) title += " #" + std::to_string(view.endpoint_window_number);
  stream->set_session_title(UiText(title));
#if _WIN32
  ConfigureWindowsStreamTaskbar(stream->window().win32_hwnd());
  ConfigureWindowsFileDrop(stream->window().win32_hwnd(), view.windows_file_drop);
  ConfigureWindowsWindowIcons(stream->window().win32_hwnd());
#elif defined(__APPLE__)
  if (view.chrome_attempts > 0) {
    if (ConfigureStreamWindowLiveResize(stream->window().appkit_view(),
            [weak = slint::ComponentWeakHandle(stream), session = std::weak_ptr(props)](bool active) {
              if (auto handle = weak.lock()) {
                (*handle)->set_fullscreen_transitioning(active);
                if (!active) {
                  StreamView::ApplyMacWindowState(**handle);
                  if (auto props = session.lock()) props->frame_dirty_.store(true);
                }
                return (*handle)->get_native_video_enabled();
              }
              return false;
            }, [this, id = props->remote_id_] {
              auto* view = FindStreamView(id);
              return view && RequestWindowFullscreen(*view);
            })) {
      view.chrome_attempts = 0;
    } else {
      --view.chrome_attempts;
    }
  }
#endif
  const bool attached_now = view.presenter.EnsureAttached();
#if defined(__APPLE__)
  if (attached_now) stream->set_native_display_tabs(false);
#endif
  const MiniRtcConnectionStatus status = props->connection_status_.load();
  SyncDisplayWindows(view);
  SyncStreamDisplayTabs(view, status == MiniRtcConnectionConnected);
  if (view.position_attempts > 0 && NativeWindowReady(stream->window())) {
    if (PositionWindowAtCenter(stream->window(), ui_->main->window(),
            view.normal_size.width, view.normal_size.height))
      --view.position_attempts;
    else
      view.position_attempts = 0;
    if (view.position_attempts == 0 && !view.suppress_desktop_show) {
      stream->show();
      if (remote_display_settings_.GetToolbarPreferences(props->device_preference_key_).fullscreen &&
          !view.Fullscreen())
        SetStreamFullscreen(view, true);
    }
  }
  const bool visible = view.Visible();
  const bool became_visible = visible && !view.was_visible;
  if (became_visible) view.presenter.Invalidate();
  if (attached_now || became_visible) {
    NotifyVideoFrameReady(*props);
  }
  view.was_visible = visible;
  std::optional<bool> lock_result;
  std::optional<bool> lock_policy;
  bool other_controllers = false;
  bool lock_pending = false;
  bool remote_update_available = false;
  std::optional<bool> remote_service_available;
  bool wayland_share_ended = false;
  std::string remote_version;
  HostPlatform remote_platform = HostPlatform::Unknown;
  if (status == MiniRtcConnectionConnected) {
    std::lock_guard lock(props->remote_version_mutex_);
    lock_policy = props->lock_on_disconnect_;
    other_controllers = props->other_controllers_connected_;
    lock_result = props->disconnect_lock_request_.TakeResult();
    lock_pending = props->disconnect_lock_request_.id != 0;
    remote_platform = props->remote_platform_;
    remote_service_available = props->remote_service_available_;
    if (props->net_traffic_stats_button_pressed_) remote_version = props->remote_app_version_;
    wayland_share_ended = props->wayland_share_ended_;
    // Wait for host_info: a version still in transit is not a legacy peer.
    if (props->remote_host_info_received_ && !props->remote_update_dismissed_) {
      remote_update_available = props->remote_app_version_.empty() ||
          (update_checker_->latest() &&
           AvailableAppUpdate(props->remote_app_version_,
                              *update_checker_->latest()).has_value());
    }
  }
  stream->set_automatic_disconnect_lock(lock_policy == true);
  stream->set_manual_disconnect_lock(lock_policy == false && !props->view_only_);
  stream->set_other_controllers_connected(other_controllers);
  stream->set_disconnect_lock_pending(lock_pending);
  if (lock_result == true) {
    DisconnectSession(props->remote_id_);
    return;
  }
  if (lock_result == false) {
    stream->set_disconnect_lock_failed(true);
    stream->invoke_open_disconnect_menu();
  }
  stream->set_remote_update_visible(remote_update_available);
#ifndef __OHOS__
  const bool game_mouse_available = visible && props->relative_mouse_supported_ &&
      props->control_mouse_ && !props->view_only_ &&
      status == MiniRtcConnectionConnected;
  stream->set_game_mouse_available(game_mouse_available);
  if (stream->get_game_mode_enabled()) {
    if (game_mouse_available && focus_on_stream_window_ && ui_->input_display < 0 &&
        controlled_remote_id_ == props->remote_id_ && !stream->get_local_input_active())
      FlushGameMouseMotion(view);
    else
      EndGameMouse(view);
  }
  if (view.sensitivity_capture == StreamView::SensitivityCapture::Active) {
    if (visible && focus_on_stream_window_ && ui_->input_display < 0 && controlled_remote_id_ == props->remote_id_ &&
        ui_->gallery_control_id.empty() && props->control_mouse_ && !props->view_only_ &&
        status == MiniRtcConnectionConnected &&
        !stream->get_local_input_active() && !stream->get_fullscreen_transitioning()) {
      FlushSensitivityCapture(view);
    } else {
      EndSensitivityCapture(view);
    }
  }
#endif
  stream->set_swap_macos_ctrl_cmd_visible(
      MacosModifierSwap::AppliesTo(remote_platform));
  const bool windows_host = remote_platform == HostPlatform::Windows;
  stream->set_shortcuts_visible(windows_host);
  stream->set_secure_attention_available(windows_host && remote_service_available == true);
  stream->set_service_warning(UiText(
      windows_host && remote_service_available == false
          ? localization::remote_service_unavailable_message[localization_language_index_]
          : std::string{}));
  const bool approval_rejected = props->host_approval_rejected_.load();
  const bool approval_pending = !approval_rejected && props->host_approval_pending_.load();
  const auto codecs = props->net_traffic_stats_.LoadVideoCodecs();
  const bool hevc_timeout = status == MiniRtcConnectionConnected &&
      !codecs.hevc_timeout_stream.empty() &&
      codecs.hevc_timeout_stream == MakeDisplayStreamId(props->selected_display_);
  stream->set_video_warning(UiText(wayland_share_ended
      ? localization::wayland_share_ended[localization_language_index_]
      : hevc_timeout ? localization::remote_hevc_timeout[localization_language_index_]
                     : std::string{}));
  const bool waiting_for_frame =
      !approval_rejected && !approval_pending &&
      status == MiniRtcConnectionStatus::MiniRtcConnectionConnected &&
      !hevc_timeout && !wayland_share_ended && !stream->get_has_frame();
  // Once the peer is connected, the frame-waiting hint replaces the
  // connection status. Keeping these states mutually exclusive also avoids a
  // transient overlap when both properties are synchronized in one tick.
  std::string stream_status_text;
  if (approval_rejected) {
    std::string reason;
    {
      std::lock_guard lock(props->host_approval_mutex_);
      reason = props->host_approval_reject_reason_;
    }
    stream_status_text = reason == "timeout"
        ? "Host approval timed out."
        : "The user at the host declined the connection request.";
  } else if (approval_pending) {
    stream_status_text = "Waiting for the user at the host to accept...";
  } else if (status != MiniRtcConnectionStatus::MiniRtcConnectionConnected) {
    stream_status_text = ConnectionStatusText(status, localization_language_index_);
  }
  stream->set_status_text(UiText(stream_status_text));
  stream->set_receiving_text(UiText(
          waiting_for_frame
              ? localization::receiving_screen[localization_language_index_]
              : std::string{}));
  stream->set_mouse_control_enabled(props->control_mouse_);
  stream->set_view_only(props->view_only_);
  if (props->toolbar_save_failed_.exchange(false))
    stream->invoke_show_drop_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
  if (visible && props->password_save_failed_ && !props->password_save_warning_shown_) {
    stream->invoke_show_drop_error(UiText(localization::Literal(
        "无法保存密码，请检查系统凭据库后重试。", localization_language_index_)));
    props->password_save_warning_shown_ = true;
  }
  if (visible || status != MiniRtcConnectionConnected)
    stream->set_session_connected(status == MiniRtcConnectionConnected);
  bool restore_privacy = false;
  {
    std::lock_guard lock(props->privacy_status_mutex_);
    const auto& status = props->privacy_status_;
    const auto& command = props->privacy_request_;
    const uint64_t now = SDL_GetTicks();
    const auto controls = GetPrivacyControlState(
        status, props->privacy_status_received_, command.pending,
        now - props->privacy_status_tick_, now - command.tick);
    const bool connected =
        props->connection_status_.load() == MiniRtcConnectionConnected;
    // The host needs an active capture before it can accept an enable command.
    if (props->view_only_ || props->wall_managed_) props->privacy_restore_pending_ = false;
    restore_privacy = props->privacy_restore_pending_ && connected && controls.can_restore &&
        props->control_mouse_ && props->privacy_desktop_available_ && stream->get_has_frame();
    stream->set_privacy_unlock_visible(connected && props->privacy_unlock_notice_);
    stream->set_privacy_can_lock(connected && !props->view_only_ &&
                                 props->privacy_desktop_available_ && controls.can_lock);
    stream->set_privacy_active(controls.active);
    stream->set_privacy_off(connected && controls.off);
    stream->set_privacy_unsupported(controls.unsupported);
    stream->set_privacy_visible(props->privacy_desktop_available_);
    stream->set_privacy_can_toggle(
        props->privacy_desktop_available_ && props->control_mouse_ &&
        connected && controls.can_toggle);
    const int language = localization_language_index_;
    std::string text = !connected || !props->privacy_status_received_
        ? localization::privacy_screen[language]
        : controls.unsupported ? localization::privacy_unsupported[language]
        : controls.enabled ? localization::privacy_on[language]
        : controls.off ? localization::privacy_off[language]
        : localization::privacy_screen[language];
    stream->set_privacy_status_text(UiText(text));
  }
  if (restore_privacy) view.SendPrivacy(StreamView::PrivacyAction::Restore);
  std::optional<VideoPoint> game_cursor;
  if (stream->get_game_mouse_active()) {
    std::lock_guard lock(props->remote_cursor_state_mutex_);
    const bool remote_cursor_active =
        status == MiniRtcConnectionConnected && props->control_mouse_ &&
        props->remote_cursor_state_received_;
    if (remote_cursor_active) {
      const auto& cursor = props->remote_cursor_state_;
      if (cursor.position_valid &&
          cursor.display_id == props->selected_display_ && cursor.visible &&
          (cursor.render_mode == CursorRenderMode::separate ||
           cursor.render_mode == CursorRenderMode::legacy) &&
          cursor.shape != RemoteCursorShape::none) {
        game_cursor = VideoPoint{cursor.x + cursor.visual_offset_x, cursor.y + cursor.visual_offset_y};
      }
    }
  }
  float game_cursor_x = -1;
  if (game_cursor) {
    std::lock_guard lock(props->video_frame_mutex_);
    if (props->video_width_ > 0 && props->video_height_ > 0) {
      const float width = stream->get_video_area_width(), height = stream->get_video_area_height();
      const float scale = std::min(width / props->video_width_, height / props->video_height_);
      game_cursor_x = width * 0.5f + (game_cursor->x - 0.5f) * props->video_width_ * scale;
      stream->set_game_cursor_y(height * 0.5f + (game_cursor->y - 0.5f) * props->video_height_ * scale);
    }
  }
  stream->set_game_cursor_x(game_cursor_x);
  stream->set_audio_enabled(props->audio_capture_button_pressed_);
  using MicUi = RemoteSession::MicrophoneUi;
  const auto mic = props->microphone_ui_;
#ifndef __OHOS__
  stream->set_microphone_visible(status == MiniRtcConnectionConnected && props->microphone_supported_);
#endif
  stream->set_microphone_active(mic == MicUi::sending);
  stream->set_microphone_pending(mic == MicUi::waiting);
  stream->set_microphone_error(mic == MicUi::busy || mic == MicUi::remote_error ||
                               mic == MicUi::local_error || mic == MicUi::connection_error);
  const int mic_language = localization_language_index_;
  const auto mic_tooltip = [&] {
    switch (mic) {
      case MicUi::sending: return localization::microphone_disable[mic_language];
      case MicUi::waiting: return localization::microphone_pending[mic_language];
      case MicUi::busy: return localization::microphone_busy[mic_language];
      case MicUi::remote_error:
        if (windows_host) return localization::microphone_windows_remote_error[mic_language];
        return remote_platform == HostPlatform::MacOS
            ? localization::microphone_mac_remote_error[mic_language]
            : localization::microphone_remote_error[mic_language];
      case MicUi::local_error: return localization::microphone_local_error[mic_language];
      case MicUi::connection_error: return localization::microphone_connection_error[mic_language];
      default: return windows_host ? localization::microphone_windows_enable[mic_language]
                                   : localization::microphone_enable[mic_language];
    }
  };
  stream->set_microphone_tooltip(UiText(mic_tooltip()));
  stream->set_microphone_setup_needed(windows_host && mic == MicUi::remote_error &&
                                     stream->get_microphone_visible() && !props->view_only_);
  {
    std::lock_guard lock(props->video_settings_mutex_);
    // Preview subscriptions share the requested settings. Reverting on a
    // delayed reply would send the previous frame rate back to the host.
    const bool waiting_for_reply = props->video_settings_pending_ &&
        SDL_GetTicks() - props->video_settings_request_tick_ > 5000;
    stream->set_video_settings_enabled(status == MiniRtcConnectionConnected &&
                                     props->video_settings_supported_);
    stream->set_video_settings_feedback(UiText(
        props->video_settings_failed_
            ? localization::video_settings_failed[localization_language_index_]
            : waiting_for_reply ? localization::video_settings_pending[localization_language_index_]
            : props->video_settings_save_failed_
                ? localization::Literal("保存失败，请重试", localization_language_index_) : ""));
    view.confirmed_frame_rate = props->confirmed_frame_rate_.Get();
    stream->set_video_quality_index(props->video_settings_.quality);
    stream->set_high_frame_rate_supported(props->high_frame_rate_supported_);
    stream->set_frame_rate_index(int(std::find(kVideoFrameRates.begin(), kVideoFrameRates.end(),
        props->video_settings_.frame_rate) - kVideoFrameRates.begin()));
    stream->set_adaptation_policy_index(props->video_settings_.preference);
  }
  view.ObserveWindowState();
  stream->set_stats_visible(props->net_traffic_stats_button_pressed_);

  {
    std::lock_guard lock(props->display_resolution_mutex_);
    auto& state = props->display_resolution_;
    state.Expire(SDL_GetTicks());
    view.resolution_choices = {};
    int selected = -1;
    std::vector<slint::SharedString> resolutions;
    for (const auto& display : state.displays) {
      if (display.display_id != props->selected_display_) continue;
      view.resolution_choices = display;
      for (const auto& mode : display.modes) {
        if (mode == display.current) selected = int(resolutions.size());
        resolutions.emplace_back(UiText(FormatResolution(mode.width, mode.height)));
      }
      break;
    }
    const bool visible = status == MiniRtcConnectionConnected &&
                         !resolutions.empty();
    ui::UpdateModelRows(*view.resolution_model, std::move(resolutions));
    stream->set_remote_resolution_visible(visible);
    stream->set_remote_resolution_enabled(visible && !props->view_only_ && !state.pending);
    stream->set_remote_resolution_index(selected);
    stream->set_remote_resolution_feedback(UiText(
        state.failed ? localization::video_settings_failed[localization_language_index_] : ""));
  }

  SyncStreamCursor(view);

  const auto net = props->net_traffic_stats_.Load();
  if (props->net_traffic_stats_button_pressed_) {
    static const auto local_system = UiText(PlatformVersion(ClientPlatform(), CROSSDESK_VERSION));
    stream->set_stats_controller(local_system);
    stream->set_stats_host(UiText(PlatformVersion(remote_platform, remote_version)));
    stream->set_stats_capture(UiText(status == MiniRtcConnectionConnected && !codecs.capture_method.empty()
                                        ? codecs.capture_method : "—"));
  }
  stream->set_stats_encoder(UiText(
      status == MiniRtcConnectionConnected && !codecs.remote_encoder.empty()
          ? codecs.remote_encoder : "—"));
  stream->set_stats_decoder(UiText(
      status == MiniRtcConnectionConnected && !codecs.local_decoder.empty()
          ? codecs.local_decoder : "—"));
  stream->set_stats_encryption_enabled(
      status == MiniRtcConnectionConnected && net.srtp_active);
  std::vector<ui::NetworkStatsRow> stats_rows;
  stats_rows.reserve(4);
  const auto append_stats_row = [&](const std::string& label,
                                    const auto& inbound, const auto& outbound) {
    ui::NetworkStatsRow row;
    row.label = UiText(label);
    row.inbound = UiText(FormatBitrate(inbound.bitrate));
    row.outbound = UiText(FormatBitrate(outbound.bitrate));
    row.loss_rate = UiText(FormatLossRate(inbound.loss_rate));
    stats_rows.push_back(std::move(row));
  };
  append_stats_row(localization::video[localization_language_index_],
                   net.video_inbound_stats, net.video_outbound_stats);
  append_stats_row(localization::audio[localization_language_index_],
                   net.audio_inbound_stats, net.audio_outbound_stats);
  append_stats_row(localization::data[localization_language_index_],
                   net.data_inbound_stats, net.data_outbound_stats);
  append_stats_row(localization::total[localization_language_index_],
                   net.total_inbound_stats, net.total_outbound_stats);
  ui::UpdateModelRows(*view.stats_model, std::move(stats_rows));
  {
    std::lock_guard lock(props->video_frame_mutex_);
    stream->set_stats_resolution(UiText(FormatResolution(props->video_width_, props->video_height_)));
  }
  const auto mode = props->traversal_mode_.load();
  const bool direct = mode == MiniRtcTraversalP2P &&
                      status == MiniRtcConnectionConnected;
  stream->set_stats_connection_mode(UiText(mode == MiniRtcTraversalP2P
      ? localization::connection_mode_direct[localization_language_index_]
      : mode == MiniRtcTraversalRelay
          ? localization::connection_mode_relay[localization_language_index_] +
                (net.relay_protocol[0] ? " (" + std::string(net.relay_protocol) + ")" : "") : "—"));
  stream->set_stats_local_endpoint(UiText(direct ? net.local_endpoint : ""));
  std::string remote_endpoint = direct ? net.remote_endpoint : "";
  const auto& session = props->lan_session_;
  if (!remote_endpoint.empty() && session &&
      lan::IsDnsName(session->target.address))
    remote_endpoint =
        lan::FormatEndpoint(session->target.address, session->target.port) +
        " → " + remote_endpoint;
  stream->set_stats_remote_endpoint(UiText(remote_endpoint));

  stream->set_stats_fps(UiText(std::to_string(props->fps_)));
  if (props->net_traffic_stats_button_pressed_) {
    const auto decoded = props->received_video_stats_.Get();
    stream->set_stats_decode_fps(UiText(decoded.fps ? std::to_string(*decoded.fps) : "—"));
    stream->set_stats_target_fps(UiText(view.confirmed_frame_rate ? std::to_string(*view.confirmed_frame_rate) : "—"));
  }
  const auto now = std::chrono::steady_clock::now();
  const bool show_latency = props->net_traffic_stats_button_pressed_ &&
                            status == MiniRtcConnectionConnected;
  const bool refresh_latency = show_latency &&
      (props->last_latency_refresh_ == std::chrono::steady_clock::time_point{} ||
       now - props->last_latency_refresh_ >= 1s);
  if (!show_latency) {
    props->last_latency_refresh_ = {};
    props->video_latency_snapshot_.reset();
  } else if (refresh_latency) {
    props->last_latency_refresh_ = now;
    props->video_latency_snapshot_ = props->video_latency_->Get(now);
  }
  const auto& latency = props->video_latency_snapshot_;
  stream->set_stats_video_latency(UiText(
          latency ? std::to_string(
                        static_cast<int>(std::lround(latency->average_ms))) +
                        " ms"
                  : "—"));
  const auto display_rtt = props->net_traffic_stats_.SmoothedRttMs(now);
  std::string connection_latency = "—";
  if (show_latency && display_rtt) {
    connection_latency =
        *display_rtt < 1
            ? "<1 ms"
            : std::to_string(static_cast<int>(std::lround(*display_rtt))) + " ms";
  }
  stream->set_stats_connection_latency(UiText(connection_latency));
  if (refresh_latency) {
    LOG_DEBUG("Latency stats: remote={} video_ms={} video_samples={} video_endpoint={} "
              "rtt_raw_ms={} rtt_display_ms={}",
              props->remote_id_, latency ? latency->average_ms : -1,
              latency ? latency->samples : 0,
              !latency ? "unavailable" : latency->estimated ? "estimated" : "presented",
              net.rtt_ms,
              display_rtt.value_or(-1));
  }
  const bool sidebar_open = stream->get_ai_sidebar_open();
  if (sidebar_open != view.last_ai_sidebar_open) {
    view.last_ai_sidebar_open = sidebar_open;
#if defined(__APPLE__)
    NotifyVideoFrameReady(*props);
#endif
  }
  SyncStreamToolsState(view);
  SyncStreamTerminalWindow(view);
#if defined(__APPLE__)
  SyncMacStreamTitlebar(view);
#endif
}

std::string GuiApplication::ResolveRemoteHostAddress(
    const RemoteSession& session) const {
  if (config_center_) {
    const auto ov =
        config_center_->GetDeviceHostOverride(session.device_preference_key_);
    if (!ov.host.empty()) return ov.host;
  }
  if (session.lan_session_ && !session.lan_session_->target.address.empty()) {
    return ExtractHostFromEndpoint(session.lan_session_->target.address);
  }
  const auto mode = session.traversal_mode_.load();
  if (mode == MiniRtcTraversalP2P) {
    const auto net = session.net_traffic_stats_.Load();
    const std::string ip = ExtractHostFromEndpoint(net.remote_endpoint);
    if (!ip.empty()) return ip;
  }
  if (!session.remote_host_name_.empty() &&
      session.remote_host_name_ != "unknown") {
    return session.remote_host_name_;
  }
  return "";
}

void GuiApplication::SyncStreamToolsState(StreamView& view) {
  if (!config_center_) return;
  auto& stream = view.window;
  const std::string resolved_host = ResolveRemoteHostAddress(*view.session);
  stream->set_resolved_host_address(UiText(resolved_host));

  const auto bookmarks = config_center_->GetBrowserBookmarks();
  std::vector<ui::BrowserBookmarkItem> rows;
  rows.reserve(bookmarks.size());
  for (const auto& bm : bookmarks) {
    ui::BrowserBookmarkItem item;
    item.id = UiText(bm.id);
    item.name = UiText(bm.name);
    item.scheme = UiText(bm.scheme);
    item.host = UiText(bm.host);
    item.port = UiText(bm.port > 0 ? std::to_string(bm.port) : "");
    item.path = UiText(bm.path);
    const std::string preview = BuildBookmarkUrl(bm, resolved_host);
    item.preview_url = UiText(
        preview.empty()
            ? (bm.scheme + "://{host}" +
               (bm.port > 0 ? ":" + std::to_string(bm.port) : "") + bm.path)
            : preview);
    rows.push_back(std::move(item));
  }
  ui::UpdateModelRows(*view.bookmark_model, std::move(rows));

  const auto ai = config_center_->GetAiLlmConfig();
  std::string provider_name = "OpenAI";
  for (const auto& p : GetAiProviders()) {
    if (p.id == ai.provider) {
      provider_name = p.display_name;
      break;
    }
  }
  stream->set_ai_provider_label(UiText(provider_name));
  stream->set_ai_model_label(UiText(ai.model));
  const auto key_it = ai.api_keys.find(ai.provider);
  const bool has_key = key_it != ai.api_keys.end() && !key_it->second.empty();
  stream->set_ai_has_api_key(has_key);
  if (view.tools_settings_window) {
    (*view.tools_settings_window)
        ->set_resolved_host_address(UiText(resolved_host));
  }
  if (view.terminal_window) {
    (*view.terminal_window)->set_ai_provider_label(UiText(provider_name));
    (*view.terminal_window)->set_ai_model_label(UiText(ai.model));
    (*view.terminal_window)->set_ai_has_api_key(has_key);
  }
}

void GuiApplication::EnsureStreamToolsSettingsWindow(StreamView& view) {
  if (view.tools_settings_window) return;
  auto sw = ui::StreamToolsSettingsWindow::create();
  RegisterFontAwesome(sw->window());
  ConfigurePlatformUiFont(sw);
  sw->set_terminal_options(view.terminal_option_model);
  sw->set_browser_options(view.browser_option_model);
  sw->set_ai_model_options(view.ai_model_option_model);
  sw->set_browser_bookmarks(view.bookmark_model);

  const std::string remote_id = view.session->remote_id_;
  sw->on_terminal_option_changed([this, remote_id](int index) {
    if (auto* v = FindStreamView(remote_id);
        v && v->tools_settings_window && index >= 0 &&
        index < static_cast<int>(v->detected_terminals.size())) {
      (*v->tools_settings_window)
          ->set_show_custom_terminal(v->detected_terminals[index].id ==
                                     "custom");
    }
  });
  sw->on_browser_option_changed([this, remote_id](int index) {
    if (auto* v = FindStreamView(remote_id);
        v && v->tools_settings_window && index >= 0 &&
        index < static_cast<int>(v->detected_browsers.size())) {
      (*v->tools_settings_window)
          ->set_show_custom_browser(v->detected_browsers[index].id == "custom");
    }
  });
  sw->on_ai_provider_changed([this, remote_id](int index) {
    auto* v = FindStreamView(remote_id);
    if (!v || !v->tools_settings_window) return;
    const auto providers = GetAiProviders();
    if (index < 0 || index >= static_cast<int>(providers.size())) return;
    const std::string prev_provider = v->ai_draft_config.provider;
    const std::string prev_key((*v->tools_settings_window)->get_ai_api_key());
    if (!prev_provider.empty()) {
      v->ai_draft_config.api_keys[prev_provider] = prev_key;
    }
    const auto& next = providers[index];
    v->ai_draft_config.provider = next.id;
    const auto it = v->ai_draft_config.api_keys.find(next.id);
    (*v->tools_settings_window)
        ->set_ai_api_key(
            UiText(it != v->ai_draft_config.api_keys.end() ? it->second : ""));
    ApplyAiModelList(*v, next.models, next.models.empty() ? "" : next.models[0]);
    FetchStreamAiModels(*v, false);
  });
  sw->on_ai_model_changed([this, remote_id](int index) {
    if (auto* v = FindStreamView(remote_id);
        v && v->tools_settings_window && index >= 0 &&
        index < static_cast<int>(v->ai_available_models.size())) {
      (*v->tools_settings_window)
          ->set_ai_custom_model(UiText(v->ai_available_models[index]));
    }
  });
  sw->on_ai_refresh_models([this, remote_id] {
    if (auto* v = FindStreamView(remote_id)) FetchStreamAiModels(*v, true);
  });
  sw->on_add_browser_bookmark(
      [this](slint::SharedString name, slint::SharedString scheme,
             slint::SharedString host, slint::SharedString port_str,
             slint::SharedString path) {
        if (!config_center_) return;
        auto bookmarks = config_center_->GetBrowserBookmarks();
        ConfigCenter::BrowserBookmark bm;
        bm.name = std::string(name);
        bm.id = bm.name + "_" + std::to_string(bookmarks.size() + 1);
        bm.scheme = std::string(scheme) == "https" ? "https" : "http";
        bm.host = std::string(host);
        int parsed_port = 0;
        try {
          const std::string ps(port_str);
          if (!ps.empty()) parsed_port = std::stoi(ps);
        } catch (...) {
          parsed_port = 0;
        }
        bm.port = (parsed_port >= 1 && parsed_port <= 65535) ? parsed_port : 0;
        bm.path = std::string(path);
        if (bm.path.empty()) bm.path = "/";
        bookmarks.push_back(std::move(bm));
        config_center_->SetBrowserBookmarks(bookmarks);
        for (auto& [_, other] : ui_->streams) SyncStreamToolsState(other);
      });
  sw->on_delete_browser_bookmark([this](int index) {
    if (!config_center_) return;
    auto bookmarks = config_center_->GetBrowserBookmarks();
    if (index < 0 || index >= static_cast<int>(bookmarks.size())) return;
    bookmarks.erase(bookmarks.begin() + index);
    config_center_->SetBrowserBookmarks(bookmarks);
    for (auto& [_, other] : ui_->streams) SyncStreamToolsState(other);
  });
  sw->on_open_browser_bookmark([this, remote_id](int index) {
    if (auto* v = FindStreamView(remote_id)) {
      OpenStreamBrowserBookmark(*v, index);
    }
  });
  sw->on_save_tools_settings([this, remote_id] {
    if (auto* v = FindStreamView(remote_id)) SaveStreamToolsSettings(*v);
  });
  sw->on_close_settings([this, remote_id] {
    if (auto* v = FindStreamView(remote_id); v && v->tools_settings_window) {
      (*v->tools_settings_window)->hide();
    }
  });
  sw->window().on_close_requested(
      [weak = slint::ComponentWeakHandle(sw)] {
        if (auto handle = weak.lock()) {
          (*handle)->hide();
        }
        return slint::CloseRequestResponse::HideWindow;
      });
  view.tools_settings_window = std::move(sw);
}

void GuiApplication::OpenStreamToolsSettings(StreamView& view, int tab) {
  EnsureStreamToolsSettingsWindow(view);
  PrepareStreamToolsSettings(view, tab);
  if (!view.tools_settings_window) return;
  auto& win = (*view.tools_settings_window)->window();
  win.set_minimized(false);
  (*view.tools_settings_window)->show();
  win.request_redraw();
#if defined(__APPLE__)
  MacActivateWindow(win.appkit_view());
#elif defined(_WIN32)
  SetForegroundWindow(win.win32_hwnd());
#elif defined(__linux__) && !defined(__OHOS__)
  if (win.wayland_surface()) {
    platform::ActivateWaylandWindow(win.wayland_display(),
                                    win.wayland_surface(), {});
  } else {
    if (!ui_->x11_focus_display) ui_->x11_focus_display = XOpenDisplay(nullptr);
    X11ActivateWindow(ui_->x11_focus_display, "Tools & AI Settings");
  }
#endif
}

void GuiApplication::PrepareStreamToolsSettings(StreamView& view, int tab) {
  if (!config_center_) return;
  EnsureStreamToolsSettingsWindow(view);
  auto& sw = *view.tools_settings_window;
  sw->set_active_tab(tab);
  sw->set_tools_settings_feedback("");
  view.window->set_tools_settings_tab(tab);
  view.window->set_tools_settings_feedback("");

  // Detect installed terminal clients & browsers dynamically.
  view.detected_terminals = DetectTerminalClients();
  std::vector<slint::SharedString> term_labels;
  int selected_term = 0;
  const std::string cur_term = config_center_->GetDefaultTerminal();
  for (size_t i = 0; i < view.detected_terminals.size(); ++i) {
    const auto& opt = view.detected_terminals[i];
    std::string label = opt.display_name;
    if (opt.id != "auto" && opt.id != "custom" && opt.installed) {
      label += " (Installed)";
    }
    term_labels.push_back(UiText(label));
    if (opt.id == cur_term) selected_term = static_cast<int>(i);
  }
  ui::UpdateModelRows(*view.terminal_option_model, std::move(term_labels));
  sw->set_terminal_index(selected_term);
  sw->set_custom_terminal_command(
      UiText(config_center_->GetCustomTerminalCommand()));
  sw->set_show_custom_terminal(cur_term == "custom");

  view.detected_browsers = DetectBrowsers();
  std::vector<slint::SharedString> browser_labels;
  int selected_browser = 0;
  const std::string cur_browser = config_center_->GetDefaultBrowser();
  for (size_t i = 0; i < view.detected_browsers.size(); ++i) {
    const auto& opt = view.detected_browsers[i];
    std::string label = opt.display_name;
    if (opt.id != "system" && opt.id != "custom" && opt.installed) {
      label += " (Installed)";
    }
    browser_labels.push_back(UiText(label));
    if (opt.id == cur_browser) selected_browser = static_cast<int>(i);
  }
  ui::UpdateModelRows(*view.browser_option_model, std::move(browser_labels));
  sw->set_browser_index(selected_browser);
  sw->set_custom_browser_command(
      UiText(config_center_->GetCustomBrowserCommand()));
  sw->set_show_custom_browser(cur_browser == "custom");

  sw->set_ssh_default_user(UiText(config_center_->GetSshDefaultUser()));
  sw->set_ssh_default_port(
      UiText(std::to_string(config_center_->GetSshDefaultPort())));
  const auto ov = config_center_->GetDeviceHostOverride(
      view.session->device_preference_key_);
  sw->set_device_host_override(UiText(ov.host));
  sw->set_device_ssh_user_override(UiText(ov.ssh_user));
  sw->set_device_ssh_port_override(
      UiText(ov.ssh_port > 0 ? std::to_string(ov.ssh_port) : ""));

  // AI settings
  view.ai_draft_config = config_center_->GetAiLlmConfig();
  const auto providers = GetAiProviders();
  int provider_idx = 0;
  for (size_t i = 0; i < providers.size(); ++i) {
    if (providers[i].id == view.ai_draft_config.provider) {
      provider_idx = static_cast<int>(i);
      break;
    }
  }
  sw->set_ai_provider_index(provider_idx);
  const auto key_it =
      view.ai_draft_config.api_keys.find(view.ai_draft_config.provider);
  sw->set_ai_api_key(
      UiText(key_it != view.ai_draft_config.api_keys.end() ? key_it->second
                                                           : ""));
  sw->set_ai_base_url(UiText(view.ai_draft_config.base_url));
  ApplyAiLiveModelList(view, view.ai_draft_config.live_model);
  std::vector<slint::SharedString> voices{"Default"};
  for (const auto voice : gemini_live::kVoices) voices.push_back(UiText(voice));
  voices.emplace_back("Other…");
  sw->set_ai_live_voice_options(
      std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(voices)));
  const auto& live_voice = view.ai_draft_config.live_voice;
  const auto preset = std::find(gemini_live::kVoices.begin(), gemini_live::kVoices.end(), live_voice);
  const bool custom_voice = !live_voice.empty() && preset == gemini_live::kVoices.end();
  const int voice_index = live_voice.empty() ? 0 :
      static_cast<int>(std::distance(gemini_live::kVoices.begin(), preset)) + 1;
  sw->set_ai_live_voice_index(voice_index);
  sw->set_ai_live_voice_name(custom_voice ? UiText(live_voice) : slint::SharedString{});
  sw->set_ai_allow_control(view.ai_draft_config.allow_control);
  sw->set_ai_show_tool_windows(view.ai_draft_config.show_tool_windows);
  sw->set_ai_max_tool_steps(
      UiText(std::to_string(std::clamp(view.ai_draft_config.max_tool_steps, 1, 100))));
  ApplyAiModelList(view, providers[provider_idx].models,
                   view.ai_draft_config.model);
  FetchStreamAiModels(view, false);
  SyncStreamToolsState(view);
}

void GuiApplication::ApplyAiModelList(StreamView& view,
                                      std::vector<std::string> models,
                                      const std::string& preferred_model) {
  view.ai_available_models = std::move(models);
  std::vector<slint::SharedString> labels;
  labels.reserve(view.ai_available_models.size());
  int model_idx = 0;
  bool found = false;
  for (size_t i = 0; i < view.ai_available_models.size(); ++i) {
    labels.push_back(UiText(view.ai_available_models[i]));
    if (!preferred_model.empty() &&
        view.ai_available_models[i] == preferred_model) {
      model_idx = static_cast<int>(i);
      found = true;
    }
  }
  ui::UpdateModelRows(*view.ai_model_option_model, std::move(labels));
  if (view.tools_settings_window) {
    auto& sw = *view.tools_settings_window;
    sw->set_ai_model_index(model_idx);
    if (!preferred_model.empty()) {
      sw->set_ai_custom_model(UiText(preferred_model));
    } else if (!view.ai_available_models.empty() && !found) {
      sw->set_ai_custom_model(UiText(view.ai_available_models[0]));
    }
  }
}

void GuiApplication::ApplyAiLiveModelList(
    StreamView& view, std::optional<std::string_view> configured_model) {
  if (!ui_ || !view.tools_settings_window) return;
  auto& sw = *view.tools_settings_window;
  std::vector<std::string> models{
      ConfigCenter::AiLlmConfig::kDefaultLiveModel,
      "gemini-3.8-live",
      "gemini-3.8-live-extended-thinking"};
  for (const auto& id : ui_->ai_cached_live_models) {
    if (std::find(models.begin(), models.end(), id) == models.end())
      models.push_back(id);
  }
  if (!configured_model && models == view.ai_available_live_models) return;

  std::string selected = ConfigCenter::AiLlmConfig::kDefaultLiveModel;
  std::string custom;
  bool keep_custom = false;
  if (configured_model) {
    selected = gemini_live::NormalizeModel(*configured_model);
    if (selected.empty()) selected = std::string(*configured_model);
  } else {
    const auto previous_index = sw->get_ai_live_model_index();
    const auto previous_size = static_cast<int>(view.ai_available_live_models.size());
    custom = std::string(sw->get_ai_live_model());
    keep_custom = previous_index == previous_size && previous_size > 0;
    if (previous_index >= 0 && previous_index < previous_size)
      selected = view.ai_available_live_models[previous_index];
  }
  const auto found = std::find(models.begin(), models.end(), selected);
  if (!keep_custom && found == models.end()) custom = selected;
  const int model_index = keep_custom ? static_cast<int>(models.size()) :
      static_cast<int>(std::distance(models.begin(), found));

  std::vector<slint::SharedString> labels;
  labels.reserve(models.size() + 1);
  for (const auto& id : models) labels.push_back(UiText(id));
  labels.emplace_back("Other…");
  auto options = std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(labels));
  view.ai_available_live_models = std::move(models);
  sw->set_ai_live_model_options(options);
  sw->set_ai_live_model_index(model_index);
  sw->set_ai_live_model(UiText(custom));
  view.window->set_ai_live_model_options(options);
  view.window->set_ai_live_model_index(model_index);
  view.window->set_ai_live_model(UiText(custom));
}

void GuiApplication::FetchStreamAiModels(StreamView& view, bool force_refresh) {
  if (!ui_ || !view.tools_settings_window) return;
  auto& sw = *view.tools_settings_window;
  const auto providers = GetAiProviders();
  const int p_idx = sw->get_ai_provider_index();
  if (p_idx < 0 || p_idx >= static_cast<int>(providers.size())) return;
  const std::string provider_id = providers[p_idx].id;
  const std::string api_key(sw->get_ai_api_key());
  const std::string base_url(sw->get_ai_base_url());
  const std::string current_model(sw->get_ai_custom_model());
  const std::string cache_key = provider_id + "|" + base_url;
  const uint64_t gen = ++view.ai_model_fetch_gen;
  ApplyAiLiveModelList(view);

  if (!force_refresh) {
    const auto cached = ui_->ai_cached_models.find(cache_key);
    if (cached != ui_->ai_cached_models.end() && !cached->second.empty()) {
      ApplyAiModelList(view, cached->second, current_model);
      sw->set_ai_models_loading(false);
      sw->set_ai_models_status(
          UiText("Loaded " + std::to_string(cached->second.size()) +
                 " chat models (cached). Click Refresh to update."));
      return;
    }
  }

  if (api_key.empty() && base_url.empty()) {
    sw->set_ai_models_loading(false);
    sw->set_ai_models_status(
        "Enter an API key and click Refresh to fetch chat models (showing fallback presets).");
    return;
  }

  const std::string remote_id = view.session->remote_id_;
  auto alive = ui_->alive;
  sw->set_ai_models_loading(true);
  sw->set_ai_models_status("Fetching latest chat models from API…");

  std::thread([this, alive, remote_id, gen, provider_id, api_key, base_url,
               cache_key]() {
    auto res = FetchAiProviderModels(provider_id, api_key, base_url);
    slint::invoke_from_event_loop(
        [this, alive, remote_id, gen, provider_id, cache_key,
         res = std::move(res)]() mutable {
          if (!alive || !alive->load() || !ui_) return;
          auto* v = FindStreamView(remote_id);
          if (!v || v->ai_model_fetch_gen != gen || !v->tools_settings_window) {
            return;
          }
          auto& w = *v->tools_settings_window;
          w->set_ai_models_loading(false);
          if (!res.live_models.empty()) {
            ui_->ai_cached_live_models = std::move(res.live_models);
            ApplyAiLiveModelList(*v);
          }
          if (res.models.empty()) {
            w->set_ai_models_status(res.ok
                ? UiText("No chat models returned. Showing fallback presets.")
                : UiText("Could not fetch chat models: " + res.error +
                         " (showing fallback presets)"));
            return;
          }
          ui_->ai_cached_models[cache_key] = res.models;
          auto preferred = std::string(w->get_ai_custom_model());
          if (preferred.empty()) preferred = res.models.front();
          const size_t count = res.models.size();
          ApplyAiModelList(*v, std::move(res.models), preferred);
          w->set_ai_models_status(
              UiText("Loaded " + std::to_string(count) +
                     " chat models from " + provider_id + " API."));
        });
  }).detach();
}

void GuiApplication::SaveStreamToolsSettings(StreamView& view) {
  if (!config_center_ || !view.tools_settings_window) return;
  auto& sw = *view.tools_settings_window;
  const int live_model_index = sw->get_ai_live_model_index();
  const int other_model_index = static_cast<int>(view.ai_available_live_models.size());
  if (live_model_index < 0 || live_model_index > other_model_index || other_model_index == 0) {
    sw->set_tools_settings_feedback("Choose a Gemini Live model.");
    return;
  }
  const auto live_model = gemini_live::NormalizeModel(
      live_model_index == other_model_index ? std::string(sw->get_ai_live_model())
                                           : view.ai_available_live_models[live_model_index]);
  if (live_model.empty()) {
    sw->set_tools_settings_feedback("Enter a valid Gemini Live model ID, such as gemini-4-live.");
    return;
  }
  const int voice_index = sw->get_ai_live_voice_index();
  const int other_voice_index = static_cast<int>(gemini_live::kVoices.size()) + 1;
  if (voice_index < 0 || voice_index > other_voice_index) {
    sw->set_tools_settings_feedback("Choose a Gemini Live voice or the provider default.");
    return;
  }
  std::string live_voice;
  if (voice_index == other_voice_index) {
    live_voice = Trim(std::string(sw->get_ai_live_voice_name()));
    if (live_voice.empty() || !gemini_live::ValidVoice(live_voice)) {
      sw->set_tools_settings_feedback("Enter a valid Gemini Live voice name, such as Kore.");
      return;
    }
  } else if (voice_index > 0) {
    live_voice = gemini_live::kVoices[voice_index - 1];
  }
  auto draft = view.ai_draft_config;
  draft.live_model = live_model;
  draft.live_voice = std::move(live_voice);
  const auto providers = GetAiProviders();
  const int p_idx = sw->get_ai_provider_index();
  if (p_idx >= 0 && p_idx < static_cast<int>(providers.size())) {
    draft.provider = providers[p_idx].id;
  }
  draft.model = std::string(sw->get_ai_custom_model());
  draft.base_url = std::string(sw->get_ai_base_url());
  draft.allow_control = sw->get_ai_allow_control();
  draft.show_tool_windows = sw->get_ai_show_tool_windows();
  try {
    const std::string ms(sw->get_ai_max_tool_steps());
    if (!ms.empty()) {
      draft.max_tool_steps = std::clamp(std::stoi(ms), 1, 100);
    }
  } catch (...) {
    draft.max_tool_steps = 12;
  }
  draft.api_keys[draft.provider] =
      std::string(sw->get_ai_api_key());
  if (config_center_->SetAiLlmConfig(draft) != 0) {
    sw->set_tools_settings_feedback("Could not save AI settings.");
    return;
  }
  view.ai_draft_config = config_center_->GetAiLlmConfig();

  const int term_idx = sw->get_terminal_index();
  if (term_idx >= 0 &&
      term_idx < static_cast<int>(view.detected_terminals.size())) {
    config_center_->SetDefaultTerminal(view.detected_terminals[term_idx].id);
  }
  config_center_->SetCustomTerminalCommand(
      std::string(sw->get_custom_terminal_command()));

  const int browser_idx = sw->get_browser_index();
  if (browser_idx >= 0 &&
      browser_idx < static_cast<int>(view.detected_browsers.size())) {
    config_center_->SetDefaultBrowser(view.detected_browsers[browser_idx].id);
  }
  config_center_->SetCustomBrowserCommand(
      std::string(sw->get_custom_browser_command()));

  int ssh_port = 22;
  try {
    const std::string ps(sw->get_ssh_default_port());
    if (!ps.empty()) ssh_port = std::stoi(ps);
  } catch (...) {
    ssh_port = 22;
  }
  config_center_->SetSshDefaults(std::string(sw->get_ssh_default_user()),
                                 ssh_port);

  ConfigCenter::DeviceHostOverride ov;
  ov.host = std::string(sw->get_device_host_override());
  ov.ssh_user = std::string(sw->get_device_ssh_user_override());
  try {
    const std::string ps(sw->get_device_ssh_port_override());
    if (!ps.empty()) ov.ssh_port = std::stoi(ps);
  } catch (...) {
    ov.ssh_port = 0;
  }
  config_center_->SetDeviceHostOverride(view.session->device_preference_key_,
                                        ov);

  for (auto& [_, other] : ui_->streams) {
    SyncStreamToolsState(other);
#if defined(__APPLE__)
    SyncMacStreamTitlebar(other);
#endif
  }
  sw->set_tools_settings_feedback("Saved");
  sw->hide();
  view.window->set_tools_settings_open(false);
}

std::shared_ptr<TerminalTabSession> GuiApplication::FindTerminalTab(
    StreamView& view, const std::string& tab_id) {
  if (tab_id.empty()) return nullptr;
  for (const auto& tab : view.terminal_tabs) {
    if (tab && tab->id == tab_id) return tab;
  }
  return nullptr;
}

std::shared_ptr<TerminalTabSession> GuiApplication::ActiveHumanTerminalTab(
    StreamView& view) {
  if (auto tab = FindTerminalTab(view, view.human_active_terminal_tab_id)) {
    return tab;
  }
  if (!view.terminal_tabs.empty()) {
    view.human_active_terminal_tab_id = view.terminal_tabs.front()->id;
    return view.terminal_tabs.front();
  }
  return nullptr;
}

void GuiApplication::ReapRetiringTerminalTabs(StreamView& view) {
  for (auto it = view.retiring_terminal_tabs.begin();
       it != view.retiring_terminal_tabs.end();) {
    auto& tab = *it;
    if (!tab || !tab->ai_worker.joinable() || tab->worker_finished.load()) {
      if (tab && tab->ai_worker.joinable()) {
        tab->ai_worker.join();
      }
      it = view.retiring_terminal_tabs.erase(it);
    } else {
      ++it;
    }
  }
}

void GuiApplication::SyncTerminalTabsModel(StreamView& view) {
  if (!view.terminal_window) return;
  std::vector<ui::TerminalTabItem> items;
  items.reserve(view.terminal_tabs.size());
  for (const auto& tab : view.terminal_tabs) {
    if (!tab) continue;
    ui::TerminalTabItem item;
    item.id = UiText(tab->id);
    item.title = UiText(tab->title);
    const bool running = tab->session && tab->session->IsRunning();
    const std::string target = tab->session ? tab->session->Target() : "";
    item.subtitle = UiText(
        running ? (target.empty() ? "Connected" : target) : "Disconnected");
    item.running = running;
    item.active = (tab->id == view.human_active_terminal_tab_id);
    item.ai_control = tab->ai_control;
    item.ai_busy = tab->ai_busy;
    item.ai_status = UiText(tab->ai_status_text);
    item.ai_handover_requested = tab->ai_handover_requested;
    item.ai_focused_other =
        !tab->ai_focus_tab_id.empty() && tab->ai_focus_tab_id != tab->id;

    bool targeted_by_peer = (view.stream_ai_focus_tab_id == tab->id);
    if (!targeted_by_peer) {
      for (const auto& other : view.terminal_tabs) {
        if (other && other->id != tab->id && other->ai_focus_tab_id == tab->id) {
          targeted_by_peer = true;
          break;
        }
      }
    }
    item.ai_targeted_by_peer = targeted_by_peer;

    int unread = 0;
    {
      std::lock_guard lock(tab->inbox_mutex);
      for (const auto& m : tab->inbox) {
        if (!m.read) ++unread;
      }
    }
    item.unread_messages = unread;
    items.push_back(std::move(item));
  }
  ui::UpdateModelRows(*view.terminal_tabs_model, std::move(items));
}

void GuiApplication::SyncActiveTerminalAiUi(StreamView& view) {
  if (!view.terminal_window) return;
  auto& tw = *view.terminal_window;
  auto tab = ActiveHumanTerminalTab(view);
  if (!tab) {
    view.terminal_ai_tab_id.clear();
    tw->set_active_tab_id("");
    tw->set_active_tab_title("Shell");
    tw->set_active_tab_ai_focus_label("");
    tw->set_ai_control_active(false);
    tw->set_ai_handover_requested(false);
    tw->set_ai_handover_reason("");
    tw->set_ai_busy(false);
    tw->set_ai_status_text("");
    tw->set_ai_continue_prompt_open(false);
    tw->set_ai_continue_prompt_text("");
    ui::UpdateModelRows(*view.terminal_ai_messages_model,
                        std::vector<ui::AiChatItem>{});
    return;
  }

  const bool tab_changed = view.terminal_ai_tab_id != tab->id;
  view.terminal_ai_tab_id = tab->id;
  tw->set_active_tab_id(UiText(tab->id));
  tw->set_active_tab_title(UiText(tab->title));
  std::string focus_label;
  if (!tab->ai_focus_tab_id.empty() && tab->ai_focus_tab_id != tab->id) {
    if (auto focused = FindTerminalTab(view, tab->ai_focus_tab_id)) {
      focus_label = focused->title + " (" + focused->id + ")";
    }
  }
  tw->set_active_tab_ai_focus_label(UiText(focus_label));
  tw->set_ai_control_active(tab->ai_control);
  tw->set_ai_handover_requested(tab->ai_handover_requested);
  tw->set_ai_handover_reason(UiText(tab->ai_handover_reason));
  tw->set_ai_busy(tab->ai_busy);
  tw->set_ai_status_text(UiText(tab->ai_status_text));
  tw->set_ai_continue_prompt_open(tab->ai_continue_prompt_open);
  tw->set_ai_continue_prompt_text(UiText(tab->ai_continue_prompt_text));

  UpdateAiChatRows(*view.terminal_ai_messages_model, tab->ai_history, tab_changed);
}

bool GuiApplication::SelectHumanTerminalTab(StreamView& view,
                                            const std::string& tab_id,
                                            const std::string& notice) {
  auto next = FindTerminalTab(view, tab_id);
  if (!next) return false;
  if (view.terminal_window) {
    if (auto prev = FindTerminalTab(view, view.human_active_terminal_tab_id)) {
      prev->ai_draft_text =
          std::string((*view.terminal_window)->get_ai_draft_text());
    }
  }
  view.human_active_terminal_tab_id = next->id;
  view.terminal_last_rendered_tab_id.clear();
  if (view.terminal_window) {
    (*view.terminal_window)->set_ai_draft_text(UiText(next->ai_draft_text));
    (*view.terminal_window)->set_view_switch_notice(UiText(notice));
  }
  SyncActiveTerminalAiUi(view);
  SyncTerminalTabsModel(view);
  SyncStreamTerminalWindow(view);
  return true;
}

std::shared_ptr<TerminalTabSession> GuiApplication::CreateTerminalTab(
    StreamView& view, const std::string& title,
    const std::string& user_override, int port_override,
    bool inherit_ai_control, bool select_for_human, bool show_window,
    std::string* error_out) {
  if (!config_center_) {
    if (error_out) *error_out = "Configuration not available.";
    return nullptr;
  }
  EnsureStreamTerminalWindow(view, show_window);

  const uint64_t seq = view.next_terminal_tab_seq++;
  auto tab = std::make_shared<TerminalTabSession>();
  tab->id = "tab-" + std::to_string(seq);
  tab->title = title.empty() ? ("Shell " + std::to_string(seq)) : title;
  tab->user_override = user_override;
  tab->port_override = port_override;
  tab->ai_control = inherit_ai_control;
  tab->ai_focus_tab_id = tab->id;

  const std::string remote_id = view.session->remote_id_;
  auto alive = ui_->alive;
  tab->session->SetOnOutputCallback([this, alive, remote_id] {
    slint::invoke_from_event_loop([this, alive, remote_id] {
      if (!alive || !alive->load() || !ui_) return;
      if (auto* v = FindStreamView(remote_id)) {
        SyncStreamTerminalWindow(*v);
      }
    });
  });
  const bool use_ghostty_vt =
      config_center_->GetDefaultTerminal() == "ghostty_vt";
  tab->session->SetUseGhosttyVt(use_ghostty_vt);

  const std::string host = ResolveRemoteHostAddress(*view.session);
  const auto ov = config_center_->GetDeviceHostOverride(
      view.session->device_preference_key_);
  const std::string user =
      !user_override.empty()
          ? user_override
          : (ov.ssh_user.empty() ? config_center_->GetSshDefaultUser()
                                 : ov.ssh_user);
  const int port =
      port_override > 0
          ? port_override
          : (ov.ssh_port > 0 ? ov.ssh_port : config_center_->GetSshDefaultPort());

  std::string err;
  const bool ok = tab->session->Start(host, user, port, 100, 30, &err);
  if (!ok && error_out) *error_out = err;

  view.terminal_tabs.push_back(tab);
  if (view.human_active_terminal_tab_id.empty() || select_for_human) {
    if (view.terminal_window) {
      if (auto prev = FindTerminalTab(view, view.human_active_terminal_tab_id)) {
        prev->ai_draft_text =
            std::string((*view.terminal_window)->get_ai_draft_text());
      }
      (*view.terminal_window)->set_ai_draft_text(UiText(tab->ai_draft_text));
      (*view.terminal_window)->set_view_switch_notice("");
      (*view.terminal_window)->set_status_banner(ok ? UiText("") : UiText(err));
    }
    view.human_active_terminal_tab_id = tab->id;
    view.terminal_last_rendered_tab_id.clear();
  }
  SyncActiveTerminalAiUi(view);
  SyncTerminalTabsModel(view);
  SyncStreamTerminalWindow(view);
  if (show_window) {
    EnsureStreamTerminalWindow(view, true);
  }
  return tab;
}

void GuiApplication::CloseTerminalTab(StreamView& view,
                                      const std::string& tab_id) {
  if (view.terminal_tabs.size() <= 1) return;
  auto it = std::find_if(view.terminal_tabs.begin(), view.terminal_tabs.end(),
                         [&](const auto& t) { return t && t->id == tab_id; });
  if (it == view.terminal_tabs.end()) return;
  auto tab = *it;
  const size_t removed_idx =
      static_cast<size_t>(std::distance(view.terminal_tabs.begin(), it));
  view.terminal_tabs.erase(it);

  if (tab->ai_cancel) tab->ai_cancel->store(true);
  if (tab->ai_continue_waiter) {
    std::lock_guard lock(tab->ai_continue_waiter->mutex);
    tab->ai_continue_waiter->decided = true;
    tab->ai_continue_waiter->should_continue = false;
    tab->ai_continue_waiter->cv.notify_all();
  }
  if (tab->session) {
    tab->session->SetOnOutputCallback(nullptr);
    tab->session->Stop();
  }
  if (tab->ai_worker.joinable()) {
    view.retiring_terminal_tabs.push_back(tab);
  }

  for (auto& other : view.terminal_tabs) {
    if (other && other->ai_focus_tab_id == tab_id) {
      other->ai_focus_tab_id = other->id;
    }
  }
  if (view.stream_ai_focus_tab_id == tab_id) {
    view.stream_ai_focus_tab_id.clear();
  }

  if (view.human_active_terminal_tab_id == tab_id) {
    const size_t next_idx =
        std::min(removed_idx, view.terminal_tabs.size() - 1);
    view.human_active_terminal_tab_id = view.terminal_tabs[next_idx]->id;
    view.terminal_last_rendered_tab_id.clear();
    if (view.terminal_window) {
      (*view.terminal_window)
          ->set_ai_draft_text(
              UiText(view.terminal_tabs[next_idx]->ai_draft_text));
      (*view.terminal_window)->set_view_switch_notice("");
    }
  }
  ReapRetiringTerminalTabs(view);
  SyncActiveTerminalAiUi(view);
  SyncTerminalTabsModel(view);
  SyncStreamTerminalWindow(view);
}

void GuiApplication::EnsureStreamTerminalWindow(StreamView& view,
                                                bool show_window) {
  const std::string remote_id = view.session->remote_id_;
  if (!view.terminal_window) {
    auto tw = ui::StreamTerminalWindow::create();
    RegisterFontAwesome(tw->window());
    ConfigurePlatformUiFont(tw);
    tw->set_terminal_spans(view.terminal_spans_model);
    tw->set_terminal_tabs(view.terminal_tabs_model);
    tw->set_ai_messages(view.terminal_ai_messages_model);

    tw->on_select_terminal_tab([this, remote_id](slint::SharedString id) {
      if (auto* v = FindStreamView(remote_id)) {
        SelectHumanTerminalTab(*v, std::string(id), "");
      }
    });
    tw->on_new_terminal_tab([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        std::string err;
        auto tab = CreateTerminalTab(*v, "", "", 0, false, true, true, &err);
        if (!err.empty() && v->terminal_window) {
          (*v->terminal_window)->set_status_banner(UiText(err));
        }
        (void)tab;
      }
    });
    tw->on_close_terminal_tab([this, remote_id](slint::SharedString id) {
      if (auto* v = FindStreamView(remote_id)) {
        CloseTerminalTab(*v, std::string(id));
      }
    });
    tw->on_dismiss_view_switch_notice([this, remote_id] {
      if (auto* v = FindStreamView(remote_id); v && v->terminal_window) {
        (*v->terminal_window)->set_view_switch_notice("");
      }
    });

    tw->on_set_ai_control([this, remote_id](bool ai_active) {
      if (auto* v = FindStreamView(remote_id)) {
        if (auto tab = ActiveHumanTerminalTab(*v)) {
          tab->ai_control = ai_active;
          tab->ai_handover_requested = false;
          tab->ai_handover_reason.clear();
          SyncActiveTerminalAiUi(*v);
          SyncTerminalTabsModel(*v);
        }
      }
    });
    tw->on_send_command([this, remote_id](slint::SharedString cmd) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || tab->ai_control) return;
        if (tab->session && tab->session->IsRunning()) {
          tab->session->ScrollToBottom();
          tab->session->WriteInput(std::string(cmd), true);
        }
      }
    });
    tw->on_send_raw_input([this, remote_id](slint::SharedString raw) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || tab->ai_control) return;
        if (tab->session && tab->session->IsRunning()) {
          tab->session->ScrollToBottom();
          tab->session->WriteInput(std::string(raw), false);
        }
      }
    });
    tw->on_send_terminal_key([this, remote_id](slint::SharedString text,
                                               bool ctrl, bool alt) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || tab->ai_control || !tab->session ||
            !tab->session->IsRunning()) {
          return;
        }
        const std::string s(text);
        if (s.empty()) return;
        std::string payload;
        if (ctrl && s.size() == 1) {
          unsigned char ch = static_cast<unsigned char>(s[0]);
          if (ch >= 'a' && ch <= 'z') {
            payload.push_back(static_cast<char>(ch - 'a' + 1));
          } else if (ch >= 'A' && ch <= 'Z') {
            payload.push_back(static_cast<char>(ch - 'A' + 1));
          } else if (ch == '[' || ch == '3') {
            payload.push_back('\x1b');
          } else if (ch == '\\' || ch == '4') {
            payload.push_back('\x1c');
          } else if (ch == ']' || ch == '5') {
            payload.push_back('\x1d');
          } else if (ch == '^' || ch == '6') {
            payload.push_back('\x1e');
          } else if (ch == '_' || ch == '7') {
            payload.push_back('\x1f');
          } else if (ch == ' ' || ch == '@' || ch == '2') {
            payload.push_back('\x00');
          } else {
            payload = s;
          }
        } else if (alt) {
          payload.push_back('\x1b');
          payload += s;
        } else {
          payload = s;
        }
        tab->session->ScrollToBottom();
        tab->session->WriteInput(payload, false);
      }
    });
    tw->on_paste_clipboard([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || tab->ai_control || !tab->session ||
            !tab->session->IsRunning()) {
          return;
        }
        if (char* clip = SDL_GetClipboardText()) {
          std::string text(clip);
          SDL_free(clip);
          if (!text.empty()) {
            tab->session->ScrollToBottom();
            tab->session->WriteInput(text, false);
          }
        }
      }
    });
    tw->on_copy_selection([this, remote_id](int r1, int c1, int r2, int c2) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || !tab->session) return;
        const std::string text =
            tab->session->ExtractSelection(r1, c1, r2, c2);
        if (!text.empty()) {
          SDL_SetClipboardText(text.c_str());
        }
      }
    });
    tw->on_resize_terminal([this, remote_id](int cols, int rows) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || !tab->session) return;
        tab->session->Resize(cols, rows);
        SyncStreamTerminalWindow(*v);
      }
    });
    tw->on_scroll_terminal([this, remote_id](int delta_rows) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || !tab->session) return;
        tab->session->ScrollViewport(delta_rows);
        SyncStreamTerminalWindow(*v);
      }
    });
    tw->on_send_control([this, remote_id](slint::SharedString ctrl) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (tab && tab->session && tab->session->IsRunning()) {
          tab->session->ScrollToBottom();
          tab->session->SendControl(std::string(ctrl));
        }
      }
    });
    tw->on_close_terminal([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        if (v->terminal_window) (*v->terminal_window)->hide();
      }
    });
    tw->window().on_close_requested(
        [weak = slint::ComponentWeakHandle(tw)] {
          if (auto handle = weak.lock()) {
            (*handle)->hide();
          }
          return slint::CloseRequestResponse::HideWindow;
        });
    tw->on_reconnect_terminal([this, remote_id] {
      if (auto* v = FindStreamView(remote_id); v && config_center_) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab) {
          std::string err;
          EnsureStreamTerminalStarted(*v, true, "", 0, &err);
          return;
        }
        tab->session->Stop();
        const std::string host = ResolveRemoteHostAddress(*v->session);
        const auto ov = config_center_->GetDeviceHostOverride(
            v->session->device_preference_key_);
        const std::string user =
            !tab->user_override.empty()
                ? tab->user_override
                : (ov.ssh_user.empty() ? config_center_->GetSshDefaultUser()
                                       : ov.ssh_user);
        const int port =
            tab->port_override > 0
                ? tab->port_override
                : (ov.ssh_port > 0 ? ov.ssh_port
                                   : config_center_->GetSshDefaultPort());
        std::string err;
        const bool ok = tab->session->Start(host, user, port, 100, 30, &err);
        if (v->terminal_window) {
          (*v->terminal_window)
              ->set_status_banner(ok ? UiText("") : UiText(err));
        }
        v->terminal_last_rendered_tab_id.clear();
        SyncTerminalTabsModel(*v);
        SyncStreamTerminalWindow(*v);
      }
    });
    tw->on_clear_terminal([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (tab && tab->session) {
          tab->session->Clear();
          v->terminal_last_rendered_tab_id.clear();
          SyncStreamTerminalWindow(*v);
        }
      }
    });
    tw->on_open_external_terminal([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        if (!config_center_) return;
        const std::string h = ResolveRemoteHostAddress(*v->session);
        const auto dev_ov = config_center_->GetDeviceHostOverride(
            v->session->device_preference_key_);
        auto tab = ActiveHumanTerminalTab(*v);
        const std::string u =
            (tab && !tab->user_override.empty())
                ? tab->user_override
                : (dev_ov.ssh_user.empty() ? config_center_->GetSshDefaultUser()
                                           : dev_ov.ssh_user);
        const int p =
            (tab && tab->port_override > 0)
                ? tab->port_override
                : (dev_ov.ssh_port > 0 ? dev_ov.ssh_port
                                       : config_center_->GetSshDefaultPort());
        std::string err;
        if (!LaunchSshTerminal(config_center_->GetDefaultTerminal(),
                               config_center_->GetCustomTerminalCommand(), h, u,
                               p, "", &err) &&
            v->terminal_window) {
          (*v->terminal_window)->set_status_banner(UiText(err));
        }
      }
    });
    tw->on_ai_send_message([this, remote_id](slint::SharedString text) {
      if (auto* v = FindStreamView(remote_id)) {
        if (auto tab = ActiveHumanTerminalTab(*v)) {
          StartTerminalAiChatTurn(*v, tab->id, std::string(text), 0);
        }
      }
    });
    tw->on_ai_stop_generation([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        if (auto tab = ActiveHumanTerminalTab(*v)) {
          StopTerminalAiChatTurn(*v, tab->id);
        }
      }
    });
    tw->on_ai_respond_continue([this, remote_id](bool accepted) {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab) return;
        tab->ai_continue_prompt_open = false;
        if (accepted) tab->ai_status_text = "Continuing…";
        if (tab->ai_continue_waiter) {
          std::lock_guard lock(tab->ai_continue_waiter->mutex);
          tab->ai_continue_waiter->decided = true;
          tab->ai_continue_waiter->should_continue = accepted;
          tab->ai_continue_waiter->cv.notify_all();
        }
        SyncActiveTerminalAiUi(*v);
        SyncTerminalTabsModel(*v);
      }
    });
    tw->on_ai_clear_chat([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        auto tab = ActiveHumanTerminalTab(*v);
        if (!tab || tab->ai_busy) return;
        tab->ai_history.clear();
        tab->ai_status_text.clear();
        SyncActiveTerminalAiUi(*v);
        SyncTerminalTabsModel(*v);
      }
    });
    tw->on_open_ai_settings([this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        OpenStreamToolsSettings(*v, 1);
      }
    });
    view.terminal_window = std::move(tw);
    SyncStreamToolsState(view);
    SyncActiveTerminalAiUi(view);
    SyncTerminalTabsModel(view);
  }

  if (show_window && view.terminal_window) {
    auto& win = (*view.terminal_window)->window();
    win.set_minimized(false);
    (*view.terminal_window)->show();
    win.request_redraw();
#if defined(__APPLE__)
    view.terminal_mac_chrome_configured =
        ConfigureDarkWindowChrome(win.appkit_view());
    MacActivateWindow(win.appkit_view());
#elif defined(_WIN32)
    SetForegroundWindow(win.win32_hwnd());
#elif defined(__linux__) && !defined(__OHOS__)
    if (win.wayland_surface()) {
      platform::ActivateWaylandWindow(win.wayland_display(),
                                      win.wayland_surface(), {});
    } else {
      if (!ui_->x11_focus_display) ui_->x11_focus_display = XOpenDisplay(nullptr);
      X11ActivateWindow(ui_->x11_focus_display,
                        std::string((*view.terminal_window)->get_target_label()));
    }
#endif
  }
}

bool GuiApplication::EnsureStreamTerminalStarted(
    StreamView& view, bool show_window, const std::string& user_override,
    int port_override, std::string* error_out) {
  if (!config_center_) {
    if (error_out) *error_out = "Configuration not available.";
    return false;
  }
  EnsureStreamTerminalWindow(view, show_window);
  if (view.terminal_tabs.empty()) {
    auto tab = CreateTerminalTab(view, "", user_override, port_override, false,
                                 true, show_window, error_out);
    return tab && tab->session && tab->session->IsRunning();
  }
  auto tab = ActiveHumanTerminalTab(view);
  if (!tab) return false;
  const bool use_ghostty_vt =
      config_center_->GetDefaultTerminal() == "ghostty_vt";
  tab->session->SetUseGhosttyVt(use_ghostty_vt);

  bool ok = true;
  if (!tab->session->IsRunning()) {
    const std::string host = ResolveRemoteHostAddress(*view.session);
    const auto ov = config_center_->GetDeviceHostOverride(
        view.session->device_preference_key_);
    const std::string eff_user =
        !user_override.empty()
            ? user_override
            : (!tab->user_override.empty()
                   ? tab->user_override
                   : (ov.ssh_user.empty() ? config_center_->GetSshDefaultUser()
                                          : ov.ssh_user));
    const int eff_port =
        port_override > 0
            ? port_override
            : (tab->port_override > 0
                   ? tab->port_override
                   : (ov.ssh_port > 0 ? ov.ssh_port
                                      : config_center_->GetSshDefaultPort()));
    std::string err;
    ok = tab->session->Start(host, eff_user, eff_port, 100, 30, &err);
    if (!ok) {
      if (error_out) *error_out = err;
      if (view.terminal_window) {
        (*view.terminal_window)->set_status_banner(UiText(err));
      }
    } else if (view.terminal_window) {
      (*view.terminal_window)->set_status_banner("");
    }
  }

  SyncActiveTerminalAiUi(view);
  SyncTerminalTabsModel(view);
  SyncStreamTerminalWindow(view);
  if (show_window) {
    EnsureStreamTerminalWindow(view, true);
  }
  return ok;
}

void GuiApplication::SyncStreamTerminalWindow(StreamView& view) {
  ReapRetiringTerminalTabs(view);
  auto tab = ActiveHumanTerminalTab(view);
  if (!view.terminal_window || !tab || !tab->session) return;
#if defined(__APPLE__)
  if (!view.terminal_mac_chrome_configured &&
      (*view.terminal_window)->window().is_visible()) {
    view.terminal_mac_chrome_configured = ConfigureDarkWindowChrome(
        (*view.terminal_window)->window().appkit_view());
  }
#endif
  const uint64_t rev = tab->session->Revision();
  const bool running = tab->session->IsRunning();
  if (tab->id == view.terminal_last_rendered_tab_id &&
      rev == view.terminal_last_revision &&
      running == view.terminal_last_running) {
    return;
  }
  view.terminal_last_rendered_tab_id = tab->id;
  view.terminal_last_revision = rev;
  view.terminal_last_running = running;
  auto& tw = *view.terminal_window;
  tw->set_active_tab_id(UiText(tab->id));
  tw->set_active_tab_title(UiText(tab->title));
  tw->set_target_label(UiText(tab->session->Target()));
  tw->set_running(running);
  tw->set_using_ghostty_vt(tab->session->IsUsingGhosttyVt());
  const auto snap = tab->session->SnapshotViewport();
  std::vector<ui::TerminalSpanItem> ui_spans;
  ui_spans.reserve(snap.spans.size());
  for (const auto& sp : snap.spans) {
    ui::TerminalSpanItem item;
    item.row = sp.row;
    item.col = sp.col;
    item.cells = sp.cell_count;
    item.text = UiText(sp.text);
    item.fg = slint::Color::from_argb_encoded(sp.fg_argb);
    item.bg = slint::Color::from_argb_encoded(sp.bg_argb);
    item.has_bg = sp.has_bg;
    item.bold = sp.bold;
    item.italic = sp.italic;
    item.underline = sp.underline;
    ui_spans.push_back(std::move(item));
  }
  ui::UpdateModelRows(*view.terminal_spans_model, std::move(ui_spans));
  tw->set_grid_cols(snap.cols);
  tw->set_grid_rows(snap.rows);
  tw->set_cursor_col(snap.cursor_col);
  tw->set_cursor_row(snap.cursor_row);
  tw->set_cursor_style(snap.cursor_style);
  tw->set_cursor_visible(snap.cursor_visible);
  tw->set_cursor_blinking(snap.cursor_blinking);
  tw->set_output_revision(static_cast<int>(rev & 0x7fffffff));
  SyncTerminalTabsModel(view);
}

void GuiApplication::StopTerminalAiChatTurn(StreamView& view,
                                            const std::string& tab_id) {
  auto tab = FindTerminalTab(view, tab_id);
  if (!tab) return;
  if (tab->ai_cancel) tab->ai_cancel->store(true);
  if (tab->ai_continue_waiter) {
    std::lock_guard lock(tab->ai_continue_waiter->mutex);
    tab->ai_continue_waiter->decided = true;
    tab->ai_continue_waiter->should_continue = false;
    tab->ai_continue_waiter->cv.notify_all();
  }
  tab->ai_continue_prompt_open = false;
  tab->ai_status_text = "Stopping…";
  SyncActiveTerminalAiUi(view);
  SyncTerminalTabsModel(view);
}

void GuiApplication::StartTerminalAiChatTurn(StreamView& view,
                                             const std::string& tab_id,
                                             const std::string& prompt,
                                             int inter_session_depth) {
  auto tab = FindTerminalTab(view, tab_id);
  if (!config_center_ || prompt.empty() || !tab || tab->ai_busy) {
    return;
  }
  if (tab->ai_worker.joinable()) tab->ai_worker.join();

  tab->ai_history.push_back({"user", prompt, ""});
  const auto ai_cfg = config_center_->GetAiLlmConfig();
  const std::string remote_id = view.session->remote_id_;
  const std::string resolved_host = ResolveRemoteHostAddress(*view.session);

  std::shared_ptr<TerminalTabSession> target_tab =
      FindTerminalTab(view, tab->ai_focus_tab_id);
  if (!target_tab) {
    target_tab = tab;
    tab->ai_focus_tab_id = tab->id;
  }

  std::string terminal_snapshot;
  std::string terminal_target;
  bool terminal_running = false;
  uint64_t total_lines = 0;
  if (target_tab->session) {
    terminal_target = target_tab->session->Target();
    terminal_running = target_tab->session->IsRunning();
    total_lines = target_tab->session->TotalLines();
    const auto read_res = target_tab->session->Read(
        "last_lines", 30, "terminal_chat_ctx:" + tab->id);
    terminal_snapshot = read_res.output;
  }

  std::string tabs_summary;
  for (const auto& t : view.terminal_tabs) {
    if (!t) continue;
    int unread = 0;
    {
      std::lock_guard lock(t->inbox_mutex);
      for (const auto& m : t->inbox) {
        if (!m.read) ++unread;
      }
    }
    tabs_summary += "\n  - " + t->id + " (\"" + t->title + "\")" +
                    (t->id == tab->id ? " [YOU]" : "") +
                    (t->id == view.human_active_terminal_tab_id
                         ? " [USER_SEES]"
                         : "") +
                    (t->id == target_tab->id ? " [AI_TARGET]" : "") +
                    " running=" + ((t->session && t->session->IsRunning()) ? "yes" : "no") +
                    " owner=" + (t->ai_control ? "ai" : "human") +
                    " ai_busy=" + (t->ai_busy ? "yes" : "no") +
                    " unread_msgs=" + std::to_string(unread);
  }

  int self_unread = 0;
  std::string self_unread_preview;
  {
    std::lock_guard lock(tab->inbox_mutex);
    for (const auto& m : tab->inbox) {
      if (!m.read) {
        ++self_unread;
        self_unread_preview += "\n  * From " + m.from_title + " (" +
                               m.from_tab_id + "): " + m.body.substr(0, 160);
      }
    }
  }

  std::string human_title = "(none)";
  if (auto ht = ActiveHumanTerminalTab(view)) human_title = ht->title;

  std::string session_ctx =
      "ATTACHED TERMINAL CONTEXT (Primary Focus):\n"
      "- Your Own Tab Session ID: " + tab->id + " (Title: \"" + tab->title + "\")\n"
      "- Your Current Working Target Tab: " + target_tab->id + " (Title: \"" + target_tab->title + "\")\n"
      "- Tab User Currently Sees: " +
      (view.human_active_terminal_tab_id.empty() ? "(none)" : view.human_active_terminal_tab_id) +
      " (\"" + human_title + "\")\n"
      "- Parallel Terminal Sessions:" + tabs_summary +
      "\n- Target SSH: " + (terminal_target.empty() ? "(not started yet)" : terminal_target) +
      "\n- Target Terminal Running: " + (terminal_running ? "yes" : "no") +
      "\n- Target Input Owner (Handover State): " +
      (target_tab->ai_control
           ? "AI (write/control access GRANTED; human inline input locked)"
           : "HUMAN (READ-ONLY for AI — human is in control; crossdesk_terminal_write and crossdesk_terminal_control are blocked until the user switches that tab's You|AI handover toggle to AI)") +
      "\n- Target Total History Lines: " + std::to_string(total_lines) +
      "\n- Process Surveillance & Interruption: Use crossdesk_terminal_watch to monitor running processes live (never crossdesk_ssh_exec('sleep ...')) and crossdesk_terminal_control to send Ctrl+C / Ctrl+Z / Ctrl+D / Ctrl+\\ / Esc / arrow keys.\n"
      "- Multi-Session Coordination: Use crossdesk_terminal_switch_session to change YOUR working target tab silently without changing what the human sees, crossdesk_terminal_set_user_view to explicitly switch what tab the human user sees, and crossdesk_terminal_send_message / crossdesk_terminal_read_messages to communicate internally with peer tab AI sessions.\n"
      "- You ALSO have full access to all CrossDesk MCP tools whenever helpful.\n"
      "\nRemote Session:\n"
      "- Remote ID: " + remote_id +
      "\n- Device Name: " + SessionDisplayName(remote_id) +
      "\n- Resolved Host Address: " +
      (resolved_host.empty() ? "(unknown)" : resolved_host);
  if (self_unread > 0) {
    session_ctx += "\n\nUnread Internal Messages (" +
                   std::to_string(self_unread) +
                   " — call crossdesk_terminal_read_messages to read/mark read):" +
                   self_unread_preview;
  }
  if (!terminal_snapshot.empty()) {
    session_ctx += "\n\nLatest Target Screen Snapshot (last <=30 lines):\n```\n" +
                   terminal_snapshot + "\n```";
  }

  std::vector<AiChatMessage> prior_history(tab->ai_history.begin(),
                                           tab->ai_history.end() - 1);
  auto cancel = std::make_shared<std::atomic<bool>>(false);
  tab->ai_cancel = cancel;
  tab->ai_busy = true;
  tab->ai_status_text = "Thinking…";
  tab->worker_finished.store(false);
  SyncActiveTerminalAiUi(view);
  SyncTerminalTabsModel(view);

  tab->ai_worker = std::thread(
      [this, remote_id, tab, tab_id, ai_cfg, session_ctx,
       prior_history = std::move(prior_history), prompt, cancel,
       inter_session_depth]() {
        auto on_message = [this, remote_id, tab_id](const AiChatMessage& msg) {
          slint::invoke_from_event_loop([this, remote_id, tab_id, msg] {
            auto* v = FindStreamView(remote_id);
            if (!v) return;
            auto t = FindTerminalTab(*v, tab_id);
            if (!t) return;
            t->ai_history.push_back(msg);
            if (msg.role == "tool") {
              t->ai_status_text = "Ran " + msg.tool_name;
            }
            if (v->human_active_terminal_tab_id == tab_id) {
              SyncActiveTerminalAiUi(*v);
            }
            SyncTerminalTabsModel(*v);
          });
        };

        auto on_status = [this, remote_id, tab_id](const std::string& status) {
          slint::invoke_from_event_loop([this, remote_id, tab_id, status] {
            auto* v = FindStreamView(remote_id);
            if (!v) return;
            auto t = FindTerminalTab(*v, tab_id);
            if (!t) return;
            t->ai_status_text = status;
            if (v->terminal_window &&
                v->human_active_terminal_tab_id == tab_id) {
              (*v->terminal_window)->set_ai_status_text(UiText(status));
            }
            SyncTerminalTabsModel(*v);
          });
        };

        auto exec_tool = [this, remote_id, tab_id, cancel, on_status,
                          inter_session_depth](const std::string& name,
                                               const nlohmann::json& args) {
          AiToolExecContext ctx;
          ctx.owner_tab_id = tab_id;
          ctx.cancel_flag = cancel;
          ctx.on_status = on_status;
          ctx.inter_session_depth = inter_session_depth;
          return ExecuteAiTool(remote_id, name, args.dump(), ctx);
        };

        auto ask_continue = [this, remote_id, tab_id, cancel](
                                int completed_steps, int max_steps) -> bool {
          auto waiter = std::make_shared<AiContinueWaiter>();
          slint::invoke_from_event_loop([this, remote_id, tab_id, waiter,
                                         completed_steps, max_steps] {
            auto* v = FindStreamView(remote_id);
            auto t = v ? FindTerminalTab(*v, tab_id) : nullptr;
            if (!v || !t || !v->terminal_window) {
              std::lock_guard lock(waiter->mutex);
              waiter->decided = true;
              waiter->should_continue = false;
              waiter->cv.notify_all();
              return;
            }
            t->ai_continue_waiter = waiter;
            t->ai_continue_prompt_text =
                "Reached " + std::to_string(max_steps) + " tool calls (" +
                std::to_string(completed_steps) + " total). Continue?";
            t->ai_continue_prompt_open = true;
            t->ai_status_text = "Waiting to continue…";
            if (v->human_active_terminal_tab_id == tab_id) {
              SyncActiveTerminalAiUi(*v);
            }
            SyncTerminalTabsModel(*v);
          });
          std::unique_lock lock(waiter->mutex);
          while (!waiter->decided && !(cancel && cancel->load())) {
            waiter->cv.wait_for(lock, std::chrono::milliseconds(100));
          }
          const bool ok = waiter->decided && waiter->should_continue &&
                          !(cancel && cancel->load());
          slint::invoke_from_event_loop([this, remote_id, tab_id] {
            if (auto* v = FindStreamView(remote_id)) {
              if (auto t = FindTerminalTab(*v, tab_id)) {
                t->ai_continue_prompt_open = false;
                if (v->human_active_terminal_tab_id == tab_id) {
                  SyncActiveTerminalAiUi(*v);
                }
                SyncTerminalTabsModel(*v);
              }
            }
          });
          return ok;
        };

        RunAiAssistantTurn(ai_cfg, session_ctx, prior_history, prompt, exec_tool,
                           on_message, cancel.get(),
                           std::clamp(ai_cfg.max_tool_steps, 1, 100),
                           ask_continue);

        tab->worker_finished.store(true);
        slint::invoke_from_event_loop([this, remote_id, tab_id] {
          auto* v = FindStreamView(remote_id);
          if (!v) return;
          if (auto t = FindTerminalTab(*v, tab_id)) {
            t->ai_continue_prompt_open = false;
            t->ai_busy = false;
            t->ai_status_text.clear();
            if (v->human_active_terminal_tab_id == tab_id) {
              SyncActiveTerminalAiUi(*v);
            }
            SyncTerminalTabsModel(*v);
          }
        });
      });
}

void GuiApplication::OpenStreamSshTerminal(StreamView& view) {
  if (!config_center_) return;
  const std::string term = config_center_->GetDefaultTerminal();
  if (term.empty() || term == "auto" || term == "builtin" ||
      term == "ghostty_vt") {
    std::string err;
    if (!EnsureStreamTerminalStarted(view, true, "", 0, &err) && !err.empty()) {
      view.window->set_service_warning(UiText(err));
    }
    return;
  }
  const std::string host = ResolveRemoteHostAddress(*view.session);
  const auto ov = config_center_->GetDeviceHostOverride(
      view.session->device_preference_key_);
  const std::string user =
      ov.ssh_user.empty() ? config_center_->GetSshDefaultUser() : ov.ssh_user;
  const int port =
      ov.ssh_port > 0 ? ov.ssh_port : config_center_->GetSshDefaultPort();
  std::string err;
  if (!LaunchSshTerminal(term, config_center_->GetCustomTerminalCommand(), host,
                         user, port, "", &err)) {
    view.window->set_service_warning(UiText(err));
    if (ui_) {
      ui_->main->set_offline_warning(UiText(err));
      ui_->wall->set_gallery_notice(UiText(err));
    }
  }
}

void GuiApplication::OpenStreamBrowserBookmark(StreamView& view, int index) {
  if (!config_center_) return;
  const auto bookmarks = config_center_->GetBrowserBookmarks();
  if (index < 0 || index >= static_cast<int>(bookmarks.size())) {
    OpenStreamToolsSettings(view, 0);
    return;
  }
  const std::string host = ResolveRemoteHostAddress(*view.session);
  const std::string url = BuildBookmarkUrl(bookmarks[index], host);
  if (url.empty()) {
    view.window->set_service_warning(
        "No remote host address available. Set a host in Settings → Tools.");
    return;
  }
  std::string err;
  if (!LaunchBrowserUrl(config_center_->GetDefaultBrowser(),
                        config_center_->GetCustomBrowserCommand(), url, &err)) {
    view.window->set_service_warning(UiText(err));
  }
}

void GuiApplication::StopAiChatTurn(StreamView& view) {
  if (view.ai_cancel) view.ai_cancel->store(true);
  if (view.ai_continue_waiter) {
    std::lock_guard lock(view.ai_continue_waiter->mutex);
    view.ai_continue_waiter->decided = true;
    view.ai_continue_waiter->should_continue = false;
    view.ai_continue_waiter->cv.notify_all();
  }
  view.window->set_ai_continue_prompt_open(false);
  view.window->set_ai_status_text("Stopping…");
}

void GuiApplication::StartAiChatTurn(StreamView& view,
                                     const std::string& prompt) {
  if (!config_center_ || prompt.empty() || view.window->get_ai_busy()) return;
  if (view.ai_worker.joinable()) view.ai_worker.join();

  view.ai_history.push_back({"user", prompt, ""});
  UpdateAiChatRows(*view.ai_messages_model, view.ai_history);

  const auto ai_cfg = config_center_->GetAiLlmConfig();
  const std::string remote_id = view.session->remote_id_;
  const std::string resolved_host = ResolveRemoteHostAddress(*view.session);
  const std::string session_ctx =
      "Remote ID: " + remote_id +
      "\nDevice Name: " + SessionDisplayName(remote_id) +
      "\nResolved Host Address: " +
      (resolved_host.empty() ? "(unknown)" : resolved_host);

  // Snapshot history prior to the new user prompt (RunAiAssistantTurn appends prompt).
  std::vector<AiChatMessage> prior_history(view.ai_history.begin(),
                                           view.ai_history.end() - 1);
  auto cancel = std::make_shared<std::atomic<bool>>(false);
  view.ai_cancel = cancel;
  view.window->set_ai_busy(true);
  view.window->set_ai_status_text("Thinking…");

  view.ai_worker = std::thread([this, remote_id, ai_cfg, session_ctx,
                                prior_history = std::move(prior_history),
                                prompt, cancel]() {
    auto on_message = [this, remote_id](const AiChatMessage& msg) {
      slint::invoke_from_event_loop([this, remote_id, msg] {
        auto* v = FindStreamView(remote_id);
        if (!v) return;
        v->ai_history.push_back(msg);
        UpdateAiChatRows(*v->ai_messages_model, v->ai_history);
        if (msg.role == "tool") {
          v->window->set_ai_status_text(UiText("Ran " + msg.tool_name));
        }
      });
    };

    auto on_status = [this, remote_id](const std::string& status) {
      slint::invoke_from_event_loop([this, remote_id, status] {
        if (auto* v = FindStreamView(remote_id)) {
          v->window->set_ai_status_text(UiText(status));
        }
      });
    };

    auto exec_tool = [this, remote_id, cancel, on_status](
                         const std::string& name, const nlohmann::json& args) {
      AiToolExecContext ctx;
      ctx.cancel_flag = cancel;
      ctx.on_status = on_status;
      return ExecuteAiTool(remote_id, name, args.dump(), ctx);
    };

    auto ask_continue = [this, remote_id, cancel](int completed_steps,
                                                  int max_steps) -> bool {
      auto waiter = std::make_shared<StreamView::AiContinueWaiter>();
      slint::invoke_from_event_loop(
          [this, remote_id, waiter, completed_steps, max_steps] {
            auto* v = FindStreamView(remote_id);
            if (!v) {
              std::lock_guard lock(waiter->mutex);
              waiter->decided = true;
              waiter->should_continue = false;
              waiter->cv.notify_all();
              return;
            }
            v->ai_continue_waiter = waiter;
            v->window->set_ai_continue_prompt_text(UiText(
                "Reached " + std::to_string(max_steps) + " tool calls (" +
                std::to_string(completed_steps) + " total). Continue?"));
            v->window->set_ai_continue_prompt_open(true);
            v->window->set_ai_status_text("Waiting to continue…");
          });
      std::unique_lock lock(waiter->mutex);
      while (!waiter->decided && !(cancel && cancel->load())) {
        waiter->cv.wait_for(lock, std::chrono::milliseconds(100));
      }
      const bool ok = waiter->decided && waiter->should_continue &&
                      !(cancel && cancel->load());
      slint::invoke_from_event_loop([this, remote_id] {
        if (auto* v = FindStreamView(remote_id)) {
          v->window->set_ai_continue_prompt_open(false);
        }
      });
      return ok;
    };

    RunAiAssistantTurn(ai_cfg, session_ctx, prior_history, prompt, exec_tool,
                       on_message, cancel.get(),
                       std::clamp(ai_cfg.max_tool_steps, 1, 100),
                       ask_continue);

    slint::invoke_from_event_loop([this, remote_id] {
      auto* v = FindStreamView(remote_id);
      if (!v) return;
      v->window->set_ai_continue_prompt_open(false);
      v->window->set_ai_busy(false);
      v->window->set_ai_status_text("");
    });
  });
}

AiToolResult GuiApplication::ExecuteAiTool(const std::string& remote_id,
                                           const std::string& tool_name,
                                           const std::string& args_json,
                                           const AiToolExecContext& ctx) {
  using json = nlohmann::json;
  const json args = json::parse(args_json, nullptr, false);
  const json safe_args = args.is_object() ? args : json::object();

  // Helper to run a small synchronous lambda on the Slint UI thread.
  auto on_ui = [](auto fn) {
    using R = decltype(fn());
    std::promise<R> promise;
    auto future = promise.get_future();
    slint::invoke_from_event_loop([&promise, fn = std::move(fn)]() mutable {
      try {
        promise.set_value(fn());
      } catch (...) {
        promise.set_exception(std::current_exception());
      }
    });
    return future.get();
  };

  const std::string caller_cursor_prefix =
      ctx.owner_tab_id.empty() ? std::string("stream") : ctx.owner_tab_id;

  // --- Multi-session management & internal AI communication tools ---
  if (tool_name == "crossdesk_terminal_list_sessions") {
    return on_ui([this, &remote_id, &ctx]() {
      AiToolResult res;
      auto* v = FindStreamView(remote_id);
      if (!v) {
        res.ok = false;
        res.data = {{"error", "Remote session is no longer active."}};
        res.summary = "Session closed";
        return res;
      }
      std::string working_target_id = v->stream_ai_focus_tab_id;
      if (!ctx.owner_tab_id.empty()) {
        if (auto owner = FindTerminalTab(*v, ctx.owner_tab_id)) {
          working_target_id = owner->ai_focus_tab_id.empty()
                                  ? owner->id
                                  : owner->ai_focus_tab_id;
        }
      }
      if (working_target_id.empty()) {
        working_target_id = v->human_active_terminal_tab_id;
      }
      json arr = json::array();
      for (const auto& tab : v->terminal_tabs) {
        if (!tab) continue;
        int unread = 0;
        {
          std::lock_guard lock(tab->inbox_mutex);
          for (const auto& m : tab->inbox) {
            if (!m.read) ++unread;
          }
        }
        const bool running = tab->session && tab->session->IsRunning();
        const std::string target = tab->session ? tab->session->Target() : "";
        const uint64_t total_lines =
            tab->session ? tab->session->TotalLines() : 0;
        const int64_t idle_ms = tab->session ? tab->session->IdleMs() : 0;
        const std::string cur_line =
            tab->session ? tab->session->CurrentLine() : "";
        arr.push_back({
            {"session_id", tab->id},
            {"title", tab->title},
            {"running", running},
            {"target", target},
            {"terminal_owner", tab->ai_control ? "ai" : "human"},
            {"ai_write_allowed", tab->ai_control},
            {"ai_busy", tab->ai_busy},
            {"ai_status", tab->ai_status_text},
            {"ai_focus_tab_id", tab->ai_focus_tab_id},
            {"is_your_current_tab", tab->id == ctx.owner_tab_id},
            {"is_your_working_target", tab->id == working_target_id},
            {"is_user_visible", tab->id == v->human_active_terminal_tab_id},
            {"total_lines", total_lines},
            {"idle_ms", idle_ms},
            {"unread_inbox_count", unread},
            {"current_prompt", cur_line},
        });
      }
      res.ok = true;
      res.data = {
          {"sessions", arr},
          {"count", v->terminal_tabs.size()},
          {"your_tab_id", ctx.owner_tab_id},
          {"your_working_target_id", working_target_id},
          {"user_visible_tab_id", v->human_active_terminal_tab_id},
      };
      res.summary = "Listed " + std::to_string(v->terminal_tabs.size()) +
                    " terminal session(s)";
      return res;
    });
  }

  if (tool_name == "crossdesk_terminal_create_session") {
    const std::string title = safe_args.value("title", "");
    const std::string user = safe_args.value("user", "");
    const int port = safe_args.value("port", 0);
    const bool switch_ai_focus = safe_args.value("switch_ai_focus", true);
    const bool switch_user_view = safe_args.value("switch_user_view", false);
    return on_ui([this, &remote_id, &ctx, &title, &user, port, switch_ai_focus,
                  switch_user_view]() {
      AiToolResult res;
      auto* v = FindStreamView(remote_id);
      if (!v) {
        res.ok = false;
        res.data = {{"error", "Remote session is no longer active."}};
        res.summary = "Session closed";
        return res;
      }
      std::string err;
      const bool open_win = switch_user_view || !v->terminal_window;
      auto tab = CreateTerminalTab(*v, title, user, port, false,
                                   switch_user_view, open_win, &err);
      if (!tab) {
        res.ok = false;
        res.data = {{"error", err.empty() ? "Failed to create terminal tab." : err}};
        res.summary = "Create session failed";
        return res;
      }
      if (switch_ai_focus) {
        if (!ctx.owner_tab_id.empty()) {
          if (auto owner = FindTerminalTab(*v, ctx.owner_tab_id)) {
            owner->ai_focus_tab_id = tab->id;
          }
        } else {
          v->stream_ai_focus_tab_id = tab->id;
        }
        SyncActiveTerminalAiUi(*v);
        SyncTerminalTabsModel(*v);
      }
      const bool running = tab->session && tab->session->IsRunning();
      res.ok = running || err.empty();
      res.data = {
          {"created", true},
          {"session_id", tab->id},
          {"title", tab->title},
          {"running", running},
          {"target", tab->session ? tab->session->Target() : ""},
          {"terminal_owner", tab->ai_control ? "ai" : "human"},
          {"switched_ai_focus", switch_ai_focus},
          {"switched_user_view",
           v->human_active_terminal_tab_id == tab->id},
          {"user_visible_tab_id", v->human_active_terminal_tab_id},
          {"error", err},
      };
      res.summary = "Created session " + tab->title + " (" + tab->id + ")";
      return res;
    });
  }

  if (tool_name == "crossdesk_terminal_switch_session") {
    const std::string target_id = safe_args.value("session_id", "");
    const int tail_lines =
        std::clamp(safe_args.value("read_tail_lines", 20), 0, 200);
    return on_ui([this, &remote_id, &ctx, &caller_cursor_prefix, &target_id,
                  tail_lines]() {
      AiToolResult res;
      auto* v = FindStreamView(remote_id);
      if (!v) {
        res.ok = false;
        res.data = {{"error", "Remote session is no longer active."}};
        res.summary = "Session closed";
        return res;
      }
      auto target = FindTerminalTab(*v, target_id);
      if (!target) {
        res.ok = false;
        res.data = {{"error", "Terminal session not found: " + target_id}};
        res.summary = "Session not found";
        return res;
      }
      if (!ctx.owner_tab_id.empty()) {
        if (auto owner = FindTerminalTab(*v, ctx.owner_tab_id)) {
          owner->ai_focus_tab_id = target->id;
        }
      } else {
        v->stream_ai_focus_tab_id = target->id;
      }
      SyncActiveTerminalAiUi(*v);
      SyncTerminalTabsModel(*v);

      std::string output;
      std::string prompt;
      if (target->session && tail_lines > 0) {
        const auto r = target->session->Read(
            "last_lines", tail_lines, caller_cursor_prefix + ":default");
        output = r.output;
        prompt = r.current_prompt;
      } else if (target->session) {
        prompt = target->session->CurrentLine();
      }
      res.ok = true;
      res.data = {
          {"switched_ai_focus", true},
          {"user_view_changed", false},
          {"your_working_target_id", target->id},
          {"your_working_target_title", target->title},
          {"user_visible_tab_id", v->human_active_terminal_tab_id},
          {"running", target->session && target->session->IsRunning()},
          {"terminal_owner", target->ai_control ? "ai" : "human"},
          {"ai_write_allowed", target->ai_control},
          {"idle_ms", target->session ? target->session->IdleMs() : 0},
          {"current_prompt", prompt},
          {"output", output},
      };
      res.summary = "AI working target -> " + target->title + " (" +
                    target->id + ", user view unchanged)";
      return res;
    });
  }

  if (tool_name == "crossdesk_terminal_set_user_view") {
    const std::string target_id = safe_args.value("session_id", "");
    const std::string reason = safe_args.value("reason", "");
    const bool also_switch_ai =
        safe_args.value("also_switch_ai_focus", false);
    return on_ui([this, &remote_id, &ctx, &target_id, &reason,
                  also_switch_ai]() {
      AiToolResult res;
      auto* v = FindStreamView(remote_id);
      if (!v) {
        res.ok = false;
        res.data = {{"error", "Remote session is no longer active."}};
        res.summary = "Session closed";
        return res;
      }
      auto target = FindTerminalTab(*v, target_id);
      if (!target) {
        res.ok = false;
        res.data = {{"error", "Terminal session not found: " + target_id}};
        res.summary = "Session not found";
        return res;
      }
      std::string from_label = "AI";
      if (!ctx.owner_tab_id.empty()) {
        if (auto owner = FindTerminalTab(*v, ctx.owner_tab_id)) {
          from_label = owner->title;
          if (also_switch_ai) {
            owner->ai_focus_tab_id = target->id;
          }
        }
      } else if (also_switch_ai) {
        v->stream_ai_focus_tab_id = target->id;
      }
      EnsureStreamTerminalWindow(*v, true);
      std::string notice = from_label + " switched your view to " +
                           target->title +
                           (reason.empty() ? "" : (": " + reason));
      SelectHumanTerminalTab(*v, target->id, notice);

      std::string ai_target = v->stream_ai_focus_tab_id;
      if (!ctx.owner_tab_id.empty()) {
        if (auto owner = FindTerminalTab(*v, ctx.owner_tab_id)) {
          ai_target = owner->ai_focus_tab_id;
        }
      }
      res.ok = true;
      res.data = {
          {"user_view_switched", true},
          {"user_visible_tab_id", target->id},
          {"user_visible_tab_title", target->title},
          {"also_switched_ai_focus", also_switch_ai},
          {"your_working_target_id", ai_target},
          {"notice", notice},
      };
      res.summary = "Switched user view -> " + target->title + " (" +
                    target->id + ")";
      return res;
    });
  }

  if (tool_name == "crossdesk_terminal_send_message") {
    const std::string to_id = safe_args.value("to_session_id", "");
    const std::string body = safe_args.value("message", "");
    const bool trigger_ai = safe_args.value("trigger_ai", false);
    return on_ui([this, &remote_id, &ctx, &to_id, &body, trigger_ai]() {
      AiToolResult res;
      auto* v = FindStreamView(remote_id);
      if (!v) {
        res.ok = false;
        res.data = {{"error", "Remote session is no longer active."}};
        res.summary = "Session closed";
        return res;
      }
      if (to_id.empty() || body.empty()) {
        res.ok = false;
        res.data = {{"error", "Both to_session_id and message are required."}};
        res.summary = "Invalid message arguments";
        return res;
      }
      const std::string from_id =
          ctx.owner_tab_id.empty() ? std::string("stream_ai") : ctx.owner_tab_id;
      std::string from_title = "Stream AI";
      if (!ctx.owner_tab_id.empty()) {
        if (auto owner = FindTerminalTab(*v, ctx.owner_tab_id)) {
          from_title = owner->title;
        }
      }

      std::vector<std::shared_ptr<TerminalTabSession>> targets;
      if (to_id == "all") {
        for (const auto& t : v->terminal_tabs) {
          if (t && t->id != ctx.owner_tab_id) targets.push_back(t);
        }
      } else if (auto t = FindTerminalTab(*v, to_id)) {
        targets.push_back(t);
      }
      if (targets.empty()) {
        res.ok = false;
        res.data = {{"error", "No matching target terminal session: " + to_id}};
        res.summary = "Recipient not found";
        return res;
      }

      json delivered = json::array();
      for (const auto& target : targets) {
        uint64_t msg_id = 0;
        {
          std::lock_guard lock(target->inbox_mutex);
          msg_id = target->next_inbox_seq++;
          target->inbox.push_back({msg_id, from_id, from_title, body, false});
        }
        target->ai_history.push_back(
            {"tool", "From " + from_title + " (" + from_id + "): " + body,
             "internal_message"});

        bool woken = false;
        std::string wake_note;
        if (trigger_ai) {
          if (target->id == ctx.owner_tab_id) {
            wake_note = "same_session";
          } else if (target->ai_busy) {
            wake_note = "peer_busy";
          } else if (ctx.inter_session_depth >= 4) {
            wake_note = "max_depth_reached";
          } else {
            const std::string wake_prompt =
                "[Internal message from " + from_title + " (" + from_id +
                ")]: " + body;
            StartTerminalAiChatTurn(*v, target->id, wake_prompt,
                                    ctx.inter_session_depth + 1);
            woken = true;
          }
        }
        delivered.push_back({
            {"session_id", target->id},
            {"title", target->title},
            {"message_id", msg_id},
            {"triggered_ai", woken},
            {"trigger_note", wake_note},
        });
      }
      SyncActiveTerminalAiUi(*v);
      SyncTerminalTabsModel(*v);
      res.ok = true;
      res.data = {{"delivered", delivered}, {"count", delivered.size()}};
      res.summary = "Sent internal message to " +
                    std::to_string(delivered.size()) + " session(s)";
      return res;
    });
  }

  if (tool_name == "crossdesk_terminal_read_messages") {
    const std::string req_id = safe_args.value("session_id", "");
    const bool unread_only = safe_args.value("unread_only", false);
    const bool mark_read = safe_args.value("mark_read", true);
    return on_ui([this, &remote_id, &ctx, &req_id, unread_only, mark_read]() {
      AiToolResult res;
      auto* v = FindStreamView(remote_id);
      if (!v) {
        res.ok = false;
        res.data = {{"error", "Remote session is no longer active."}};
        res.summary = "Session closed";
        return res;
      }
      std::shared_ptr<TerminalTabSession> target =
          req_id.empty()
              ? (ctx.owner_tab_id.empty() ? ActiveHumanTerminalTab(*v)
                                          : FindTerminalTab(*v, ctx.owner_tab_id))
              : FindTerminalTab(*v, req_id);
      if (!target) {
        res.ok = false;
        res.data = {{"error", "No matching terminal session found."}};
        res.summary = "Session not found";
        return res;
      }
      json msgs = json::array();
      int unread_remaining = 0;
      bool changed = false;
      {
        std::lock_guard lock(target->inbox_mutex);
        for (auto& m : target->inbox) {
          const bool was_read = m.read;
          if (!unread_only || !was_read) {
            msgs.push_back({
                {"id", m.id},
                {"from_session_id", m.from_tab_id},
                {"from_title", m.from_title},
                {"message", m.body},
                {"was_read", was_read},
            });
          }
          if (mark_read && !m.read) {
            m.read = true;
            changed = true;
          }
          if (!m.read) ++unread_remaining;
        }
      }
      if (changed) SyncTerminalTabsModel(*v);
      res.ok = true;
      res.data = {
          {"session_id", target->id},
          {"title", target->title},
          {"messages", msgs},
          {"count", msgs.size()},
          {"unread_remaining", unread_remaining},
      };
      res.summary = "Read " + std::to_string(msgs.size()) +
                    " internal message(s)";
      return res;
    });
  }

  // --- Interactive Built-in Terminal MCP tools (read, watch, write, control) ---
  if (tool_name == "crossdesk_terminal_read" ||
      tool_name == "crossdesk_terminal_watch" ||
      tool_name == "crossdesk_terminal_write" ||
      tool_name == "crossdesk_terminal_control") {
    const bool is_write = (tool_name == "crossdesk_terminal_write" ||
                           tool_name == "crossdesk_terminal_control");
    const bool open_win = safe_args.value("open_window", is_write);
    const std::string req_session_id = safe_args.value("session_id", "");
    const std::string cursor_id = safe_args.value("cursor_id", "default");
    const std::string effective_cursor =
        caller_cursor_prefix + ":" + (cursor_id.empty() ? "default" : cursor_id);
    const bool include_screen = safe_args.value("include_screen", false);

    std::string handover_reason;
    if (tool_name == "crossdesk_terminal_write") {
      const std::string req_cmd = safe_args.value("command", "");
      const std::string req_ctrl = safe_args.value("control", "none");
      handover_reason =
          (req_ctrl != "none" && !req_ctrl.empty()) ? req_ctrl : req_cmd.substr(0, 48);
    } else if (tool_name == "crossdesk_terminal_control") {
      if (safe_args.contains("keys") && safe_args["keys"].is_array() &&
          !safe_args["keys"].empty()) {
        for (const auto& k : safe_args["keys"]) {
          if (k.is_string()) {
            if (!handover_reason.empty()) handover_reason += " ";
            handover_reason += k.get<std::string>();
          }
        }
      } else {
        handover_reason = safe_args.value("key", "ctrl");
      }
      if (handover_reason.size() > 48) handover_reason.resize(48);
    }

    struct TermHandle {
      bool valid = false;
      bool ai_control = false;
      bool handover_blocked = false;
      int unread_inbox_count = 0;
      std::string tab_id;
      std::string tab_title;
      std::shared_ptr<SshTerminalSession> session;
      std::string error;
    };

    const TermHandle handle = on_ui([this, &remote_id, &ctx, &req_session_id,
                                     is_write, open_win, &handover_reason]() {
      TermHandle out;
      auto* v = FindStreamView(remote_id);
      if (!v) {
        out.error = "Remote session is no longer active.";
        return out;
      }
      std::shared_ptr<TerminalTabSession> target;
      if (!req_session_id.empty()) {
        target = FindTerminalTab(*v, req_session_id);
        if (!target) {
          out.error = "Terminal session not found: " + req_session_id;
          return out;
        }
      } else {
        std::string focus_id;
        if (!ctx.owner_tab_id.empty()) {
          if (auto owner = FindTerminalTab(*v, ctx.owner_tab_id)) {
            focus_id = owner->ai_focus_tab_id.empty() ? owner->id
                                                      : owner->ai_focus_tab_id;
          }
        } else {
          focus_id = v->stream_ai_focus_tab_id;
        }
        if (!focus_id.empty()) {
          target = FindTerminalTab(*v, focus_id);
        }
        if (!target) {
          target = ActiveHumanTerminalTab(*v);
        }
      }

      if (!target && (is_write || open_win)) {
        std::string err;
        target = CreateTerminalTab(*v, "", "", 0, false, true, open_win, &err);
        if (!err.empty()) out.error = err;
      } else if (target && (is_write || open_win) &&
                 (!target->session || !target->session->IsRunning())) {
        // Start disconnected target tab if requested to write/open.
        if (target->id == v->human_active_terminal_tab_id) {
          std::string err;
          if (!EnsureStreamTerminalStarted(*v, open_win, target->user_override,
                                           target->port_override, &err) &&
              !err.empty()) {
            out.error = err;
          }
        } else if (config_center_ && target->session) {
          const std::string host = ResolveRemoteHostAddress(*v->session);
          const auto ov = config_center_->GetDeviceHostOverride(
              v->session->device_preference_key_);
          const std::string u =
              !target->user_override.empty()
                  ? target->user_override
                  : (ov.ssh_user.empty() ? config_center_->GetSshDefaultUser()
                                         : ov.ssh_user);
          const int p =
              target->port_override > 0
                  ? target->port_override
                  : (ov.ssh_port > 0 ? ov.ssh_port
                                     : config_center_->GetSshDefaultPort());
          std::string err;
          if (!target->session->Start(host, u, p, 100, 30, &err) && !err.empty()) {
            out.error = err;
          }
          SyncTerminalTabsModel(*v);
        }
      } else if (target && open_win) {
        EnsureStreamTerminalWindow(*v, true);
      }

      if (!target) {
        out.valid = true;
        return out;
      }

      out.valid = true;
      out.tab_id = target->id;
      out.tab_title = target->title;
      out.ai_control = target->ai_control;
      out.session = target->session;
      {
        std::lock_guard lock(target->inbox_mutex);
        for (const auto& m : target->inbox) {
          if (!m.read) ++out.unread_inbox_count;
        }
      }

      if (is_write && !target->ai_control) {
        EnsureStreamTerminalWindow(*v, true);
        target->ai_handover_reason = handover_reason;
        target->ai_handover_requested = true;
        if (v->human_active_terminal_tab_id == target->id) {
          SyncActiveTerminalAiUi(*v);
        }
        SyncTerminalTabsModel(*v);
        out.handover_blocked = true;
        return out;
      }
      return out;
    });

    AiToolResult res;
    if (!handle.valid) {
      res.ok = false;
      res.data = {{"error", handle.error}};
      res.summary = "Terminal lookup failed";
      return res;
    }
    if (handle.handover_blocked) {
      res.ok = false;
      res.data = {
          {"handover_required", true},
          {"session_id", handle.tab_id},
          {"title", handle.tab_title},
          {"terminal_owner", "human"},
          {"ai_write_allowed", false},
          {"error",
           "Terminal handover required on " + handle.tab_title + " (" +
               handle.tab_id +
               "): Human currently owns terminal input. Ask the user to switch "
               "that tab's You|AI handover toggle to AI (or click 'Hand Over "
               "to AI' in the terminal banner), then retry."}};
      res.summary = "Handover required (" + handle.tab_title + ")";
      return res;
    }
    if (!handle.session) {
      res.ok = false;
      res.data = {
          {"error",
           "No active terminal session yet. Call crossdesk_terminal_write, "
           "crossdesk_terminal_create_session, or crossdesk_ssh_open to start "
           "the interactive terminal."}};
      res.summary = "Terminal not started";
      return res;
    }

    if (tool_name == "crossdesk_terminal_read") {
      const std::string mode = safe_args.value("mode", "since_last_pull");
      const int last_lines = safe_args.value("last_lines", 0);
      const auto r = handle.session->Read(mode, last_lines, effective_cursor);
      res.ok = true;
      res.data = {
          {"session_id", handle.tab_id},
          {"title", handle.tab_title},
          {"running", r.running},
          {"terminal_owner", handle.ai_control ? "ai" : "human"},
          {"ai_write_allowed", handle.ai_control},
          {"idle_ms", handle.session->IdleMs()},
          {"unread_inbox_count", handle.unread_inbox_count},
          {"target", r.target},
          {"mode", r.mode},
          {"total_lines", r.total_lines},
          {"returned_from_line", r.returned_from_line},
          {"returned_to_line", r.returned_to_line},
          {"new_lines_count", r.new_lines_count},
          {"truncated", r.truncated},
          {"current_prompt", r.current_prompt},
          {"output", r.output},
      };
      if (include_screen) {
        res.data["screen_tail"] = handle.session->ScreenText(40);
      }
      res.summary = "Read " + std::to_string(r.new_lines_count) +
                    " lines [" + handle.tab_title + "]";
      return res;
    }

    if (tool_name == "crossdesk_terminal_watch") {
      const int timeout_ms =
          std::clamp(safe_args.value("timeout_ms", 10000), 200, 60000);
      const int idle_ms =
          std::clamp(safe_args.value("idle_ms", 1500), 0, 30000);
      const std::string until_pattern =
          safe_args.value("until_pattern", "");

      const uint64_t base_rev = handle.session->Revision();
      const uint64_t base_lines = handle.session->TotalLines();
      bool saw_output = false;
      bool matched_pattern = false;
      std::string stop_reason = "timeout";

      const auto start_tp = std::chrono::steady_clock::now();
      const auto deadline = start_tp + std::chrono::milliseconds(timeout_ms);
      auto last_status_tp = start_tp;

      while (true) {
        if (ctx.cancel_flag && ctx.cancel_flag->load()) {
          stop_reason = "cancelled";
          break;
        }
        const uint64_t cur_rev = handle.session->Revision();
        if (cur_rev != base_rev) {
          saw_output = true;
        }
        if (!until_pattern.empty() &&
            handle.session->ContainsRecentOutputCaseInsensitive(base_lines,
                                                                until_pattern)) {
          matched_pattern = true;
          stop_reason = "pattern_matched";
          break;
        }
        if (!handle.session->IsRunning()) {
          stop_reason = "session_ended";
          break;
        }
        const int64_t cur_idle = handle.session->IdleMs();
        if (saw_output && cur_idle >= idle_ms) {
          stop_reason = "idle";
          break;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
          stop_reason = "timeout";
          break;
        }
        if (ctx.on_status &&
            now - last_status_tp >= std::chrono::milliseconds(1000)) {
          last_status_tp = now;
          const auto secs =
              std::chrono::duration_cast<std::chrono::seconds>(now - start_tp)
                  .count();
          ctx.on_status("Watching " + handle.tab_title + " (" +
                        std::to_string(secs) + "s)…");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }

      const auto elapsed_ms =
          std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now() - start_tp)
              .count();
      const bool output_changed = (handle.session->Revision() != base_rev);
      const auto r =
          handle.session->Read("since_last_pull", 500, effective_cursor);
      res.ok = (stop_reason != "cancelled");
      res.data = {
          {"session_id", handle.tab_id},
          {"title", handle.tab_title},
          {"running", r.running},
          {"terminal_owner", handle.ai_control ? "ai" : "human"},
          {"ai_write_allowed", handle.ai_control},
          {"stop_reason", stop_reason},
          {"matched_pattern", matched_pattern},
          {"elapsed_ms", elapsed_ms},
          {"idle_ms", handle.session->IdleMs()},
          {"output_changed", output_changed},
          {"unread_inbox_count", handle.unread_inbox_count},
          {"target", r.target},
          {"total_lines", r.total_lines},
          {"returned_from_line", r.returned_from_line},
          {"returned_to_line", r.returned_to_line},
          {"new_lines_count", r.new_lines_count},
          {"truncated", r.truncated},
          {"current_prompt", r.current_prompt},
          {"output", r.output},
      };
      if (include_screen || (output_changed && r.new_lines_count == 0)) {
        res.data["screen_tail"] = handle.session->ScreenText(40);
      }
      res.summary = "Watched " + handle.tab_title + " (" + stop_reason +
                    ", " + std::to_string(r.new_lines_count) + " lines)";
      return res;
    }

    // Write / Control require a running PTY session.
    if (!handle.session->IsRunning()) {
      res.ok = false;
      res.data = {{"session_id", handle.tab_id},
                  {"title", handle.tab_title},
                  {"error", handle.error.empty()
                                ? "SSH terminal session is not running."
                                : handle.error}};
      res.summary = "Terminal disconnected";
      return res;
    }

    if (tool_name == "crossdesk_terminal_control") {
      std::vector<std::string> tokens;
      if (safe_args.contains("keys") && safe_args["keys"].is_array() &&
          !safe_args["keys"].empty()) {
        for (const auto& k : safe_args["keys"]) {
          if (k.is_string() && !k.get<std::string>().empty()) {
            tokens.push_back(k.get<std::string>());
          }
        }
      } else {
        const std::string single_key = safe_args.value("key", "");
        const int repeat = std::clamp(safe_args.value("repeat", 1), 1, 10);
        if (!single_key.empty()) {
          for (int i = 0; i < repeat; ++i) tokens.push_back(single_key);
        }
      }

      if (tokens.empty()) {
        res.ok = false;
        res.data = {
            {"error",
             "Provide 'key' (e.g. ctrl_c, ctrl_z, ctrl_d, ctrl_backslash, "
             "esc, up, down, enter) or non-empty 'keys' array."}};
        res.summary = "No control key specified";
        return res;
      }

      const int delay_ms = std::clamp(safe_args.value("delay_ms", 60), 0, 2000);
      const int wait_ms = std::clamp(safe_args.value("wait_ms", 1000), 0, 15000);

      handle.session->ScrollToBottom();
      const uint64_t rev_before = handle.session->Revision();
      json sent_keys = json::array();
      for (size_t i = 0; i < tokens.size(); ++i) {
        if (ctx.cancel_flag && ctx.cancel_flag->load()) {
          res.ok = false;
          res.data = {{"error", "Cancelled."}, {"sent_keys", sent_keys}};
          res.summary = "Control cancelled";
          return res;
        }
        std::string canonical;
        if (!handle.session->SendKeyOrChar(tokens[i], &canonical)) {
          res.ok = false;
          res.data = {
              {"sent_keys", sent_keys},
              {"error",
               "Unsupported or failed control key '" + tokens[i] +
                   "'. Supported: ctrl_a..ctrl_z (ctrl_c, ctrl_z, ctrl_d, "
                   "ctrl_l, ...), ctrl_backslash, ctrl_close_bracket, "
                   "ctrl_space, esc, tab, shift_tab, enter, backspace, delete, "
                   "up, down, left, right, home, end, page_up, page_down, "
                   "f1..f12, alt_<key>, or a single printable character."}};
          res.summary = "Invalid control key: " + tokens[i];
          return res;
        }
        sent_keys.push_back(canonical.empty() ? tokens[i] : canonical);
        if (i + 1 < tokens.size() && delay_ms > 0) {
          std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
        }
      }

      const auto start_tp = std::chrono::steady_clock::now();
      const auto deadline = start_tp + std::chrono::milliseconds(wait_ms);
      uint64_t last_rev = rev_before;
      auto last_change = start_tp;
      while (std::chrono::steady_clock::now() < deadline) {
        if (ctx.cancel_flag && ctx.cancel_flag->load()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const uint64_t cur_rev = handle.session->Revision();
        if (cur_rev != last_rev) {
          last_rev = cur_rev;
          last_change = std::chrono::steady_clock::now();
        } else if (last_rev != rev_before &&
                   std::chrono::steady_clock::now() - last_change >=
                       std::chrono::milliseconds(250)) {
          break;
        }
      }

      const auto r =
          handle.session->Read("since_last_pull", 200, effective_cursor);
      res.ok = true;
      res.data = {
          {"session_id", handle.tab_id},
          {"title", handle.tab_title},
          {"sent_keys", sent_keys},
          {"running", r.running},
          {"idle_ms", handle.session->IdleMs()},
          {"unread_inbox_count", handle.unread_inbox_count},
          {"target", r.target},
          {"total_lines", r.total_lines},
          {"returned_from_line", r.returned_from_line},
          {"returned_to_line", r.returned_to_line},
          {"new_lines_count", r.new_lines_count},
          {"truncated", r.truncated},
          {"current_prompt", r.current_prompt},
          {"output", r.output},
      };
      if (include_screen) {
        res.data["screen_tail"] = handle.session->ScreenText(40);
      }
      res.summary = "Sent " + sent_keys.dump() + " [" + handle.tab_title + "]";
      return res;
    }

    // crossdesk_terminal_write
    const std::string command = safe_args.value("command", "");
    const bool press_enter = safe_args.value("press_enter", true);
    const std::string control = safe_args.value("control", "none");
    const int wait_ms = std::clamp(safe_args.value("wait_ms", 1200), 0, 15000);

    handle.session->ScrollToBottom();
    const uint64_t rev_before = handle.session->Revision();
    bool wrote = false;
    if (control != "none" && !control.empty()) {
      wrote = handle.session->SendControl(control);
    } else {
      wrote = handle.session->WriteInput(command, press_enter);
    }
    if (!wrote) {
      res.ok = false;
      res.data = {{"session_id", handle.tab_id},
                  {"error", "Failed to write to terminal PTY."}};
      res.summary = "Terminal write failed";
      return res;
    }

    // Wait briefly for live output to arrive and settle so the AI immediately sees results.
    const auto start_tp = std::chrono::steady_clock::now();
    const auto deadline = start_tp + std::chrono::milliseconds(wait_ms);
    uint64_t last_rev = rev_before;
    auto last_change = start_tp;
    while (std::chrono::steady_clock::now() < deadline) {
      if (ctx.cancel_flag && ctx.cancel_flag->load()) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      const uint64_t cur_rev = handle.session->Revision();
      if (cur_rev != last_rev) {
        last_rev = cur_rev;
        last_change = std::chrono::steady_clock::now();
      } else if (last_rev != rev_before &&
                 std::chrono::steady_clock::now() - last_change >=
                     std::chrono::milliseconds(250)) {
        break;
      }
    }

    const auto r =
        handle.session->Read("since_last_pull", 200, effective_cursor);
    res.ok = true;
    res.data = {
        {"written", true},
        {"session_id", handle.tab_id},
        {"title", handle.tab_title},
        {"command", command},
        {"control", control},
        {"running", r.running},
        {"idle_ms", handle.session->IdleMs()},
        {"unread_inbox_count", handle.unread_inbox_count},
        {"target", r.target},
        {"total_lines", r.total_lines},
        {"returned_from_line", r.returned_from_line},
        {"returned_to_line", r.returned_to_line},
        {"new_lines_count", r.new_lines_count},
        {"truncated", r.truncated},
        {"current_prompt", r.current_prompt},
        {"output", r.output},
    };
    if (include_screen) {
      res.data["screen_tail"] = handle.session->ScreenText(40);
    }
    const std::string label =
        (control != "none" && !control.empty()) ? control : command.substr(0, 40);
    res.summary = "Terminal `" + label + "` [" + handle.tab_title + "] (" +
                  std::to_string(r.new_lines_count) + " new lines)";
    return res;
  }

  // --- SSH tools can run blocking command capture OFF the UI thread ---
  if (tool_name == "crossdesk_ssh_exec" || tool_name == "crossdesk_ssh_open") {
    struct SshParams {
      bool valid = false;
      std::string host;
      std::string user;
      int port = 22;
      std::string terminal_id;
      std::string custom_cmd;
      bool default_open_window = true;
    };
    const SshParams p = on_ui([this, &remote_id, &safe_args]() {
      SshParams out;
      auto* v = FindStreamView(remote_id);
      if (!v || !config_center_) return out;
      out.valid = true;
      out.host = ResolveRemoteHostAddress(*v->session);
      const auto ov = config_center_->GetDeviceHostOverride(
          v->session->device_preference_key_);
      out.user = safe_args.value(
          "user", ov.ssh_user.empty() ? config_center_->GetSshDefaultUser()
                                      : ov.ssh_user);
      out.port = safe_args.value(
          "port",
          ov.ssh_port > 0 ? ov.ssh_port : config_center_->GetSshDefaultPort());
      out.terminal_id = config_center_->GetDefaultTerminal();
      out.custom_cmd = config_center_->GetCustomTerminalCommand();
      out.default_open_window =
          config_center_->GetAiLlmConfig().show_tool_windows;
      return out;
    });
    AiToolResult res;
    if (!p.valid) {
      res.ok = false;
      res.data = {{"error", "Remote session is no longer active."}};
      res.summary = "Session closed";
      return res;
    }
    const std::string cmd =
        tool_name == "crossdesk_ssh_exec" ? safe_args.value("command", "") : "";
    const bool open_win =
        tool_name == "crossdesk_ssh_open" ||
        safe_args.value("open_window", false);
    if (open_win) {
      if (p.terminal_id.empty() || p.terminal_id == "auto" ||
          p.terminal_id == "builtin" || p.terminal_id == "ghostty_vt") {
        std::string err;
        bool handover_blocked = false;
        std::string tab_id;
        const bool started = on_ui([this, &remote_id, &p, &cmd, &err,
                                    &handover_blocked, &tab_id]() {
          auto* v = FindStreamView(remote_id);
          if (!v) {
            err = "Remote session is no longer active.";
            return false;
          }
          const bool ok =
              EnsureStreamTerminalStarted(*v, true, p.user, p.port, &err);
          auto tab = ActiveHumanTerminalTab(*v);
          if (tab) tab_id = tab->id;
          if (ok && !cmd.empty() && tab && tab->session) {
            if (!tab->ai_control) {
              handover_blocked = true;
              tab->ai_handover_reason = cmd.substr(0, 48);
              tab->ai_handover_requested = true;
              SyncActiveTerminalAiUi(*v);
              SyncTerminalTabsModel(*v);
            } else {
              tab->session->WriteInput(cmd, true);
            }
          }
          return ok;
        });
        if (started && handover_blocked) {
          res.ok = false;
          res.data = {
              {"launched", true},
              {"builtin_terminal", true},
              {"session_id", tab_id},
              {"handover_required", true},
              {"terminal_owner", "human"},
              {"host", p.host},
              {"error",
               "Opened built-in terminal, but Human currently owns terminal "
               "input. Ask the user to hand over control to AI before running "
               "commands."}};
          res.summary = "Opened terminal (handover needed to run command)";
          return res;
        }
        res.ok = started;
        res.data = started
                       ? json{{"launched", true},
                              {"builtin_terminal", true},
                              {"session_id", tab_id},
                              {"host", p.host},
                              {"command", cmd}}
                       : json{{"error", err}};
        res.summary = started ? ("Opened built-in terminal to " + p.host)
                              : ("Terminal failed: " + err);
        return res;
      }
      std::string err;
      const bool launched = LaunchSshTerminal(
          p.terminal_id, p.custom_cmd, p.host, p.user, p.port, cmd, &err);
      res.ok = launched;
      res.data = launched ? json{{"launched", true}, {"host", p.host}, {"command", cmd}}
                          : json{{"error", err}};
      res.summary = launched
                        ? ("Opened SSH terminal to " + p.host)
                        : ("SSH failed: " + err);
      return res;
    }
    const auto ssh_res = RunSshCommand(p.host, p.user, p.port, cmd, 25);
    res.ok = ssh_res.started && ssh_res.error.empty();
    res.data = {{"host", p.host},
                {"command", cmd},
                {"exit_code", ssh_res.exit_code},
                {"output", ssh_res.output},
                {"error", ssh_res.error}};
    res.summary = res.ok
                      ? ("SSH `" + cmd.substr(0, 48) + "` (exit " +
                         std::to_string(ssh_res.exit_code) + ")")
                      : ("SSH error: " + ssh_res.error);
    return res;
  }

  // --- Remote file listing (polls FileBrowser off the UI thread) ---
  if (tool_name == "crossdesk_files_list") {
    const std::string path = safe_args.value("path", "");
    const bool open_win = safe_args.value("open_window", false);
    const uint32_t req_id = on_ui([this, &remote_id, &path, open_win]() -> uint32_t {
      auto* v = FindStreamView(remote_id);
      if (!v) return 0;
      if (open_win) OpenFileManager(remote_id);
      if (!transfers_.OpenBrowser(remote_id)) return 0;
      return transfers_.browser().List(remote_id, path, false);
    });
    AiToolResult res;
    if (req_id == 0) {
      res.ok = false;
      res.data = {{"error", "Remote file browser unavailable for this session."}};
      res.summary = "File browser unavailable";
      return res;
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
      if (auto ev = transfers_.browser().TakeEvent(remote_id, req_id)) {
        res.ok = ev->result.value("ok", true);
        res.data = ev->result;
        const size_t count = ev->result.contains("entries") &&
                                     ev->result["entries"].is_array()
                                 ? ev->result["entries"].size()
                                 : 0;
        res.summary = "Listed " + (path.empty() ? std::string("~") : path) +
                      " (" + std::to_string(count) + " items)";
        return res;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    transfers_.browser().CancelList(remote_id, req_id);
    res.ok = false;
    res.data = {{"error", "Timed out waiting for remote directory listing."}};
    res.summary = "Directory listing timed out";
    return res;
  }

  // --- All other tools run quickly on the UI thread ---
  return on_ui([this, &remote_id, &tool_name, &safe_args]() -> AiToolResult {
    AiToolResult res;
    auto* v = FindStreamView(remote_id);
    if (!v || !v->session) {
      res.ok = false;
      res.data = {{"error", "Remote session is no longer active."}};
      res.summary = "Session closed";
      return res;
    }
    const auto& props = v->session;
    const auto ai_cfg = config_center_ ? config_center_->GetAiLlmConfig()
                                       : ConfigCenter::AiLlmConfig{};

    if (tool_name == "crossdesk_get_session") {
      const auto net = props->net_traffic_stats_.Load();
      const auto mode = props->traversal_mode_.load();
      json displays = json::array();
      for (const auto& d : props->display_info_list_) {
        displays.push_back(
            {{"name", d.name}, {"width", d.width}, {"height", d.height}});
      }
      res.data = {
          {"remote_id", props->remote_id_},
          {"display_name", SessionDisplayName(props->remote_id_)},
          {"host_name", props->remote_host_name_},
          {"resolved_host", ResolveRemoteHostAddress(*props)},
          {"selected_display", props->selected_display_.load()},
          {"displays", displays},
          {"video_width", props->video_width_},
          {"video_height", props->video_height_},
          {"mode", mode == MiniRtcTraversalP2P ? "direct" : "relay"},
          {"rtt_ms", net.rtt_ms},
          {"mouse_control_enabled", props->control_mouse_},
          {"audio_enabled", props->audio_capture_button_pressed_},
      };
      res.summary = "Read session state";
      return res;
    }

    if (tool_name == "crossdesk_screenshot") {
      const int max_edge = safe_args.value("max_edge", 1024);
      std::vector<unsigned char> nv12;
      int w = 0;
      int h = 0;
      bool got = v->renderer &&
                 v->renderer->CopyLatestNv12(remote_id, &nv12, &w, &h);
      if (!got) {
        std::lock_guard lock(props->video_frame_mutex_);
        if (props->front_frame_ && props->video_width_ > 0 &&
            props->video_height_ > 0) {
          nv12 = *props->front_frame_;
          w = props->video_width_;
          h = props->video_height_;
          got = true;
        }
      }
      if (!got || nv12.empty()) {
        res.ok = false;
        res.data = {{"error", "No video frame received yet."}};
        res.summary = "No frame available";
        return res;
      }
      std::string b64;
      int out_w = 0;
      int out_h = 0;
      if (!EncodeNv12ToBase64Jpeg(nv12.data(), nv12.size(), w, h, max_edge,
                                  &b64, &out_w, &out_h)) {
        res.ok = false;
        res.data = {{"error", "Failed to encode screenshot."}};
        res.summary = "Screenshot encode failed";
        return res;
      }
      v->ai_last_screenshot_width = out_w;
      v->ai_last_screenshot_height = out_h;
      res.image_base64_jpeg = std::move(b64);
      res.image_width = out_w;
      res.image_height = out_h;
      res.data = {{"width", out_w},
                  {"height", out_h},
                  {"source_width", w},
                  {"source_height", h},
                  {"selected_display", props->selected_display_.load()}};
      res.summary = "Captured " + std::to_string(out_w) + "×" +
                    std::to_string(out_h) + " screenshot";
      return res;
    }

    if (tool_name == "crossdesk_action") {
      if (!ai_cfg.allow_control) {
        res.ok = false;
        res.data = {{"error", "AI remote control is disabled in Settings → AI."}};
        res.summary = "Control blocked by setting";
        return res;
      }
      if (!props->peer_ || !props->control_mouse_ ||
          props->connection_status_.load() !=
              MiniRtcConnectionStatus::MiniRtcConnectionConnected) {
        res.ok = false;
        res.data = {{"error", "Session is not connected or mouse control is off."}};
        res.summary = "Control unavailable";
        return res;
      }
      const std::string type = safe_args.value("type", "");
      auto norm_coords = [&]() -> std::pair<float, float> {
        float x = safe_args.value("x", 0.0f);
        float y = safe_args.value("y", 0.0f);
        const bool normalized = safe_args.value("normalized", false);
        if (!normalized) {
          const float rw = v->ai_last_screenshot_width > 0
                               ? static_cast<float>(v->ai_last_screenshot_width)
                               : static_cast<float>(std::max(1, props->video_width_));
          const float rh = v->ai_last_screenshot_height > 0
                               ? static_cast<float>(v->ai_last_screenshot_height)
                               : static_cast<float>(std::max(1, props->video_height_));
          x /= rw;
          y /= rh;
        }
        return {std::clamp(x, 0.0f, 1.0f), std::clamp(y, 0.0f, 1.0f)};
      };
      auto send_mouse = [&](float nx, float ny, MouseFlag flag, int scroll = 0) {
        RemoteAction act{};
        act.type = ControlType::mouse;
        act.m.x = nx;
        act.m.y = ny;
        act.m.s = scroll;
        act.m.flag = flag;
        const std::string msg = act.to_json();
        MiniRtcSendReliableDataFrame(props->peer_, msg.c_str(), msg.size(),
                                     props->mouse_label_.c_str());
      };

      if (type == "move") {
        auto [nx, ny] = norm_coords();
        send_mouse(nx, ny, MouseFlag::move);
        res.summary = "Moved cursor";
      } else if (type == "click" || type == "double_click" ||
                 type == "right_click") {
        auto [nx, ny] = norm_coords();
        const MouseFlag down =
            type == "right_click" ? MouseFlag::right_down : MouseFlag::left_down;
        const MouseFlag up =
            type == "right_click" ? MouseFlag::right_up : MouseFlag::left_up;
        send_mouse(nx, ny, MouseFlag::move);
        send_mouse(nx, ny, down);
        send_mouse(nx, ny, up);
        if (type == "double_click") {
          send_mouse(nx, ny, down);
          send_mouse(nx, ny, up);
        }
        res.summary = type + " at (" +
                      std::to_string(static_cast<int>(safe_args.value("x", 0.0))) +
                      ", " +
                      std::to_string(static_cast<int>(safe_args.value("y", 0.0))) +
                      ")";
      } else if (type == "scroll") {
        auto [nx, ny] = norm_coords();
        const int dy = static_cast<int>(safe_args.value("delta_y", -3.0));
        const int dx = static_cast<int>(safe_args.value("delta_x", 0.0));
        if (dy != 0) send_mouse(nx, ny, MouseFlag::wheel_vertical, dy);
        if (dx != 0) send_mouse(nx, ny, MouseFlag::wheel_horizontal, dx);
        res.summary = "Scrolled (" + std::to_string(dx) + ", " +
                      std::to_string(dy) + ")";
      } else if (type == "type_text") {
        const std::string text = safe_args.value("text", "");
        RemoteAction act{};
        act.type = ControlType::text_input;
        act.text = text;
        const std::string msg = act.to_json();
        MiniRtcSendReliableDataFrame(props->peer_, msg.c_str(), msg.size(),
                                     props->keyboard_label_.c_str());
        res.summary = "Typed \"" + text.substr(0, 40) + "\"";
      } else if (type == "key_press" || type == "hotkey") {
        auto map_vk = [](std::string key) -> int {
          std::transform(key.begin(), key.end(), key.begin(),
                         [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
          if (key == "ENTER" || key == "RETURN") return 0x0D;
          if (key == "ESC" || key == "ESCAPE") return 0x1B;
          if (key == "TAB") return 0x09;
          if (key == "BACKSPACE") return 0x08;
          if (key == "DELETE" || key == "DEL") return 0x2E;
          if (key == "SPACE") return 0x20;
          if (key == "LEFT") return 0x25;
          if (key == "UP") return 0x26;
          if (key == "RIGHT") return 0x27;
          if (key == "DOWN") return 0x28;
          if (key == "CTRL" || key == "CONTROL") return 0x11;
          if (key == "ALT" || key == "OPTION") return 0x12;
          if (key == "SHIFT") return 0x10;
          if (key == "META" || key == "CMD" || key == "WIN" || key == "SUPER")
            return 0x5B;
          if (key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z')
            return static_cast<int>(key[0]);
          if (key.size() == 1 && key[0] >= '0' && key[0] <= '9')
            return static_cast<int>(key[0]);
          if (key.size() >= 2 && key[0] == 'F') {
            try {
              const int fn = std::stoi(key.substr(1));
              if (fn >= 1 && fn <= 12) return 0x6F + fn;
            } catch (...) {
            }
          }
          return -1;
        };
        auto send_vk = [&](int vk, bool down) {
          RemoteAction act{};
          act.type = ControlType::keyboard;
          act.k.key_value = static_cast<std::size_t>(vk);
          act.k.flag = down ? KeyFlag::key_down : KeyFlag::key_up;
          const std::string msg = act.to_json();
          MiniRtcSendReliableDataFrame(props->peer_, msg.c_str(), msg.size(),
                                       props->keyboard_label_.c_str());
        };
        std::vector<int> vks;
        if (type == "key_press") {
          const int vk = map_vk(safe_args.value("key", ""));
          if (vk >= 0) vks.push_back(vk);
        } else if (safe_args.contains("keys") && safe_args["keys"].is_array()) {
          for (const auto& k : safe_args["keys"]) {
            if (k.is_string()) {
              const int vk = map_vk(k.get<std::string>());
              if (vk >= 0) vks.push_back(vk);
            }
          }
        }
        if (vks.empty()) {
          res.ok = false;
          res.data = {{"error", "Unrecognized key name."}};
          res.summary = "Unknown key";
          return res;
        }
        for (int vk : vks) send_vk(vk, true);
        for (auto it = vks.rbegin(); it != vks.rend(); ++it)
          send_vk(*it, false);
        res.summary = "Sent " + type;
      } else {
        res.ok = false;
        res.data = {{"error", "Unsupported action type: " + type}};
        res.summary = "Unsupported action";
        return res;
      }
      res.data = {{"applied", true}, {"type", type}};
      return res;
    }

    if (tool_name == "crossdesk_select_display") {
      const int idx = safe_args.value("display_index", 0);
      if (idx < 0 || idx >= static_cast<int>(props->display_info_list_.size())) {
        res.ok = false;
        res.data = {{"error", "Invalid display_index"}};
        res.summary = "Invalid display";
        return res;
      }
      props->selected_display_ = idx;
      RemoteAction act{};
      act.type = ControlType::display_id;
      act.d = idx;
      const std::string msg = act.to_json();
      MiniRtcSendReliableDataFrame(props->peer_, msg.c_str(), msg.size(),
                                   props->control_data_label_.c_str());
      res.data = {{"selected_display", idx}};
      res.summary = "Switched to display " + std::to_string(idx + 1);
      return res;
    }

    if (tool_name == "crossdesk_clipboard_get") {
      char* text = SDL_GetClipboardText();
      const std::string value = text ? text : "";
      if (text) SDL_free(text);
      res.data = {{"text", value}};
      res.summary = "Read clipboard (" + std::to_string(value.size()) + " chars)";
      return res;
    }

    if (tool_name == "crossdesk_clipboard_set") {
      const std::string text = safe_args.value("text", "");
      SDL_SetClipboardText(text.c_str());
      clipboard_.HandleLocalUpdate(ClipboardController::LocalUpdate::ExternalChange);
      res.data = {{"applied", true}, {"length", text.size()}};
      res.summary = "Updated clipboard (" + std::to_string(text.size()) + " chars)";
      return res;
    }

    if (tool_name == "crossdesk_open_file_transfer") {
      OpenFileManager(remote_id);
      res.data = {{"opened", true}};
      res.summary = "Opened two-column File Transfer window";
      return res;
    }

    if (tool_name == "crossdesk_files_transfer") {
      const std::string direction = safe_args.value("direction", "upload");
      const bool download = direction == "download";
      const std::string destination = safe_args.value("destination", "");
      std::vector<std::string> paths;
      if (safe_args.contains("paths") && safe_args["paths"].is_array()) {
        for (const auto& p : safe_args["paths"]) {
          if (p.is_string() && !p.get<std::string>().empty()) {
            paths.push_back(p.get<std::string>());
          }
        }
      }
      if (paths.empty() || destination.empty()) {
        res.ok = false;
        res.data = {{"error", "paths and destination are required."}};
        res.summary = "Invalid transfer arguments";
        return res;
      }
      const bool open_win =
          safe_args.value("open_window", ai_cfg.show_tool_windows);
      if (open_win) OpenFileManager(remote_id);
      if (!transfers_.OpenBrowser(remote_id)) {
        res.ok = false;
        res.data = {{"error", "File transfer channel unavailable."}};
        res.summary = "File transfer unavailable";
        return res;
      }
      transfers_.browser().Copy(remote_id, paths, destination, download);
      res.data = {{"queued", true},
                  {"direction", direction},
                  {"count", paths.size()},
                  {"destination", destination},
                  {"window_opened", open_win}};
      res.summary = (download ? "Downloading " : "Uploading ") +
                    std::to_string(paths.size()) + " item(s) → " + destination;
      return res;
    }

    if (tool_name == "crossdesk_browser_open") {
      std::string url = safe_args.value("url", "");
      const std::string host = ResolveRemoteHostAddress(*props);
      ConfigCenter::BrowserBookmark tmp;
      tmp.name = "AI";
      tmp.host = url;
      const std::string expanded = BuildBookmarkUrl(tmp, host);
      std::string err;
      const bool opened = config_center_ &&
                          LaunchBrowserUrl(
                              config_center_->GetDefaultBrowser(),
                              config_center_->GetCustomBrowserCommand(),
                              expanded, &err);
      res.ok = opened;
      res.data = opened ? json{{"opened", true}, {"url", expanded}}
                        : json{{"error", err.empty() ? "Invalid URL" : err}};
      res.summary = opened ? ("Opened " + expanded) : ("Browser error: " + err);
      return res;
    }

    if (tool_name == "crossdesk_system_command") {
      if (!ai_cfg.allow_control) {
        res.ok = false;
        res.data = {{"error", "AI remote control is disabled in Settings → AI."}};
        res.summary = "Control blocked by setting";
        return res;
      }
      const std::string cmd = safe_args.value("command", "");
      RemoteAction act{};
      act.type = ControlType::service_command;
      act.c.flag = cmd == "send_sas" ? ServiceCommandFlag::send_sas
                                     : ServiceCommandFlag::lock_workstation;
      const std::string msg = act.to_json();
      MiniRtcSendReliableDataFrame(props->peer_, msg.c_str(), msg.size(),
                                   props->control_data_label_.c_str());
      res.data = {{"sent", true}, {"command", cmd}};
      res.summary = "Sent system command: " + cmd;
      return res;
    }

    if (tool_name == "crossdesk_video_settings") {
      const int quality = safe_args.value("quality", 2);
      const int fps = safe_args.value("fps", 60);
      const int pref = safe_args.value("preference", 1);
      RemoteAction act{};
      act.type = ControlType::video_settings;
      act.vs = {quality, fps, pref};
      if (props->peer_ && ValidVideoSettings(act.vs)) {
        std::lock_guard lock(props->video_settings_mutex_);
        act.vs.request_id = props->video_settings_.request_id + 1;
        const std::string msg = act.to_json();
        MiniRtcSendReliableDataFrame(props->peer_, msg.c_str(), msg.size(),
                                     props->control_data_label_.c_str());
        props->video_settings_ = act.vs;
      }
      res.data = {{"applied", true},
                  {"quality", quality},
                  {"fps", fps},
                  {"preference", pref}};
      res.summary = "Updated video settings";
      return res;
    }

    res.ok = false;
    res.data = {{"error", "Unknown tool: " + tool_name}};
    res.summary = "Unknown tool: " + tool_name;
    return res;
  });
}

#if defined(__APPLE__)
void GuiApplication::SyncMacStreamTitlebar(StreamView& view) {
  auto& stream = view.window;
  void* appkit_view = stream->window().appkit_view();
  if (!appkit_view) return;

  if (!view.titlebar_toolbar_attached) {
    const std::string remote_id = view.session->remote_id_;
    StreamTitlebarCallbacks cbs;
    cbs.on_toggle_tools_collapsed = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        const bool next_expanded = !v->window->get_topbar_tools_expanded();
        v->window->set_topbar_tools_expanded(next_expanded);
        SyncMacStreamTitlebar(*v);
      }
    };
    cbs.on_display = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) v->window->invoke_toggle_display_menu();
    };
    cbs.on_shortcut = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) v->window->invoke_toggle_shortcut_menu();
    };
    cbs.on_mouse = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        v->window->invoke_toggle_mouse_control();
      }
    };
    cbs.on_privacy = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        v->window->invoke_toggle_privacy();
      }
    };
    cbs.on_audio = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        v->window->invoke_toggle_audio();
      }
    };
    cbs.on_file_transfer = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        v->window->invoke_select_file();
      }
    };
    cbs.on_video_settings = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) v->window->invoke_toggle_video_menu();
    };
    cbs.on_stats = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        v->window->invoke_toggle_stats();
      }
    };
    cbs.on_ssh_terminal = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) OpenStreamSshTerminal(*v);
    };
    cbs.on_browser_menu = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) v->window->invoke_toggle_browser_menu();
    };
    cbs.on_browser_bookmark = [this, remote_id](int idx) {
      if (auto* v = FindStreamView(remote_id)) OpenStreamBrowserBookmark(*v, idx);
    };
    cbs.on_ai_sidebar = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        v->window->invoke_toggle_ai_sidebar();
        NotifyVideoFrameReady(*v->session);
      }
    };
    cbs.on_tools_settings = [this, remote_id] {
      slint::invoke_from_event_loop([this, remote_id] {
        if (auto* v = FindStreamView(remote_id)) {
          OpenStreamToolsSettings(*v, 0);
        }
      });
    };
    cbs.on_fullscreen = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) {
        v->window->invoke_toggle_fullscreen();
      }
    };
    cbs.on_disconnect = [this, remote_id] {
      if (auto* v = FindStreamView(remote_id)) v->window->invoke_toggle_disconnect_menu();
    };

    if (AttachMacStreamTitlebarToolbar(appkit_view, std::move(cbs))) {
      view.titlebar_toolbar_attached = true;
      stream->set_topbar_controls_hosted(true);
    }
  }

  if (!view.titlebar_toolbar_attached) return;

  StreamTitlebarState st;
  st.tools_collapsed = !stream->get_topbar_tools_expanded();
  st.display_number = stream->get_selected_display() + 1;
  st.secure_attention_supported = stream->get_shortcuts_visible() && !view.session->view_only_;
  st.mouse_control_enabled = stream->get_mouse_control_enabled();
  st.privacy_visible = stream->get_privacy_visible();
  st.privacy_active = stream->get_privacy_active();
  st.privacy_off = stream->get_privacy_off();
  st.privacy_unsupported = stream->get_privacy_unsupported();
  st.privacy_can_toggle = stream->get_privacy_can_toggle();
  st.privacy_tooltip = std::string(stream->get_privacy_status_text());
  st.audio_enabled = stream->get_audio_enabled();
  st.video_menu_open = stream->get_video_menu_open();
  st.stats_visible = stream->get_stats_visible();
  st.ai_sidebar_open = stream->get_ai_sidebar_open();
  st.fullscreen_enabled = stream->get_fullscreen_enabled();
  st.disconnect_menu_open = stream->get_disconnect_menu_open();
  if (config_center_) {
    const std::string resolved_host = ResolveRemoteHostAddress(*view.session);
    for (const auto& bm : config_center_->GetBrowserBookmarks()) {
      const std::string url = BuildBookmarkUrl(bm, resolved_host);
      st.bookmarks.push_back(
          {bm.name, bm.name + (url.empty() ? "" : (" — " + url))});
    }
  }
  UpdateMacStreamTitlebarToolbar(appkit_view, st);
}
#endif

void GuiApplication::SyncSessionVideoStats() {
  const auto now = VideoLatencyFrame::Clock::now();
  const bool log = last_video_frame_gap_log_time_ ==
                       VideoLatencyFrame::Clock::time_point{} ||
      now - last_video_frame_gap_log_time_ >= std::chrono::seconds(5);
  if (log) last_video_frame_gap_log_time_ = now;
  std::shared_lock lock(remote_sessions_mutex_);
  for (const auto& [id, props] : remote_sessions_) {
    if (!props) continue;
    const bool connected = props->connection_status_ == MiniRtcConnectionConnected;
    props->UpdatePresentationFps(connected, now);
    const bool paused = props->preview_subscription_supported_ &&
                        props->preview_requested_.fps == 0;
    const auto* view = FindStreamView(id);
    const bool active = connected && view && view->Visible() && !props->closing_ && !paused;
    LogVideoFrameDiagnostics(id,
        props->video_latency_->SetFrameGapTrackingEnabled(
            active, props->selected_display_, now));
    if (active && log) {
      LogVideoFrameDiagnostics(id, props->video_latency_->TakeDiagnostics(now));
    }
  }
}

void GuiApplication::SyncStreamVideoFrame(
    StreamView& view, std::optional<double> timer_lateness_ms) {
  const auto& props = view.session;
  props->video_latency_->RecordRenderTick(timer_lateness_ms);

  SlintVideoPresenter<>::Frame frame;
  {
    std::lock_guard lock(props->video_frame_mutex_);
    frame.nv12 = props->front_frame_;
    frame.width = props->video_width_;
    frame.height = props->video_height_;
    frame.sequence = props->video_frame_sequence_;
    frame.timing = props->video_frame_timing_;
  }

  const auto result = view.presenter.Present(frame);
  if (result.width > 0 && result.height > 0) {
    view.window
        ->set_stats_resolution(UiText(FormatResolution(result.width, result.height)));
  }
  props->frame_count_ += result.new_frames;
}

void GuiApplication::PresentPendingVideoFrame(std::optional<double> timer_lateness_ms) {
  for (auto& [_, view] : ui_->streams) {
    if (view.Visible() && (view.session->frame_dirty_.exchange(false) || view.presenter.NeedsRedraw()))
      SyncStreamVideoFrame(view, timer_lateness_ms);
    for (auto& [slot, display] : view.display_windows) {
      auto& frame = *display.frame;
      if (!frame.visible || !(frame.dirty.exchange(false) || display.presenter.NeedsRedraw())) continue;
      gui_detail::DisplayWindowFrame::Presenter::Frame latest;
      {
        std::lock_guard lock(frame.mutex);
        latest = frame.latest;
      }
      const auto result = display.presenter.Present(latest);
      if (result.width > 0 && result.height > 0) {
        display.window->set_source_width(result.width);
        display.window->set_source_height(result.height);
      }
    }
  }
}

void GuiApplication::RequestVideoPresent() {
  if (!video_present_enabled_.load(std::memory_order_relaxed)) return;
  // A decoder thread can produce frames faster than the UI drains wakeups, and
  // the post itself allocates on the event queue. Coalesce to one in-flight
  // task; the newest frame is picked up when it runs because presentation reads
  // the session's latest frame, not a queued copy.
  if (video_present_queued_.exchange(true, std::memory_order_acq_rel)) return;
  const auto queued_at = std::chrono::steady_clock::now();
  // Safe to capture this: the task only runs while the event loop is running,
  // and Cleanup() (which resets ui_) runs after run_event_loop() returns.
  slint::invoke_from_event_loop([this, queued_at] {
    video_present_queued_.store(false, std::memory_order_release);
    if (exit_ || !ui_) return;
    const double queued_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - queued_at).count();
    for (auto& [_, view] : ui_->streams) {
      if (view.Visible() && view.session->frame_dirty_)
        view.session->video_latency_->RecordFrameWake(queued_ms);
    }
    PresentPendingVideoFrame();
  });
}

void GuiApplication::UpdateVideoFrameScheduler() {
#if defined(__APPLE__)
  if (ui_->video_scheduler.IsRunning()) {
    bool visible = false, pending = false;
    for (auto& [_, view] : ui_->streams) {
      if (view.Visible()) {
        visible = true;
        pending |= view.session->frame_dirty_ || view.presenter.NeedsRedraw();
      }
      for (auto& [slot, display] : view.display_windows) {
        if (!display.frame->visible) continue;
        visible = true;
        pending |= display.frame->dirty || display.presenter.NeedsRedraw();
      }
    }
    ui_->video_scheduler.SetEnabled(visible);
    if (pending) ui_->video_scheduler.Request();
    return;
  }
#endif
  const bool visible = std::any_of(ui_->streams.begin(), ui_->streams.end(),
      [](const auto& entry) { return entry.second.HasVisibleVideo(); });
  video_present_enabled_.store(visible, std::memory_order_relaxed);
  if (!visible) {
    if (ui_->video_timer.running()) ui_->video_timer.stop();
    next_video_frame_time_ = {};
  } else if (!ui_->video_timer.running()) {
    ScheduleNextVideoFrame();
  }
}

void GuiApplication::ScheduleNextVideoFrame() {
  // Frame arrival can already wake the UI immediately. This timer picks up
  // pending work between wakeups and is shared by all visible stream windows.
  // Use the fastest confirmed target; legacy peers start at the previous 60 Hz.
  int refresh_rate = 0;
  for (const auto& [_, view] : ui_->streams) {
    if (view.HasVisibleVideo())
      refresh_rate = std::max(refresh_rate, view.confirmed_frame_rate.value_or(60));
  }
  if (refresh_rate == 0) refresh_rate = 60;  // All streams are paused or hidden.
  const auto frame_interval = std::chrono::nanoseconds(1'000'000'000 / refresh_rate);
  const auto now = std::chrono::steady_clock::now();
  if (next_video_frame_time_ == std::chrono::steady_clock::time_point{}) {
    next_video_frame_time_ = now;
  }

  if (now >= next_video_frame_time_) {
    const double lateness_ms = std::chrono::duration<double, std::milli>(
        now - next_video_frame_time_).count();
    for (auto& [_, view] : ui_->streams) {
      if (!view.Visible()) continue;
      view.session->video_latency_->RecordSchedulerTick(
          lateness_ms, (now - next_video_frame_time_) / frame_interval);
    }
    // Measure a long stall before resynchronizing, without replaying missed
    // frames. Otherwise the most important scheduler delays appear as zero.
    if (now - next_video_frame_time_ > 250ms) next_video_frame_time_ = now;
    PresentPendingVideoFrame(lateness_ms);
    do {
      next_video_frame_time_ += frame_interval;
    } while (next_video_frame_time_ <= now);
  }

  const auto after_render = std::chrono::steady_clock::now();
  const auto remaining = std::max(next_video_frame_time_ - after_render,
                                  std::chrono::steady_clock::duration::zero());
  const auto delay_ns =
      std::chrono::duration_cast<std::chrono::nanoseconds>(remaining).count();
  const auto delay_ms = std::max<int64_t>(1, (delay_ns + 999'999) / 1'000'000);
  ui_->video_timer.start(slint::TimerMode::SingleShot,
                         std::chrono::milliseconds(delay_ms),
                         [this] { ScheduleNextVideoFrame(); });
}

void GuiApplication::BindTrustedDeviceCallbacks(bool gallery_window) {
  const auto main = ui_->Window(gallery_window);
  main->on_trust_action([this, main](
      slint::SharedString action, slint::SharedString id, slint::SharedString key) {
    const auto message = [this](const char* text) {
      return UiText(localization::Literal(text, localization_language_index_));
    };
    const bool copying = action == "copy";
    const auto set_error = [&](const char* text) {
      if (copying) main->set_trust_copy_error(message(text));
      else main->set_trusted_devices_error(message(text));
    };
    if (copying || action == "open" || action == "close") {
      main->set_trust_copy_error("");
      main->set_trust_copy_notice("");
    }
    if (!copying) {
      main->set_trusted_devices_error("");
      main->set_trusted_devices_notice("");
    }
    if (action == "open" || action == "close") {
      main->set_trust_pairing_input("");
      SyncTrustedDevices();
      return;
    }
    if (!trusted_devices_) {
      set_error("无法读取设备身份或可信列表，请修复后再启用。");
      return;
    }
    if (action == "edit") return;
    try {
      if (copying) {
        const auto text = trusted_devices_->PairingInfo(client_id_, GetHostName());
        if (SDL_SetClipboardText(text.c_str()))
          main->set_trust_copy_notice(message("配对信息已复制。"));
        else set_error("无法访问剪贴板，请重试。");
      } else if (action == "import") {
        const auto input = std::string(main->get_trust_pairing_input());
        if (input.empty()) return;
        const auto device = TrustedDevices::ParsePairingInfo(input);
        if (!device) {
          set_error("配对信息无效，请从控制端重新复制。");
          return;
        }
        // The Add action approves the current input. Import only updates the
        // list; a live connection must still complete its own authentication.
        const bool existing = trusted_devices_->Contains(device->public_key);
        if (existing ? PublishSharedIdentity() : AddTrustedDevice(*device)) {
          main->set_trusted_devices_notice(message(existing
              ? "已在可信列表中" : "已加入可信设备。"));
          main->set_trust_pairing_input("");
        } else set_error("无法更新可信设备，请检查列表容量和存储权限后重试。");
      } else if ((action == "add" && !TrustController(std::string(id), std::string(key))) ||
                 (action == "remove" && !RemoveTrustedDevice(std::string(key)))) {
        set_error("无法更新可信设备，请检查列表容量和存储权限后重试。");
      }
    } catch (const std::exception&) {
      set_error(copying ? "无法复制配对信息，请重试。"
                        : "无法更新可信设备，请检查列表容量和存储权限后重试。");
    }
    SyncTrustedDevices();
  });
}

void GuiApplication::SyncTrustedDevices() {
  if (!ui_->main->get_trusted_devices_open() && !ui_->wall->get_trusted_devices_open()) return;
  std::vector<ui::TrustedDeviceEntry> saved, candidates;
  if (trusted_devices_) {
    for (const auto& device : trusted_devices_->List()) saved.push_back(TrustRow(device));
    for (const auto& id : ConnectedControllers())
      if (const auto device = VerifiedController(id);
          device && !trusted_devices_->Contains(device->public_key))
        candidates.push_back(TrustRow(*device, id));
  }
  std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
    return std::string(a.remote_id) < std::string(b.remote_id);
  });
  std::string signature = trusted_devices_ ? "ready" : "unavailable";
  for (const auto* rows : {&saved, &candidates}) {
    signature += "|";
    for (const auto& device : *rows)
      signature += std::string(device.remote_id) + '\0' + std::string(device.public_key) + '\0' +
          std::string(device.display_name) + '\0' + std::string(device.device_id) + '\0';
  }
  if (signature != ui_->trusted_device_signature) {
    // Tick runs frequently. Hash keys and update Slint only when the rows change.
    for (auto* rows : {&saved, &candidates})
      for (auto& device : *rows)
        device.fingerprint = TrustFingerprint(TrustedDevices::Fingerprint(std::string(device.public_key)));
    ui_->trusted_device_model->set_vector(std::move(saved));
    ui_->trust_candidate_model->set_vector(std::move(candidates));
    ui_->trusted_device_signature = std::move(signature);
    const auto fingerprint = TrustFingerprint(trusted_devices_ ? trusted_devices_->Fingerprint() : "");
    for (auto& window : {ui_->main, ui_->wall}) {
      window->set_trusted_devices(ui_->trusted_device_model);
      window->set_trust_candidates(ui_->trust_candidate_model);
      window->set_device_fingerprint(fingerprint);
    }
  }
  if (!trusted_devices_) {
    for (auto& window : {ui_->main, ui_->wall})
      window->set_trusted_devices_error(UiText(localization::Literal(
          "无法读取设备身份或可信列表，请修复后再启用。", localization_language_index_)));
  }
}

void GuiApplication::ConfigureLocalGeminiLive(const ConfigCenter::AiLlmConfig& config) {
  support_ai_.ConfigureGeminiLive(std::string(GeminiApiKey(config)), config.live_model,
                                  config.live_voice);
}

void GuiApplication::StartLocalAiLive(std::string owner) {
  const auto show_error = [&](std::string message) {
    ui_->ai_live_error_owner = owner;
    ui_->ai_live_error_message = std::move(message);
  };
  if (ui_->ai_live_owner) {
    if (*ui_->ai_live_owner != owner) show_error("Gemini Live is open in another panel.");
    return;
  }
  if (voice_audio_active_.load() || microphone_target_) {
    show_error("End the voice call or stop sharing the microphone before starting Gemini Live.");
    return;
  }
  if (ui_->main->get_approval_dialog_open()) {
    show_error("Finish the incoming connection request before starting Gemini Live.");
    return;
  }
  if (support_config_.enabled && (!owner.empty() || HasActiveSession())) return;
  std::weak_ptr<RemoteSession> live_stream;
  if (!owner.empty()) {
    auto* stream = FindStreamView(owner);
    if (!stream || !stream->Visible() || !stream->window->get_ai_sidebar_open() ||
        stream->window->get_chat_tab_selected()) return;
    live_stream = stream->session;
  }
  if (!support_config_.enabled) {
    if (!config_center_) {
      show_error("Gemini Live settings are unavailable.");
      return;
    }
    const auto config = config_center_->GetAiLlmConfig();
    ConfigureLocalGeminiLive(config);
    if (!support_ai_.LiveAvailable()) {
      const auto key = GeminiApiKey(config);
      if (key.empty()) show_error("Add a Gemini API key in Tools & AI Settings to start Live.");
      else if (!gemini_live::ValidKey(key))
        show_error("The Gemini API key is invalid. Check it in Tools & AI Settings.");
      else if (gemini_live::NormalizeModel(config.live_model).empty())
        show_error("Choose a valid Gemini Live model in Tools & AI Settings.");
      else if (!gemini_live::ValidVoice(config.live_voice))
        show_error("Choose a valid Gemini Live voice in Tools & AI Settings.");
      else show_error("Gemini Live is unavailable right now.");
      return;
    }
  }
  if (support_ai_.StartLive()) {
    ui_->ai_live_error_owner.reset();
    ui_->ai_live_error_message.clear();
    ui_->ai_live_stream = std::move(live_stream);
    ui_->ai_live_owner = std::move(owner);
  } else {
    auto error = support_ai_.Get().error;
    show_error(error.empty() ? "Gemini Live is unavailable right now." : std::move(error));
  }
}

void GuiApplication::StopLocalAiLive(std::string_view owner) {
  if (ui_->ai_live_owner && *ui_->ai_live_owner == owner) {
    support_ai_.StopLive();
    ui_->ai_live_owner.reset();
    ui_->ai_live_stream.reset();
  }
}

void GuiApplication::ToggleLocalAiMute(std::string_view owner) {
  if (ui_->ai_live_owner && *ui_->ai_live_owner == owner) support_ai_.ToggleMute();
}

bool GuiApplication::SendHostAiMessage(std::string text) {
  text = Trim(std::move(text));
  if (text.empty() || text.size() > 8192) return false;
  if (support_config_.enabled) {
    return !HasActiveSession() && !ui_->main->get_approval_dialog_open() &&
           support_ai_.Send(std::move(text));
  }
  if (ui_->host_ai_reply.valid()) return false;
  auto config = config_center_->GetAiLlmConfig();
  const auto key = config.api_keys.find(config.provider);
  if (key == config.api_keys.end() || key->second.empty()) return false;
  config.allow_control = false;
  config.show_tool_windows = false;
  auto cancel = std::make_shared<std::atomic<bool>>(false);
  auto history = ui_->host_ai_history;
  ui_->host_ai_history.push_back({"user", text, {}});
  ui_->host_ai_cancel = cancel;
  ui_->host_ai_reply = std::async(std::launch::async,
      [config = std::move(config), history = std::move(history), text = std::move(text), cancel] {
        std::vector<AiChatMessage> replies;
        RunAiAssistantTurn(config,
            "You are helping the local CrossDesk user. This is a standalone question "
            "and answer conversation. You have no access to the local or remote device.",
            history, text,
            [](const std::string&, const nlohmann::json&) {
              return AiToolResult{.ok = false, .summary = "Device tools are unavailable in AI Help."};
            },
            [&](const AiChatMessage& message) {
              if (message.role != "tool") replies.push_back(message);
            },
            cancel.get(), 1);
        return replies;
      });
  return true;
}

void GuiApplication::SelectHostChatPeer(int index) {
  if (index < 0 || index >= static_cast<int>(ui_->host_chat_peers.size())) return;
  const auto& peer = ui_->host_chat_peers[index];
  const auto& selected = ui_->host_chat_selection;
  if (selected && selected->id == peer.id && selected->generation == peer.generation) return;
  ui_->host_chat_selection = peer;
  ui_->host_chat_revision = 0;
  auto& edge = *ui_->host_help_sidebar;
  edge->set_chat_draft_text("");
  ui::UpdateModelRows(*ui_->host_chat_messages, std::vector<ui::StreamChatItem>{});
}

void GuiApplication::PositionHostHelpSidebar(bool animate) {
  const auto now = std::chrono::steady_clock::now();
  if (animate) ui_->host_help_next_position = now + 500ms;
  auto& edge = *ui_->host_help_sidebar;
  auto& window = edge->window();
#ifdef __APPLE__
  if (PositionMacHostHelpSidebar(window.appkit_view(), ui_->main->window().appkit_view(),
                                 edge->get_panel_width(), animate)) return;
#endif
  auto display = DisplayForSlintWindow(ui_->main->window());
  SDL_Rect bounds{};
  if (!display || !SDL_GetDisplayUsableBounds(display, &bounds)) {
    display = SDL_GetPrimaryDisplay();
    if (!SDL_GetDisplayUsableBounds(display, &bounds)) return;
  }
#ifdef __APPLE__
  const float scale = 1.0f;
#else
  const float scale = std::max(0.01f, SDL_GetDisplayContentScale(display));
#endif
  float width = edge->get_panel_width();
  const float height = bounds.h / scale;
  const auto size = window.size();
  const auto window_scale = std::max(0.01f, window.scale_factor());
#ifndef __APPLE__
  if (animate && CanUseGlobalPointerPosition()) {
    ui_->host_help_slide_start = now;
    ui_->host_help_slide_width = size.width / window_scale;
  }
  if (ui_->host_help_slide_start != std::chrono::steady_clock::time_point{}) {
    const float progress = std::chrono::duration<float, std::milli>(
        now - ui_->host_help_slide_start).count() / 180.0f;
    if (progress < 1.0f) {
      const float remainder = 1.0f - progress;
      width += (ui_->host_help_slide_width - width) * remainder * remainder;
    } else {
      ui_->host_help_slide_start = {};
    }
  }
#endif
  if (std::abs(size.width / window_scale - width) > 0.5f ||
      std::abs(size.height / window_scale - height) > 0.5f)
    window.set_size(slint::LogicalSize({width, height}));
  if (CanUseGlobalPointerPosition()) {
#ifdef __APPLE__
    window.set_position(slint::LogicalPosition({float(bounds.x), float(bounds.y)}));
#else
    const auto position = window.position();
#ifdef _WIN32
    if (const HWND hwnd = window.win32_hwnd();
        hwnd && (position.x != bounds.x || position.y != bounds.y ||
                 !(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST))) {
      SetWindowPos(hwnd, HWND_TOPMOST, bounds.x, bounds.y, 0, 0,
                   SWP_NOACTIVATE | SWP_NOSIZE);
      return;
    }
#endif
    if (position.x != bounds.x || position.y != bounds.y)
      window.set_position(slint::PhysicalPosition({bounds.x, bounds.y}));
#endif
  }
}

void GuiApplication::OpenHostHelpSidebar(bool chat) {
  if (!ui_->host_help_sidebar) SyncHostHelpSidebar();
  if (!ui_->host_help_sidebar) return;
  auto& edge = *ui_->host_help_sidebar;
  if (chat) StopLocalAiLive("");
  if (chat) {
    const auto unread = std::find_if(ui_->host_chat_peers.begin(), ui_->host_chat_peers.end(),
        [](const auto& peer) { return peer.received > peer.read; });
    if (unread != ui_->host_chat_peers.end())
      SelectHostChatPeer(static_cast<int>(unread - ui_->host_chat_peers.begin()));
  }
  edge->set_selected_tab(chat ? 0 : 1);
  edge->set_expanded(true);
  const bool visible = edge->window().is_visible();
  if (!visible) edge->show();
  PositionHostHelpSidebar(visible);
}

void GuiApplication::SyncHostHelpSidebar() {
  if (unattended_host_) return;
  if (!ui_->host_help_sidebar) {
    auto& edge = ui_->host_help_sidebar.emplace(ui::HostHelpSidebar::create());
    ui_theme::Apply(edge, config_center_->GetThemePreference());
    RegisterFontAwesome(edge->window());
    ConfigurePlatformUiFont(edge);
    edge->set_support_mode(support_config_.enabled);
    edge->set_chat_messages(ui_->host_chat_messages);
    edge->set_chat_peer_labels(ui_->host_chat_labels);
    edge->set_ai_messages(support_config_.enabled ? ui_->support_ai_messages : ui_->host_ai_messages);
    edge->on_chat_peer_selected([this](int index) { SelectHostChatPeer(index); });
    edge->on_chat_opened([this] { StopLocalAiLive(""); });
    edge->on_chat_send([this](slint::SharedString text) {
      const auto& selected = ui_->host_chat_selection;
      return selected && SendSessionChat(selected->id, true, std::string_view(text),
                                         selected->generation);
    });
    edge->on_ai_send([this](slint::SharedString text) {
      return SendHostAiMessage(std::string(text));
    });
    edge->on_ai_start_live([this] { StartLocalAiLive(""); });
    edge->on_ai_stop_live([this] { StopLocalAiLive(""); });
    edge->on_ai_toggle_mute([this] { ToggleLocalAiMute(""); });
    edge->on_toggle_expanded([this] {
      if (!(*ui_->host_help_sidebar)->get_expanded()) StopLocalAiLive("");
      PositionHostHelpSidebar(true);
    });
    edge->window().on_close_requested([this] {
      StopLocalAiLive("");
      (*ui_->host_help_sidebar)->set_expanded(false);
      if (!CanUseGlobalPointerPosition()) return slint::CloseRequestResponse::HideWindow;
      PositionHostHelpSidebar(true);
      return slint::CloseRequestResponse::KeepWindowShown;
    });
  }
  auto& edge = *ui_->host_help_sidebar;
  const bool automatic = CanUseGlobalPointerPosition() &&
                         (support_config_.enabled || !ui_->controller_ids.empty());
  if (automatic && !edge->window().is_visible()) {
    PositionHostHelpSidebar(false);
#ifdef _WIN32
    const HWND native = edge->window().win32_hwnd();
    const LONG_PTR style = native ? GetWindowLongPtrW(native, GWL_EXSTYLE) : 0;
    if (native) SetWindowLongPtrW(native, GWL_EXSTYLE, style | WS_EX_NOACTIVATE);
#endif
    edge->show();
#ifdef _WIN32
    if (native) SetWindowLongPtrW(native, GWL_EXSTYLE, style);
#endif
    PositionHostHelpSidebar(false);
  } else if (!automatic && !edge->get_expanded() && edge->window().is_visible()) {
    edge->hide();
  }
  const auto now = std::chrono::steady_clock::now();
  bool sliding = false;
#ifndef __APPLE__
  sliding = ui_->host_help_slide_start != std::chrono::steady_clock::time_point{};
#endif
  if (edge->window().is_visible() && (sliding || now >= ui_->host_help_next_position)) {
    ui_->host_help_next_position = now + 500ms;
    PositionHostHelpSidebar(false);
  }

  std::vector<SlintUi::HostChatPeer> peers;
  std::vector<slint::SharedString> labels;
  int selected = -1;
  int first_unread = -1;
  for (const auto& id : ui_->controller_ids) {
    const auto status = SessionChat(id, true, false);
    if (!status.available) continue;
    SlintUi::HostChatPeer peer{id, status.generation, 0, status.received};
    const auto existing = std::find_if(ui_->host_chat_peers.begin(), ui_->host_chat_peers.end(),
        [&](const auto& row) { return row.id == id && row.generation == peer.generation; });
    if (existing != ui_->host_chat_peers.end()) peer.read = existing->read;
    if (ui_->host_chat_selection && ui_->host_chat_selection->id == id &&
        ui_->host_chat_selection->generation == peer.generation) selected = peers.size();
    if (first_unread < 0 && peer.received > peer.read) first_unread = peers.size();
    const auto name = SessionDisplayName(id);
    labels.push_back(UiText(name.empty() || name == id ? id : name + " · " + id));
    peers.push_back(std::move(peer));
  }
  ui_->host_chat_peers = std::move(peers);
  ui::UpdateModelRows(*ui_->host_chat_labels, std::move(labels));
  if (selected < 0 && !ui_->host_chat_peers.empty()) {
    selected = first_unread < 0 ? 0 : first_unread;
    SelectHostChatPeer(selected);
  } else if (selected < 0 && ui_->host_chat_selection) {
    ui_->host_chat_selection.reset();
    ui_->host_chat_revision = 0;
    edge->set_chat_draft_text("");
    ui::UpdateModelRows(*ui_->host_chat_messages, std::vector<ui::StreamChatItem>{});
  }
  edge->set_chat_peer_index(selected);
  edge->set_chat_available(selected >= 0);
  if (selected >= 0 && edge->window().is_visible() && edge->get_expanded() &&
      edge->get_selected_tab() == 0) {
    auto& peer = ui_->host_chat_peers[selected];
    auto chat = SessionChat(peer.id, true, false);
    if (chat.revision != ui_->host_chat_revision) chat = SessionChat(peer.id, true);
    if (chat.generation == peer.generation && chat.available) {
      peer.read = chat.received;
      if (chat.revision != ui_->host_chat_revision) {
        std::vector<ui::StreamChatItem> rows;
        rows.reserve(chat.messages.size());
        for (const auto& message : chat.messages)
          rows.push_back({UiText(message.text), !message.outgoing});
        ui::UpdateModelRows(*ui_->host_chat_messages, std::move(rows));
        ui_->host_chat_revision = chat.revision;
      }
    }
  }
  const bool unread = std::any_of(ui_->host_chat_peers.begin(), ui_->host_chat_peers.end(),
      [](const auto& peer) { return peer.received > peer.read; });
  edge->set_chat_unread(unread);
  ui_->main->set_host_chat_unread(unread);

  if (!support_config_.enabled) {
    const auto config = config_center_->GetAiLlmConfig();
    ConfigureLocalGeminiLive(config);
    support_ai_.Tick();
    if (ui_->host_ai_reply.valid() && ui_->host_ai_reply.wait_for(0s) == std::future_status::ready) {
      try {
        auto reply = ui_->host_ai_reply.get();
        ui_->host_ai_history.insert(ui_->host_ai_history.end(),
                                   std::make_move_iterator(reply.begin()),
                                   std::make_move_iterator(reply.end()));
      } catch (const std::exception&) {
        ui_->host_ai_history.push_back({"error", "The AI request failed.", {}});
      }
      while (ui_->host_ai_history.size() > 40) ui_->host_ai_history.erase(ui_->host_ai_history.begin());
    }
    const auto provider_key = config.api_keys.find(config.provider);
    edge->set_ai_available(provider_key != config.api_keys.end() && !provider_key->second.empty());
    edge->set_ai_sending(ui_->host_ai_reply.valid());
    if (edge->get_expanded() && edge->get_selected_tab() == 1) {
      std::vector<ui::SupportAiMessage> rows;
      rows.reserve(ui_->host_ai_history.size());
      for (const auto& message : ui_->host_ai_history)
        rows.push_back({UiText(message.role), UiText(message.content)});
      ui::UpdateModelRows(*ui_->host_ai_messages, std::move(rows));
    }
  } else {
    edge->set_ai_available(support_ai_.Available());
    edge->set_ai_technician_connected(HasActiveSession());
  }
  const auto ai = support_ai_.Get();
  if (ui_->ai_live_owner) {
    const auto owner = *ui_->ai_live_owner;
    const auto* stream = owner.empty() ? nullptr : FindStreamView(owner);
    const bool owner_visible = owner.empty()
        ? edge->window().is_visible() && edge->get_expanded() && edge->get_selected_tab() == 1
        : stream && stream->session == ui_->ai_live_stream.lock() && stream->Visible();
    if (!ai.live) {
      ui_->ai_live_error_owner = owner;
      ui_->ai_live_error_message = ai.error;
      StopLocalAiLive(owner);
    } else if (!owner_visible || ui_->main->get_approval_dialog_open() ||
               voice_audio_active_.load() || microphone_target_) {
      StopLocalAiLive(owner);
    }
  }
  const bool owns_live = ui_->ai_live_owner && ui_->ai_live_owner->empty();
  edge->set_ai_live_available(support_ai_.LiveAvailable());
  edge->set_ai_live(owns_live && ai.live);
  edge->set_ai_muted(owns_live && ai.muted);
  const bool show_live_error = ui_->ai_live_error_owner && ui_->ai_live_error_owner->empty();
  edge->set_ai_error(show_live_error ? UiText(ui_->ai_live_error_message)
      : support_config_.enabled ? UiText(ai.error) : slint::SharedString{});
  if (support_config_.enabled) {
    edge->set_ai_sending(ai.sending);
    if (edge->get_expanded() && edge->get_selected_tab() == 1) {
      std::vector<ui::SupportAiMessage> rows;
      rows.reserve(ai.messages.size());
      for (const auto& message : ai.messages) rows.push_back({UiText(message.role), UiText(message.text)});
      ui::UpdateModelRows(*ui_->support_ai_messages, std::move(rows));
    }
  }
}

void GuiApplication::SyncHostVoiceWindow() {
  const auto voice = HostVoice();
  if (voice.phase == VoiceStatus::Phase::idle) {
    if (ui_->host_voice_window) {
      (*ui_->host_voice_window)->hide();
      ui_->host_voice_window.reset();
    }
    return;
  }

  const bool created = !ui_->host_voice_window;
  if (created) {
    auto& prompt = ui_->host_voice_window.emplace(ui::HostVoiceWindow::create());
    ui_theme::Apply(prompt, config_center_->GetThemePreference());
    ConfigurePlatformUiFont(prompt);
    LocalizeVoice(prompt, localization_language_index_);
    prompt->on_accept_call([this] {
      if (ui_->ai_live_owner) StopLocalAiLive(*ui_->ai_live_owner);
      AcceptVoiceCall();
    });
    prompt->on_mute([this] { ToggleVoiceMute(); });
    const auto dismiss = [this] {
      if (ui_->host_voice_window) (*ui_->host_voice_window)->hide();
      EndVoiceCall();
    };
    prompt->on_end(dismiss);
    prompt->window().on_close_requested([dismiss] {
      dismiss();
      return slint::CloseRequestResponse::HideWindow;
    });
  }
  auto& prompt = *ui_->host_voice_window;
  prompt->set_phase(ToUiVoicePhase(voice.phase));
  prompt->set_muted(voice.muted);
  prompt->set_confirm_unmute(voice.confirm_unmute);
  prompt->set_peer(UiText(SessionDisplayName(voice.peer)));
  if (created) {
    prompt->show();
#if defined(__APPLE__)
    MacActivateWindow(prompt->window().appkit_view());
#elif defined(_WIN32)
    if (const HWND window = prompt->window().win32_hwnd()) {
      if (!SetForegroundWindow(window)) FlashWindow(window, FALSE);
    }
#endif
  }
}

void GuiApplication::SyncIncomingControllers() {
  if (!incoming_controllers_changed_.exchange(false)) return;
  std::vector<ui::ControllerEntry> controllers;
  {
    std::shared_lock lock(connection_status_mutex_);
    controllers.reserve(connection_status_.size());
    for (const auto& [id, status] : connection_status_) {
      if (status != MiniRtcConnectionConnected) continue;
      const auto host = controller_hosts_.find(id);
      const std::string name =
          host != controller_hosts_.end() && !host->second.DisplayName().empty()
              ? host->second.DisplayName() : id;
      controllers.push_back({UiText(id), UiText(name)});
    }
  }
  // Stable ordering and model identity preserve radio selection, hover and
  // scrolling while the 16 ms UI timer reconciles asynchronous peer events.
  std::sort(controllers.begin(), controllers.end(), [](const auto& a, const auto& b) {
    return std::string(a.remote_id) < std::string(b.remote_id);
  });
  std::vector<std::string> ids;
  ids.reserve(controllers.size());
  for (const auto& controller : controllers) ids.emplace_back(controller.remote_id);
  if (ids != ui_->controller_ids) ui_->main->set_confirming_disconnect(false);
  if (ids.empty()) ui_->main->set_controller_panel_open(false);
  ui_->controller_ids = std::move(ids);
  ui::UpdateModelRows(*ui_->controller_model, std::move(controllers));
  const int selected = server_window_state::ReconcileSelectedController(
      ui_->controller_ids, &selected_server_remote_id_);
  ui_->main->set_selected_controller(selected);
}

void GuiApplication::CancelFileTransfer(uint32_t file_id) {
  using Status = RemoteSession::FileTransferStatus;
  const auto found = ui_->transfer_notifications.find(file_id);
  if (found == ui_->transfer_notifications.end()) return;
  auto& info = found->second.info;
  if (info.receiving || (info.status != Status::Queued && info.status != Status::Sending))
    return;
  // DeskHub tasks waiting for a concurrency slot have no sender yet.
  for (auto& operation : ui_->batch_operations) {
    if (operation.file_id == file_id &&
        operation.state == SlintUi::BatchOperation::State::Queued) {
      operation.state = SlintUi::BatchOperation::State::Finished;
      info.status = Status::Cancelled;
      info.rate_bps = 0;
      return;
    }
  }
  if (transfers_.CancelSend(file_id)) {
    info.status = Status::Cancelling;
    info.rate_bps = 0;
  }
}

std::string GuiApplication::SessionDisplayName(const std::string& remote) {
  Thumbnail::RecentConnection device{};
  device.remote_id = remote;
  if (const auto props = FindRemoteSession(remote)) {
    device.remote_id = props->DeviceRecordId();
    std::lock_guard lock(props->remote_version_mutex_);
    device.remote_host_name = props->remote_display_name_.empty()
        ? props->remote_host_name_ : props->remote_display_name_;
  } else {
    std::shared_lock lock(connection_status_mutex_);
    if (const auto host = controller_hosts_.find(remote);
        host != controller_hosts_.end())
      device.remote_host_name = host->second.DisplayName();
  }
  if (device.remote_host_name.empty() || device.remote_host_name == "unknown") {
    for (const auto& [_, recent] : recent_connections_) {
      if (recent.remote_id == device.remote_id) {
        device.remote_host_name = recent.remote_host_name;
        break;
      }
    }
  }
  const auto name = settings_.RecentConnectionDisplayName(device);
  // Keep transport IDs out of the header while peer information is arriving.
  return name == device.remote_id ? std::string{} : name;
}

void GuiApplication::OpenFileManager(const std::string& remote, bool expand_tasks) {
  if (!transfers_.OpenBrowser(remote)) return;
  if (!transfers_.BrowserSupported(remote)) {
    // Host information from older clients omits the capability. Use their
    // existing file protocol and picker directly, without a directory RPC.
    const auto generation = transfers_.browser().Generation(remote);
    OpenFileDialog(std::string(localization::select_file[localization_language_index_]),
        [this, remote, generation](std::string path) {
          if (path.empty() || !transfers_.BrowserConnected(remote) ||
              transfers_.browser().Generation(remote) != generation) return;
          const auto props = FindRemoteSession(remote);
          transfers_.ProcessSelectedFile(path, props,
              props ? props->file_label_ : file_label_, remote);
        });
    return;
  }
  auto& browser = ui_->file_browsers[remote];
  if (browser && !browser->Tick()) browser.reset();
  if (!browser) {
    const bool controller = static_cast<bool>(FindRemoteSession(remote));
    browser = std::make_unique<FileBrowserWindow>(transfers_, remote, controller,
        localization_language_index_);
    browser->SetTheme(config_center_->GetThemePreference());
  }
  browser->SetPeerName(SessionDisplayName(remote));
  browser->Show(expand_tasks);
  ui_->next_transfer_sync = {};
  SyncFileTransferNotifications();
}

void GuiApplication::SyncClipboardNotification() {
  using Status = file_transfer::ReceiveStatus;
  const auto snapshot = clipboard_.NotificationSnapshot();
  const auto hide = [this] {
    if (ui_->clipboard_notification) (*ui_->clipboard_notification)->hide();
    ui_->clipboard_notification.reset();
    ui_->clipboard_notification_id = 0;
    ui_->clipboard_notification_display = 0;
  };
  if (!snapshot) { hide(); return; }
  const auto& progress = snapshot->transfer;
  const bool active = progress.status == Status::Receiving;
  const bool completed = progress.status == Status::Completed;
  const bool failed = progress.status == Status::Failed;
  using OfferError = Clipboard::FileOfferError;
  const bool unavailable = snapshot->offer_error != OfferError::NoError;
  const auto now = std::chrono::steady_clock::now();
  if (!active && now - snapshot->updated > (failed ? 6s : 3s)) {
    clipboard_.DismissNotification(snapshot->id); hide(); return;
  }
  if (ui_->clipboard_notification_id != snapshot->id) {
    hide();
    // Avoid flashing a progress window for tiny selections; they go straight
    // to the short completion confirmation on the receiving computer.
    if (active && now - snapshot->started < 250ms) return;
    ui_->clipboard_notification.emplace(ui::ClipboardFileNotification::create());
    ui_->clipboard_notification_id = snapshot->id;
    auto& component = *ui_->clipboard_notification;
    ui_theme::Apply(component, config_center_->GetThemePreference());
    RegisterFontAwesome(component->window());
    ConfigurePlatformUiFont(component);
    const auto action = [this, id = snapshot->id] {
      const auto current = clipboard_.NotificationSnapshot();
      if (!current || current->id != id) return;
      if (current->transfer.status == Status::Receiving) clipboard_.CancelFileReceive(id);
      else clipboard_.DismissNotification(id);
    };
    component->on_action_requested(action);
    component->window().on_close_requested([action] {
      action(); return slint::CloseRequestResponse::KeepWindowShown;
    });
    if (CanUseGlobalPointerPosition()) {
      float x = 0, y = 0;
      SDL_GetGlobalMouseState(&x, &y);
      const SDL_Point point{static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y))};
      ui_->clipboard_notification_display = SDL_GetDisplayForPoint(&point);
    }
  }
  auto& component = *ui_->clipboard_notification;
  const auto text = [this](const char* key) {
    return UiText(localization::Literal(key, localization_language_index_));
  };
  component->set_unavailable(unavailable);
  if (unavailable) {
    const bool fuse_error = snapshot->offer_error == OfferError::UnavailableRuntime ||
                            snapshot->offer_error == OfferError::MountFailed;
    component->set_heading(text("文件粘贴暂不可用"));
    component->set_detail(fuse_error ? text("请检查 FUSE 安装和挂载权限。")
                                     : text("剪贴板文件接收失败"));
    component->set_summary(text("可使用文件传输窗口发送文件。"));
  } else {
    component->set_heading(text(active ? "正在接收剪贴板文件" : completed ? "剪贴板文件接收完成"
                                  : failed ? "剪贴板文件接收失败" : "已取消文件接收"));
    component->set_detail(UiText(progress.name));
    auto count = localization::Literal("{0} / {1} 个文件", localization_language_index_);
    for (const auto& [key, value] : {std::pair{"{0}", std::to_string(progress.completed_files)},
                                    std::pair{"{1}", std::to_string(progress.files)}})
      if (const auto pos = count.find(key); pos != std::string::npos) count.replace(pos, 3, value);
    component->set_summary(UiText(count + " · " + FormatFileSize(progress.received) +
                                  " / " + FormatFileSize(progress.total)));
  }
  const float fraction = completed ? 1.0f : progress.total
      ? static_cast<float>(static_cast<double>(progress.received) / progress.total)
      : progress.files ? static_cast<float>(progress.completed_files) / progress.files : 0.0f;
  component->set_progress(std::clamp(fraction, 0.0f, 1.0f));
  component->set_active(active); component->set_completed(completed); component->set_failed(failed);
  component->set_action_label(active ? UiText(localization::cancel[localization_language_index_])
                                     : text("关闭"));
  SDL_Rect bounds{};
  if (!SDL_GetDisplayUsableBounds(ui_->clipboard_notification_display, &bounds)) {
    ui_->clipboard_notification_display = SDL_GetPrimaryDisplay();
    if (!SDL_GetDisplayUsableBounds(ui_->clipboard_notification_display, &bounds)) return;
  }
#if defined(__APPLE__)
  const float scale = 1;
#else
  const float scale = std::max(0.01f, SDL_GetDisplayContentScale(ui_->clipboard_notification_display));
#endif
  auto& window = component->window();
  const float width = std::min(344.0f, std::max(1.0f, bounds.w / scale - 32));
  const float window_scale = std::max(0.01f, window.scale_factor());
  const auto size = window.size();
  if (std::abs(size.width / window_scale - width) > 0.5f ||
      std::abs(size.height / window_scale - 112) > 0.5f)
    window.set_size(slint::LogicalSize({width, 112}));
  if (CanUseGlobalPointerPosition()) {
    const float x = bounds.x / scale + std::max(0.0f, bounds.w / scale - width - 16);
    const float y = bounds.y / scale + std::max(0.0f, bounds.h / scale - 128);
#if defined(__APPLE__)
    const auto position = window.position();
    if (std::abs(position.x / window_scale - x) > 0.5f ||
        std::abs(position.y / window_scale - y) > 0.5f)
      window.set_position(slint::LogicalPosition({x, y}));
#else
    const slint::PhysicalPosition target({static_cast<int32_t>(std::lround(x * scale)),
                                         static_cast<int32_t>(std::lround(y * scale))});
    const auto position = window.position();
    if (position.x != target.x || position.y != target.y) window.set_position(target);
#endif
  }
  if (window.is_visible() || !NativeWindowReady(window)) return;
#if _WIN32
  const auto configure = [&] {
    if (const HWND hwnd = window.win32_hwnd()) {
      SetWindowLongPtr(hwnd, GWL_EXSTYLE,
          (GetWindowLongPtr(hwnd, GWL_EXSTYLE) | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) & ~WS_EX_APPWINDOW);
      SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
          SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    }
  };
  configure();
#endif
#if defined(__APPLE__)
  ShowFileTransferNotification(window.appkit_view(), [&window] { window.show(); });
#else
  component->show();
#endif
#if _WIN32
  configure();
#endif
}

void GuiApplication::SyncFileTransferNotifications() {
  using Status = RemoteSession::FileTransferStatus;
  using namespace transfer_notification;
  const auto now = std::chrono::steady_clock::now();
  if (now < ui_->next_transfer_sync) return;
  ui_->next_transfer_sync = now + std::chrono::milliseconds(150);
  std::set<uint32_t> live;
  ui_->transfers_pending = false;
  for (auto& info : transfers_.TransferTasks()) {
    // Include hidden tasks and individual files within a batch.
    if (info.status != Status::Completed && info.status != Status::Failed &&
        info.status != Status::Cancelled) ui_->transfers_pending = true;
    if (info.parent_id || !info.notify_locally) continue;
    live.insert(info.file_id);
    ui_->transfer_notifications[info.file_id].info = std::move(info);
  }
  for (const auto& operation : ui_->batch_operations)
    if (operation.file_id && operation.state != SlintUi::BatchOperation::State::Finished)
      live.insert(operation.file_id);

  auto& ids = ui_->visible_transfer_ids;
  ids.clear();
  uint64_t bytes = 0, total = 0, rate = 0;
  size_t active = 0, failed = 0, cancelled = 0, done_files = 0, file_count = 0;
  ui_->transfer_details_peer.clear();
  std::erase_if(ui_->transfer_notifications, [&](const auto& item) {
    const auto& notification = item.second;
    return !live.count(item.first) && (notification.info.batch ||
        notification.presentation.dismissed || notification.presentation.result_seen);
  });
  for (auto& [id, notification] : ui_->transfer_notifications) {
    auto& info = notification.info;
    if (!live.count(id) && info.status != Status::Completed &&
        info.status != Status::Failed && info.status != Status::Cancelled)
      info.status = Status::Failed;
    const auto browser = ui_->file_browsers.find(info.remote_id);
    const bool in_browser = browser != ui_->file_browsers.end() && browser->second->PresentsTransfers();
    const bool presented = in_browser && browser->second->PresentsResult(id, info.status);
    if (!notification.presentation.ShowNotification(in_browser, presented)) continue;
    if (info.status == Status::Completed) {
      if (notification.completed_at == std::chrono::steady_clock::time_point{})
        notification.completed_at = now;
      if (now - notification.completed_at >= std::chrono::seconds(4)) {
        notification.presentation.dismissed = true;
        continue;
      }
    }
    ids.push_back(id);
    failed += info.batch ? std::max(size_t(info.status == Status::Failed), info.batch->failed)
                         : size_t(info.status == Status::Failed);
    cancelled += info.batch ? info.batch->cancelled : size_t(info.status == Status::Cancelled);
    if (info.status != Status::Failed && info.status != Status::Cancelled && info.status != Status::Completed)
      ++active;
    total += info.file_size;
    bytes += info.sent_bytes;
    rate += info.rate_bps;
    done_files += info.batch ? info.batch->completed : size_t(info.status == Status::Completed);
    file_count += info.batch ? info.batch->files : 1;
    if (ui_->transfer_details_peer.empty() && transfers_.BrowserSupported(info.remote_id) &&
        transfers_.BrowserConnected(info.remote_id))
      ui_->transfer_details_peer = info.remote_id;
  }
  if (ids.empty()) {
    if (ui_->transfer_window && (*ui_->transfer_window)->window().is_visible())
      (*ui_->transfer_window)->hide();
    ui_->transfer_display = 0;
    return;
  }
  const auto& first = ui_->transfer_notifications.at(ids.front()).info;
  if (!ui_->transfer_display) {
    const auto* view = FindStreamView(first.remote_id);
    const auto& anchor = view && view->Visible()
        ? view->window->window()
        : ui_->gallery_shown ? ui_->wall->window() : ui_->main->window();
    ui_->transfer_display = DisplayForSlintWindow(anchor);
  }
  SDL_Rect bounds{};
  if (!SDL_GetDisplayUsableBounds(ui_->transfer_display, &bounds)) {
    ui_->transfer_display = SDL_GetPrimaryDisplay();
    if (!SDL_GetDisplayUsableBounds(ui_->transfer_display, &bounds)) return;
  }
#if defined(__APPLE__)
  const float desktop_scale = 1;
#else
  const float desktop_scale = std::max(0.01f, SDL_GetDisplayContentScale(ui_->transfer_display));
#endif
  const float screen_x = bounds.x / desktop_scale;
  const float screen_y = bounds.y / desktop_scale;
  const float screen_width = bounds.w / desktop_scale;
  const bool clipboard_visible = ui_->clipboard_notification &&
      (*ui_->clipboard_notification)->window().is_visible() &&
      ui_->clipboard_notification_display == ui_->transfer_display;
  const float screen_height = bounds.h / desktop_scale - (clipboard_visible ? 122.0f : 0.0f);
  const auto layout = Fit(screen_width, screen_height);
  const bool created = !ui_->transfer_window;
  if (created) {
    ui_->transfer_window.emplace(ui::FileTransferNotification::create());
    auto& window = *ui_->transfer_window;
    ui_theme::Apply(window, config_center_->GetThemePreference());
    RegisterFontAwesome(window->window());
    const auto dismiss = [this] {
      for (const auto id : ui_->visible_transfer_ids)
        ui_->transfer_notifications.at(id).presentation.dismissed = true;
      (*ui_->transfer_window)->hide();
    };
    window->on_dismissed(dismiss);
    window->on_open_requested([this] {
      const auto peer = ui_->transfer_details_peer;
      if (!peer.empty()) OpenFileManager(peer, true);
    });
    window->on_cancel_requested([this] {
      if (ui_->visible_transfer_ids.size() == 1) CancelFileTransfer(ui_->visible_transfer_ids.front());
    });
    window->window().on_close_requested([dismiss] {
      dismiss();
      return slint::CloseRequestResponse::KeepWindowShown;
    });
  }
  auto& component = *ui_->transfer_window;
  const bool completed = !active && !failed && !cancelled;
  ui::FileTransferEntry entry;
  auto count = localization::Literal("{0} / {1} 个文件", localization_language_index_);
  for (const auto& [key, value] : {std::pair{"{0}", done_files}, std::pair{"{1}", file_count}})
    if (const auto pos = count.find(key); pos != std::string::npos) count.replace(pos, 3, std::to_string(value));
  entry.name = UiText(first.file_name + (ids.size() > 1 ? " +" + std::to_string(ids.size() - 1) : ""));
  auto status = ids.size() == 1 && first.status == Status::Queued
      ? std::string(localization::queued[localization_language_index_]) : count;
  if (failed) status += " · " + std::to_string(failed) + " " + localization::failed[localization_language_index_];
  if (cancelled) status += " · " + std::to_string(cancelled) + " " + localization::cancelled[localization_language_index_];
  entry.status = UiText(status);
  entry.progress = completed ? 1.f : total ? std::clamp(float(bytes) / total, 0.f, 1.f) : 0.f;
  entry.speed = UiText(FormatTransferRate(static_cast<uint32_t>(std::min<uint64_t>(rate, UINT32_MAX))));
  entry.size = UiText(FormatFileSize(bytes) + " / " + FormatFileSize(total));
  component->set_entry(entry);
  auto device = ids.size() == 1 ? first.remote_id : ui_->transfer_details_peer;
  if (!device.empty()) {
    const auto name = SessionDisplayName(device);
    if (!name.empty()) device = name;
  }
  component->set_remote_id(UiText(device));
  component->set_heading(UiText(localization::file_transfer_progress[localization_language_index_]));
  component->set_transferring(active > 0);
  component->set_completed(completed);
  component->set_failed(failed > 0);
  component->set_cancelled(cancelled && !active);
  component->set_can_open(!ui_->transfer_details_peer.empty());
  component->set_can_cancel(ids.size() == 1 && !first.batch && !first.receiving &&
      (first.status == Status::Queued || first.status == Status::Sending));
  component->set_cancel_text(UiText(localization::cancel[localization_language_index_]));
  auto& window = component->window();
  const auto size = window.size();
  const float scale = std::max(window.scale_factor(), 0.01f);
  if (created || std::abs(size.width / scale - layout.width) > 0.5f ||
      std::abs(size.height / scale - layout.height) > 0.5f) {
    window.set_size(slint::LogicalSize({layout.width, layout.height}));
  }
  const auto position = Place(layout, screen_x, screen_y, screen_width, screen_height, 0);
  if (CanUseGlobalPointerPosition()) {
    const auto current = window.position();
#if defined(__APPLE__)
    if (created || std::abs(current.x / scale - position.x) > 0.5f ||
        std::abs(current.y / scale - position.y) > 0.5f)
      window.set_position(slint::LogicalPosition({position.x, position.y}));
#else
    const auto x = static_cast<int32_t>(std::lround(position.x * desktop_scale));
    const auto y = static_cast<int32_t>(std::lround(position.y * desktop_scale));
    if (created || current.x != x || current.y != y)
      window.set_position(slint::PhysicalPosition({x, y}));
#endif
  }
  if (!window.is_visible()) {
    // Wait until native placement and focus restoration can be synchronous.
    if (!NativeWindowReady(window)) return;
#if _WIN32
    // Tool windows stay out of Alt-Tab and must not interrupt remote input.
    const auto configure = [&] {
      const HWND hwnd = window.win32_hwnd();
      if (!hwnd) return;
      SetWindowLongPtr(hwnd, GWL_EXSTYLE,
          (GetWindowLongPtr(hwnd, GWL_EXSTYLE) | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) & ~WS_EX_APPWINDOW);
      SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
          SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    };
    configure();
#endif
#if defined(__APPLE__)
    ShowFileTransferNotification(window.appkit_view(), [&window] { window.show(); });
#else
    component->show();
#endif
#if _WIN32
    configure();
#endif
  }

}

namespace {
int ServerIndex(const std::vector<SignalServer>& servers, const std::string& key) {
  for (size_t i = 0; i < servers.size(); ++i)
    if (servers[i].Key() == key) return static_cast<int>(i);
  return -1;
}

std::vector<SignalServer> ServerOptions(const ConfigCenter& config) {
  auto servers = config.SavedServers();
  servers.insert(servers.begin(), SignalServer{});
  const auto active = config.ActiveServer();
  if (ServerIndex(servers, active.Key()) < 0) servers.push_back(active);
  return servers;
}

auto ServerLabels(const std::vector<SignalServer>& servers, int language) {
  auto model = std::make_shared<slint::VectorModel<slint::SharedString>>();
  for (const auto& server : servers) {
    std::string label = server.Public() ? localization::server_public[language] : server.Key();
    if (!server.name.empty()) label = server.name + " · " + label;
    model->push_back(UiText(label));
  }
  return model;
}
}  // namespace

void GuiApplication::ResetServerDraft(bool gallery) {
  server_draft_dirty_[gallery] = false;
  draft_server_key_[gallery] = config_center_->ActiveServer().Key();
  server_drafts_[gallery] = ServerOptions(*config_center_);
  RefreshServerDraft(gallery, -1);
}

void GuiApplication::RefreshServerDraft(bool gallery, int index) {
  auto& window = ui_->Window(gallery);
  const auto& draft = server_drafts_[gallery];
  const int active = ServerIndex(draft, draft_server_key_[gallery]);
  window->set_server_options(ServerLabels(draft, localization_language_index_));
  window->set_server_active_index(active);
  SelectDraftServer(gallery, index < 0 ? active : index);
}

void GuiApplication::SelectDraftServer(bool gallery, int index) {
  if (index < 0 || index >= static_cast<int>(server_drafts_[gallery].size())) return;
  auto& window = ui_->Window(gallery);
  window->set_server_index(index);
  window->set_self_hosted_enabled(index > 0);
  EditDraftServer(gallery, index);
}

void GuiApplication::EditDraftServer(bool gallery, int index) {
  auto& window = ui_->Window(gallery);
  const auto& draft = server_drafts_[gallery];
  if (index < -1 || index >= static_cast<int>(draft.size())) return;
  const auto server = index < 0 ? SignalServer{} : draft[index];
  window->set_server_edit_index(index);
  window->set_server_nickname(UiText(server.name));
  window->set_server_host(UiText(server.host));
  window->set_server_port(server.port ? UiText(std::to_string(server.port)) : slint::SharedString{});
  window->set_self_host_settings_error("");
}

bool GuiApplication::ValidateSelfHostedSettingsFromUi(bool gallery) {
  auto& window = ui_->Window(gallery);
  auto& draft = server_drafts_[gallery];
  const int index = window->get_server_edit_index();
  auto parsed = SignalServer::Parse(std::string(window->get_server_host()),
      ParsePort(window->get_server_port()).value_or(0), std::string(window->get_server_nickname()));
  if (!parsed || index < -1 || index == 0 || index >= static_cast<int>(draft.size())) {
    window->set_self_host_settings_error(UiText(
        localization::self_hosted_address_invalid[localization_language_index_]));
    return false;
  }
  const int duplicate = ServerIndex(draft, parsed->Key());
  if (duplicate >= 0 && duplicate != index) {
    EditDraftServer(gallery, duplicate);
    return false;
  }
  // Editing the active address keeps the previous shortcut until a successful
  // switch. Adding a bookmark never changes the outer selection.
  if (index < 0 || (index == window->get_server_active_index() && duplicate < 0))
    draft.push_back(*parsed);
  else draft[index] = *parsed;
  server_draft_dirty_[gallery] = true;
  RefreshServerDraft(gallery, window->get_server_index());
  return true;
}

void GuiApplication::SyncServerControls() {
  const auto language = localization_language_index_;
  const auto& change = server_switch_;
  std::string notice;
  switch (change.state) {
    case SwitchState::Idle: break;
    case SwitchState::Connecting: notice = localization::server_connecting[language]; break;
    case SwitchState::Confirm: notice = localization::server_legacy[language]; break;
    case SwitchState::Rejected:
      notice = localization::identity_rejected[language];
      if (!change.target.Public()) notice += "\n" + std::string(localization::confirm_register_device[language]);
      break;
    case SwitchState::Tls: notice = localization::server_tls[language]; break;
    case SwitchState::Busy: notice = localization::server_busy[language]; break;
    case SwitchState::Recovery: notice = localization::server_recovery[language]; break;
    case SwitchState::Storage: notice = localization::self_hosted_save_failed[language]; break;
    case SwitchState::Failed: notice = localization::server_switch_failed[language]; break;
  }
  if (!notice.empty()) {
    notice += "\n";
    if (!change.target.name.empty()) notice += change.target.name + " · ";
    notice += change.target.Public() ? localization::server_public[language] : change.target.Key();
    if (!change.expected_id.empty()) notice += "\nID " + change.expected_id;
  }
  for (const auto& window : {ui_->main, ui_->wall}) {
    window->set_server_switching(server_switching_);
    window->set_server_notice(UiText(notice));
    window->set_server_confirm(change.state == SwitchState::Confirm);
    window->set_server_rejected(change.state == SwitchState::Rejected && !change.target.Public());
  }
}

bool GuiApplication::SaveSettingsFromUi(bool gallery_window) {
  auto& window = ui_->Window(gallery_window);
  const auto& draft = server_drafts_[gallery_window];
  const int index = window->get_server_index();
  if (index < 0 || index >= static_cast<int>(draft.size())) return false;
  const auto target = draft[index];
  const bool switching = target.Key() != config_center_->ActiveServer().Key();
  if (server_switching_ || draft_server_key_[gallery_window] != config_center_->ActiveServer().Key() ||
      ((switching || server_draft_dirty_[gallery_window]) && ui_->Window(!gallery_window)->get_settings_open()) ||
      (switching && (ServerBusy() || (!managed_host_frontend_ && settings_.HasPendingPasswordChange())))) {
    window->set_settings_save_error(UiText(localization::server_busy[localization_language_index_]));
    return false;
  }
#if _WIN32
  if (ui_->Window(gallery_window)->get_receive_folder_pending() || host_proxy_save_request_) return false;
  const auto previous_host_config = config_center_->ExportSharedHostConfig();
#endif
  const auto previous_route = GetSignalingRoute(*config_center_);
  const bool previous_roughtime = config_center_->IsRoughtimeEnabled();
  const bool saved = PersistSettingsFromUi(gallery_window);
#ifdef _WIN32
  const bool network_changed = previous_route.second != config_center_->GetProxySettings() ||
                               previous_roughtime != config_center_->IsRoughtimeEnabled();
  if (!saved && network_changed)
    config_center_->RestoreNetworkFromHostConfig(previous_host_config);
  if (saved && managed_host_frontend_ && network_changed &&
      !pending_local_config_.is_null()) {
    previous_host_proxy_ = previous_host_config;
    host_proxy_save_request_ = pending_local_config_.at("request").get<uint64_t>();
    host_proxy_save_gallery_ = gallery_window;
    host_proxy_draft_version_ = ui_->Window(gallery_window)->get_proxy_draft_version();
    ui_->main->set_host_proxy_save_pending(true);
    ui_->Window(true)->set_host_proxy_save_pending(true);
    return false;
  }
#endif
  const bool route_changed = previous_route != GetSignalingRoute(*config_center_);
  auto& other = ui_->Window(!gallery_window);
  if (other->get_roughtime_enabled() == previous_roughtime)
    other->set_roughtime_enabled(config_center_->IsRoughtimeEnabled());
  const auto current_proxy = config_center_->GetProxySettings();
  const auto& old = previous_route.second;
  if (old != current_proxy && other->get_proxy_mode_index() == static_cast<int>(old.mode) &&
      std::string(other->get_signaling_proxy()) == old.url &&
      std::string(other->get_proxy_username()) == old.username && other->get_proxy_password().empty()) {
    other->set_proxy_mode_index(static_cast<int>(current_proxy.mode));
    other->set_legacy_proxy_available(current_proxy.mode == ProxyMode::SignalingOnly);
    other->set_signaling_proxy(UiText(current_proxy.url));
    other->set_proxy_username(UiText(current_proxy.username));
    other->set_proxy_has_password(!current_proxy.credential.empty());
  }
  // Individual settings are committed separately. Even if a later setter
  // fails, the saved endpoint and preview preference already apply.
  if (saved || route_changed || ui_->main->get_ip_direct_enabled() != config_center_->IsIpDirectEnabled())
    ApplySettingsFromConfig(route_changed);
  else settings_.ApplyPreviewPreference();
  if (saved) {
    ResetSettingsUi(gallery_window);
    if (switching) SwitchServer(target);
    ui_->gallery_synced = {};
  }
  return saved;
}

#ifdef _WIN32
void GuiApplication::FinishHostProxySave(uint64_t request, bool accepted) {
  // TickLocalHost has matched the reply to the latest outgoing snapshot.
  // That snapshot may also include preferences saved while the host was reconnecting.
  if (!host_proxy_save_request_ || request < host_proxy_save_request_) return;
  host_proxy_save_request_ = 0;
  ui_->main->set_host_proxy_save_pending(false);
  ui_->Window(true)->set_host_proxy_save_pending(false);
  auto& window = ui_->Window(host_proxy_save_gallery_);
  if (accepted) {
    const auto target = server_drafts_[host_proxy_save_gallery_].at(window->get_server_index());
    ApplySettingsFromConfig(true);
    if (target.Key() != config_center_->ActiveServer().Key()) SwitchServer(target);
    if (window->get_proxy_draft_version() == host_proxy_draft_version_) {
      ResetSettingsUi(host_proxy_save_gallery_);
      window->set_settings_open(false);
      window->set_self_host_settings_open(false);
    }
    ui_->gallery_synced = {};
  } else {
    if (!config_center_->RestoreNetworkFromHostConfig(previous_host_proxy_))
      LOG_ERROR("Could not restore the previous host network configuration");
    window->set_settings_save_error(UiText(localization::Literal("保存失败，请重试", localization_language_index_)));
  }
  previous_host_proxy_.clear();
}
#endif

void GuiApplication::StopIdConnections() {
  // Never close or recreate the LAN manager, its sessions, or the local host
  // IPC proxy. The Windows SYSTEM process closes its own network peer.
  if (!managed_host_frontend_) CloseConnectionPeer();
  else announcements_.Reset();
#ifdef _WIN32
  local_reconnect_deadline_ = 0;
  local_reconnect_on_attach_ = false;
#endif
  pending_reconnects_.clear();
  reconnect_errors_.clear();
  need_to_rejoin_ = false;
  {
    std::lock_guard lock(pending_presence_probe_mutex_);
    pending_presence_probe_ = pending_presence_result_ready_ = pending_presence_online_ = false;
    pending_presence_remote_id_.clear();
    pending_presence_password_.clear();
    pending_presence_remember_password_ = false;
  }
  {
    std::lock_guard lock(password_change_mutex_);
    // The ID password journal remains on disk for recovery when ID is restored.
    password_change_pending_ = password_change_result_ready_ = false;
    credential_recovery_in_progress_ = credential_recovery_attempt_pending_ = false;
    credential_recovery_action_ = CredentialRecoveryAction::Idle;
    pending_password_change_request_id_.clear();
    pending_local_password_.clear();
  }
  if (connection_dialog_target_.rfind("lan/", 0) != 0) {
    connection_dialog_target_.clear();
    show_connection_status_window_ = false;
  }
  RetryFailedIdPeerCloses();
  // The unattended host owns incoming controllers only.
  if (!ui_) return;
  std::vector<std::string> viewers;
  {
    std::shared_lock lock(remote_sessions_mutex_);
    for (const auto& [id, session] : remote_sessions_)
      if (!session->lan_session_) viewers.push_back(id);
  }
  for (const auto& id : viewers) DisconnectSession(id);
}

bool GuiApplication::CanChangeIpOnlyPolicy() const {
#if defined(__OHOS__)
  return false;
#elif defined(_WIN32)
  if (managed_host_frontend_)
    return local_host_ && local_host_->Connected() && host_ip_policy_.Ready() &&
           local_host_status_.values.contains("ip_direct_enabled");
  if (shared_identity_ && shared_identity_->OwnsRegistration()) return true;
  // A separate persistent installation cannot be controlled from a portable
  // or alternate frontend. Do not claim that a per-user switch stopped it.
  bool enabled = false;
  return QueryUnattendedEnabled(enabled) && !enabled &&
      !SharedHostIdentity::Configured() && !IsSharedIdentityServiceConfigured();
#elif defined(__linux__)
  return !HeadlessConsole::Instance().active() && !std::getenv("CROSSDESK_HEADLESS_ACTIVE");
#else
  return true;
#endif
}

bool GuiApplication::SaveNetworkAccess(bool enable_ip, bool only) {
  const bool previous_only = config_center_->IsIpDirectOnly();
  if (only == previous_only && enable_ip == config_center_->IsIpDirectEnabled()) return true;
  if (only != previous_only && !CanChangeIpOnlyPolicy()) return false;
#ifdef _WIN32
  if (managed_host_frontend_) {
    if (!CanChangeIpOnlyPolicy() || (enable_ip && !PrepareUnattendedLan())) return false;
    const auto request = host_ip_policy_.Begin(only, enable_ip);
    if (!request) return false;
    if (!SendLocalHostCommand({{"op", "ip_policy"}, {"request", *request},
                               {"only", only}, {"enable_ip", enable_ip}})) {
      host_ip_policy_.Reject(*request);
      return false;
    }
    reconcile_host_lan_policy_ = true;
    host_ip_policy_deadline_ = GetTickCount64() + 15000;
    return true;
  }
#endif
  if (config_center_->SetNetworkAccess(enable_ip, only) != 0) return false;
  if (only && !previous_only) StopIdConnections();
  return true;
}

void GuiApplication::SyncIpOnlyPolicyUi() {
  const bool id_blocked = !IdConnectionsAllowed();
  bool confirmed_only = IdConnectionsStopped();
  bool cleanup_failed = IdPeerCleanupFailed();
  bool host_unconfirmed = false;
#ifdef _WIN32
  if (managed_host_frontend_) {
    const bool attached = local_host_ && local_host_->Connected();
    confirmed_only &= attached && host_ip_policy_.ConfirmedOnly();
    host_unconfirmed = id_blocked && (!attached || !host_ip_policy_.HasReport());
    cleanup_failed |= attached && local_host_status_.values.value("ip_cleanup_failed", false);
  } else if (id_blocked) {
    // The existence of an independently configured host is not evidence it
    // applied this profile's policy (e.g. when launching a portable copy).
    const auto now = GetTickCount64();
    if (now >= next_ip_only_conflict_check_) {
      ip_only_conflict_ = !CanChangeIpOnlyPolicy();
      next_ip_only_conflict_check_ = now + 2000;
    }
    host_unconfirmed = ip_only_conflict_;
    confirmed_only &= !host_unconfirmed;
  }
#endif
  auto& main = ui_->main;
  if (main->get_id_connections_blocked() != id_blocked) {
    main->set_id_connections_blocked(id_blocked);
    main->invoke_set_connection_mode(id_blocked || config_center_->GetConnectionMode() ==
                                                    ConfigCenter::CONNECTION_MODE::DIRECT_IP);
  }
  ui_->wall->set_id_connections_blocked(id_blocked);
  for (const auto& window : {ui_->main, ui_->wall}) {
    const int saved = config_center_->IsIpDirectOnly() ? 1 : config_center_->IsIpDirectEnabled() ? 2 : 0;
    if (saved != window->get_network_mode_saved()) {
      // A reply can arrive after settings were reopened or in the other
      // window. Never turn a stale draft into an implicit restore-ID action.
      window->set_network_mode_saved(saved);
      window->set_network_mode_index(saved);
    }
#ifdef _WIN32
    if (managed_host_frontend_) {
      const bool ready = CanChangeIpOnlyPolicy();
      window->set_can_change_ip_only(ready);
      window->set_network_mode_editable(ready);
    }
#endif
    window->set_ip_only_status(id_blocked && (cleanup_failed || !confirmed_only)
        ? UiText((cleanup_failed ? localization::ip_only_apply_failed : host_unconfirmed
        ? localization::ip_only_host_unconfirmed : localization::ip_only_applying)
            [localization_language_index_]) : slint::SharedString{});
  }
}

bool GuiApplication::PersistSettingsFromUi(bool gallery_window) {
#ifdef _WIN32
  // A later setter can fail after earlier values were persisted. Reconcile
  // with the host on the next status even when no config request was sent.
  if (managed_host_frontend_)
    local_host_status_.config_dirty = local_host_status_.identity_dirty = true;
#endif
  auto& main = ui_->Window(gallery_window);
  main->set_settings_save_error("");
  const bool ip_only = main->get_ip_only_draft();
  const bool saved_ip_only = config_center_->IsIpDirectOnly();
  const bool change_ip_only = ip_only != saved_ip_only;
  if (change_ip_only && !CanChangeIpOnlyPolicy()) {
    main->set_settings_save_error(UiText(localization::ip_only_unavailable[localization_language_index_]));
    return false;
  }
  if (main->get_trusted_devices_only() && !trusted_devices_) {
    main->set_settings_save_error(UiText(localization::Literal(
        "无法读取设备身份或可信列表，请修复后再启用。", localization_language_index_)));
    return false;
  }
  const auto previous_proxy = config_center_->GetProxySettings();
  ProxySettings proxy;
  proxy.mode = static_cast<ProxyMode>(main->get_proxy_mode_index());
  const std::string address(main->get_signaling_proxy());
  auto url = proxy.mode == ProxyMode::System ? FixedSystemProxy() :
      proxy.mode == ProxyMode::SignalingOnly ? ConfigCenter::NormalizeSignalingProxy(address) :
      ConfigCenter::NormalizeNetworkProxy(proxy.mode == ProxyMode::Off ? "" : address);
  if (!url || (proxy.mode != ProxyMode::Off && url->empty())) {
    main->set_settings_tab(0);
    main->set_settings_save_error(UiText((proxy.mode == ProxyMode::System ? localization::proxy_system_missing :
        localization::network_proxy_invalid)[localization_language_index_]));
    return false;
  }
  proxy.url = *url;
  std::optional<std::string> new_password;
  if (proxy.mode == ProxyMode::Manual) {
    proxy.username = std::string(main->get_proxy_username());
    const auto entered = std::string(main->get_proxy_password());
    if (proxy.url == previous_proxy.url && proxy.username == previous_proxy.username)
      proxy.credential = previous_proxy.credential;
    if (!entered.empty() || (!proxy.username.empty() && proxy.credential.empty())) new_password = entered;
  }
  const bool proxy_changed = new_password.has_value() || proxy != previous_proxy;
  if (proxy_changed || main->get_roughtime_enabled() != config_center_->IsRoughtimeEnabled()) {
#ifdef _WIN32
    if (managed_host_frontend_ && (!local_host_ || !local_host_->Connected() || !pending_local_config_.is_null())) {
      main->set_settings_save_error(UiText(localization::proxy_host_pending[localization_language_index_]));
      return false;
    }
#endif
    std::lock_guard lock(password_change_mutex_);
    if (HasActiveSession() || password_change_pending_ || credential_recovery_in_progress_) {
      main->set_settings_save_error(UiText(localization::console_settings_busy[localization_language_index_]));
      return false;
    }
  }
  const auto& servers = server_drafts_[gallery_window];
  if (change_ip_only && (proxy_changed || servers.at(main->get_server_index()).Key() !=
                                         config_center_->ActiveServer().Key())) {
    main->set_settings_save_error(UiText(localization::ip_only_save_separately[localization_language_index_]));
    return false;
  }
  const auto wall_settings = gallery::StreamSettings::FromIndices(
      main->get_gallery_resolution_draft(), main->get_gallery_frame_rate_draft(),
      main->get_gallery_bandwidth_draft());
  const bool wall_changed = wall_settings &&
      (wall_settings->resolution != ui_->gallery.stream_settings.resolution ||
       wall_settings->frame_rate != ui_->gallery.stream_settings.frame_rate ||
       wall_settings->bandwidth_mbps != ui_->gallery.stream_settings.bandwidth_mbps);
  const auto shared_wall_path = std::filesystem::path(cache_path_) / "deskhub.json";
  gallery::Workspace previous_wall;
  const bool wall_readable = !wall_changed || previous_wall.Load(shared_wall_path);
  auto updated_wall = previous_wall;
  if (wall_settings) updated_wall.stream_settings = *wall_settings;
  // Persist the draft first, but leave live sessions unchanged until the
  // common save succeeds. Restore the previous wall file if it fails.
  if (!wall_settings || (wall_changed && (!wall_readable || !updated_wall.Save(shared_wall_path)))) {
    main->set_gallery_settings_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    main->set_settings_tab(1);
    return false;
  }
  if (server_draft_dirty_[gallery_window]) {
    if (!config_center_->SaveServers({servers.begin() + 1, servers.end()})) {
      if (wall_changed) previous_wall.Save(shared_wall_path);
      main->set_settings_save_error(UiText(localization::self_hosted_save_failed[localization_language_index_]));
      return false;
    }
  }
  if (proxy_changed && config_center_->SetProxySettings(proxy, new_password) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  const auto keep_awake = static_cast<KeepAwakeMode>(main->get_keep_awake_index());
  if (config_center_->SetKeepAwakeMode(keep_awake) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (config_center_->SetLockOnDisconnect(main->get_lock_on_disconnect_enabled()) != 0) {
    if (wall_changed && !previous_wall.Save(shared_wall_path))
      LOG_ERROR("Failed to restore DeskHub settings after lock preference save failure");
    main->set_settings_save_error(UiText(
        localization::Literal("无法保存断开后锁屏设置，请重试。", localization_language_index_)));
    return false;
  }
#endif
  if (config_center_->SetPrivacyLocalUnlock(main->get_privacy_local_unlock_allowed()) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(
        localization::Literal("无法保存隐私屏解锁设置，请重试。", localization_language_index_)));
    return false;
  }
#ifdef __APPLE__
  if (config_center_->SetAutoVirtualDisplay(main->get_auto_virtual_display()) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  const bool immersive = main->get_immersive_fullscreen();
  if (immersive != config_center_->IsMacosImmersiveFullscreenEnabled()) {
    if (config_center_->SetMacosImmersiveFullscreen(immersive) != 0) {
      if (wall_changed) previous_wall.Save(shared_wall_path);
      main->set_settings_save_error(UiText(localization::Literal("保存失败，请重试", localization_language_index_)));
      return false;
    }
    SetMacStreamImmersiveFullscreen(immersive);
    ui_->Window(!gallery_window)->set_immersive_fullscreen(immersive);
  }
#endif
  if (!SaveClipboardSyncSetting(main->get_clipboard_sync_enabled())) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
#if defined(_WIN32) || defined(__APPLE__)
  const int mode_index = main->get_privacy_mode_index();
  const auto& modes = kPrivacyScreenModes;
  if (mode_index < 0 || mode_index >= static_cast<int>(std::size(modes)) ||
      config_center_->SetPrivacyScreenMode(modes[mode_index]) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
#endif
  if (config_center_->SetDesktopRealtimeRateControl(main->get_desktop_realtime_rate_control()) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(localization::Literal(
        "保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (config_center_->SetPauseVideoWhenMinimized(main->get_pause_video_when_minimized()) != 0) {
    if (wall_changed && !previous_wall.Save(shared_wall_path))
      LOG_ERROR("Failed to restore DeskHub settings after video pause preference save failure");
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  try {
    const bool listen_all = main->get_lan_listen_all_draft();
    if (LanAvailable() && main->get_ip_direct_enabled_draft()) {
      lan_->SetListenAll(listen_all);
    } else if (lan_) {
      // Persist the preference without rebinding a disabled/stopping listener.
      if (listen_all != lan_->identity().listen_all())
        lan_->identity().SaveListenerMode(listen_all, {});
    } else if (listen_all != main->get_lan_listen_all()) {
      // Do not open/create an inactive identity when this preference is unchanged.
      lan::Identity identity(LanDirectory());
      identity.Load();
      if (listen_all != identity.listen_all())
        identity.SaveListenerMode(listen_all, {});
    }
  } catch (const std::exception& error) {
    if (wall_changed && !previous_wall.Save(shared_wall_path))
      LOG_ERROR("Failed to restore DeskHub settings after listener settings failure");
    main->set_settings_tab(0);
    main->set_settings_save_error(
        main->global<ui::LanStrings>().invoke_error_message(UiText(error.what())));
    return false;
  }
  language_button_value_ =
      std::clamp(main->get_language_index(), 0, localization::kSystemLanguage);
  video_encode_format_button_value_ = std::clamp(
      main->get_codec_index(), 0, static_cast<int>(ConfigCenter::kVideoEncodeFormats.size()) - 1);
  enable_self_hosted_ = config_center_->IsSelfHosted();
#if !defined(__OHOS__)
  enable_autostart_ = main->get_autostart_enabled();
#endif
  enable_daemon_ = main->get_daemon_enabled();

  localization_language_ =
      static_cast<ConfigCenter::LANGUAGE>(language_button_value_);
  localization_language_index_ = localization::detail::ClampLanguageIndex(language_button_value_);
  const int term_choice = main->get_terminal_engine_index();
  const std::string chosen_terminal =
      term_choice == 1 ? "ghostty_vt"
                       : (term_choice == 2 ? "ghostty" : "builtin");
  config_center_->SetDefaultTerminal(chosen_terminal);
  for (auto& [_, view] : ui_->streams) {
    for (const auto& tab : view.terminal_tabs) {
      if (tab && tab->session) {
        tab->session->SetUseGhosttyVt(chosen_terminal == "ghostty_vt");
      }
    }
    SyncStreamToolsState(view);
  }
  config_center_->SetLanguage(localization_language_);
  SyncPrivacyScreenSettings();
  if (config_center_->SetVideoEncodeFormat(
          ConfigCenter::kVideoEncodeFormats[video_encode_format_button_value_]) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (config_center_->SetForceRelay(main->get_force_relay_enabled()) != 0 ||
      config_center_->SetRoughtimeEnabled(main->get_roughtime_enabled()) != 0) {
    if (wall_changed) previous_wall.Save(shared_wall_path);
    main->set_settings_save_error(UiText(localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  main->set_force_relay_enabled(config_center_->IsForceRelay());
  if (config_center_->SetTrustedDevicesOnly(main->get_trusted_devices_only()) != 0) {
    main->set_settings_save_error(UiText(localization::Literal(
        "无法保存可信设备设置，请重试。", localization_language_index_)));
    return false;
  }
  TickControllerTrust();
  if (!SaveNetworkAccess(main->get_ip_direct_enabled_draft(), ip_only)) {
    main->set_settings_save_error(UiText(localization::ip_only_save_failed[localization_language_index_]));
    return false;
  }
#if !defined(__OHOS__)
#ifdef _WIN32
  std::string autostart_error;
  const bool autostart_saved = SetGuiAutostart(enable_autostart_, autostart_error);
#else
  const bool autostart_saved = config_center_->SetAutostart(enable_autostart_) == 0;
#endif
  if (!autostart_saved) {
    enable_autostart_ = config_center_->IsEnableAutostart();
    main->set_autostart_enabled(enable_autostart_);
#ifdef _WIN32
    const auto& translated = localization::Literal(autostart_error, localization_language_index_);
    main->set_settings_save_error(UiText(translated.empty() ? autostart_error : translated));
#else
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
#endif
    return false;
  }
#endif
  if (config_center_->SetDaemon(enable_daemon_) != 0) {
    enable_daemon_ = config_center_->IsEnableDaemon();
    main->set_daemon_enabled(enable_daemon_);
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (config_center_->SetSaveRemotePreviews(main->get_save_remote_previews()) != 0) {
    LOG_ERROR("Failed to save remote preview preference");
  }
  reload_recent_connections_ = true;
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  if (main->get_mute_local_audio_available() &&
      config_center_->SetMuteLocalAudio(main->get_mute_local_audio()) != 0) {
    main->set_settings_save_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (config_center_->SetPrivacyScreen(main->get_privacy_on_connect_enabled()) !=
      0) {
    main->set_privacy_on_connect_enabled(
        config_center_->IsEnablePrivacyScreen());
  }
#endif

  if (main->get_local_display_name_edited() &&
      !settings_.SetLocalDisplayName(std::string(main->get_local_display_name_draft()))) {
    main->set_settings_save_error("Could not save your display name. Try again.");
    return false;
  }
  ui_->main->set_support_display_name(UiText(settings_.ConfiguredDisplayName()));

  const std::string path(main->get_file_save_path());
  std::memset(file_transfer_save_path_buf_, 0,
              sizeof(file_transfer_save_path_buf_));
  std::strncpy(file_transfer_save_path_buf_, path.c_str(),
               sizeof(file_transfer_save_path_buf_) - 1);
  config_center_->SetFileTransferSavePath(path);

  if (wall_changed) {
    ui_->gallery.stream_settings = *wall_settings;
    std::shared_lock lock(remote_sessions_mutex_);
    for (const auto& [_, props] : remote_sessions_)
      if (props && !props->closing_ && props->wall_managed_)
        props->preview_needs_sync_ = true;
    ui_->gallery_synced = {};
  }
  const bool approval_setting =
      support_config_.enabled ? true : main->get_require_host_approval();
  if (config_center_->SetRequireHostApproval(approval_setting) != 0 ||
      config_center_->SetSupportCallHomeUrl(
          Trim(std::string(main->get_support_call_home_url()))) != 0 ||
      config_center_->SetSupportCallHomeToken(
          Trim(std::string(main->get_support_call_home_token()))) != 0) {
    main->set_settings_save_error(UiText(localization::Literal(
        "保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (ui_->wall->get_support_queue_open()) PollSupportQueue(true);
  TickControllerTrust();
  if (!PublishSharedIdentity(true)) {
    main->set_settings_save_error(UiText(localization::Literal(
        "保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (config_center_->SetUseRemoteCursor(main->get_use_remote_cursor()) != 0) {
    main->set_settings_save_error(UiText(localization::Literal(
        "保存失败，请重试", localization_language_index_)));
    return false;
  }
  const auto previous_backend = config_center_->GetSlintBackend();
  const auto backend = static_cast<SlintBackendPreference>(main->get_slint_backend_index());
  if (config_center_->SetSlintBackend(backend) != 0) {
    main->set_settings_save_error(UiText(localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  auto& other_window = ui_->Window(!gallery_window);
  if (other_window->get_slint_backend_index() == static_cast<int>(previous_backend))
    other_window->set_slint_backend_index(static_cast<int>(backend));
  const auto previous_theme = config_center_->GetThemePreference();
  const auto theme = static_cast<ThemePreference>(main->get_theme_index());
  if (config_center_->SetThemePreference(theme) != 0) {
    main->set_settings_save_error(UiText(localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  if (other_window->get_theme_index() == static_cast<int>(previous_theme))
    other_window->set_theme_index(static_cast<int>(theme));
  if (theme != previous_theme) ApplyWindowThemes();
#ifdef _WIN32
  const bool all_outputs = main->get_capture_all_audio_outputs();
  if (main->get_capture_all_audio_outputs_available() &&
      all_outputs != config_center_->IsCaptureAllAudioOutputsEnabled()) {
    if (config_center_->SetCaptureAllAudioOutputs(all_outputs) != 0) {
      main->set_settings_save_error(UiText(
          localization::Literal("保存失败，请重试", localization_language_index_)));
      return false;
    }
    // A second open settings window must not restore the previous capture scope.
    other_window->set_capture_all_audio_outputs(all_outputs);
  }
#endif
#if CROSSDESK_HAS_UPDATER
  if (main->get_auto_download_updates_supported()) {
    const bool download = main->get_auto_download_updates();
    const bool install = main->get_auto_install_updates_supported() && main->get_auto_install_updates();
    if (config_center_->SetUpdatePreferences(download, install) != 0) {
      main->set_settings_save_error(UiText(
          localization::Literal("保存失败，请重试", localization_language_index_)));
      return false;
    }
    other_window->set_auto_download_updates(download);
    other_window->set_auto_install_updates(install);
  }
#endif
  return true;
}

void GuiApplication::LoadHistoryWorkspace() {
  ui_->gallery = {};
  ui_->gallery_path = settings_.HistoryDirectory() / "deskhub.json";
  if (!ui_->gallery.Load(ui_->gallery_path))
    LOG_WARN("Could not load DeskHub workspace; original file retained");
  gallery::Workspace shared;
  if (shared.Load(std::filesystem::path(cache_path_) / "deskhub.json"))
    ui_->gallery.stream_settings = shared.stream_settings;
}

void GuiApplication::ApplySettingsFromConfig(bool reconnect) {
  const bool changed_history = settings_.SelectHistoryServer();
  settings_.ApplyPreviewPreference();
  if (changed_history) {
    if (ui_) ReleaseControl();
    CloseAllRemoteSessions();
    ReloadRecentConnections();
    device_presence_cache_.SetSignalConnected(false);
    gallery_presence_ids_.clear();
    {
      std::lock_guard lock(pending_presence_probe_mutex_);
      pending_presence_probe_ = false;
      pending_presence_result_ready_ = false;
      pending_presence_remote_id_.clear();
      pending_presence_password_.clear();
      pending_presence_remember_password_ = false;
    }
    connection_dialog_target_.clear();
    show_connection_status_window_ = false;
    if (ui_) {
      ui_->recent_group_filter.reset();
      ui_->recent_preview_images.clear();
      ui_->recent_model_signature.clear();
      ui_->recent_model->set_vector({});
      ui_->gallery_previews.clear();
      ui_->gallery_pending_previews.clear();
      ui_->gallery_ids.clear();
      ui_->gallery_focus.clear();
      ui_->gallery_auth_id.clear();
      ui_->gallery_requested_auth.clear();
      ui_->batch_operations.clear();
      ui_->gallery_hidden_active_ids.clear();
      ui_->gallery_recent_model->set_vector({});
      ui_->gallery_network_model->set_vector({});
      ui_->gallery_model->set_vector({});
      ui_->gallery_selected_model->set_vector({});
      ui_->wall->set_gallery_group_index(0);
      ui_->wall->invoke_reset_gallery_transient();
      for (const auto& window : {ui_->main, ui_->wall})
        window->invoke_reset_history_view();
      LoadHistoryWorkspace();
      ui_->gallery_synced = {};
      SyncMainWindow();
    }
  }
  language_button_value_ = static_cast<int>(config_center_->GetLanguage());
  localization_language_index_ = localization::detail::ClampLanguageIndex(language_button_value_);
  localization_language_ = config_center_->GetLanguage();
  video_encode_format_button_value_ = config_center_->GetVideoEncodeFormatIndex();
  enable_self_hosted_ = config_center_->IsSelfHosted();
  enable_autostart_ = config_center_->IsEnableAutostart();
  enable_daemon_ = config_center_->IsEnableDaemon();
  SyncPrivacyScreenSettings();
  const auto path = config_center_->GetFileTransferSavePath();
  std::snprintf(file_transfer_save_path_buf_, sizeof(file_transfer_save_path_buf_), "%s", path.c_str());
  const auto host = config_center_->GetSignalServerHost();
  std::snprintf(signal_server_ip_self_, sizeof(signal_server_ip_self_), "%s", host.c_str());
  const int port = config_center_->GetSignalServerPort();
  const auto port_text = port > 0 ? std::to_string(port) : std::string{};
  std::snprintf(signal_server_port_self_, sizeof(signal_server_port_self_), "%s", port_text.c_str());
  language_button_value_last_ = language_button_value_;
  video_encode_format_button_value_last_ = video_encode_format_button_value_;
  enable_self_hosted_last_ = enable_self_hosted_;
  enable_autostart_last_ = enable_autostart_;
  enable_daemon_last_ = enable_daemon_;
  file_transfer_save_path_last_ = path;
#if defined(__linux__) && !defined(__OHOS__)
  HeadlessConsole::Instance().SetLanguage(localization_language_index_);
#endif
  if (ui_) {
    SyncGatewaysUi();
    ApplyWindowThemes();
    ui_->localized_language = -1;
    for (const auto& window : {ui_->main, ui_->wall})
      window->set_ip_direct_enabled(config_center_->IsIpDirectEnabled());
    if (!ui_->main->get_settings_open()) ResetSettingsUi();
    if (!ui_->wall->get_settings_open()) ResetSettingsUi(true);
  }
  ApplyLanSettings();
  if (changed_history) return;
  if (!config_center_->HasActiveGateway()) {
    CloseConnectionPeer();
  } else if (reconnect && !HasActiveSession()) {
    // Tick recreates the peer after asynchronous cleanup, using the committed
    // configuration. Keep the application and its console running throughout.
    CloseAllRemoteSessions();
  } else {
    MiniRtcConnectionParams params{};
    params.video_codec = config_center_->GetPreferredVideoCodec();
    params.hardware_acceleration = true;
    params.turn_mode = static_cast<MiniRtcTurnMode>(config_center_->GetTurnMode());
    params.desktop_encoding_mode = config_center_->GetDesktopEncodingMode();
    if (params.video_codec != preferred_video_codec_ || params.turn_mode != params_.turn_mode ||
        params.desktop_encoding_mode != params_.desktop_encoding_mode) {
      if (!ApplyConnectionParams(params)) {
        LOG_ERROR("Failed to apply connection settings without reconnecting");
      }
    }
  }
}

bool GuiApplication::ApplyQuickGatewayFromUi(bool gallery_window) {
  auto& main = ui_->Window(gallery_window);
  const bool self_hosted = main->get_self_hosted_enabled();
  if (self_hosted) {
    if (!ValidateSelfHostedSettingsFromUi(gallery_window)) return false;
    const auto port = ParsePort(main->get_server_port());
    if (!port || config_center_->SetServerEndpoint(
                     std::string(main->get_server_host()), *port) != 0) {
      main->set_self_host_settings_error(UiText(
          localization::self_hosted_save_failed[localization_language_index_]));
      return false;
    }
  }
  if (config_center_->SetSelfHosted(self_hosted) != 0) {
    main->set_self_host_settings_error(UiText(
        localization::self_hosted_save_failed[localization_language_index_]));
    return false;
  }
  main->set_self_host_settings_error("");
  ApplySettingsFromConfig(true);
  return true;
}

void GuiApplication::SyncGatewaysUi() {
  if (!ui_ || !config_center_) return;
  const bool self_hosted = config_center_->IsSelfHosted();
  const std::string active_host = config_center_->GetSignalServerHost();
  const int active_port = config_center_->GetSignalServerPort();
  const std::string active_id = config_center_->GetActiveGatewayId();
  const auto saved = config_center_->GetSavedGateways();

  std::vector<ui::SavedGatewayItem> items;
  items.reserve(saved.size());
  for (const auto& gw : saved) {
    ui::SavedGatewayItem row{};
    row.id = UiText(gw.id);
    row.name = UiText(gw.name);
    row.host = UiText(gw.host);
    row.port = gw.port;
    row.enabled = gw.enabled;
    row.active = self_hosted && gw.enabled &&
                 ((!active_id.empty() && gw.id == active_id) ||
                  (active_id.empty() && gw.host == active_host &&
                   gw.port == active_port));
    items.push_back(std::move(row));
  }
  const bool official_enabled = config_center_->IsOfficialGatewayEnabled();
  const bool gateway_active = config_center_->HasActiveGateway();
  auto model =
      std::make_shared<slint::VectorModel<ui::SavedGatewayItem>>(std::move(items));
  for (const auto& window : {ui_->main, ui_->wall}) {
    window->set_saved_gateways(model);
    window->set_self_hosted_enabled(self_hosted);
    window->set_official_gateway_enabled(official_enabled);
    window->set_gateway_active(gateway_active);
  }
}

void GuiApplication::SelectGatewayFromUi(const std::string& id) {
  if (!config_center_) return;
  if (id.empty()) {
    if (!config_center_->IsOfficialGatewayEnabled()) return;
    config_center_->SetActiveGatewayId("");
    config_center_->SetSelfHosted(false);
    ApplySettingsFromConfig(true);
    PublishSharedIdentity(true);
    SyncGatewaysUi();
    return;
  }
  const auto saved = config_center_->GetSavedGateways();
  for (const auto& gw : saved) {
    if (gw.id == id) {
      if (!gw.enabled) return;
      if (config_center_->SetServerEndpoint(gw.host, gw.port) != 0) return;
      if (config_center_->SetSelfHosted(true) != 0) return;
      config_center_->SetActiveGatewayId(gw.id);
      ApplySettingsFromConfig(true);
      PublishSharedIdentity(true);
      SyncGatewaysUi();
      return;
    }
  }
}

void GuiApplication::ToggleOfficialGatewayEnabledFromUi(bool enabled) {
  if (!config_center_) return;
  if (config_center_->SetOfficialGatewayEnabled(enabled) != 0) return;
  if (!enabled) {
    if (!config_center_->IsSelfHosted()) {
      const auto saved = config_center_->GetSavedGateways();
      bool switched = false;
      for (const auto& gw : saved) {
        if (gw.enabled) {
          if (config_center_->SetServerEndpoint(gw.host, gw.port) == 0 &&
              config_center_->SetSelfHosted(true) == 0) {
            config_center_->SetActiveGatewayId(gw.id);
            switched = true;
          }
          break;
        }
      }
      if (!switched) {
        config_center_->SetActiveGatewayId("");
        config_center_->SetSelfHosted(false);
      }
      ApplySettingsFromConfig(true);
    }
    PublishSharedIdentity(true);
  } else {
    if (!config_center_->IsSelfHosted()) {
      ApplySettingsFromConfig(true);
    }
    PublishSharedIdentity(true);
  }
  SyncGatewaysUi();
  SyncMainWindow();
}

void GuiApplication::ToggleGatewayEnabledFromUi(const std::string& id,
                                                bool enabled) {
  if (!config_center_ || id.empty()) return;
  auto saved = config_center_->GetSavedGateways();
  bool found = false;
  bool disabled_active = false;
  const bool was_any_active = config_center_->HasActiveGateway();
  const bool self_hosted = config_center_->IsSelfHosted();
  const std::string active_id = config_center_->GetActiveGatewayId();
  const std::string active_host = config_center_->GetSignalServerHost();
  const int active_port = config_center_->GetSignalServerPort();
  for (auto& gw : saved) {
    if (gw.id == id) {
      gw.enabled = enabled;
      found = true;
      if (!enabled && self_hosted &&
          ((!active_id.empty() && gw.id == active_id) ||
           (gw.host == active_host && gw.port == active_port))) {
        disabled_active = true;
      }
      break;
    }
  }
  if (!found) return;
  if (config_center_->SetSavedGateways(saved) != 0) return;
  if (disabled_active) {
    bool switched = false;
    for (const auto& gw : saved) {
      if (gw.enabled) {
        if (config_center_->SetServerEndpoint(gw.host, gw.port) == 0 &&
            config_center_->SetSelfHosted(true) == 0) {
          config_center_->SetActiveGatewayId(gw.id);
          switched = true;
        }
        break;
      }
    }
    if (!switched) {
      config_center_->SetActiveGatewayId("");
      config_center_->SetSelfHosted(false);
    }
    ApplySettingsFromConfig(true);
    PublishSharedIdentity(true);
  } else if (enabled && !was_any_active) {
    for (const auto& gw : saved) {
      if (gw.id == id) {
        if (config_center_->SetServerEndpoint(gw.host, gw.port) == 0 &&
            config_center_->SetSelfHosted(true) == 0) {
          config_center_->SetActiveGatewayId(gw.id);
          ApplySettingsFromConfig(true);
          PublishSharedIdentity(true);
        }
        break;
      }
    }
  }
  SyncGatewaysUi();
  SyncMainWindow();
}

bool GuiApplication::SaveGatewayFromUi(const std::string& edit_id,
                                       const std::string& name,
                                       const std::string& host,
                                       const std::string& port_text,
                                       bool gallery_window) {
  auto& main = ui_->Window(gallery_window);
  const std::string trimmed_host = Trim(host);
  MiniRtcSignalServerAddress address{};
  if (trimmed_host.empty() ||
      MiniRtcParseSignalServerAddress(trimmed_host.data(), trimmed_host.size(),
                                      &address) != 0) {
    main->set_gateway_form_error(UiText(
        localization::self_hosted_address_invalid[localization_language_index_]));
    return false;
  }
  const auto parsed_port =
      address.port ? std::optional<int>(address.port)
                   : ParsePort(UiText(Trim(port_text)));
  if (!parsed_port) {
    main->set_gateway_form_error(UiText(
        localization::self_hosted_port_invalid[localization_language_index_]));
    return false;
  }
  const std::string normalized_host =
      std::string(address.host) + address.target;
  const std::string trimmed_name = Trim(name);
  const std::string final_name =
      trimmed_name.empty() ? normalized_host : trimmed_name;

  auto saved = config_center_->GetSavedGateways();
  const bool was_any_active = config_center_->HasActiveGateway();
  bool active_updated = false;
  bool added_auto_activate = false;
  std::string added_id;
  if (edit_id.empty()) {
    int max_num = 0;
    for (const auto& gw : saved) {
      if (gw.id.rfind("gw-", 0) == 0) {
        try {
          max_num = std::max(max_num, std::stoi(gw.id.substr(3)));
        } catch (...) {
        }
      }
    }
    ConfigCenter::SavedGateway entry;
    entry.id = "gw-" + std::to_string(max_num + 1);
    entry.name = final_name;
    entry.host = normalized_host;
    entry.port = *parsed_port;
    entry.enabled = true;
    added_id = entry.id;
    added_auto_activate = !was_any_active;
    saved.push_back(std::move(entry));
  } else {
    const std::string active_id = config_center_->GetActiveGatewayId();
    for (auto& gw : saved) {
      if (gw.id == edit_id) {
        gw.name = final_name;
        gw.host = normalized_host;
        gw.port = *parsed_port;
        if (config_center_->IsSelfHosted() && active_id == gw.id) {
          active_updated = true;
        }
        break;
      }
    }
  }
  if (config_center_->SetSavedGateways(saved) != 0) {
    main->set_gateway_form_error(UiText(
        localization::self_hosted_save_failed[localization_language_index_]));
    return false;
  }
  if (added_auto_activate) {
    if (config_center_->SetServerEndpoint(normalized_host, *parsed_port) == 0 &&
        config_center_->SetSelfHosted(true) == 0) {
      config_center_->SetActiveGatewayId(added_id);
      ApplySettingsFromConfig(true);
      PublishSharedIdentity(true);
    }
  } else if (active_updated) {
    config_center_->SetServerEndpoint(normalized_host, *parsed_port);
    ApplySettingsFromConfig(true);
    PublishSharedIdentity(true);
  }
  main->set_gateway_form_error("");
  SyncGatewaysUi();
  SyncMainWindow();
  return true;
}

void GuiApplication::DeleteGatewayFromUi(const std::string& id) {
  if (!config_center_ || id.empty()) return;
  auto saved = config_center_->GetSavedGateways();
  bool deleted_active = false;
  const bool self_hosted = config_center_->IsSelfHosted();
  const std::string active_id = config_center_->GetActiveGatewayId();
  const std::string active_host = config_center_->GetSignalServerHost();
  const int active_port = config_center_->GetSignalServerPort();
  const auto it = std::remove_if(saved.begin(), saved.end(), [&](const auto& gw) {
    if (gw.id != id) return false;
    if (self_hosted && ((!active_id.empty() && gw.id == active_id) ||
                        (gw.host == active_host && gw.port == active_port))) {
      deleted_active = true;
    }
    return true;
  });
  if (it == saved.end()) return;
  saved.erase(it, saved.end());
  if (config_center_->SetSavedGateways(saved) != 0) return;
  if (deleted_active) {
    bool switched = false;
    for (const auto& gw : saved) {
      if (gw.enabled) {
        if (config_center_->SetServerEndpoint(gw.host, gw.port) == 0 &&
            config_center_->SetSelfHosted(true) == 0) {
          config_center_->SetActiveGatewayId(gw.id);
          switched = true;
        }
        break;
      }
    }
    if (!switched) {
      config_center_->SetActiveGatewayId("");
      config_center_->SetSelfHosted(false);
    }
    ApplySettingsFromConfig(true);
    PublishSharedIdentity(true);
  }
  SyncGatewaysUi();
  SyncMainWindow();
}

void GuiApplication::ConfirmConnectGateway(const std::string& host, int port,
                                           bool self_hosted) {
  if (!ui_ || !ui_->pending_gateway_connect) return;
  const auto pending = *ui_->pending_gateway_connect;
  ui_->pending_gateway_connect.reset();
  ui_->pending_connect_modes.erase(pending.remote_id);
  const bool uses_stored_history = host == pending.stored_gateway.host &&
      port == pending.stored_gateway.port && self_hosted == pending.stored_gateway.self_hosted &&
      !pending.source_history_directory.empty();
  const auto history = uses_stored_history ? settings_.HistoryForDirectory(pending.source_history_directory)
      : settings_.HistoryForGateway(host, port);
  const auto password = history->LoadConnectionPassword(
      pending.remote_id, Thumbnail::ConnectionOrigin::Foreground);
  if (ConnectTo(pending.remote_id, password.c_str(), !password.empty(), false,
                {.view_only = pending.view_only}, host, port, self_hosted) == 0 &&
      pending.mode != 0) {
    ui_->pending_connect_modes[pending.remote_id] = {pending.mode, {host, port, self_hosted}};
  }
}

void GuiApplication::CancelConnectGateway() {
  if (!ui_) return;
  ui_->pending_gateway_connect.reset();
}

void GuiApplication::LoadForkUpdatesReadIds() {
  if (!ui_) return;
  ui_->fork_updates_read_ids.clear();
  try {
    const auto path =
        std::filesystem::path(cache_path_) / "fork_updates_read.json";
    if (!std::filesystem::exists(path)) return;
    std::ifstream in(path);
    const auto parsed = nlohmann::json::parse(in, nullptr, false);
    if (parsed.is_array()) {
      for (const auto& entry : parsed) {
        if (entry.is_string() && !entry.get<std::string>().empty()) {
          ui_->fork_updates_read_ids.insert(entry.get<std::string>());
        }
      }
    }
  } catch (const std::exception& e) {
    LOG_WARN("Failed to load fork updates read state: {}", e.what());
  }
}

void GuiApplication::SaveForkUpdatesReadIds() {
  if (!ui_) return;
  try {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& id : ui_->fork_updates_read_ids) {
      arr.push_back(id);
    }
    const auto path =
        std::filesystem::path(cache_path_) / "fork_updates_read.json";
    std::ofstream out(path, std::ios::trunc);
    out << arr.dump(2);
  } catch (const std::exception& e) {
    LOG_WARN("Failed to save fork updates read state: {}", e.what());
  }
}

void GuiApplication::StartForkUpdatesFetch() {
  if (!ui_ || ui_->fork_updates_pending.valid()) return;
  ui_->fork_updates_loading = true;
  ui_->fork_updates_failed = false;
  SyncForkUpdatesUi();
  try {
    ui_->fork_updates_pending = std::async(std::launch::async, FetchForkUpdates);
  } catch (const std::exception& e) {
    LOG_WARN("Failed to start fork updates fetch: {}", e.what());
    ui_->fork_updates_loading = false;
    ui_->fork_updates_failed = true;
    SyncForkUpdatesUi();
  }
}

void GuiApplication::PollForkUpdates() {
  if (!ui_ || !ui_->fork_updates_pending.valid()) return;
  if (ui_->fork_updates_pending.wait_for(0ms) != std::future_status::ready)
    return;
  std::optional<std::vector<ForkUpdateMessage>> result;
  try {
    result = ui_->fork_updates_pending.get();
  } catch (const std::exception& e) {
    LOG_WARN("Fork updates fetch threw: {}", e.what());
  } catch (...) {
    LOG_WARN("Fork updates fetch failed with unknown error");
  }
  ui_->fork_updates_loading = false;
  if (result) {
    ui_->fork_updates_items = std::move(*result);
    ui_->fork_updates_loaded = true;
    ui_->fork_updates_failed = false;
    if (ui_->fork_update_selected_id.empty() &&
        !ui_->fork_updates_items.empty()) {
      ui_->fork_update_selected_id = ui_->fork_updates_items.front().id;
    }
  } else {
    ui_->fork_updates_failed = true;
  }
  SyncForkUpdatesUi();
}

void GuiApplication::SyncForkUpdatesUi() {
  if (!ui_) return;
  int unread = 0;
  std::vector<ui::AnnouncementItem> rows;
  rows.reserve(ui_->fork_updates_items.size());
  const ForkUpdateMessage* selected_msg = nullptr;
  for (const auto& item : ui_->fork_updates_items) {
    const bool is_read = ui_->fork_updates_read_ids.count(item.id) > 0;
    if (!is_read) ++unread;
    ui::AnnouncementItem row{};
    row.id = UiText(item.id);
    row.revision = UiText(item.version);
    row.title = UiText(item.title);
    row.date = UiText(item.date);
    row.read = is_read;
    if (item.id == ui_->fork_update_selected_id) {
      selected_msg = &item;
    }
    rows.push_back(std::move(row));
  }
  auto model =
      std::make_shared<slint::VectorModel<ui::AnnouncementItem>>(std::move(rows));
  for (const auto& window : {ui_->main, ui_->wall}) {
    window->set_fork_updates(model);
    window->set_fork_updates_unread(unread);
    window->set_fork_updates_loading(ui_->fork_updates_loading);
    window->set_fork_updates_failed(ui_->fork_updates_failed);
    window->set_fork_updates_loaded(ui_->fork_updates_loaded);
    if (selected_msg) {
      const bool is_read =
          ui_->fork_updates_read_ids.count(selected_msg->id) > 0;
      window->set_fork_update_selected_id(UiText(selected_msg->id));
      window->set_fork_update_selected_title(UiText(selected_msg->title));
      window->set_fork_update_selected_date(UiText(selected_msg->date));
      window->set_fork_update_selected_read(is_read);
      window->set_fork_update_selected_body(
          announcement_text::Format(selected_msg->body));
    } else {
      window->set_fork_update_selected_id("");
      window->set_fork_update_selected_title("");
      window->set_fork_update_selected_date("");
      window->set_fork_update_selected_read(true);
      window->set_fork_update_selected_body(slint::StyledText{});
    }
  }
}

void GuiApplication::OpenForkUpdate(const std::string& id) {
  if (!ui_ || id.empty()) return;
  ui_->fork_update_selected_id = id;
  if (ui_->fork_updates_read_ids.insert(id).second) {
    SaveForkUpdatesReadIds();
  }
  SyncForkUpdatesUi();
}

void GuiApplication::ReadAllForkUpdates() {
  if (!ui_) return;
  bool changed = false;
  for (const auto& item : ui_->fork_updates_items) {
    if (ui_->fork_updates_read_ids.insert(item.id).second) {
      changed = true;
    }
  }
  if (changed) SaveForkUpdatesReadIds();
  SyncForkUpdatesUi();
}

void GuiApplication::ExportConnectionsWithPasswords() {
  if (!ui_ || exit_ || ui_->file_dialog_open) return;
  ui_->file_dialog_open = true;
  std::weak_ptr<void> lifetime = ui_->file_dialog_lifetime;
  auto finished = [this, lifetime](std::string path) {
    if (lifetime.expired()) return;
    ui_->file_dialog_open = false;
    if (exit_ || path.empty()) return;
    try {
      auto destination = PathFromUtf8(path);
      if (destination.extension() != ".json") {
        destination += ".json";
      }
      const bool has_active_gw = config_center_->HasActiveGateway();
      const bool active_gw_self_hosted =
          has_active_gw && config_center_->IsSelfHosted();
      const std::string active_gw_host =
          has_active_gw
              ? (active_gw_self_hosted ? config_center_->GetSignalServerHost()
                                       : config_center_->GetDefaultServerHost())
              : "";
      const int active_gw_port =
          has_active_gw
              ? (active_gw_self_hosted
                     ? config_center_->GetSignalServerPort()
                     : config_center_->GetDefaultSignalServerPort())
              : 0;

      nlohmann::json items = nlohmann::json::array();
      std::set<std::string> seen_keys;
      const auto append_record = [&](const Thumbnail::RecentConnection& conn,
                                     const std::string& alias,
                                     const std::vector<std::string>& groups,
                                     const std::string& fallback_gw_host,
                                     int fallback_gw_port,
                                     bool fallback_gw_self_hosted) {
        const bool is_lan = !conn.lan.address.empty();
        const std::string gw_host =
            !is_lan ? (!conn.gateway.host.empty() ? conn.gateway.host : fallback_gw_host)
                    : "";
        const int gw_port =
            !is_lan ? (conn.gateway.port > 0 ? conn.gateway.port : fallback_gw_port)
                    : 0;
        const bool gw_self_hosted =
            !is_lan ? (!conn.gateway.host.empty() ? conn.gateway.self_hosted
                                                  : fallback_gw_self_hosted)
                    : false;
        const std::string dedup_key =
            is_lan ? ("lan|" + conn.remote_id)
                   : ("id|" + conn.remote_id + "|" + gw_host + ":" + std::to_string(gw_port));
        if (!seen_keys.insert(dedup_key).second) return;

        nlohmann::json entry = {
            {"kind", is_lan ? "lan_direct" : "cloud_id"},
            {"remote_id", conn.remote_id},
            {"host_name", conn.remote_host_name},
            {"alias", alias},
            {"platform", HostPlatformName(conn.platform)},
            {"password", conn.remember_password ? conn.password : ""},
            {"remember_password", conn.remember_password},
            {"groups", groups},
        };
        if (is_lan) {
          entry["lan"] = {{"address", conn.lan.address},
                          {"port", conn.lan.port},
                          {"fingerprint", conn.lan.fingerprint}};
        } else if (!gw_host.empty() && gw_port > 0) {
          entry["gateway"] = {{"host", gw_host},
                              {"port", gw_port},
                              {"self_hosted", gw_self_hosted}};
        }
        items.push_back(std::move(entry));
      };

      // Export all records from the current active history store first.
      for (const auto& [_, conn] : recent_connections_) {
        const std::string display = settings_.RecentConnectionDisplayName(conn);
        const std::string alias =
            (display != conn.remote_host_name && display != conn.remote_id &&
             display != lan::FormatEndpoint(conn.lan.address, conn.lan.port))
                ? display
                : "";
        std::vector<std::string> groups;
        for (const auto& member : ui_->gallery.members) {
          if (member.id == conn.remote_id && !member.group.empty()) {
            groups.push_back(member.group);
          }
        }
        append_record(conn, alias, groups,
                      active_gw_host, active_gw_port, active_gw_self_hosted);
      }

      // Also scan sibling server history directories so connections across
      // multiple gateways are included in one export.
      std::error_code ec;
      const auto servers_root = settings_.HistoryDirectory().parent_path();
      if (!servers_root.empty() && std::filesystem::is_directory(servers_root, ec)) {
        for (const auto& dir_entry : std::filesystem::directory_iterator(servers_root, ec)) {
          if (!dir_entry.is_directory() ||
              dir_entry.path() == settings_.HistoryDirectory())
            continue;
          const auto thumbs_dir = dir_entry.path() / "thumbnails";
          if (!std::filesystem::is_directory(thumbs_dir, ec)) continue;
          Thumbnail other_store(thumbs_dir.string(), aes128_key_, aes128_iv_);
          std::vector<std::pair<std::string, Thumbnail::RecentConnection>> other_conns;
          if (other_store.LoadThumbnail(other_conns) != 0) continue;
          std::unordered_map<std::string, std::string> other_aliases;
          std::ifstream af(dir_entry.path() / "recent_connection_aliases.json");
          if (af.good()) {
            auto aj = nlohmann::json::parse(af, nullptr, false);
            if (aj.is_object()) {
              const auto* map_obj =
                  aj.contains("aliases") && aj["aliases"].is_object()
                      ? &aj["aliases"]
                      : &aj;
              for (auto it = map_obj->begin(); it != map_obj->end(); ++it) {
                if (it.value().is_string())
                  other_aliases[it.key()] = it.value().get<std::string>();
              }
            }
          }
          for (const auto& [_, conn] : other_conns) {
            auto ait = other_aliases.find(conn.remote_id);
            append_record(conn, ait != other_aliases.end() ? ait->second : "",
                          {}, "", 0, false);
          }
        }
      }

      nlohmann::json root = {
          {"format", "crossdesk-connections"},
          {"version", 1},
          {"includes_passwords", true},
          {"connections", std::move(items)},
      };
      private_file::Write(destination, root.dump(2));
      ui_->main->set_connections_io_notice(
          UiText("Exported " + std::to_string(root["connections"].size()) +
                 " connections"));
      ui_->connections_io_notice_until = std::chrono::steady_clock::now() + 6s;
    } catch (const std::exception& error) {
      LOG_ERROR("Failed to export connections: {}", error.what());
      ui_->main->set_connections_io_notice(
          UiText("Export failed: " + std::string(error.what())));
      ui_->connections_io_notice_until = std::chrono::steady_clock::now() + 6s;
    }
  };
  const std::string title = "Export Connections (with Passwords)";
  const std::string filename = "crossdesk-connections.json";
#if defined(__APPLE__)
  SaveNativeFileDialog(title, filename, std::move(finished));
#else
  const char* filters[] = {"*.json"};
  const char* path = tinyfd_saveFileDialog(title.c_str(), filename.c_str(), 1,
                                           filters, "JSON file");
  finished(path ? path : "");
#endif
}

void GuiApplication::ImportConnectionsWithPasswords() {
  if (!ui_ || exit_ || !thumbnail_) return;
  OpenFileDialog("Import Connections", [this](std::string path) {
    if (path.empty() || !thumbnail_) return;
    try {
      std::ifstream input(PathFromUtf8(path), std::ios::binary);
      auto root = nlohmann::json::parse(input, nullptr, false);
      if (!root.is_object() || !root.contains("connections") ||
          !root["connections"].is_array()) {
        throw std::runtime_error("Invalid CrossDesk connections file");
      }
      int imported = 0;
      bool aliases_dirty = false;
      bool gallery_dirty = false;
      auto updated_gallery = ui_->gallery;
      for (const auto& entry : root["connections"]) {
        if (!entry.is_object()) continue;
        Thumbnail::RecentConnection rec;
        const std::string kind = entry.value("kind", "cloud_id");
        rec.remote_id = entry.value("remote_id", std::string{});
        rec.remote_host_name = entry.value("host_name", std::string{});
        rec.password = entry.value("password", std::string{});
        rec.remember_password =
            entry.value("remember_password", !rec.password.empty()) &&
            !rec.password.empty();
        rec.platform = ParseHostPlatform(entry.value("platform", "unknown"));
        if (kind == "lan_direct" && entry.contains("lan") &&
            entry["lan"].is_object()) {
          const auto& lan_obj = entry["lan"];
          rec.lan.address = lan_obj.value("address", std::string{});
          rec.lan.port = lan_obj.value("port", 52888u);
          rec.lan.fingerprint = lan_obj.value("fingerprint", std::string{});
          if (!rec.lan.address.empty() && rec.lan.port > 0) {
            rec.remote_id = Thumbnail::LanRecordId(rec.lan.address, rec.lan.port);
          }
        } else if (entry.contains("gateway") && entry["gateway"].is_object()) {
          const auto& gw = entry["gateway"];
          rec.gateway.host = gw.value("host", std::string{});
          rec.gateway.port = gw.value("port", 0);
          rec.gateway.self_hosted = gw.value("self_hosted", false);
        }
        if (rec.remote_id.empty()) continue;
        const auto history = rec.gateway.host.empty() || rec.gateway.port <= 0 ? thumbnail_
            : settings_.HistoryForGateway(rec.gateway.host, rec.gateway.port);
        if (!history->UpsertRecord(rec)) continue;
        ++imported;
        const std::string alias = Trim(entry.value("alias", std::string{}));
        if (!alias.empty()) {
          settings_.SetRecentConnectionAlias(rec.remote_id, alias);
          aliases_dirty = true;
        }
        if (kind != "lan_direct" && entry.contains("groups") &&
            entry["groups"].is_array()) {
          std::vector<std::string> groups;
          for (const auto& g : entry["groups"]) {
            if (g.is_string() && !g.get<std::string>().empty())
              groups.push_back(g.get<std::string>());
          }
          if (!groups.empty()) {
            updated_gallery.SetGroups(rec.remote_id, groups);
            gallery_dirty = true;
          }
        }
      }
      if (aliases_dirty) settings_.SaveRecentConnectionAliases();
      if (gallery_dirty && updated_gallery.Save(ui_->gallery_path)) {
        ui_->gallery = std::move(updated_gallery);
        ui_->gallery_synced = {};
      }
      reload_recent_connections_ = true;
      ui_->recent_model_signature.clear();
      ui_->main->set_connections_io_notice(
          UiText("Imported " + std::to_string(imported) + " connections"));
      ui_->connections_io_notice_until = std::chrono::steady_clock::now() + 6s;
    } catch (const std::exception& error) {
      LOG_ERROR("Failed to import connections: {}", error.what());
      ui_->main->set_connections_io_notice(
          UiText("Import failed: " + std::string(error.what())));
      ui_->connections_io_notice_until = std::chrono::steady_clock::now() + 6s;
    }
  });
}

void GuiApplication::ConnectFromUi(const std::string& requested_id, int mode, bool view_only,
                                   const std::string& history_key) {
  if (support_config_.enabled || server_switching_) return;
  const Thumbnail::RecentConnection* selected = nullptr;
  if (!history_key.empty()) {
    const auto row = std::find_if(recent_connections_.begin(), recent_connections_.end(),
        [&](const auto& entry) {
          return entry.second.controller_id.empty() &&
                 RecentConnectionKey(entry.first, entry.second) == history_key;
        });
    if (row == recent_connections_.end()) return;
    selected = &row->second;
  }
  const auto& input = selected ? selected->remote_id : requested_id;
  ui_->gallery_auth_id.clear();
  if (Thumbnail::IsLanRecordId(input)) {
    if (!LanAvailable()) return;
    if (auto existing = FindRemoteSession(input);
        existing && !existing->closing_ && existing->connection_established_) {
      if (view_only && !existing->view_only_) SetSessionViewOnly(existing, true);
      if (mode == 1) {
        OpenFileManager(existing->remote_id_);
      } else if (mode == 2) {
        existing->stream_window_open_ = true;
        auto [view_it, created] =
            ui_->streams.try_emplace(existing->remote_id_, existing);
        if (created) {
          view_it->second.suppress_desktop_show = true;
          InitializeStreamWindow(view_it->second);
        }
        OpenStreamSshTerminal(view_it->second);
      } else {
        ShowStreamWindow(existing);
      }
      return;
    }
    for (const auto& [_, recent] : recent_connections_)
      if (!recent.lan.address.empty() &&
          (recent.remote_id == input ||
           Thumbnail::LanRecordId(recent.lan.address, recent.lan.port) == input)) {
        ui_->pending_lan_connect_mode = mode;
        ui_->main->invoke_request_lan_connection(
            UiText(lan::FormatEndpoint(recent.lan.address, recent.lan.port)), "", false, view_only);
        return;
      }
    return;
  }
  if (!IdConnectionsAllowed()) {
    ui_->main->set_connection_input_error(UiText(localization::ip_only_id_disabled[localization_language_index_]));
    return;
  }
  const std::string remote_id = CompactPeerId(input);
  if (!gallery::Workspace::ValidId(remote_id)) {
    ui_->main->set_connection_input_error(
        UiText(localization::Literal("请输入有效的 9 位设备 ID", localization_language_index_)));
    return;
  }
  ui_->main->set_connection_input_error("");
  const auto [active_self_hosted, active_gateway_host, active_gateway_port] =
      GetSignalServerSettings(*config_center_);
  const bool selected_gateway = selected && !selected->gateway.host.empty() && selected->gateway.port > 0;
  const std::string& gateway_host = selected_gateway ? selected->gateway.host : active_gateway_host;
  const int gateway_port = selected_gateway ? selected->gateway.port : active_gateway_port;
  const bool gateway_self_hosted = selected_gateway ? selected->gateway.self_hosted : active_self_hosted;
  if (auto existing = FindRemoteSession(remote_id);
      existing && !existing->closing_ && existing->connection_established_ &&
      existing->gateway_host_ == gateway_host && existing->gateway_port_ == gateway_port &&
      existing->gateway_self_hosted_ == gateway_self_hosted) {
    if (view_only && !existing->view_only_) SetSessionViewOnly(existing, true);
    if (mode == 1) {
      OpenFileManager(existing->remote_id_);
    } else if (mode == 2) {
      existing->stream_window_open_ = true;
      auto [view_it, created] =
          ui_->streams.try_emplace(existing->remote_id_, existing);
      if (created) {
        view_it->second.suppress_desktop_show = true;
        InitializeStreamWindow(view_it->second);
      }
      OpenStreamSshTerminal(view_it->second);
    } else {
      ShowStreamWindow(existing);
    }
    return;
  }

  ui_->pending_connect_modes.erase(remote_id);

  bool found = false;
  int result = -1;
  for (const auto& [_, connection] : recent_connections_) {
    if (connection.remote_id == remote_id && connection.controller_id.empty() &&
        (selected ? &connection == selected
                  : connection.gateway.host.empty() ||
                    (connection.gateway.host == gateway_host && connection.gateway.port == gateway_port))) {
      found = true;
      const bool has_stored_gw =
          !connection.gateway.host.empty() && connection.gateway.port > 0;
      if (has_stored_gw) {
        const std::string official_host = config_center_->GetDefaultServerHost();
        const int official_port = config_center_->GetDefaultSignalServerPort();
        const bool official_enabled = config_center_->IsOfficialGatewayEnabled();
        const bool has_active_gw = config_center_->HasActiveGateway();
        const bool active_self_hosted = config_center_->IsSelfHosted();
        const std::string active_host =
            active_self_hosted ? config_center_->GetSignalServerHost()
                               : official_host;
        const int active_port =
            active_self_hosted ? config_center_->GetSignalServerPort()
                               : official_port;
        const auto saved_gateways = config_center_->GetSavedGateways();

        auto label_for = [&](const std::string& h, int p,
                             bool sh) -> std::string {
          if (!sh && h == official_host && p == official_port) return "Official";
          for (const auto& gw : saved_gateways) {
            if (gw.host == h && gw.port == p) return gw.name;
          }
          return h;
        };

        bool stored_disabled = false;
        if (!connection.gateway.self_hosted &&
            connection.gateway.host == official_host &&
            connection.gateway.port == official_port) {
          stored_disabled = !official_enabled;
        } else {
          for (const auto& gw : saved_gateways) {
            if (gw.host == connection.gateway.host &&
                gw.port == connection.gateway.port) {
              stored_disabled = !gw.enabled;
              break;
            }
          }
        }

        std::vector<ui::GatewayChoiceItem> choices;
        auto add_choice = [&](const std::string& cid, const std::string& label,
                              const std::string& h, int p, bool sh,
                              bool is_stored) {
          for (const auto& existing : choices) {
            if (std::string(existing.host) == h && existing.port == p) return;
          }
          ui::GatewayChoiceItem item{};
          item.id = UiText(cid);
          item.label = UiText(label);
          item.endpoint = UiText(h + ":" + std::to_string(p));
          item.host = UiText(h);
          item.port = p;
          item.self_hosted = sh;
          item.is_stored = is_stored;
          choices.push_back(std::move(item));
        };

        const std::string stored_label = label_for(
            connection.gateway.host, connection.gateway.port,
            connection.gateway.self_hosted);
        if (!stored_disabled) {
          add_choice("stored", stored_label, connection.gateway.host,
                     connection.gateway.port, connection.gateway.self_hosted,
                     true);
        }
        if (has_active_gw) {
          // Active gateway next (if different)
          add_choice("active",
                     label_for(active_host, active_port, active_self_hosted) +
                         " (Current)",
                     active_host, active_port, active_self_hosted, false);
        }
        if (official_enabled) {
          // Official gateway
          add_choice("official", "Official", official_host, official_port, false,
                     false);
        }
        // All other enabled saved gateways
        for (const auto& gw : saved_gateways) {
          if (!gw.enabled) continue;
          add_choice(gw.id, gw.name, gw.host, gw.port, true, false);
        }

        if (choices.empty()) {
          offline_warning_text_ =
              "No gateway is enabled. Open Gateways to enable Official or a custom gateway.";
          show_offline_warning_window_ = true;
          return;
        }

        const bool same_as_active =
            has_active_gw &&
            connection.gateway.host == active_host &&
            connection.gateway.port == active_port;
        if (!same_as_active || stored_disabled || choices.size() > 1) {
          using Pending = decltype(ui_->pending_gateway_connect)::value_type;
          ui_->pending_gateway_connect = Pending{
              remote_id, mode, view_only, connection.gateway, connection.source_history_directory};
          const auto display_name =
              settings_.RecentConnectionDisplayName(connection);
          auto model =
              std::make_shared<slint::VectorModel<ui::GatewayChoiceItem>>(
                  std::move(choices));
          ui_->main->set_connect_gateway_target_name(UiText(display_name));
          ui_->main->set_connect_gateway_target_id(UiText(remote_id));
          ui_->main->set_connect_gateway_stored_label(UiText(stored_label));
          ui_->main->set_connect_gateway_stored_endpoint(
              UiText(connection.gateway.host + ":" +
                     std::to_string(connection.gateway.port)));
          ui_->main->set_connect_gateway_stored_disabled(stored_disabled);
          ui_->main->set_connect_gateway_choices(model);
          ui_->main->set_connect_gateway_prompt_open(true);
          return;
        }
      }
      if (!has_stored_gw && !config_center_->HasActiveGateway()) {
        offline_warning_text_ =
            "No gateway is enabled. Open Gateways to enable Official or a custom gateway.";
        show_offline_warning_window_ = true;
        return;
      }
      const auto history = connection.source_history_directory.empty() ? thumbnail_
          : settings_.HistoryForDirectory(connection.source_history_directory);
      const auto password = history->LoadConnectionPassword(
          remote_id, Thumbnail::ConnectionOrigin::Foreground);
      result = ConnectTo(remote_id, password.c_str(), !password.empty(), false, {.view_only = view_only},
                         connection.gateway.host, connection.gateway.port,
                         connection.gateway.self_hosted);
      break;
    }
  }
  if (!found) {
    if (!config_center_->HasActiveGateway()) {
      offline_warning_text_ =
          "No gateway is enabled. Open Gateways to enable Official or a custom gateway.";
      show_offline_warning_window_ = true;
      return;
    }
    const auto password = thumbnail_->LoadConnectionPassword(remote_id, Thumbnail::ConnectionOrigin::Foreground);
    result = ConnectTo(remote_id, password.c_str(), !password.empty(), false, {.view_only = view_only});
  }
  if (result == 0 && mode != 0)
    ui_->pending_connect_modes[remote_id] = {mode, {gateway_host, gateway_port, gateway_self_hosted}};
}

void GuiApplication::SetSessionViewOnly(const std::shared_ptr<RemoteSession>& session, bool view_only) {
  if (controlled_remote_id_ == session->remote_id_ || ui_->gallery_control_id == session->remote_id_ ||
      !gallery_group_control_id_.empty())
    ReleaseControl();
  if (view_only) {
    if (microphone_target_ == session) StopMicrophone();
    session->clipboard_focused_ = false;
    session->legacy_display_input_.DiscardPending();
  }
  session->view_only_ = view_only;
  if (view_only) clipboard_.RevokeSessionFileOffers(session->remote_id_);
  session->control_mouse_ = !view_only;
  session->enable_mouse_control_ = !view_only;
}

void GuiApplication::ShowStreamWindow(const std::shared_ptr<RemoteSession>& session) {
  session->stream_window_open_ = true;
  if (auto* view = FindStreamView(session->remote_id_)) {
    view->suppress_desktop_show = false;
    // Let the initial presentation install the display tabs and position the window.
    if (view->position_attempts > 0) return;
    auto& window = view->window->window();
    window.set_minimized(false);
    view->window->show();
#if defined(__APPLE__)
    MacActivateWindow(window.appkit_view());
#elif defined(_WIN32)
    SetForegroundWindow(window.win32_hwnd());
#elif defined(__linux__) && !defined(__OHOS__)
    if (window.wayland_surface()) {
      platform::ActivateWaylandWindow(window.wayland_display(), window.wayland_surface(), {});
    } else {
      if (!ui_->x11_focus_display) ui_->x11_focus_display = XOpenDisplay(nullptr);
      X11ActivateWindow(ui_->x11_focus_display, std::string(view->window->get_session_title()));
    }
#endif
  }
}

#if defined(__APPLE__)
void GuiApplication::ShowWindowForDockReopen() {
  const StreamView* target = nullptr;
  std::uint64_t latest_order = 0;
  for (const auto& [_, view] : ui_->streams) {
    const auto& window = view.window->window();
    if (view.session->closing_ || !view.session->stream_window_open_ ||
        !NativeWindowReady(window) ||
        (!window.is_visible() && !window.is_minimized()))
      continue;

    const auto order = StreamWindowActivationOrder(window.appkit_view());
    if (!target || order > latest_order ||
        (order == latest_order && view.Visible() && !target->Visible())) {
      target = &view;
      latest_order = order;
    }
  }

  if (target) ShowStreamWindow(target->session);
  else ShowMainWindow();
}
#endif

void GuiApplication::CloseDisconnectedSessions() {
  std::vector<std::shared_ptr<RemoteSession>> closed;
  {
    std::shared_lock lock(remote_sessions_mutex_);
    for (const auto& [id, props] : remote_sessions_) {
      if (props && props->remote_close_pending_.exchange(false)) {
        closed.push_back(props);
      }
    }
  }
  // CloseRemoteSession drains transport callbacks and takes the session map
  // lock. Do this on the UI thread, outside both the callback and map lock.
  for (const auto& props : closed) {
    if (props->polling_join_) PollIdJoin(props);
    if (props->join_error_) continue;
    if (props->remote_trust_rejected_) {
      const auto target = props->lan_session_
          ? lan::FormatEndpoint(props->lan_session_->target.address, props->lan_session_->target.port)
          : FormatPeerId(props->remote_id_.c_str());
      ui_->Window(props->wall_managed_)->set_untrusted_target(UiText(target));
    }
    DisconnectSession(props->remote_id_);
  }
}

bool GuiApplication::TryRequestDisconnectLock(StreamView& view) {
  const auto& session = view.session;
  if (!session->peer_ || session->closing_ || session->view_only_ ||
      session->connection_status_ != MiniRtcConnectionConnected ||
      FindRemoteSession(session->remote_id_) != session) return false;
  RemoteAction action{};
  action.type = ControlType::disconnect_lock_request;
  {
    std::lock_guard lock(session->remote_version_mutex_);
    if (session->disconnect_lock_request_.id) return true;
    if (session->lock_on_disconnect_ != false || session->other_controllers_connected_) return false;
    if (++next_disconnect_lock_request_ == 0) ++next_disconnect_lock_request_;
    action.lock_request_id = next_disconnect_lock_request_;
    session->disconnect_lock_request_.Begin(action.lock_request_id);
  }
  view.window->set_disconnect_lock_failed(false);
  view.window->set_disconnect_lock_pending(true);
  const auto message = action.to_json();
  if (MiniRtcSendReliableDataFrame(session->peer_, message.data(), message.size(),
                                   session->control_data_label_.c_str()) != 0) {
    std::lock_guard lock(session->remote_version_mutex_);
    session->disconnect_lock_request_.Complete(action.lock_request_id, false);
  }
  return true;
}

void GuiApplication::DisconnectSession(const std::string& id) {
  const auto props = FindRemoteSession(id);
  const std::string remote_id = props ? props->remote_id_ : id;
  // A user disconnect also cancels work that could reconnect this device.
  // Mark in place: this can run while SyncGallery is iterating the queue.
  for (auto& operation : ui_->batch_operations) {
    if (operation.id == id || (props && operation.id == props->DeviceRecordId())) {
      operation.state = SlintUi::BatchOperation::State::Finished;
      operation.password.reset();
    }
  }
  CancelPendingConnection(remote_id);
  if (ui_->gallery_requested_auth == remote_id)
    ui_->gallery_requested_auth.clear();
  if (ui_->gallery_auth_id == remote_id) {
    ui_->gallery_auth_id.clear();
    show_connection_status_window_ = false;
  }
  if (!props) {
    return;
  }
  if (controlled_remote_id_ == remote_id || ui_->gallery_control_id == remote_id)
    ReleaseControl();
  else if (!gallery_group_control_id_.empty())
    ReleasePressedInput();
  keyboard_.ReleaseRemotePressedKeys(remote_id, "stream_window_closed");
  CloseRemoteSession(props);
  ResetRemoteSessionResources(props);
  {
    std::unique_lock lock(remote_sessions_mutex_);
    remote_sessions_.erase(remote_id);
  }
  if (connection_dialog_target_ == remote_id) connection_dialog_target_.clear();
}

void GuiApplication::ResetPointerMotion() {
  ui_->pointer_motion = {};
  ui_->wall->global<ui::RemoteCursor>().invoke_reset();
  if (auto* view = FindStreamView(controlled_remote_id_); view && ui_->gallery_control_id.empty()) {
    EndSensitivityCapture(*view);
    view->sensitivity_capture = StreamView::SensitivityCapture::Ready;
    view->sensitivity_motion = {};
    view->window->global<ui::RemoteCursor>().invoke_reset();
  }
}

#ifndef __OHOS__
void GuiApplication::CancelRemoteDrag() {
  FlushPointerMove();
  RemoteAction escape{};
  escape.type = ControlType::keyboard;
  escape.k = {0x1b, 0x01, false, KeyFlag::key_down};
  SendRemoteInput(escape);
  escape.k.flag = KeyFlag::key_up;
  SendRemoteInput(escape);
  ReleasePressedMouseButtons();
}

void GuiApplication::CancelFileDrag(StreamView& view, bool escape_pressed) {
  auto drag = std::move(view.file_drag);
  if (!drag || drag->handed_off || !drag->outside || controlled_remote_id_ != view.session->remote_id_ ||
      !ui_->gallery_control_id.empty() || ui_->input_display >= 0 || !ui_->pressed_mouse_buttons.count(1)) return;
  // A timed-out or superseded release might still be a file drag. Escape
  // first so releasing over the last remote folder cannot move the original.
  if ((drag->drop_target.valid() && !drag->paths) || escape_pressed) CancelRemoteDrag();
  else if (drag->drop_target.valid()) ReleasePressedMouseButtons();
}

bool GuiApplication::HandleFileDrag(StreamView& view, int button, int kind, VideoPoint position) {
  using Kind = slint::PointerEventKind;
  const auto event = static_cast<Kind>(kind);
  auto drag = view.file_drag;
  if (!drag) return false;
  if (event == Kind::Down || view.window->get_modal_visible() || view.session->view_only_ ||
      ui_->input_display >= 0 || !ui_->gallery_control_id.empty()) {
    CancelFileDrag(view);
    return false;
  }
  if (drag->drop_target.valid()) return true;
  const bool release = event == Kind::Up && button == static_cast<int>(slint::PointerEventButton::Left);
  if (!release && event != Kind::Move) return false;
  auto& window = view.window->window();
  const auto size = window.size();
  const float y = position.y + view.window->get_video_area_top();
  drag->outside = position.x < 0 || y < 0 || position.x * window.scale_factor() >= size.width ||
                  y * window.scale_factor() >= size.height;
  if (release && !drag->outside) {
    view.file_drag.reset();
    return drag->handed_off;
  }
  if (!drag->requested && (drag->outside ||
      std::hypot(position.x - drag->press.x, position.y - drag->press.y) >= 4)) {
    drag->requested = true;
    const auto session = view.session;
    const std::weak_ptr<StreamView::FileDrag> current = drag;
    if (!transfers_.browser().ReadDragSources(session->remote_id_, drag->origin.first, drag->origin.second,
        [this, session, current](std::vector<std::string> paths) {
          slint::invoke_from_event_loop([this, session, current, paths = std::move(paths)]() mutable {
            const auto drag = current.lock();
            auto* view = FindStreamView(session->remote_id_);
            if (!drag || !view || view->session != session || view->file_drag != drag) return;
            drag->paths = std::move(paths);
            FinishFileDrag(*view);
          });
        })) { view.file_drag.reset(); return false; }
  }
  if (release) {
    const auto point = LocalFilePoint(window, position.x, y);
    if (!point) { view.file_drag.reset(); return drag->handed_off; }
    drag->drop_target = transfers_.browser().CaptureDropTarget(view.session->remote_id_, point->first, point->second);
    drag->release_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  }
  FinishFileDrag(view);
  return drag->handed_off || drag->drop_target.valid();
}

void GuiApplication::FinishFileDrag(StreamView& view) {
  auto drag = view.file_drag;
  if (!drag || !drag->paths) return;
  if (view.session->closing_ || view.session->view_only_ || !view.session->stream_window_open_ ||
      controlled_remote_id_ != view.session->remote_id_ || ui_->input_display >= 0) {
    view.file_drag.reset();
    return;
  }
  if (drag->paths->empty()) { CancelFileDrag(view); return; }
  if (!drag->outside) return;
  // Only cancel a confirmed file drag. An ordinary drag that leaves the
  // window still receives its normal remote button-up.
  if (!drag->handed_off && ui_->pressed_mouse_buttons.count(1)) {
    CancelRemoteDrag();
    drag->handed_off = true;
  }
  if (!drag->handed_off || !drag->drop_target.valid()) return;
  view.file_drag.reset();
  auto error = [weak = slint::ComponentWeakHandle(view.window), language = localization_language_index_] {
    slint::invoke_from_event_loop([weak, language] {
      if (auto target = weak.lock()) (*target)->invoke_show_drop_error(UiText(localization::Literal(
          "无法发送到此位置，请在文件管理器中选择目标目录。", language)));
    });
  };
  if (!transfers_.DownloadDrop(view.session->remote_id_, std::move(*drag->paths), std::move(drag->drop_target), error))
    error();
}
#endif

bool GuiApplication::PrepareSensitivityCapture(StreamView& view, VideoPoint local, bool pressed) {
#ifndef __OHOS__
  using Capture = StreamView::SensitivityCapture;
  auto& stream = view.window;
  if (config_center_->GetMouseSensitivityPercent() == 100) return true;
  const auto bounds = view.VideoFrame();
  if (!bounds || view.session->view_only_ || stream->get_fullscreen_transitioning()) return false;
  auto& state = view.sensitivity_capture;
  if (view.WaitingForSensitivityReentry()) {
    if (!bounds->Contains(local)) {
      if (state == Capture::WarpedEdge) return false;
      state = Capture::Ready;
      return false;
    }
    if (state == Capture::WarpedEdge) {
      // A queued move can still carry the coordinates from before the warp.
      constexpr float kReentryInset = 2;
      const auto edge = *view.sensitivity_exit_edge;
      if (!bounds->HasReenteredFrom(local, edge, kReentryInset)) return false;
      auto native = StreamPointerPosition(stream->window());
      if (!native) return false;
      native->y -= stream->get_video_area_top();
      if (!bounds->HasReenteredFrom(*native, edge, kReentryInset) ||
          stream->invoke_is_local_control_area(native->x, native->y)) return false;
      local = *native;
    } else if (!pressed) {
      if (state == Capture::Handoff) state = Capture::HandoffInside;
      return false;
    }
    state = Capture::Ready;
  }
  if (state == Capture::Ready && bounds->Contains(local) &&
      !stream->invoke_is_local_control_area(local.x, local.y)) {
    if (!stream->window().set_relative_mouse_capture(true)) {
      state = Capture::Unavailable;
    } else {
      keyboard_.TakeEscapePress();
      state = Capture::Active;
      view.sensitivity_motion.Start(local, *bounds);
      auto& cursor = stream->global<ui::RemoteCursor>();
      cursor.set_adjusted_y(local.y);
      cursor.set_adjusted_x(local.x);
      cursor.set_outside_video(false);
      stream->set_sensitivity_capture_active(true);
    }
  }
#endif
  return true;
}

void GuiApplication::EndSensitivityCapture(StreamView& view, std::optional<VideoPoint> handoff,
                                           std::optional<VideoEdge> edge, bool keep_drag) {
#ifndef __OHOS__
  using Capture = StreamView::SensitivityCapture;
  if (view.sensitivity_capture != Capture::Active) return;
  view.sensitivity_capture = Capture::Handoff;
  if (!keep_drag && ui_->gallery_control_id.empty() && controlled_remote_id_ == view.session->remote_id_)
    ReleasePressedMouseButtons();
  auto& stream = view.window;
  const auto& window = stream->window();
  const auto place_handoff = [&] {
    if (!handoff) return false;
    const auto video_top = stream->get_video_area_top();
    if (edge) {
      if (const auto bounds = view.VideoFrame()) {
        constexpr float kEdgeExitOffset = 4;
        const auto outside = bounds->OffsetFromEdge(view.sensitivity_motion.Position(), *edge,
                                                    kEdgeExitOffset);
        const float pixel = 1 / std::max(1.0f, window.scale_factor());
        const auto inside = bounds->Clamp(bounds->OffsetFromEdge(*handoff, *edge, -pixel));
        // At the outermost display edge, land just inside the frame.
        if (PlaceStreamControlPointer(window, outside.x, video_top + outside.y, true) ||
            PlaceStreamControlPointer(window, inside.x, video_top + inside.y, true)) return true;
      }
    }
    return PlaceStreamControlPointer(window, handoff->x, video_top + handoff->y);
  };
  if (keep_drag) {
    // Relative-mode buttons came from the capture overlay. Transfer the
    // outstanding release to the absolute input surface before hiding it.
    stream->invoke_set_remote_button(slint::PointerEventButton::Left, true);
  } else {
    stream->invoke_reset_pressed_input();
  }
  bool placed = false;
#if defined(__APPLE__)
  // Quartz can place the cursor while it is still disassociated.
  placed = place_handoff();
  window.set_relative_mouse_capture(false);
#else
  // Windows and X11 must remove confinement before moving the hidden cursor.
  window.release_relative_mouse_capture([&] { placed = place_handoff(); });
#endif
  view.sensitivity_exit_edge = placed ? edge : std::nullopt;
  stream->global<ui::RemoteCursor>().invoke_reset();
  stream->set_sensitivity_capture_active(false);
  view.sensitivity_motion = {};
  if (placed) {
    if (edge) {
      view.sensitivity_capture = Capture::WarpedEdge;
    } else if (stream->invoke_is_local_control_area(handoff->x, handoff->y)) {
      view.sensitivity_capture = Capture::Ready;
    }
  }
#endif
}

bool GuiApplication::FlushSensitivityCapture(StreamView& view) {
#ifndef __OHOS__
  auto& stream = view.window;
  const auto bounds = view.VideoFrame();
  const int percent = config_center_->GetMouseSensitivityPercent();
  double dx = 0, dy = 0;
  if (!bounds || percent == 100 || !stream->window().take_relative_mouse_motion(dx, dy)) {
    EndSensitivityCapture(view);
    return false;
  }
  if (keyboard_.TakeEscapePress()) {
    CancelFileDrag(view);
    EndSensitivityCapture(view, bounds->Clamp(view.sensitivity_motion.Position()));
    return false;
  }
  const auto previous = view.sensitivity_motion.Position();
  const auto point = view.sensitivity_motion.Move(dx, dy, *bounds, percent);
  if (view.file_drag && (dx || dy))
    HandleFileDrag(view, 0, static_cast<int>(slint::PointerEventKind::Move), point);
  // Keep the remote drag captured until its last button-up has been sent.
  const bool can_handoff = ui_->pressed_mouse_buttons.empty();
  // The toolbar can sit over a black bar. Use the attempted motion only for
  // local hit testing, and keep the displayed and forwarded hotspot in-frame.
  const VideoBounds surface{0, 0, stream->get_video_area_width(), stream->get_video_area_height()};
  const auto toolbar_target = surface.Clamp(view.sensitivity_motion.ProjectedPosition());
  if (can_handoff && stream->invoke_is_local_control_area(toolbar_target.x, toolbar_target.y)) {
    EndSensitivityCapture(view, toolbar_target);
    return false;
  }
  if (point.x != previous.x || point.y != previous.y) {
    auto& cursor = stream->global<ui::RemoteCursor>();
    cursor.set_adjusted_y(point.y);
    cursor.set_adjusted_x(point.x);
    SendPointerInput(static_cast<int>(slint::PointerEventButton::Other),
                     static_cast<int>(slint::PointerEventKind::Move), point.x, point.y, false);
  }
  const auto edge = view.sensitivity_motion.ExitEdge();
  const bool file_drag = view.file_drag && view.file_drag->paths && !view.file_drag->paths->empty();
  if ((can_handoff || file_drag) && edge && !stream->get_fullscreen_enabled()) {
    // Native placement can round to a physical pixel. Stay at least one
    // physical pixel inside the exclusive frame edges.
    const float pixel = 1 / std::max(0.01f, stream->window().scale_factor());
    const VideoPoint target{std::min(point.x, std::max(bounds->left, bounds->right - pixel)),
                            std::min(point.y, std::max(bounds->top, bounds->bottom - pixel))};
    EndSensitivityCapture(view, target, edge, file_drag);
    return false;
  }
#endif
  return true;
}

std::optional<VideoPoint> GuiApplication::MapRemotePointer(
    RemoteSession& session, float x, float y, bool apply_sensitivity) {
  const bool gallery = !ui_->gallery_control_id.empty();
  auto* view = FindStreamView(session.remote_id_);
  if (!gallery && !view) return std::nullopt;
  if (ui_->input_display >= 0) {
    const auto& window = view->display_windows.at(ui_->input_display).window;
    return MapVideoPoint(x, y, window->get_video_area_width(), window->get_video_area_height(),
                         window->get_source_width(), window->get_source_height(),
                         window->window().scale_factor());
  }
  const auto width = gallery ? ui_->wall->get_gallery_video_width()
                             : view->window->get_video_area_width();
  const auto height = gallery ? ui_->wall->get_gallery_video_height()
                              : view->window->get_video_area_height();
  std::optional<VideoBounds> bounds;
  if (gallery) {
    std::lock_guard lock(session.video_frame_mutex_);
    bounds = ContainedVideoBounds(width, height, session.video_width_, session.video_height_);
  } else {
    bounds = view->VideoFrame();
  }
  if (!bounds) return std::nullopt;
  const float scale = gallery ? ui_->wall->window().scale_factor()
                              : view->window->window().scale_factor();
  if (!apply_sensitivity) return bounds->Normalize({x, y}, scale);
  if (!gallery && view->sensitivity_capture == StreamView::SensitivityCapture::Active)
    return bounds->Normalize(view->sensitivity_motion.Position(), scale);

  const auto& cursor = gallery ? ui_->wall->global<ui::RemoteCursor>()
                               : view->window->global<ui::RemoteCursor>();
  if (!std::isfinite(width) || !std::isfinite(height) ||
      !(width > 0 && height > 0 && x >= 0 && x < width && y >= 0 && y < height)) {
    cursor.set_adjusted_x(-1);
    cursor.set_outside_video(true);
    return std::nullopt;
  }
  const int percent = config_center_->GetMouseSensitivityPercent();
  if (percent != 100) {
    auto& motion = gallery ? ui_->pointer_motion : view->sensitivity_motion;
    if (!cursor.get_adjusted()) {
      if (!bounds->Contains({x, y})) return std::nullopt;
      motion.Start({x, y}, *bounds);
    }
    const auto adjusted = motion.Update({x, y}, *bounds, percent);
    x = adjusted.x;
    y = adjusted.y;
    cursor.set_adjusted_y(y);
    cursor.set_adjusted_x(x);
  }
  const auto point = bounds->Normalize({x, y}, scale);
  cursor.set_outside_video(!point);
  // The stream takes over local hover after this callback. Do not send the
  // covered move, press or scroll to the peer.
  if (percent != 100 && !gallery && ui_->pressed_mouse_buttons.empty() &&
      view->window->invoke_is_local_control_area(x, y)) {
    return std::nullopt;
  }
  return point;
}

void GuiApplication::SyncPointerShift(bool shift) {
  if (ui_->gallery_control_id.empty() && !start_keyboard_capturer_) return;
  if (keyboard_capturer_is_started_ && !keyboard_capturer_uses_window_events_) {
    // A native Shift edge may already be queued for the next UI tick.
    devices_.DrainCapturedKeyboardInput();
  } else {
    keyboard_.SyncPointerShift(shift);
  }
}

void GuiApplication::EndGameMouse(StreamView& view) {
  if (!view.window->get_game_mode_enabled()) return;
  view.window->set_game_mode_enabled(false);
  if (view.window->get_game_mouse_active()) {
    if (controlled_remote_id_ == view.session->remote_id_ && ui_->gallery_control_id.empty())
      ReleasePressedMouseButtons(true);
    view.window->set_game_mouse_active(false);
#ifndef __OHOS__
    view.window->window().set_relative_mouse_capture(false);
#endif
  }
  view.window->invoke_reset_pressed_input();
}

bool GuiApplication::FlushGameMouseMotion(StreamView& view) {
#ifndef __OHOS__
  double dx = 0, dy = 0;
  if (keyboard_.TakeEscapePress()) {
    EndGameMouse(view);
    return false;
  }
  if (!view.window->get_game_mouse_active()) return true;
  if (view.window->window().take_relative_mouse_motion(dx, dy)) {
    if (dx || dy) {
      const float gain = config_center_->GetMouseSensitivityPercent() / 100.0f;
      RemoteAction action{};
      action.type = ControlType::mouse;
      action.m = view.game_motion.Move(dx * gain, dy * gain);
      if (action.m.dx || action.m.dy) SendRemoteInput(action);
    }
    return true;
  }
#endif
  EndGameMouse(view);
  return false;
}

void GuiApplication::FlushPointerMove() {
  ui_->pointer_timer.stop();
  auto move = std::exchange(ui_->pending_move, std::nullopt);
  if (!move) return;
  const auto session = ui_->move_session.lock();
  if (session && session == FindRemoteSession(controlled_remote_id_) && session->control_mouse_ &&
      move->mouse_display == ui_->PointerDisplay(*session)) {
    SendRemoteInput(*move);
    ui_->next_pointer_send = std::chrono::steady_clock::now() + 4ms;
  }
}

void GuiApplication::SendPointerInput(int button, int kind, float x, float y,
                                      bool shift, bool relative) {
  auto props = FindRemoteSession(controlled_remote_id_);
  if (!props || !props->peer_ || !props->control_mouse_) {
    return;
  }
  if (kind == 0) {
    // Losing mouse capture can cancel a gesture before the focus event.
    if (!ui_->gallery_control_id.empty() && gallery_group_control_id_.empty())
      ReleasePressedInput();
    else
      ReleaseControl();
    return;
  }
  if (kind == 2 && !ui_->pressed_mouse_buttons.count(button)) return;
  auto point = relative ? VideoPoint{} : MapRemotePointer(*props, x, y);
  if (!point) {
    if (kind != 2) return;
    point = VideoPoint{ui_->pointer_x, ui_->pointer_y};
  }

  RemoteAction action{};
  action.type = ControlType::mouse;
  action.m = {};
  action.m.x = point->x;
  action.m.y = point->y;
  action.m.relative = relative;
  action.mouse_display = relative ? -1 : ui_->PointerDisplay(*props);
  // Slint enum order: Cancel=0, Down=1, Up=2, Move=3.
  if (kind == 3) {
    action.m.flag = MouseFlag::move;
  } else if (kind == 1 || kind == 2) {
    const auto flag = PointerButtonFlag(button, kind == 1);
    if (!flag) return;
    if (kind == 1 && IsSideButton(*flag) && !props->side_buttons_supported_ &&
        gallery_group_control_id_ != controlled_remote_id_) return;
    action.m.flag = *flag;
  } else {
    return;
  }

  if (kind != 3) FlushPointerMove();
  if (kind == 1) {
    SyncPointerShift(shift);
    ui_->pressed_mouse_buttons.insert(button);
  }
  if (kind == 2) ui_->pressed_mouse_buttons.erase(button);
  ui_->pointer_display = action.mouse_display;
  ui_->pointer_x = point->x;
  ui_->pointer_y = point->y;
  if (kind == 3 && !relative) {
    // Send the first move immediately. Keep the latest absolute endpoint of a
    // burst and flush it before a click or scroll. Relative deltas are additive.
    ui_->pending_move = action;
    ui_->move_session = props;
    const auto delay = ui_->next_pointer_send - std::chrono::steady_clock::now();
    if (delay <= decltype(delay)::zero()) FlushPointerMove();
    else if (!ui_->pointer_timer.running())
      ui_->pointer_timer.start(slint::TimerMode::SingleShot,
          std::chrono::ceil<std::chrono::milliseconds>(delay), [this] { FlushPointerMove(); });
    return;
  }
  SendRemoteInput(action);
}

void GuiApplication::SendScrollInput(float delta_x, float delta_y, float x,
                                     float y, bool shift, bool precise, bool relative) {
  FlushPointerMove();
  auto props = FindRemoteSession(controlled_remote_id_);
  if (!props || !props->peer_ || !props->control_mouse_) {
    return;
  }
  const auto point = relative ? VideoPoint{} : MapRemotePointer(*props, x, y);
  if (!point) {
    return;
  }
  RemoteAction action{};
  action.type = ControlType::mouse;
  action.m.x = point->x;
  action.m.y = point->y;
  action.m.relative = relative;
  action.mouse_display = relative ? -1 : ui_->PointerDisplay(*props);
  const bool vertical = std::abs(delta_y) >= std::abs(delta_x);
  const float delta = vertical ? delta_y : delta_x;
  action.m.flag =
      vertical ? MouseFlag::wheel_vertical : MouseFlag::wheel_horizontal;
  ui_->pointer_display = action.mouse_display;
  ui_->pointer_x = point->x;
  ui_->pointer_y = point->y;
  SyncPointerShift(shift);
  SendRemoteInput(action, delta, precise);
}

#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
KeyboardLayoutMode GuiApplication::CurrentKeyboardLayoutMode() {
  if (controlled_remote_id_.empty()) return KeyboardLayoutMode::Physical;
  if (auto* view = FindStreamView(controlled_remote_id_);
      ui_->input_display < 0 && ui_->gallery_control_id.empty() && view && view->window->get_game_mode_enabled())
    return KeyboardLayoutMode::Physical;
  if (gallery_group_control_id_ != controlled_remote_id_) {
    const auto props = FindRemoteSession(controlled_remote_id_);
    return props ? props->keyboard_layout_mode_.load() : KeyboardLayoutMode::Physical;
  }
  // A group shares one physical key state. Use text only when every
  // recipient can consume the same sequence of commits and shortcuts.
  std::shared_lock lock(remote_sessions_mutex_);
  auto mode = KeyboardLayoutMode::Text;
  bool has_recipient = false;
  for (const auto& [id, props] : remote_sessions_) {
    if (!props || !props->peer_ || props->closing_ || props->view_only_ ||
        props->connection_status_ != MiniRtcConnectionConnected) continue;
    const auto peer_mode = props->keyboard_layout_mode_.load();
    if (peer_mode == KeyboardLayoutMode::Physical) return peer_mode;
    mode = (std::min)(mode, peer_mode);
    has_recipient = true;
  }
  return has_recipient ? mode : KeyboardLayoutMode::Physical;
}
#endif

void GuiApplication::SendKeyInput(const std::string& text, bool pressed,
                                  bool control, bool alt, bool shift,
                                  bool meta) {
  (void)control;
  (void)alt;
  (void)meta;
  auto props = FindRemoteSession(controlled_remote_id_);
  if (!props || !props->peer_ || !props->control_mouse_ ||
      props->connection_status_.load() != MiniRtcConnectionConnected) {
    return;
  }


  // Native capture forwards the event independently. Slint keyboard events
  // are used only by platforms whose native capture backend is unavailable.
  if (keyboard_capturer_is_started_ && !keyboard_capturer_uses_window_events_) {
    return;
  }

#ifdef __APPLE__
  if (IsMacCrossDeskKeyboardEvent()) return;
#endif
  const int virtual_key = SlintKeyToWindowsVk(text);
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  const auto character = DecodeFirstUtf8CodePoint(text);
  const auto layout_mode = CurrentKeyboardLayoutMode();
  if (character > 0x20 && !(character >= 0x7f && character <= 0x9f) &&
      !(character >= 0xF700 && character <= 0xF8FF) &&
      TranslatesLayoutKeys(layout_mode) && (
#if defined(__linux__) && !defined(__OHOS__)
          keyboard_.UsesWaylandWindow() ||
#endif
          !keyboard_.HasWindowPress(virtual_key))) {
    // Slint already provides layout-resolved text when the native hook is unavailable.
    bool text_chord = !control && !alt;
#ifdef _WIN32
    if (!text_chord && !meta && character <= 0xffff &&
        keyboard_.HasWindowPress(VK_RMENU) && !keyboard_.HasWindowPress(VK_LMENU) &&
        !keyboard_.HasWindowPress(VK_RCONTROL)) {
      // Right Alt is also an ordinary shortcut modifier on some layouts.
      const SHORT stroke = VkKeyScanExW(static_cast<wchar_t>(character), GetKeyboardLayout(0));
      text_chord = stroke != -1 && (HIBYTE(stroke) & 6) == 6;  // Ctrl + Alt
    }
#elif defined(__APPLE__)
    // Slint maps Command to control and Control to meta. Option selects characters.
    text_chord = !control;
#endif
    if (!meta && text_chord) {
      const bool prefer_key = text.size() == 1 &&
          ImeTypingKey(character, shift, layout_mode) == virtual_key;
      keyboard_.SyncPointerShift(shift);
      keyboard_.SendWindowKey(virtual_key, pressed, shift, false, text, prefer_key);
      return;
    }
  }
#endif
  keyboard_.SendWindowKey(virtual_key, pressed, shift, text == "\x13");
}

void GuiApplication::OpenFileDialog(const std::string& title,
                                   std::function<void(std::string)> completion) {
  if (!ui_ || exit_) return;
  if (ui_->file_dialog_open) {
    completion({});
    return;
  }
  ui_->file_dialog_open = true;
  std::weak_ptr<void> lifetime = ui_->file_dialog_lifetime;
  auto finished = [this, lifetime, completion = std::move(completion)](std::string path) {
    // Native callbacks can arrive after cancellation during application exit.
    if (lifetime.expired()) return;
    ui_->file_dialog_open = false;
    if (!exit_) completion(std::move(path));
  };
#if defined(__APPLE__)
  OpenNativeFileDialog(title, std::move(finished));
#else
  const char* path =
      tinyfd_openFileDialog(title.c_str(), "", 0, nullptr, nullptr, 0);
  finished(path ? path : "");
#endif
}

#if _WIN32
void GuiApplication::CancelReceiveFolderDialog() {
  auto& picker = ui_->receive_folder_dialog;
  if (!picker) return;
  picker->stop.request_stop();
  ui_->Window(picker->gallery)->set_receive_folder_pending(false);
  picker.reset();
  ui_->file_dialog_open = false;
}

void GuiApplication::PollReceiveFolderDialog() {
  auto& picker = ui_->receive_folder_dialog;
  if (!picker || picker->result.wait_for(0ms) != std::future_status::ready) return;

  auto& window = ui_->Window(picker->gallery);
  try {
    const auto path = picker->result.get();
    if (window->get_settings_open() && !path.empty()) {
      window->set_file_save_path(UiText(path));
    }
  } catch (const std::exception& error) {
    LOG_WARN("Windows folder selection failed: {}", error.what());
  }
  window->set_receive_folder_pending(false);
  picker.reset();
  ui_->file_dialog_open = false;
}
#endif

std::string GuiApplication::DiagnosticReport(bool failure) const {
  const bool custom = config_center_->IsSelfHosted();
  const auto host = custom ? config_center_->GetSignalServerHost() : config_center_->GetDefaultServerHost();
  const int port = custom ? config_center_->GetSignalServerPort() : config_center_->GetDefaultSignalServerPort();
  char report[2048]{};
  if (MiniRtcReadDiagnosticReport(DiagnosticDirectory().c_str(), host.c_str(), port,
                                  failure, report, sizeof(report)) != 0) return {};
  return std::string("CrossDesk ") + CROSSDESK_VERSION + " (" + SDL_GetPlatform() + ")\n" + report;
}

void GuiApplication::ExportDiagnosticLogs() {
  if (!ui_ || exit_ || ui_->file_dialog_open || ui_->diagnostic_export.valid()) return;
  ui_->file_dialog_open = true;
  for (const auto& window : {ui_->main, ui_->wall}) {
    window->set_feedback_exporting(true);
    window->set_feedback_status("");
    window->set_feedback_saved_path("");
    window->set_feedback_succeeded(false);
  }
  const auto filename = feedback::DiagnosticFileName();
  const auto title = localization::Literal("导出诊断日志", localization_language_index_);
  std::weak_ptr<void> lifetime = ui_->file_dialog_lifetime;
  auto finished = [this, lifetime](std::string path) {
    if (lifetime.expired()) return;
    ui_->file_dialog_open = false;
    if (exit_) return;
    if (path.empty()) {
      for (const auto& window : {ui_->main, ui_->wall}) window->set_feedback_exporting(false);
      return;
    }
    try {
      auto destination = PathFromUtf8(path);
      auto extension = destination.extension().string();
      std::transform(extension.begin(), extension.end(), extension.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (extension != ".zip") {
        destination += ".zip";
        path += ".zip";
        // The save dialog only confirms replacement of the original path.
        if (std::filesystem::exists(destination)) throw std::runtime_error("Destination exists");
      }
#ifdef __OHOS__
      // The folder picker cannot confirm replacement of an existing archive.
      if (std::filesystem::exists(destination)) throw std::runtime_error("Destination exists");
#endif
      ui_->diagnostic_saved_path = path;
      get_logger()->flush();
      feedback::DiagnosticLogDirectories directories{};
      directories.application = exec_log_path_;
      directories.transport = dll_log_path_;
#ifdef _WIN32
      directories.user_profile = platform::GetLogPath("CrossDesk");
      if (managed_host_frontend_) {
        directories.host = PathFromUtf8(local_host_status_.diagnostic_log_directory);
        directories.host_components = PathFromUtf8(local_host_status_.diagnostic_component_directory);
        directories.using_last_host_directories = !local_host_ || !local_host_->Connected() ||
            !local_host_status_.values.contains("diagnostic_log_directory");
      }
#endif
      ui_->diagnostic_export = std::async(std::launch::async,
          [directories = std::move(directories), destination] {
            return feedback::ExportDiagnostics(directories, destination, CROSSDESK_VERSION);
          });
    } catch (...) {
      for (const auto& window : {ui_->main, ui_->wall}) {
        window->set_feedback_exporting(false);
        window->set_feedback_status(UiText(localization::Literal(
            "无法保存诊断包，请选择其他位置重试。", localization_language_index_)));
      }
    }
  };
#if defined(__APPLE__)
  SaveNativeFileDialog(title, filename, std::move(finished));
#elif defined(__OHOS__)
  const char* folder = tinyfd_selectFolderDialog(title.c_str(), "");
  finished(folder ? std::string(folder) + "/" + filename : "");
#else
  const char* filters[] = {"*.zip"};
  const char* path = tinyfd_saveFileDialog(title.c_str(), filename.c_str(), 1,
                                         filters, "ZIP archive");
  finished(path ? path : "");
#endif
}

void GuiApplication::PollDiagnosticExport() {
  if (!ui_->diagnostic_export.valid() ||
      ui_->diagnostic_export.wait_for(0ms) != std::future_status::ready) return;
  feedback::ExportResult result{feedback::ExportError::write_failed};
  try { result = ui_->diagnostic_export.get(); } catch (...) {}
  const char* message = "无法保存诊断包，请选择其他位置重试。";
  switch (result.error) {
    case feedback::ExportError::none:
      message = "诊断日志已导出，请将 ZIP 附到 GitHub Issue。"; break;
    case feedback::ExportError::no_logs:
      message = "没有找到可导出的日志。"; break;
    case feedback::ExportError::read_failed:
      message = "无法读取日志，请稍后重试。"; break;
    case feedback::ExportError::write_failed: break;
  }
  const bool succeeded = result.error == feedback::ExportError::none;
  for (const auto& window : {ui_->main, ui_->wall}) {
    window->set_feedback_exporting(false);
    window->set_feedback_succeeded(succeeded);
    window->set_feedback_status(UiText(localization::Literal(message, localization_language_index_)));
    window->set_feedback_saved_path(UiText(succeeded ? ui_->diagnostic_saved_path : ""));
  }
}

bool GuiApplication::OpenUrl(const std::string& url) {
  return SDL_OpenURL(url.c_str());
}

void GuiApplication::SyncAudioPlayback() {
  const bool wall_open = ui_ && ui_->wall->window().is_visible();

  std::lock_guard delivery_lock(audio_delivery_mutex_);
  std::shared_lock lock(remote_sessions_mutex_);
  for (const auto& [id, props] : remote_sessions_) {
    const bool allowed = !props->closing_ &&
        props->connection_status_ == MiniRtcConnectionConnected &&
        props->audio_capture_button_pressed_ &&
        (props->stream_window_open_ || (wall_open && props->wall_managed_));
    if (props->audio_allowed_.exchange(allowed) != allowed)
      props->preview_needs_sync_ = true;
    if (!allowed) devices_.ClearAudio(id);
  }
}

void GuiApplication::ReleasePressedInput(bool preserve_local_ui) {
  ui_->pending_move.reset();
  ui_->pointer_timer.stop();
  ui_->next_pointer_send = {};
  {
    std::shared_lock lock(remote_sessions_mutex_);
    for (const auto& [_, session] : remote_sessions_) session->scroll_ = {};
  }
  ResetPointerMotion();
  keyboard_.ForceReleasePressedKeys();
  auto* view = FindStreamView(controlled_remote_id_);
#ifndef __OHOS__
  if (view) view->file_drag.reset();
#endif
  if (view && ui_->gallery_control_id.empty()) EndGameMouse(*view);
  ReleasePressedMouseButtons();
  if (view && ui_->gallery_control_id.empty()) {
    if (preserve_local_ui) view->window->invoke_reset_pressed_input();
    else view->window->invoke_reset_input_state();
  }
}

void GuiApplication::ReleasePressedMouseButtons(bool relative, int only_button) {
  for (int button : ui_->pressed_mouse_buttons) {
    if (only_button && button != only_button) continue;
    RemoteAction action{};
    action.type = ControlType::mouse;
    action.m = {};
    action.m.relative = relative;
    action.mouse_display = ui_->pointer_display;
    action.m.x = ui_->pointer_x;
    action.m.y = ui_->pointer_y;
    const auto flag = PointerButtonFlag(button, false);
    if (!flag) continue;
    action.m.flag = *flag;
    SendRemoteInput(action);
  }
  if (only_button) ui_->pressed_mouse_buttons.erase(only_button);
  else ui_->pressed_mouse_buttons.clear();
}

void GuiApplication::ReleaseInput(bool preserve_local_ui) {
  if (ui_->releasing_input) return;
  ui_->releasing_input = true;
  clipboard_.SetInputCaptured(nullptr);
  focus_on_stream_window_ = false;
  devices_.StopKeyboardCapturer();
#if defined(__linux__) && !defined(__OHOS__)
  keyboard_.SetWaylandSurface(nullptr);
  devices_.SetXWaylandKeyboardWindow(0);
#endif
  ReleasePressedInput(preserve_local_ui);
  if (auto props = FindRemoteSession(controlled_remote_id_)) {
    ++props->input_generation_;
    props->legacy_display_input_.DiscardPending();
    props->clipboard_focused_ = false;
  }
  controlled_remote_id_.clear();
  ui_->input_display = -1;
  start_keyboard_capturer_ = false;
  ui_->releasing_input = false;
}

void GuiApplication::ReleaseControl(bool preserve_local_ui) {
  if (ui_->releasing_input) return;
  auto gallery = FindRemoteSession(ui_->gallery_control_id);
  if (gallery) gallery->clipboard_target_ = RemoteSession::ClipboardTarget::Inactive;
  ReleaseInput(preserve_local_ui);
  gallery_group_control_id_.clear();
  ui_->wall->set_gallery_group_controlling(false);
  ui_->wall->set_gallery_remote_cursor_shape(
      static_cast<int>(RemoteCursorShape::default_cursor));
  if (!ui_->gallery_control_id.empty()) {
    ui_->gallery_control_id.clear();
    ui_->wall->set_gallery_controlling(false);
    if (gallery) {
      gallery->control_mouse_ = ui_->gallery_previous_mouse_control;
      gallery->enable_mouse_control_ = gallery->control_mouse_;
    }
  }
}

void GuiApplication::ShowGalleryWindow() {
  if (!ui_ || support_config_.enabled) return;
  auto& window = ui_->wall->window();
  if (!window.is_visible()) {
    ReleaseControl();
    std::vector<std::shared_ptr<RemoteSession>> sessions;
    {
      std::shared_lock lock(remote_sessions_mutex_);
      for (const auto& [_, props] : remote_sessions_)
        if (props && !props->closing_) sessions.push_back(props);
    }
    for (const auto& props : sessions) MuteRemoteAudio(props);
    if (!ui_->gallery_shown) {
      ui_->gallery_window.BeginRestore();
      RestoreWindowGeometry(true, true);
      ui_->gallery_shown = true;
    }
    need_to_send_recent_connections_ = true;
    ui_->wall->show();
  }
  window.set_minimized(false);
#if defined(__APPLE__)
  ConfigureMainWindowChrome(window.appkit_view(), true);
  MacActivateWindow(window.appkit_view());
  ui_->gallery_native_titlebar_attempts = 30;
#elif defined(_WIN32)
  ConfigureWindowsWindowIcons(window.win32_hwnd());
  SetForegroundWindow(window.win32_hwnd());
#elif defined(__linux__) && !defined(__OHOS__)
  if (!ui_->x11_focus_display) ui_->x11_focus_display = XOpenDisplay(nullptr);
  X11ActivateWindow(ui_->x11_focus_display, std::string(ui_->wall->get_window_title()));
#endif
  ui_->gallery_synced = {};
  SyncGallery();
}

void GuiApplication::CloseGalleryWindow() {
  if (!ui_) return;
  ui_->wall->set_support_queue_open(false);
  if (ui_->wall->get_lan_open()) {
    ui_->wall->invoke_lan_cancel_connect();
    ui_->wall->set_lan_open(false);
  }
  ReleaseControl();
  // Snapshot all receivers, not just the current wall page/group. Include
  // requests without a live session so no queued work can reconnect on close.
  std::set<std::string> disconnect_ids;
  {
    std::shared_lock lock(remote_sessions_mutex_);
    for (const auto& [id, _] : remote_sessions_) disconnect_ids.insert(id);
  }
  for (const auto& [id, _] : pending_reconnects_) disconnect_ids.insert(id);
  for (const auto& operation : ui_->batch_operations)
    disconnect_ids.insert(operation.id);
  {
    std::lock_guard lock(pending_presence_probe_mutex_);
    if (!pending_presence_remote_id_.empty())
      disconnect_ids.insert(pending_presence_remote_id_);
  }
  // Reuse explicit disconnect: cancel retries, release input/media resources,
  // and queue peer teardown without waiting for the transport on the UI thread.
  for (const auto& id : disconnect_ids) DisconnectSession(id);
  need_to_rejoin_ = false;
  ui_->wall->invoke_reset_gallery_transient();
  ui_->wall->set_alias_open(false);
  ui_->wall->set_rename_group_open(false);
  ui_->wall->set_delete_open(false);
  ui_->wall->set_device_group_open(false);
  ui_->wall->set_self_host_settings_open(false);
  ui_->wall->set_settings_open(false);
  ui_->wall->set_about_open(false);
  ui_->wall->set_messages_open(false);
  ResetSettingsUi(true);
  ui_->gallery_requested_auth.clear();
  ui_->gallery_auth_id.clear();
  show_connection_status_window_ = false;
  SyncConnectionDialog();
  SyncWindowGeometry(true);
  ui_->gallery_transition.Cancel();
  ui_->wall->set_gallery_transitioning(false);
  ui_->window_saved = {};
  SaveGalleryWindowState();
#if defined(__APPLE__)
  // Restore application presentation options while the wall is hidden. Its
  // remembered fullscreen preference is applied again on the next open.
  if (IsGalleryWindowFullscreen()) {
    SetGalleryWindowFullscreen(false);
    ui_->gallery_window.BeginRestore();
  }
#endif
  ui_->wall->hide();
  PollSupportQueue();
  ui_->gallery_synced = {};
  SyncGallery();
  SyncStreamWindows();
}

void GuiApplication::ToggleGalleryFullscreen() {
  if (!ui_ || !ui_->wall->window().is_visible() ||
      ui_->gallery_transition.Active()) return;
#if defined(__APPLE__)
  const bool fullscreen = IsGalleryWindowFullscreen();
#else
  const bool fullscreen = ui_->wall->window().is_fullscreen();
#endif
  const bool target = !(ui_->gallery_window.Restoring()
                            ? ui_->gallery_window.wall_fullscreen : fullscreen);
  ui_->gallery_transition.Begin(target, std::chrono::steady_clock::now());
  // Fullscreen only changes presentation. End held gestures before blocking
  // input, but retain the controlled session and its keyboard focus.
  if (!ui_->gallery_control_id.empty()) ReleasePressedInput();
  ui_->wall->set_gallery_transitioning(true);
  ui_->gallery_synced = {};
}

void GuiApplication::SaveGalleryWindowState() {
  if (ui_->wall->get_gallery_resizing() || ui_->connection_window.Restoring() ||
      (ui_->wall->window().is_visible() && ui_->gallery_window.Restoring()) ||
      ui_->gallery_transition.Active()) return;
  const auto now = std::chrono::steady_clock::now();
  if (now - ui_->window_saved > 1s || exit_) {
    nlohmann::json state{{"version", 2},
                         {"tile_width", ui_->wall->get_gallery_tile_width()},
                         {"focus_rail_height", ui_->wall->get_gallery_focus_rail_height()},
                         {"fullscreen", ui_->gallery_window.wall_fullscreen},
                         {"maximized", ui_->gallery_window.wall_maximized}};
    if (ui_->gallery_window.wall_size) {
      state["width"] = int(std::lround(ui_->gallery_window.wall_size->width));
      state["height"] = int(std::lround(ui_->gallery_window.wall_size->height));
    }
    if (ui_->gallery_window.wall_position) {
      state["wall_x"] = ui_->gallery_window.wall_position->x;
      state["wall_y"] = ui_->gallery_window.wall_position->y;
    }
    if (ui_->connection_window.connection_position) {
      state["connection_x"] = ui_->connection_window.connection_position->x;
      state["connection_y"] = ui_->connection_window.connection_position->y;
    }
    const auto text = state.dump();
    if (text != ui_->saved_window_signature &&
        gallery::WriteAtomically(std::filesystem::path(cache_path_) / "deskhub.json.window", text))
      ui_->saved_window_signature = text;
    ui_->window_saved = now;
  }
}

bool GuiApplication::AddGalleryDevice(const std::string& input,
                                      const std::string& password,
                                      const std::string& group,
                                      bool remember_password, bool direct) {
  const auto error = [this](const char* zh) {
    ui_->wall->set_gallery_notice(UiText(
        localization::Literal(zh, localization_language_index_).c_str()));
    return false;
  };
  auto updated = ui_->gallery;
  std::string id;
  if (direct) {
    if (!LanAvailable()) return error("IP 连接未就绪");
    try {
      id = updated.RegisterLanEndpoint(Trim(input));
    } catch (const std::exception& e) {
      ui_->wall->set_gallery_notice(
          ui_->wall->global<ui::LanStrings>().invoke_error_message(UiText(e.what())));
      return false;
    }
    if (!lan::ValidPassword(password))
      return error("访问密码必须为 6 位英文字母或数字，区分大小写。");
  } else {
    id = gallery::Workspace::NormalizeId(input);
    if (!gallery::Workspace::ValidId(id))
      return error("请输入有效的 9 位设备 ID");
    if (!lan::ValidPassword(password))
      return error("访问密码必须为 6 位英文字母或数字，区分大小写。");
    if (!signal_connected_ && !DetachedHostFrontend())
      return error("尚未连接服务器，请稍后重试");
  }
  using State = SlintUi::BatchOperation::State;
  for (const auto& operation : ui_->batch_operations)
    if (operation.id == id && operation.action == "connect" &&
        (operation.state == State::Queued || operation.state == State::Running))
      return error("该设备正在连接，请稍候");

  auto target_group = group;
  const auto validation = ui_->gallery.ResolveAssignmentGroup(
      target_group, ReservedGroupNames(localization_language_index_));
  if (const auto* message = GroupNameErrorMessage(validation)) return error(message);
  updated.Add(id, target_group);
  if (!updated.Save(ui_->gallery_path))
    return error("保存失败，请重试");
  ui_->gallery = std::move(updated);
  ui_->gallery_hidden_active_ids.erase(id);
  if (auto props = FindRemoteSession(id)) {
    props->wall_managed_ = true;
    MuteRemoteAudio(props);
  }
  for (auto& operation : ui_->batch_operations)
    if (operation.id == id && operation.action == "connect" &&
        operation.state == State::AwaitingPassword)
      operation.state = State::Finished;
  SlintUi::BatchOperation operation;
  operation.id = id;
  operation.action = "connect";
  operation.password = password;
  operation.remember_password = remember_password;
  ui_->batch_operations.push_back(std::move(operation));
  if (!direct) ui_->gallery_requested_auth = id;
  ui_->gallery_focus.clear();
  ui_->wall->set_gallery_group_index(0);
  const auto ids = ui_->gallery.Ids();
  ui_->gallery.page = (std::find(ids.begin(), ids.end(), id) - ids.begin()) /
                      ui_->gallery.capacity;
  ui_->gallery_synced = {};
  ui_->wall->set_gallery_notice("");
  return true;
}

bool GuiApplication::ImportGalleryRecent(const std::string& input_group) {
  auto updated = ui_->gallery;
  std::vector<std::string> ids;
  for (size_t i = 0; i < ui_->gallery_recent_model->row_count(); ++i) {
    const auto device = ui_->gallery_recent_model->row_data(i);
    if (device && device->selected && !device->added &&
        !ui_->gallery.Contains(std::string(device->id))) {
      if (device->endpoint.empty()) {
        ids.emplace_back(device->id);
      } else {
        try {
          ids.push_back(updated.RegisterLanEndpoint(std::string(device->endpoint)));
        } catch (const std::exception& e) {
          ui_->wall->set_gallery_notice(
              ui_->wall->global<ui::LanStrings>().invoke_error_message(UiText(e.what())));
          return false;
        }
      }
    }
  }
  if (ids.empty()) return false;
  auto group = input_group;
  const auto validation = ui_->gallery.ResolveAssignmentGroup(
      group, ReservedGroupNames(localization_language_index_));
  if (const auto* message = GroupNameErrorMessage(validation)) {
    ui_->wall->set_gallery_notice(
        UiText(localization::Literal(message, localization_language_index_)));
    return false;
  }
  updated.AddMany(ids, group);
  if (!updated.Save(ui_->gallery_path)) {
    ui_->wall->set_gallery_notice(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  ui_->gallery = std::move(updated);
  // Import only membership. Existing recent credentials remain in their own
  // store and are looked up by the normal connect action when requested.
  for (const auto& id : ids) {
    ui_->gallery_hidden_active_ids.erase(id);
    if (auto props = FindRemoteSession(id)) {
      props->wall_managed_ = true;
      MuteRemoteAudio(props);
    }
  }
  ui_->gallery_focus.clear();
  ui_->gallery.selected.clear();
  ui_->wall->set_gallery_batch(false);
  const int group_index = group.empty() ? 0 :
      int(std::find(ui_->gallery.groups.begin(), ui_->gallery.groups.end(), group) -
          ui_->gallery.groups.begin()) + 1;
  ui_->wall->set_gallery_group_index(group_index);
  const auto visible = ui_->gallery.Ids(group);
  ui_->gallery.page = (std::find(visible.begin(), visible.end(), ids.front()) -
                      visible.begin()) / ui_->gallery.capacity;
  ui_->gallery_synced = {};
  ui_->wall->set_gallery_notice("");
  return true;
}

void GuiApplication::DeviceGroupAction(const std::string& action,
                                      const std::string& value,
                                      bool gallery_window) {
  auto& editor = ui_->group_editors[gallery_window];
  auto& main = ui_->Window(gallery_window);
  main->set_device_group_error("");
  if (action == "close") {
    editor.id.clear();
    editor.options->set_vector({});
  } else if (action == "open") {
    editor.id = value;
    std::vector<ui::DeviceGroupOption> options;
    options.push_back({"", true});
    for (const auto& name : ui_->gallery.groups) {
      const bool selected = std::any_of(
          ui_->gallery.members.begin(), ui_->gallery.members.end(),
          [&](const auto& m) { return m.id == value && m.group == name; });
      options.push_back({UiText(name), selected});
      if (selected) options.front().selected = false;
    }
    editor.options->set_vector(options);
    main->set_device_group_options(editor.options);
  } else if (action == "toggle" && !editor.id.empty()) {
    bool grouped = false;
    for (size_t i = 1; i < editor.options->row_count(); ++i) {
      auto option = *editor.options->row_data(i);
      if (value.empty()) option.selected = false;
      else if (std::string(option.name) == value) option.selected = !option.selected;
      grouped |= option.selected;
      editor.options->set_row_data(i, option);
    }
    editor.options->set_row_data(0, {"", !grouped});
    if (value.empty()) main->set_device_group_new_name("");
  }
}

bool GuiApplication::SaveDeviceGroups(const std::string& new_group,
                                      bool gallery_window) {
  auto& editor = ui_->group_editors[gallery_window];
  auto& main = ui_->Window(gallery_window);
  const auto& id = editor.id;
  if (!gallery::Workspace::ValidMemberId(id)) return false;
  std::vector<std::string> names;
  for (size_t i = 0; i < editor.options->row_count(); ++i) {
    const auto option = *editor.options->row_data(i);
    if (option.selected && !option.name.empty()) names.emplace_back(option.name);
  }
  auto name = new_group;
  const auto validation = ui_->gallery.ResolveAssignmentGroup(
      name, ReservedGroupNames(localization_language_index_));
  if (const auto* message = GroupNameErrorMessage(validation)) {
    main->set_device_group_error(
        UiText(localization::Literal(message, localization_language_index_)));
    return false;
  }
  if (!name.empty()) names.push_back(name);

  auto updated = ui_->gallery;
  if (!updated.SetGroups(id, names) || !updated.Save(ui_->gallery_path)) {
    main->set_device_group_error(UiText(
        localization::Literal("保存失败，请重试", localization_language_index_)));
    return false;
  }
  constexpr int kGallerySystemGroupCount = 4;
  // Removing an empty group shifts indices. Retain the filter by name instead
  // of accidentally switching to a different group at the old index.
  const int index = ui_->wall->get_gallery_group_index();
  const auto current =
      index >= kGallerySystemGroupCount &&
              index - kGallerySystemGroupCount < int(ui_->gallery.groups.size())
          ? ui_->gallery.groups[index - kGallerySystemGroupCount]
          : std::string{};
  ui_->gallery = std::move(updated);
  if (index < kGallerySystemGroupCount) {
    ui_->wall->set_gallery_group_index(index);
  } else {
    const auto found = std::find(ui_->gallery.groups.begin(),
                                 ui_->gallery.groups.end(), current);
    ui_->wall->set_gallery_group_index(
        found == ui_->gallery.groups.end()
            ? 0
            : int(found - ui_->gallery.groups.begin()) + kGallerySystemGroupCount);
  }
  // Group edits never enroll or unhide a device, or take ownership of an
  // existing session. Only the explicit wall-add actions do that.
  ui_->gallery_synced = {};
  main->set_device_group_error("");
  SyncMainWindow();
  SyncGallery();
  return true;
}

bool GuiApplication::RenameGroup(const std::string& old_name,
                                 const std::string& new_name,
                                 bool gallery_window) {
  auto& window = ui_->Window(gallery_window);
  const auto fail = [&](const char* key) {
    window->set_rename_group_error(
        UiText(localization::Literal(key, localization_language_index_)));
    return false;
  };
  const auto trimmed = gallery::Workspace::TrimGroupName(new_name);
  if ((new_name == old_name || trimmed == old_name) && ui_->gallery.HasGroup(old_name)) {
    window->set_rename_group_error("");
    return true;
  }
  const auto validation = ui_->gallery.ValidateRenameGroup(
      old_name, new_name, ReservedGroupNames(localization_language_index_));
  if (const auto* message = GroupNameErrorMessage(validation)) return fail(message);

  auto updated = ui_->gallery;
  if (!updated.RenameGroup(old_name, trimmed) ||
      !updated.Save(ui_->gallery_path)) {
    return fail("保存失败，请重试");
  }

  constexpr int kGallerySystemGroupCount = 4;
  const int wall_index = ui_->wall->get_gallery_group_index();
  std::string wall_group =
      wall_index >= kGallerySystemGroupCount &&
              wall_index - kGallerySystemGroupCount < int(ui_->gallery.groups.size())
          ? ui_->gallery.groups[wall_index - kGallerySystemGroupCount]
          : std::string{};
  if (wall_group == old_name) wall_group = trimmed;

  ui_->gallery = std::move(updated);
  if (wall_index < kGallerySystemGroupCount) {
    ui_->wall->set_gallery_group_index(wall_index);
  } else if (wall_group.empty()) {
    ui_->wall->set_gallery_group_index(0);
  } else {
    const auto found = std::find(ui_->gallery.groups.begin(),
                                 ui_->gallery.groups.end(), wall_group);
    ui_->wall->set_gallery_group_index(
        found == ui_->gallery.groups.end()
            ? 0
            : int(found - ui_->gallery.groups.begin()) + kGallerySystemGroupCount);
  }
  if (ui_->recent_group_filter == old_name)
    ui_->recent_group_filter = trimmed;
  if (std::string(ui_->wall->get_gallery_import_group()) == old_name)
    ui_->wall->set_gallery_import_group(UiText(trimmed));

  // Keep any open device group dialogs in both windows synchronized in place.
  for (auto& editor : ui_->group_editors) {
    for (size_t row = 1; row < editor.options->row_count(); ++row) {
      auto option = *editor.options->row_data(row);
      if (std::string(option.name) == old_name) {
        option.name = UiText(trimmed);
        editor.options->set_row_data(row, option);
      }
    }
  }
  window->set_rename_group_error("");
  ui_->gallery_synced = {};
  SyncMainWindow();
  SyncGallery();
  return true;
}

bool GuiApplication::DeleteGroup(const std::string& name) {
  auto updated = ui_->gallery;
  if (!updated.DeleteGroup(name)) return true;
  if (!updated.Save(ui_->gallery_path)) return false;

  constexpr int kGallerySystemGroupCount = 4;
  const auto removed = std::find(ui_->gallery.groups.begin(), ui_->gallery.groups.end(), name);
  const int removed_index = int(removed - ui_->gallery.groups.begin()) + kGallerySystemGroupCount;
  const int selected = ui_->wall->get_gallery_group_index();
  ui_->gallery = std::move(updated);
  if (selected == removed_index) ui_->wall->set_gallery_group_index(0);
  else if (selected > removed_index) ui_->wall->set_gallery_group_index(selected - 1);
  if (ui_->recent_group_filter == name) ui_->recent_group_filter.reset();

  // A device editor can still be open in the other window.
  for (auto& editor : ui_->group_editors) {
    if (editor.options->row_count() == 0) continue;
    std::vector<ui::DeviceGroupOption> options;
    for (size_t row = 0; row < editor.options->row_count(); ++row) {
      auto option = *editor.options->row_data(row);
      if (std::string(option.name) != name) options.push_back(option);
    }
    options.front().selected = std::none_of(options.begin() + 1, options.end(),
        [](const auto& option) { return option.selected; });
    editor.options->set_vector(options);
  }
  ui_->gallery_synced = {};
  SyncMainWindow();
  SyncGallery();
  return true;
}

void GuiApplication::GalleryAction(const std::string& action,
                                   const std::string& value,
                                   bool gallery_window) {
  if (action == "input-focus") {
    if (gallery_window && !ui_->gallery_control_id.empty()) {
      ui_->gallery_video_focused = value == "gained";
      SyncGalleryInputFocus();
    }
    return;
  }
  using OperationState = SlintUi::BatchOperation::State;
  auto& wall = ui_->gallery;
  ui_->gallery_synced = {};
  if (action == "settings-open") {
    ReleaseControl();
    ResetSettingsUi(gallery_window);
    return;
  }
  if (action == "network-open") {
    ReleaseControl();
    ui_->gallery_network_synced = {};
    return;
  }
  const auto tr = [this](const char* zh) {
    return UiText(localization::Literal(zh, localization_language_index_).c_str());
  };
  if (action == "recent-open") {
    ReleaseControl();
    need_to_send_recent_connections_ = true;
    ui_->wall->set_gallery_notice("");
    constexpr int kGallerySystemGroupCount = 4;
    const int group_index = ui_->wall->get_gallery_group_index();
    ui_->wall->set_gallery_import_group(UiText(
        group_index >= kGallerySystemGroupCount &&
                group_index - kGallerySystemGroupCount < int(wall.groups.size())
            ? wall.groups[group_index - kGallerySystemGroupCount] : ""));
    std::vector<ui::GalleryRecentDevice> devices;
    std::set<std::string> seen;
    int available = 0;
    for (const auto& [_, recent] : recent_connections_) {
      if (!recent.controller_id.empty()) continue;
      const bool direct = !recent.lan.address.empty();
      const auto id = direct ? Thumbnail::LanRecordId(recent.lan.address, recent.lan.port)
                             : recent.remote_id;
      if (!gallery::Workspace::ValidMemberId(id) || !seen.insert(id).second) continue;
      ui::GalleryRecentDevice device{};
      device.id = UiText(id);
      if (direct) device.endpoint = UiText(lan::FormatEndpoint(recent.lan.address, recent.lan.port));
      device.name = UiText(settings_.RecentConnectionDisplayName(recent));
      device.online = !direct && device_presence_cache_.IsOnline(id);
      device.added = wall.Contains(id);
      device.selected = device.added;
      if (!device.added) ++available;
      devices.push_back(std::move(device));
    }
    ui_->gallery_recent_model->set_vector(std::move(devices));
    ui_->wall->set_gallery_recent_devices(ui_->gallery_recent_model);
    ui_->wall->set_gallery_recent_selected(0);
    ui_->wall->set_gallery_recent_available(available);
    return;
  }
  if (action == "recent-close") {
    ui_->gallery_recent_model->set_vector({});
    ui_->wall->set_gallery_recent_selected(0);
    ui_->wall->set_gallery_recent_available(0);
    ui_->wall->set_gallery_notice("");
    return;
  }
  if (action == "recent-select" || action == "recent-all") {
    const bool select_all = ui_->wall->get_gallery_recent_selected() <
                           ui_->wall->get_gallery_recent_available();
    int count = 0;
    for (size_t i = 0; i < ui_->gallery_recent_model->row_count(); ++i) {
      auto device = *ui_->gallery_recent_model->row_data(i);
      if (device.added) continue;
      if (action == "recent-all" || std::string(device.id) == value) {
        device.selected = action == "recent-all" ? select_all : !device.selected;
        ui_->gallery_recent_model->set_row_data(i, device);
      }
      if (device.selected) ++count;
    }
    ui_->wall->set_gallery_recent_selected(count);
    return;
  }
  if (action == "add-open") {
    ui_->wall->set_gallery_notice("");
    return;
  } else if (action == "group") {
    ReleaseControl();
    wall.page = 0;
    wall.selected.clear();
    ui_->gallery_focus.clear();
  } else if (action == "selection" || action == "view-mode") {
    ReleaseControl();
    wall.selected.clear();
    ui_->gallery_focus.clear();
  } else if (action == "select") {
    if (!wall.selected.erase(value)) wall.selected.insert(value);
  } else if (action == "all-select") {
    wall.ToggleSelectAll(ui_->gallery_ids);
  } else if (action == "page") {
    ReleaseControl();
    wall.page += value == "next" ? 1 : -1;
    ui_->gallery_focus.clear();
  } else if (action == "focus") {
    ReleaseControl();
    ui_->gallery_focus = value;
  } else if (action == "group-release") {
    // Flush releases to the old group before returning to single-device input.
    ReleasePressedInput();
    gallery_group_control_id_.clear();
    ui_->wall->set_gallery_group_controlling(false);
    if (auto viewer = FindRemoteSession(ui_->gallery_control_id))
      CaptureClipboard(viewer, RemoteSession::ClipboardTarget::Gallery);
  } else if (action == "control" || action == "group-control") {
    if (!gallery_window || !ui_->wall->window().is_visible() ||
        ui_->wall->get_support_queue_open())
      return;
    ReleaseControl();
    auto props = FindRemoteSession(value);
    if (value != ui_->gallery_focus || !props || props->view_only_ || !props->peer_ ||
        props->closing_ ||
        props->connection_status_ != MiniRtcConnectionConnected)
      return;
    {
      std::lock_guard lock(props->gallery_frame_mutex_);
      if (!props->gallery_rgba_ ||
          std::chrono::steady_clock::now() - props->gallery_frame_at_ > 5s)
        return;
    }
    // Observe any pre-existing copy before selecting a new file recipient.
    clipboard_.HandleLocalUpdate();
    ui_->gallery_previous_mouse_control = props->control_mouse_;
    ui_->gallery_video_focused = true;
    ui_->gallery_control_id = props->remote_id_;
    controlled_remote_id_ = props->remote_id_;
    if (action == "group-control") gallery_group_control_id_ = props->remote_id_;
    ui_->wall->set_gallery_group_controlling(!gallery_group_control_id_.empty());
    props->control_mouse_ = true;
    props->enable_mouse_control_ = true;
    CaptureClipboard(props, gallery_group_control_id_.empty()
                                ? RemoteSession::ClipboardTarget::Gallery
                                : RemoteSession::ClipboardTarget::Inactive);
    // The gallery window FocusScope owns keyboard input. Native capture stays
    // off so local toolbar/menu events never leak into this remote session.
    start_keyboard_capturer_ = false;
#if defined(__linux__) && !defined(__OHOS__)
    keyboard_.SetWaylandSurface(ui_->wall->window().wayland_surface());
#endif
#ifdef __APPLE__
    devices_.UpdateMacRelayTarget(!ui_->gallery_transition.Active());
#endif
    ui_->wall->set_gallery_controlling(true);
  } else if (action == "toggle-favorite") {
    if (!value.empty()) {
      auto updated = wall;
      if (updated.ToggleProfileFavorite(value) &&
          updated.Save(ui_->gallery_path)) {
        wall = std::move(updated);
        ui_->gallery_synced = {};
      }
    }
  } else if (action == "select-method") {
    const auto sep = value.find('|');
    if (sep != std::string::npos) {
      const std::string current_id = value.substr(0, sep);
      const std::string target_id = value.substr(sep + 1);
      if (!target_id.empty()) {
        auto updated = wall;
        if (updated.SelectPreferredMethod(current_id, target_id) &&
            updated.Save(ui_->gallery_path)) {
          wall = std::move(updated);
          if (ui_->gallery_focus == current_id) ui_->gallery_focus = target_id;
          if (wall.selected.erase(current_id)) wall.selected.insert(target_id);
          ui_->gallery_synced = {};
          // If the device is currently live on the old method, switch over.
          if (current_id != target_id) {
            if (auto live = FindRemoteSession(current_id);
                live && !live->closing_ &&
                live->connection_status_ ==
                    MiniRtcConnectionStatus::MiniRtcConnectionConnected) {
              DisconnectSession(current_id);
              GalleryAction("connect", target_id);
              return;
            }
          }
        }
      }
    }
  } else if (action == "remove") {
    ReleaseControl();
    auto updated = wall;
    constexpr int kGallerySystemGroupCount = 4;
    const int group_index = ui_->wall->get_gallery_group_index();
    const std::string group =
        group_index >= kGallerySystemGroupCount &&
                group_index - kGallerySystemGroupCount < int(wall.groups.size())
            ? wall.groups[group_index - kGallerySystemGroupCount]
            : "";
    updated.Remove(value, group);
    if (updated.Save(ui_->gallery_path)) {
      wall = std::move(updated);
      if (group_index < kGallerySystemGroupCount) {
        ui_->wall->set_gallery_group_index(group_index);
      } else {
        const auto retained =
            std::find(wall.groups.begin(), wall.groups.end(), group);
        ui_->wall->set_gallery_group_index(
            retained == wall.groups.end()
                ? 0
                : int(retained - wall.groups.begin()) + kGallerySystemGroupCount);
      }
      // Only removing from All devices hides an active/recent session. Removing a
      // group assignment still leaves the device enrolled in the wall.
      if (group.empty())
        ui_->gallery_hidden_active_ids.insert(value);
      ui_->gallery_focus.clear();
    }
  } else if (action == "release") {
    ReleaseControl();
  } else if (action == "open-file-transfer" || action == "open-terminal") {
    const int mode = (action == "open-file-transfer") ? 1 : 2;
    if (value.empty()) return;
    ReleaseControl();
    if (auto existing = FindRemoteSession(value);
        existing && !existing->closing_ && existing->connection_established_) {
      if (mode == 1) {
        OpenFileManager(existing->remote_id_);
      } else {
        existing->stream_window_open_ = true;
        auto [view_it, created] =
            ui_->streams.try_emplace(existing->remote_id_, existing);
        if (created) {
          view_it->second.suppress_desktop_show = true;
          InitializeStreamWindow(view_it->second);
        }
        OpenStreamSshTerminal(view_it->second);
      }
      return;
    }
    if (Thumbnail::IsLanRecordId(value)) {
      if (!LanAvailable()) {
        ui_->wall->set_offline_warning(UiText(tr("IP 连接未就绪")));
        return;
      }
      std::string endpoint = ui_->gallery.ResolveEndpointForMethod(value);
      std::string saved_pw;
      bool remember_pw = false;
      for (const auto& [_, recent] : recent_connections_) {
        if (!recent.lan.address.empty() &&
            Thumbnail::LanRecordId(recent.lan.address, recent.lan.port) == value) {
          if (endpoint.empty())
            endpoint = lan::FormatEndpoint(recent.lan.address, recent.lan.port);
          if (!recent.password.empty()) {
            saved_pw = recent.password;
            remember_pw = recent.remember_password;
          }
          break;
        }
      }
      if (saved_pw.empty()) {
        if (const auto* prof = ui_->gallery.FindProfileForRecord(value)) {
          for (const auto& sibling : prof->methods) {
            if (!Thumbnail::IsLanRecordId(sibling.record_id)) continue;
            for (const auto& [_, recent] : recent_connections_) {
              if (!recent.lan.address.empty() &&
                  Thumbnail::LanRecordId(recent.lan.address, recent.lan.port) ==
                      sibling.record_id &&
                  !recent.password.empty()) {
                saved_pw = recent.password;
                remember_pw = recent.remember_password;
                break;
              }
            }
            if (!saved_pw.empty()) break;
          }
        }
      }
      if (!endpoint.empty()) {
        ui_->pending_lan_connect_mode = mode;
        ui_->wall->invoke_request_lan_connection(UiText(endpoint),
                                                 UiText(saved_pw), remember_pw, false);
      }
      return;
    }
    ConnectFromUi(value, mode);
    return;
  } else if (action == "connect" || action == "disconnect" || action == "mute" ||
             action == "unmute" || action == "file") {
    std::vector<std::string> ids;
    if (!value.empty())
      ids.push_back(value);
    else
      for (const auto& id : ui_->gallery_ids)
        if (wall.selected.count(id)) ids.push_back(id);
    if (ids.empty()) return;
    if (action == "mute" || action == "unmute") {
      for (const auto& id : ids) {
        if (auto props = FindRemoteSession(id);
            props && !props->closing_ &&
            props->connection_status_ == MiniRtcConnectionConnected) {
          if (action == "mute") {
            MuteRemoteAudio(props);
          } else {
            UnmuteRemoteAudio(props);
          }
        }
      }
      SyncGallery();
      return;
    }
    if (action == "connect" && gallery::Workspace::ValidId(value))
      ui_->gallery_requested_auth = value;
    ReleaseControl();
    if (action == "disconnect") {
      // Disconnect must not wait for long-running file transfers to finish.
      for (const auto& id : ids) DisconnectSession(id);
      SyncGallery();
      return;
    }
    // Capture the selection before the asynchronous file picker opens.
    const auto enqueue = [this, ids, action, value](const std::string& file) {
      RemoteSession::FileTransferInfo queued_file;
      if (action == "file") {
        queued_file.file_path = PathFromUtf8(file);
        const auto name = queued_file.file_path.filename().u8string();
        queued_file.file_name.assign(name.begin(), name.end());
        std::error_code ec;
        if (std::filesystem::is_regular_file(queued_file.file_path, ec)) {
          const auto size = std::filesystem::file_size(queued_file.file_path, ec);
          if (!ec) queued_file.file_size = size;
        } else {
          queued_file.status = RemoteSession::FileTransferStatus::Failed;
        }
        if (ec) queued_file.status = RemoteSession::FileTransferStatus::Failed;
      }
      for (const auto& id : ids) {
        if (action == "connect" && !value.empty()) {
          if (auto props = FindRemoteSession(id);
              props && props->connection_auth_.Get().password_required) {
            ui_->gallery_auth_id = id;
            show_connection_status_window_ = true;
          }
        }
        const bool pending =
            std::any_of(ui_->batch_operations.begin(),
                        ui_->batch_operations.end(), [&](const auto& t) {
                          return t.id == id && t.action == action &&
                                 (t.state == OperationState::Queued ||
                                  t.state == OperationState::Running ||
                                  t.state == OperationState::AwaitingPassword);
                        });
        // Repeated file selections are distinct transfers, even to a busy peer.
        if (pending && action != "file") continue;
        SlintUi::BatchOperation operation;
        operation.id = id;
        operation.action = action;
        operation.file = file;
        if (action == "file") {
          operation.file_id = file_transfer::Session::NextFileId();
          auto& notification = ui_->transfer_notifications[operation.file_id];
          notification.info = queued_file;
          notification.info.file_id = operation.file_id;
          notification.info.remote_id = id;
          if (queued_file.status == RemoteSession::FileTransferStatus::Failed)
            operation.state = OperationState::Finished;
        }
        ui_->batch_operations.push_back(std::move(operation));
      }
      SyncGallery();
    };
    if (action == "file") {
      OpenFileDialog(std::string(tr("选择分发文件")),
          [enqueue](std::string file) {
            if (!file.empty()) enqueue(file);
          });
    } else {
      enqueue({});
    }
    return;
  }
  SyncGallery();
}

void GuiApplication::RestoreWindowGeometry(bool before_show,
                                           bool gallery_window) {
  if (!ui_) return;
  auto& placement = gallery_window ? ui_->gallery_window : ui_->connection_window;
  if (!placement.RestoringNormal()) return;
  auto& component = ui_->Window(gallery_window);
  auto& window = component->window();
  const auto current_size = window.size();
  const bool wall_mode = gallery_window;
  const bool resize_connection_height = !wall_mode && !support_config_.enabled;
  const float compact_width = component->get_minimum_window_width();
  const float compact_height = component->get_minimum_window_height();
  const float scale = std::max(window.scale_factor(), 1.0f);
  auto target_size = placement.RestoreSize(
      wall_mode, scale, compact_height, compact_width, resize_connection_height);
  auto restore_position = placement.RestorePosition(wall_mode, scale, before_show);
  if (restore_position) {
#if defined(__APPLE__)
    // Express the SDL desktop (AppKit points) and the requested anchor in
    // the same pixel units as the client size for this observation.
    const float bounds_scale = scale;
#else
    constexpr float bounds_scale = 1;
#endif
    const float x = restore_position->x * scale;
    const float y = restore_position->y * scale;
    // Clamp the requested geometry, never a stale size read immediately
    // after set_size while the compositor is still applying constraints.
    auto safe_size = target_size;
    SDL_Rect available{};
    int display_count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&display_count);
    bool found = false;
    for (int i = 0; displays && i < display_count; ++i) {
      SDL_Rect bounds{};
      if (!SDL_GetDisplayUsableBounds(displays[i], &bounds)) continue;
      bounds.x *= bounds_scale;
      bounds.y *= bounds_scale;
      bounds.w *= bounds_scale;
      bounds.h *= bounds_scale;
      if (!available.w) available = bounds;
      const float inset = 60 * bounds_scale;
      if (x < bounds.x + bounds.w - inset && x + safe_size.width > bounds.x + inset &&
          y >= bounds.y && y < bounds.y + bounds.h - inset) {
        available = bounds;
        found = true;
        break;
      }
    }
    SDL_free(displays);
    // Preserve a reachable window's anchor, including intentional edge
    // placement. Only recover coordinates when its display is unavailable.
    if (!found && available.w > 0 && available.h > 0) {
      const auto margin = uint32_t(32 * scale);
      const auto minimum = placement.RestoreSize(false, scale,
                                               compact_height, compact_width);
      safe_size.width = std::max(minimum.width,
          std::min(safe_size.width, uint32_t(available.w)));
      safe_size.height = std::max(minimum.height, std::min(
          safe_size.height, uint32_t(std::max(1, available.h - int(margin)))));
      restore_position->x = std::clamp(x, float(available.x),
          float(available.x + std::max(0, available.w - int(safe_size.width)))) / scale;
      restore_position->y = std::clamp(y, float(available.y),
          float(available.y + std::max(0, available.h - int(safe_size.height) - int(margin)))) / scale;
      if (wall_mode || resize_connection_height) target_size = safe_size;
      if (resize_connection_height) placement.connection_height = safe_size.height / scale;
    }
  }
  if (before_show) {
    float initial_y_offset = 0;
#if defined(__APPLE__)
    initial_y_offset = MainWindowInitialPositionYOffset();
#endif
    placement.PrepareForShow(window, wall_mode, target_size, restore_position,
                            initial_y_offset);
    return;
  }
  const bool normal_restored = placement.NormalSizeRestored(current_size, target_size);
  if (!normal_restored && current_size != target_size) window.set_size(target_size);
  if (restore_position) {
    const slint::PhysicalPosition target({
        int32_t(std::lround(restore_position->x * scale)),
        int32_t(std::lround(restore_position->y * scale))});
    if (window.position() != target) {
#if defined(__APPLE__)
      window.set_position(*restore_position);
#else
      window.set_position(target);
#endif
    }
  }
  if (normal_restored && wall_mode) {
    if (placement.wall_maximized &&
        !placement.wall_fullscreen) {
#if defined(__APPLE__)
      MaximizeGalleryWindowWithoutAnimation();
#else
      window.set_maximized(true);
#endif
    }
    if (placement.wall_fullscreen) {
#if defined(__APPLE__)
      ConfigureMainWindowChrome(window.appkit_view(), true);
      SetGalleryWindowFullscreen(true);
#elif defined(_WIN32)
      ui_->wall_fullscreen.Set(*component, true);
#else
      window.set_fullscreen(true);
#endif
    }
  }
}

void GuiApplication::SyncWindowGeometry(bool gallery_window) {
  auto& component = ui_->Window(gallery_window);
  auto& window = component->window();
  if (!window.is_visible() || window.is_minimized()) return;
  const auto current_size = window.size();
  auto& placement = gallery_window ? ui_->gallery_window : ui_->connection_window;
  const bool wall_mode = gallery_window;
  const bool resize_connection_height = !wall_mode && !support_config_.enabled;
  const bool transitioning = gallery_window && ui_->gallery_transition.Active();
  const float compact_width = component->get_minimum_window_width();
  const float compact_height = component->get_minimum_window_height();
#if defined(__APPLE__)
  const bool fullscreen = gallery_window && IsGalleryWindowFullscreen();
  const bool maximized = gallery_window && IsGalleryWindowMaximized();
#else
  const bool fullscreen = window.is_fullscreen();
  const bool maximized = window.is_maximized();
#endif
#if defined(_WIN32)
  if (gallery_window)
    component->set_fullscreen_top_padding(ui_->wall_fullscreen.Update(window.win32_hwnd(), fullscreen));
#endif
  if (!transitioning && placement.RecoverSizeMismatch(wall_mode, window.position(), current_size,
                                 window.scale_factor(), window.is_visible(),
                                 window.is_minimized(), fullscreen, maximized,
                                 compact_height, compact_width, resize_connection_height)) {
    ui_->restore_ticks[gallery_window] = 0;
    const auto target = placement.RestoreSize(wall_mode, window.scale_factor(),
                                               compact_height, compact_width, resize_connection_height);
    LOG_WARN("DeskHub window size mismatch: wall={} client={}x{} scale={}; restoring={}x{}",
             wall_mode, current_size.width, current_size.height,
             window.scale_factor(), target.width, target.height);
  }
  if (placement.Restoring() && ++ui_->restore_ticks[gallery_window] == 120) {
    const auto target = placement.RestoreSize(wall_mode, window.scale_factor(),
                                            compact_height, compact_width, resize_connection_height);
    LOG_WARN("DeskHub window restore delayed: wall={} client={}x{} target={}x{} scale={} fullscreen={} maximized={}",
             wall_mode, current_size.width, current_size.height, target.width,
             target.height, window.scale_factor(), fullscreen, maximized);
  }
  if (placement.RestoringNormal()) {
    RestoreWindowGeometry(false, gallery_window);
  } else if (placement.Restoring()) {
    if (placement.FinishRestore(wall_mode, current_size, fullscreen, maximized))
      LOG_INFO("DeskHub window restored: {}; client={}x{} scale={} fullscreen={} maximized={}",
               wall_mode ? "wall" : "connection", current_size.width,
               current_size.height, window.scale_factor(), fullscreen, maximized);
  } else if (window.is_visible() && !window.is_minimized() && !transitioning) {
    placement.Observe(wall_mode, window.position(), current_size, window.scale_factor(),
                      fullscreen, maximized, compact_height, compact_width, resize_connection_height);
  }
}

void GuiApplication::SyncGallery() {
  using OperationState = SlintUi::BatchOperation::State;
  if (!ui_) return;
  SyncAudioPlayback();
  SyncWindowGeometry(false);
  SyncWindowGeometry(true);
  auto& window = ui_->wall->window();
  const auto current_size = window.size();
  if (ui_->observed_gallery_size &&
      (current_size.width != ui_->observed_gallery_size->width ||
       current_size.height != ui_->observed_gallery_size->height)) {
    if (!ui_->gallery_control_id.empty() && !ui_->gallery_transition.Active())
      ReleaseControl();
    // Native resize can redraw before the usual 200ms preview refresh.
    ui_->gallery_synced = {};
  }
  ui_->observed_gallery_size = current_size;
  const bool wall_mode = window.is_visible();
  const bool visible = wall_mode && !window.is_minimized();
  auto& placement = ui_->gallery_window;
  auto& transition = ui_->gallery_transition;
  if (!visible) transition.Cancel();
#if defined(__APPLE__)
  const bool fullscreen = IsGalleryWindowFullscreen();
#else
  const bool fullscreen = window.is_fullscreen();
#endif
  // Apply publishes the requested layout once. A resize notification can
  // still describe the old native state while the fullscreen switch is pending.
  if (wall_mode && !placement.Restoring() && !transition.Active() &&
      fullscreen != ui_->wall->get_gallery_fullscreen()) {
    ReleaseControl();
    ui_->wall->set_gallery_fullscreen(fullscreen);
  }
  const bool use_remote_cursor = config_center_->UseRemoteCursor();
  auto cursor_shape = RemoteCursorShape::default_cursor;
  bool cursor_suppressed = false;
  if (!ui_->gallery_control_id.empty()) {
    // Only the selected control source owns the wall cursor, including group
    // control. Followers can report different shapes without replacing it.
    auto controlled = FindRemoteSession(ui_->gallery_control_id);
    if (!visible || ui_->wall->get_support_queue_open() ||
        !controlled || controlled->closing_ ||
        controlled->connection_status_ != MiniRtcConnectionConnected) {
      ReleaseControl();
    } else {
      if (!controlled_remote_id_.empty()) RestoreClipboardFocus(*controlled);
      HostPlatform platform;
      {
        std::lock_guard lock(controlled->remote_version_mutex_);
        platform = controlled->remote_platform_;
      }
      std::lock_guard lock(controlled->remote_cursor_state_mutex_);
      if (controlled->remote_cursor_state_received_) {
        cursor_suppressed =
            controlled->remote_cursor_state_.render_mode == CursorRenderMode::embedded;
        if (use_remote_cursor && !cursor_suppressed)
          cursor_shape = controlled->cursor_presentation_.Resolve(SDL_GetTicks(), platform);
      }
    }
  }
  ui_->wall->set_gallery_use_remote_cursor(use_remote_cursor);
  ui_->wall->set_gallery_remote_cursor_suppressed(cursor_suppressed);
  ui_->wall->set_gallery_remote_cursor_shape(static_cast<int>(cursor_shape));
  const auto now = std::chrono::steady_clock::now();
  const float scale = window.scale_factor();
  // A native fullscreen exit can briefly report an icon-sized client. Keep
  // normal geometry recovery out of the transition until that size settles.
  const bool undersized_normal =
      transition.Active() && !fullscreen && !window.is_maximized() &&
      gallery::WindowState::IsUndersized(current_size, scale,
          ui_->wall->get_minimum_window_height(), ui_->wall->get_minimum_window_width());
  const bool size_valid = current_size.width && current_size.height && !undersized_normal;
  const auto action = transition.Advance(now, current_size.width, current_size.height,
                                         scale, fullscreen, placement.Restoring(), size_valid);
  if (action == gallery::FullscreenTransition::Action::Apply) {
    // Keep previews visible while native resizing and the gallery model catch
    // up. Only input and geometry persistence wait for the window to settle.
    ui_->wall->set_gallery_fullscreen(transition.Target());
#if defined(__APPLE__)
    if (!SetGalleryWindowFullscreen(transition.Target())) {
      ui_->wall->set_gallery_fullscreen(fullscreen);
      transition.Cancel();
    } else
#elif defined(_WIN32)
    ui_->wall_fullscreen.Set(*ui_->wall, transition.Target());
#else
    window.set_fullscreen(transition.Target());
#endif
    {
      placement.wall_fullscreen = transition.Target();
    }
    ui_->gallery_synced = {};
  } else if (action == gallery::FullscreenTransition::Action::TimedOut) {
    LOG_WARN("DeskHub fullscreen transition timed out: target={} fullscreen={} client={}x{} scale={}",
             transition.Target(), fullscreen, current_size.width, current_size.height, scale);
    if (!transition.Target() && undersized_normal && !placement.Restoring()) {
      // Recover with the last valid normal position as well as its size.
      placement.wall_fullscreen = false;
      placement.wall_maximized = false;
      placement.BeginRestore();
      ui_->restore_ticks[true] = 0;
    }
  }
  ui_->wall->set_gallery_transitioning(transition.Active());
  if (!transition.Active() && now - ui_->gallery_synced <
      (visible ? 16ms : 200ms))
    return;
  ui_->gallery_synced = now;
  // Ingest newly handshaked connection methods from active sessions and
  // passively unify local recent/wall entries into unique remote profiles.
  {
    bool profiles_dirty = false;
    {
      std::shared_lock lock(remote_sessions_mutex_);
      for (const auto& [_, props] : remote_sessions_) {
        if (!props) continue;
        std::string hs_machine_id, hs_host_name, hs_preferred;
        std::vector<gallery::ConnectionMethod> hs_methods;
        {
          std::lock_guard vlock(props->remote_version_mutex_);
          if (props->handshaked_methods_.revision ==
              props->handshaked_methods_synced_rev_) {
            continue;
          }
          props->handshaked_methods_synced_rev_ =
              props->handshaked_methods_.revision;
          hs_machine_id = props->handshaked_methods_.machine_id;
          hs_host_name = props->remote_host_name_;
          hs_preferred = props->handshaked_methods_.preferred_record_id;
          hs_methods = props->handshaked_methods_.methods;
        }
        if (!hs_methods.empty() &&
            ui_->gallery.UpsertDeviceProfile(hs_machine_id, hs_host_name,
                                             hs_preferred, hs_methods)) {
          profiles_dirty = true;
        }
      }
    }
    for (const auto& [_, recent] : recent_connections_) {
      const bool direct = !recent.lan.address.empty();
      const std::string rid =
          direct ? Thumbnail::LanRecordId(recent.lan.address, recent.lan.port)
                 : recent.remote_id;
      if (!gallery::Workspace::ValidMemberId(rid)) continue;
      const std::string ep =
          direct ? lan::FormatEndpoint(recent.lan.address, recent.lan.port)
                 : "";
      const std::string mid =
          direct && !recent.lan.fingerprint.empty()
              ? ("fp:" + recent.lan.fingerprint)
              : "";
      std::vector<gallery::ConnectionMethod> one{
          gallery::ClassifyConnectionMethod(rid, ep, false)};
      if (ui_->gallery.UpsertDeviceProfile(mid, recent.remote_host_name, "",
                                           one)) {
        profiles_dirty = true;
      }
    }
    if (profiles_dirty) {
      ui_->gallery.Save(ui_->gallery_path);
    }
  }
  // Track every group and every Gateway method in saved device profiles so
  // Gateway reachability stays live even when LAN is the active method.
  auto presence_ids = ui_->gallery.Ids();
  {
    std::set<std::string> seen_presence;
    std::erase_if(presence_ids, [&](const auto& id) {
      return !gallery::Workspace::ValidId(id) || !seen_presence.insert(id).second;
    });
    for (const auto& prof : ui_->gallery.device_profiles) {
      for (const auto& m : prof.methods) {
        if (gallery::Workspace::ValidId(m.record_id) &&
            seen_presence.insert(m.record_id).second) {
          presence_ids.push_back(m.record_id);
        }
      }
    }
  }
  if (gallery_presence_ids_ != presence_ids) {
    gallery_presence_ids_ = presence_ids;
    need_to_send_recent_connections_ = true;
  }
  if (ui_->wall->get_gallery_importing()) {
    // Keep the picker selection and ordering stable when presence changes.
    int available = 0, selected = 0;
    for (size_t i = 0; i < ui_->gallery_recent_model->row_count(); ++i) {
      auto device = *ui_->gallery_recent_model->row_data(i);
      const auto props = device.endpoint.empty() ? nullptr : FindRemoteSession(std::string(device.id));
      const bool online = device.endpoint.empty()
          ? device_presence_cache_.IsOnline(std::string(device.id))
          : props && props->connection_status_ == MiniRtcConnectionConnected && !props->closing_;
      const bool added = ui_->gallery.Contains(std::string(device.id));
      if (device.online != online || device.added != added) {
        device.online = online;
        if (device.added != added) device.selected = added;
        device.added = added;
        ui_->gallery_recent_model->set_row_data(i, device);
      }
      if (!device.added) {
        ++available;
        if (device.selected) ++selected;
      }
    }
    ui_->wall->set_gallery_recent_available(available);
    ui_->wall->set_gallery_recent_selected(selected);
  }
  const auto tr = [this](const char* zh) -> std::string {
    return localization::Literal(zh, localization_language_index_).c_str();
  };
  const auto endpoint = [this](const std::string& id, const std::shared_ptr<RemoteSession>& props) {
    const auto resolved = ui_->gallery.ResolveEndpointForMethod(id);
    if (!resolved.empty()) return resolved;
    if (props && props->lan_session_) {
      const auto& target = props->lan_session_->target;
      return lan::FormatEndpoint(target.address, target.port);
    }
    for (const auto& [_, recent] : recent_connections_) {
      if (!recent.lan.address.empty() &&
          (recent.remote_id == id ||
           Thumbnail::LanRecordId(recent.lan.address, recent.lan.port) == id)) {
        return lan::FormatEndpoint(recent.lan.address, recent.lan.port);
      }
    }
    return std::string{};
  };
  const auto name = [this, &endpoint](const std::string& id) {
    auto find_recent_name = [&](const std::string& rid) -> std::string {
      for (const auto& [_, recent] : recent_connections_) {
        const std::string rec_id =
            !recent.lan.address.empty()
                ? Thumbnail::LanRecordId(recent.lan.address, recent.lan.port)
                : recent.remote_id;
        if (recent.remote_id == rid || rec_id == rid) {
          const auto lbl = settings_.RecentConnectionDisplayName(recent);
          if (!lbl.empty() && lbl != rid) return lbl;
        }
      }
      return {};
    };
    if (auto direct_name = find_recent_name(id); !direct_name.empty()) {
      return direct_name;
    }
    if (const auto* prof = ui_->gallery.FindProfileForRecord(id)) {
      for (const auto& m : prof->methods) {
        if (auto sibling_name = find_recent_name(m.record_id);
            !sibling_name.empty()) {
          return sibling_name;
        }
      }
      if (gallery::IsMeaningfulHostName(prof->host_name)) {
        return prof->host_name;
      }
    }
    Thumbnail::RecentConnection device{};
    device.remote_id = id;
    const auto props = FindRemoteSession(id);
    if (props) {
      std::lock_guard lock(props->remote_version_mutex_);
      device.remote_host_name = props->remote_host_name_;
    }
    const auto label = settings_.RecentConnectionDisplayName(device);
    return label == id && Thumbnail::IsLanRecordId(id) ? endpoint(id, props) : label;
  };
  if (visible && ui_->wall->get_gallery_network_open() &&
      now - ui_->gallery_network_synced >= 1s) {
    ui_->gallery_network_synced = now;
    ui_->wall->set_gallery_controller_system(UiText(PlatformVersion(ClientPlatform(), CROSSDESK_VERSION)));
    // This list follows live connections, independently of the wall's current
    // group and page. Never show saved, queued or still-connecting devices.
    std::vector<std::string> connected_ids;
    {
      std::shared_lock lock(remote_sessions_mutex_);
      for (const auto& [id, props] : remote_sessions_)
        if (props && !props->closing_ &&
            props->connection_status_ == MiniRtcConnectionConnected)
          connected_ids.push_back(id);
    }
    std::sort(connected_ids.begin(), connected_ids.end());
    std::vector<ui::GalleryNetworkDevice> devices;
    for (const auto& id : connected_ids) {
      const auto props = FindRemoteSession(id);
      if (!props || props->closing_ ||
          props->connection_status_ != MiniRtcConnectionConnected)
        continue;
      ui::GalleryNetworkDevice device{};
      device.name = UiText(name(props->DeviceRecordId()));
      device.id = UiText(props->lan_session_ ? endpoint(props->DeviceRecordId(), props)
                                             : FormatPeerId(id.c_str()));
      const auto stats = props->net_traffic_stats_.Load();
      const auto mode = props->lan_session_ ? MiniRtcTraversalP2P : props->traversal_mode_.load();
      device.mode = UiText(mode == MiniRtcTraversalP2P
          ? tr("直连")
          : mode == MiniRtcTraversalUnknown
              ? tr("等待统计")
              : tr("中继") + (stats.relay_protocol[0] ? " (" + std::string(stats.relay_protocol) + ")" : ""));
      device.inbound = device.outbound = device.loss = "—";
      device.video_latency = "—";
      // Prefer the wall's own frame path. An independently displayed stream
      // may still supply a measurement for a device outside the current page.
      auto video_latency = props->gallery_video_latency_->Get(now);
      if (!video_latency) video_latency = props->video_latency_->Get(now);
      if (video_latency) {
        const auto ms = video_latency->average_ms;
        device.video_latency = UiText(ms < 1 ? "<1 ms"
            : std::to_string(static_cast<int>(std::lround(ms))) + " ms");
      }
      const auto video = props->received_video_stats_.Get(now);
      device.resolution = video.width > 0 && video.height > 0
          ? UiText(FormatResolution(video.width, video.height))
          : UiText("—");
      device.fps = video.fps ? UiText(std::to_string(*video.fps) + " FPS") : UiText("—");
      const auto codecs = props->net_traffic_stats_.LoadVideoCodecs();
      {
        std::lock_guard lock(props->remote_version_mutex_);
        device.host = UiText(PlatformVersion(props->remote_platform_, props->remote_app_version_));
      }
      device.capture = UiText(codecs.capture_method.empty() ? "—" : codecs.capture_method);
      device.encoder = UiText(codecs.remote_encoder.empty() ? "—" : codecs.remote_encoder);
      device.decoder = UiText(codecs.local_decoder.empty() ? "—" : codecs.local_decoder);
      const bool has_report = props->net_traffic_stats_.HasRecentReport(now);
      if (mode == MiniRtcTraversalP2P && has_report) {
        device.local_endpoint = UiText(stats.local_endpoint);
        device.remote_endpoint = UiText(stats.remote_endpoint);
      }
      // Use negotiated transport state, never the local encryption preference.
      // Missing/stale reports cannot confirm either encrypted or plaintext.
      device.encryption_known = has_report;
      device.encryption_enabled = has_report && stats.srtp_active;
      if (mode != MiniRtcTraversalUnknown && has_report) {
        device.inbound = UiText(FormatBitrate(stats.total_inbound_stats.bitrate));
        device.outbound = UiText(FormatBitrate(stats.total_outbound_stats.bitrate));
        // MiniRTC's total loss is a sum of media fractions, not an aggregate.
        // Report video loss explicitly, and only after receiving video packets.
        if (stats.video_inbound_stats.rtp_packet_count > 0 &&
            std::isfinite(stats.video_inbound_stats.loss_rate)) {
          char loss[24];
          std::snprintf(loss, sizeof(loss), "%.1f%%",
              std::clamp(stats.video_inbound_stats.loss_rate, 0.0f, 1.0f) * 100.0f);
          device.loss = UiText(loss);
        }
      }
      devices.push_back(std::move(device));
    }
    if (ui_->gallery_network_model->row_count() != devices.size())
      ui_->gallery_network_model->set_vector(std::move(devices));
    else
      for (size_t i = 0; i < devices.size(); ++i)
        ui_->gallery_network_model->set_row_data(i, devices[i]);
  }
  // Limit simultaneous operations without keeping a user-facing operation list
  // or operation history. Targets stay fixed when the selection changes.
  int running = std::count_if(
      ui_->batch_operations.begin(), ui_->batch_operations.end(),
      [](const auto& t) { return t.state == OperationState::Running; });
  std::string next_lan_endpoint, next_lan_password;
  bool remember_lan_password = false;
  for (auto& operation : ui_->batch_operations) {
    if (!IdConnectionsAllowed() && operation.action == "connect" &&
        !Thumbnail::IsLanRecordId(operation.id) && operation.state != OperationState::Finished) {
      if (config_center_->IsIpDirectOnly()) {
        operation.state = OperationState::Finished;
        operation.password.reset();
        ui_->wall->set_gallery_notice(UiText(localization::ip_only_id_disabled[localization_language_index_]));
        continue;
      }
      // Keep queued requests intact until the host accepts or rejects the change.
      if (operation.state == OperationState::Queued) continue;
    }
    if (operation.state == OperationState::Queued && running < 4) {
      if (operation.action == "connect" && Thumbnail::IsLanRecordId(operation.id)) {
        if (const auto active = FindRemoteSession(operation.id)) {
          active->wall_managed_ = true;
          MuteRemoteAudio(active);
        } else {
          if (!next_lan_endpoint.empty() || lan_connecting_ || ui_->main->get_lan_open() ||
              ui_->wall->get_lan_open() || ui_->wall->get_connection_pending() ||
              ui_->wall->get_connection_dialog_open())
            continue;
          if (LanAvailable()) {
            const std::string ep = ui_->gallery.ResolveEndpointForMethod(operation.id);
            if (!ep.empty()) {
              next_lan_endpoint = ep;
              if (operation.password) {
                next_lan_password = std::move(*operation.password);
                remember_lan_password = operation.remember_password;
              } else {
                // Reuse remembered LAN password from this endpoint or any
                // sibling LAN method on the same unique remote device.
                auto find_saved_lan_pw = [&](const std::string& rid) {
                  for (const auto& [_, recent] : recent_connections_) {
                    if (!recent.lan.address.empty() &&
                        Thumbnail::LanRecordId(recent.lan.address,
                                               recent.lan.port) == rid &&
                        !recent.password.empty()) {
                      next_lan_password = recent.password;
                      remember_lan_password = recent.remember_password;
                      return true;
                    }
                  }
                  return false;
                };
                if (!find_saved_lan_pw(operation.id)) {
                  if (const auto* prof =
                          ui_->gallery.FindProfileForRecord(operation.id)) {
                    for (const auto& m : prof->methods) {
                      if (Thumbnail::IsLanRecordId(m.record_id) &&
                          find_saved_lan_pw(m.record_id)) {
                        break;
                      }
                    }
                  }
                }
              }
            }
          } else {
            ui_->wall->set_offline_warning(UiText(tr("IP 连接未就绪")));
          }
        }
        operation.state = OperationState::Finished;
        continue;
      }
      operation.started = now;
      operation.state = OperationState::Running;
      ++running;
      auto props = FindRemoteSession(operation.id);
      if (operation.action == "connect") {
        if (props && !props->closing_) {
          // A wall connect can reuse an already connected/connecting peer.
          props->wall_managed_ = true;
          MuteRemoteAudio(props);
        }
        const auto status = props ? props->connection_status_.load()
                                  : MiniRtcConnectionClosed;
        const bool usable = props && props->peer_ && !props->closing_;
        const bool connecting = usable &&
            (status == MiniRtcConnectionConnecting ||
             status == MiniRtcConnectionGathering);
        if (!signal_connected_ && !DetachedHostFrontend())
          operation.state = OperationState::Finished;
        else if (!(usable && status == MiniRtcConnectionConnected) &&
                 (!connecting || operation.password)) {
          std::string password = operation.password.value_or("");
          bool remember = operation.remember_password;
          if (!operation.password) {
            password = thumbnail_->LoadConnectionPassword(operation.id, Thumbnail::ConnectionOrigin::Background);
            remember = !password.empty();
          }
          // Join itself determines availability. Background probes must never
          // overwrite the interactive page's single pending presence probe.
          ConnectTo(operation.id, password.c_str(), remember, true, {.background = true});
          props = FindRemoteSession(operation.id);
          operation.password.reset();
        }
      } else if (!props || !props->peer_ ||
                 props->connection_status_ != MiniRtcConnectionConnected) {
        operation.state = OperationState::Finished;
      } else if (operation.action == "file") {
        if (!transfers_.ProcessSelectedFile(operation.file, props,
                                            props->file_label_, {}, operation.file_id))
          operation.state = OperationState::Finished;
      }
      operation.session = props;
    }
    if (operation.action == "connect" && operation.state == OperationState::Running) {
      if (pending_reconnects_.count(operation.id)) continue;
      operation.session = FindRemoteSession(operation.id);
    }
    auto props = operation.session.lock();
    if (props && ui_->gallery_requested_auth == operation.id &&
        props->connection_auth_.Get().password_required) {
      ui_->gallery_auth_id = operation.id;
      ui_->gallery_requested_auth.clear();
      show_connection_status_window_ = true;
    }
    if (operation.state == OperationState::Running ||
        operation.state == OperationState::AwaitingPassword) {
      if (!props || props->closing_)
        operation.state = OperationState::Finished;
      else if (operation.action == "connect") {
        const auto status = props->connection_status_.load();
        const auto auth = props->connection_auth_.Get();
        if (status == MiniRtcConnectionConnected)
          operation.state = OperationState::Finished;
        else if (auth.password_required && !auth.validating)
          operation.state = OperationState::AwaitingPassword;
        else if (status != MiniRtcConnectionConnecting &&
                 status != MiniRtcConnectionGathering && !auth.validating)
          operation.state = OperationState::Finished;
        else if (operation.state == OperationState::AwaitingPassword) {
          operation.state = OperationState::Running;
          operation.started = now;
        } else if (now - operation.started > 30s && !props->polling_join_) {
          operation.state = OperationState::Finished;
          // The batch slot can finish while an admitted ID transport is still negotiating.
          if (!props->join_attempt_) DisconnectSession(operation.id);
        }
      } else if (props->connection_status_ != MiniRtcConnectionConnected)
        operation.state = OperationState::Finished;
      else if (operation.action == "file") {
        std::lock_guard lock(props->file_transfer_.file_transfer_list_mutex_);
        const auto& files = props->file_transfer_.file_transfer_list_;
        const auto file = std::find_if(files.begin(), files.end(), [&](const auto& info) {
          return info.file_id == operation.file_id;
        });
        if (file == files.end() ||
            file->status == RemoteSession::FileTransferStatus::Completed ||
            file->status == RemoteSession::FileTransferStatus::Failed ||
            file->status == RemoteSession::FileTransferStatus::Cancelled)
          operation.state = OperationState::Finished;
      }
    }
  }
  std::erase_if(ui_->batch_operations, [](const auto& operation) {
    return operation.state == OperationState::Finished;
  });
  // Opening the shared password dialog can re-enter the UI. Dispatch after
  // removing the queued request, outside iteration over batch_operations.
  if (!next_lan_endpoint.empty())
    ui_->wall->invoke_request_lan_connection(UiText(next_lan_endpoint), UiText(next_lan_password),
                                             remember_lan_password, false);
  SaveGalleryWindowState();

  auto& wall = ui_->gallery;
  std::unordered_map<std::string, std::string> group_labels;
  for (const auto& member : wall.members) {
    if (member.group.empty()) continue;
    auto& label = group_labels[member.id];
    if (!label.empty()) label += " · ";
    label += member.group;
  }
  constexpr int kGallerySystemGroupCount = 4;
  std::vector<slint::SharedString> groups{
      UiText(tr("全部设备")),
      UiText("★ Favorites"),
      UiText(tr("最近连接")),
      UiText("Saved wall only")};
  for (const auto& group : wall.groups) groups.push_back(UiText(group));
  const auto old_groups = ui_->wall->get_gallery_groups();
  bool changed_groups = !old_groups || old_groups->row_count() != groups.size();
  if (!changed_groups)
    for (size_t i = 0; i < groups.size(); ++i)
      changed_groups |= old_groups->row_data(i) != groups[i];
  if (changed_groups)
    ui_->wall->set_gallery_groups(
        std::make_shared<slint::VectorModel<slint::SharedString>>(groups));
  const int group_index = std::clamp(
      ui_->wall->get_gallery_group_index(), 0,
      kGallerySystemGroupCount + int(wall.groups.size()) - 1);
  auto collect_recent_ids = [&]() {
    std::vector<std::string> rec;
    std::set<std::string> seen_rec;
    for (const auto& [_, recent] : recent_connections_) {
      const bool direct = !recent.lan.address.empty();
      const auto rid =
          direct ? Thumbnail::LanRecordId(recent.lan.address, recent.lan.port)
                 : recent.remote_id;
      if (!gallery::Workspace::ValidMemberId(rid)) continue;
      if (ui_->gallery_hidden_active_ids.count(rid)) continue;
      if (seen_rec.insert(rid).second) {
        rec.push_back(rid);
      }
    }
    return rec;
  };
  // The tab badge follows All devices, independently of the current group.
  auto all_ids = wall.Ids("");
  std::set<std::string> seen_all(all_ids.begin(), all_ids.end());
  {
    std::shared_lock lock(remote_sessions_mutex_);
    std::vector<std::string> active;
    for (const auto& [_, props] : remote_sessions_) {
      if (!props || props->closing_) continue;
      const auto& id = props->DeviceRecordId();
      if (!ui_->gallery_hidden_active_ids.count(id) && seen_all.insert(id).second)
        active.push_back(id);
    }
    std::sort(active.begin(), active.end());
    all_ids.insert(all_ids.end(), active.begin(), active.end());
  }
  const auto recent_ids = collect_recent_ids();
  for (const auto& id : recent_ids) {
    if (seen_all.insert(id).second) all_ids.push_back(id);
  }
  int total_devices = 0;
  std::set<const gallery::DeviceProfile*> counted_profiles;
  for (const auto& id : all_ids) {
    const auto* profile = wall.FindProfileForRecord(id);
    if (!profile || counted_profiles.insert(profile).second) ++total_devices;
  }
  ui_->wall->set_gallery_total_count(total_devices);

  std::vector<std::string> ids;
  if (group_index == 0) {
    ids = std::move(all_ids);
  } else if (group_index == 1) {
    // ★ Favorites
    auto all_candidates = wall.Ids("");
    std::set<std::string> seen(all_candidates.begin(), all_candidates.end());
    {
      std::shared_lock lock(remote_sessions_mutex_);
      for (const auto& [_, props] : remote_sessions_) {
        if (!props || props->closing_) continue;
        const auto& id = props->DeviceRecordId();
        if (seen.insert(id).second) all_candidates.push_back(id);
      }
    }
    for (const auto& rid : recent_ids) {
      if (seen.insert(rid).second) all_candidates.push_back(rid);
    }
    for (const auto& fav_id : wall.Favorites()) {
      if (seen.insert(fav_id).second) all_candidates.push_back(fav_id);
    }
    for (const auto& cid : all_candidates) {
      if (wall.IsProfileFavorite(cid)) ids.push_back(cid);
    }
  } else if (group_index == 2) {
    // Recent connections only
    ids = recent_ids;
  } else if (group_index == 3) {
    // Saved wall only (+ active sessions), hiding un-added recent connections
    ids = wall.Ids("");
    std::set<std::string> seen(ids.begin(), ids.end());
    std::shared_lock lock(remote_sessions_mutex_);
    std::vector<std::string> active;
    for (const auto& [_, props] : remote_sessions_) {
      if (!props || props->closing_) continue;
      const auto& id = props->DeviceRecordId();
      if (!ui_->gallery_hidden_active_ids.count(id) && seen.insert(id).second)
        active.push_back(id);
    }
    std::sort(active.begin(), active.end());
    ids.insert(ids.end(), active.begin(), active.end());
  } else {
    ids = wall.Ids(wall.groups[group_index - kGallerySystemGroupCount]);
  }
  // Deduplicate by unique remote device profile so each remote is listed once,
  // using its connected method (if live) or user-selected preferred method.
  {
    std::vector<std::string> unique_ids;
    std::set<const gallery::DeviceProfile*> seen_profiles;
    std::set<std::string> seen_plain;
    for (const auto& cid : ids) {
      const auto* prof = wall.FindProfileForRecord(cid);
      if (!prof) {
        if (seen_plain.insert(cid).second) unique_ids.push_back(cid);
        continue;
      }
      if (!seen_profiles.insert(prof).second) continue;
      std::string chosen;
      for (const auto& m : prof->methods) {
        if (auto p = FindRemoteSession(m.record_id);
            p && !p->closing_ &&
            p->connection_status_ ==
                MiniRtcConnectionStatus::MiniRtcConnectionConnected) {
          chosen = m.record_id;
          break;
        }
      }
      if (chosen.empty() && !prof->preferred_record_id.empty()) {
        chosen = prof->preferred_record_id;
      }
      if (chosen.empty() && !prof->methods.empty()) {
        chosen = prof->methods.front().record_id;
      }
      if (!chosen.empty() && seen_plain.insert(chosen).second) {
        unique_ids.push_back(chosen);
      }
    }
    ids = std::move(unique_ids);
  }
  ids = wall.OrderIds(ids);
  std::stable_partition(ids.begin(), ids.end(), [&](const std::string& id) {
    return wall.IsProfileFavorite(id);
  });
  ui_->gallery_ids = ids;
  std::erase_if(wall.selected, [&](const auto& id) {
    return std::find(ids.begin(), ids.end(), id) == ids.end();
  });
  const int columns = std::max(1, ui_->wall->get_gallery_columns());
  const int rows = std::max(1, ui_->wall->get_gallery_rows());
  wall.ResizePage(columns * rows, ids.size());
  // Resizing/fullscreen changes page capacity. Keep the focused device in
  // the page model so the rail shows the other devices on the same page.
  if (!ui_->gallery_focus.empty()) {
    const auto focused = std::find(ids.begin(), ids.end(), ui_->gallery_focus);
    if (focused != ids.end())
      wall.page = std::distance(ids.begin(), focused) / wall.capacity;
    else {
      ReleaseControl();
      ui_->gallery_focus.clear();
    }
  }
  ui_->wall->set_gallery_page(wall.page);
  ui_->wall->set_gallery_pages(
      std::max(1, (int(ids.size()) + wall.capacity - 1) / wall.capacity));
  ui_->wall->set_gallery_count(ids.size());
  int connected = 0, selected_on_page = 0;
  const auto gallery_viewport = visible && !ui_->gallery_focus.empty()
      ? gallery::PreviewResolution::Viewport(
            ui_->wall->get_gallery_video_width(),
            ui_->wall->get_gallery_video_height(), window.scale_factor())
      : gallery::PreviewResolution{};
  const auto gallery_preview_viewport = visible
      ? gallery::PreviewResolution::Viewport(
            ui_->wall->get_gallery_preview_width(),
            ui_->wall->get_gallery_preview_height(), window.scale_factor())
      : gallery::PreviewResolution{};
  std::set<std::string> preview_ids;
  std::vector<ui::GalleryTile> tiles;
  std::vector<VideoLatencyFrame> submitted_previews;
  // Periodically probe all unconnected LAN methods across DeskHub devices so
  // both tile badges and expanded connection method pickers show live status.
  if (visible && ui_->lan_probe_state) {
    const uint64_t rev = ui_->lan_probe_state->revision.load(std::memory_order_relaxed);
    if (rev != ui_->lan_probe_synced_revision) {
      ui_->lan_probe_synced_revision = rev;
    }
    std::vector<std::pair<std::string, std::string>> to_probe;
    std::set<std::string> queued_probe;
    bool has_unknown = false;
    {
      std::lock_guard lock(ui_->lan_probe_state->mutex);
      auto consider_lan = [&](const std::string& rid, const std::string& ep) {
        if (!Thumbnail::IsLanRecordId(rid) || ep.empty()) return;
        if (!queued_probe.insert(rid).second) return;
        auto props = FindRemoteSession(rid);
        const bool is_connected =
            props && !props->closing_ &&
            props->connection_status_ == MiniRtcConnectionStatus::MiniRtcConnectionConnected;
        if (is_connected) return;
        const auto it = ui_->lan_probe_state->cache.find(rid);
        if (it == ui_->lan_probe_state->cache.end()) has_unknown = true;
        if (it == ui_->lan_probe_state->cache.end() ||
            now - it->second.updated_at >= 12s) {
          to_probe.emplace_back(rid, ep);
        }
      };
      for (const auto& id : ids) {
        if (const auto* prof = wall.FindProfileForRecord(id)) {
          for (const auto& m : prof->methods) {
            consider_lan(m.record_id, m.endpoint);
          }
        } else {
          auto props = FindRemoteSession(id);
          consider_lan(id, endpoint(id, props));
        }
      }
    }
    if (!to_probe.empty() &&
        (has_unknown || now - ui_->lan_probe_last_kick >= 10s) &&
        !ui_->lan_probe_state->running.exchange(true)) {
      ui_->lan_probe_last_kick = now;
      auto probe_state = ui_->lan_probe_state;
      std::thread([probe_state = std::move(probe_state),
                   targets = std::move(to_probe)]() {
        for (const auto& [id, ep] : targets) {
          bool alive = false;
          try {
            const auto [host, port] = lan::ParseEndpoint(ep, 52888);
            alive = ProbeTcpPortAlive(host, port, 700);
          } catch (...) {
            alive = false;
          }
          {
            std::lock_guard lock(probe_state->mutex);
            probe_state->cache[id] = {alive, std::chrono::steady_clock::now()};
          }
          probe_state->revision.fetch_add(1, std::memory_order_relaxed);
        }
        probe_state->running.store(false, std::memory_order_relaxed);
      }).detach();
    }
  }
  const auto make_tile = [&](const std::string& id, bool preview) {
    ui::GalleryTile tile{};
    tile.id = UiText(id);
    tile.name = UiText(name(id));
    const auto* prof = wall.FindProfileForRecord(id);
    if (prof) {
      std::string merged_groups;
      std::set<std::string> seen_g;
      for (const auto& m : prof->methods) {
        for (const auto& member : wall.members) {
          if (member.id == m.record_id && !member.group.empty() &&
              seen_g.insert(member.group).second) {
            if (!merged_groups.empty()) merged_groups += " · ";
            merged_groups += member.group;
          }
        }
      }
      tile.group_names = UiText(merged_groups);
    } else {
      tile.group_names = UiText(group_labels[id]);
    }
    tile.selected = wall.selected.count(id);
    tile.favorite = wall.IsProfileFavorite(id);
    auto props = FindRemoteSession(id);
    const std::string active_ep = endpoint(id, props);
    tile.endpoint = UiText(active_ep);
    for (const auto& [_, recent] : recent_connections_) {
      if (recent.remote_id != id) continue;
      tile.host_name = UiText(recent.remote_host_name);
      break;
    }
    if (tile.host_name.empty() && prof &&
        gallery::IsMeaningfulHostName(prof->host_name)) {
      tile.host_name = UiText(prof->host_name);
    }
    if (props && tile.host_name.empty()) {
      std::lock_guard lock(props->remote_version_mutex_);
      tile.host_name = UiText(props->remote_host_name_);
    }
    tile.connected = props &&
                     props->connection_status_ == MiniRtcConnectionConnected &&
                     !props->closing_;
    auto check_method_status = [&](const std::string& rid, bool& is_conn,
                                   bool& is_online, bool& is_known) {
      auto mp = FindRemoteSession(rid);
      is_conn = mp && !mp->closing_ &&
                mp->connection_status_ ==
                    MiniRtcConnectionStatus::MiniRtcConnectionConnected;
      if (Thumbnail::IsLanRecordId(rid)) {
        if (is_conn) {
          is_online = true;
          is_known = true;
        } else if (ui_->lan_probe_state) {
          std::lock_guard lock(ui_->lan_probe_state->mutex);
          if (const auto it = ui_->lan_probe_state->cache.find(rid);
              it != ui_->lan_probe_state->cache.end()) {
            is_online = it->second.alive;
            is_known = true;
          } else {
            is_online = false;
            is_known = false;
          }
        } else {
          is_online = false;
          is_known = false;
        }
      } else {
        const auto online = device_presence_cache_.GetOnline(rid);
        is_online = is_conn || online.value_or(false);
        is_known = is_conn || online.has_value();
      }
    };
    {
      bool conn_dummy = false;
      check_method_status(id, conn_dummy, tile.online, tile.presence_known);
    }
    // Populate connection methods list & active method badge for this unique device
    std::vector<ui::GalleryConnectionMethod> ui_methods;
    if (prof && !prof->methods.empty()) {
      std::string active_label;
      for (const auto& m : prof->methods) {
        ui::GalleryConnectionMethod um{};
        um.record_id = UiText(m.record_id);
        um.kind = UiText(m.kind);
        um.label = UiText(m.label);
        um.endpoint = UiText(m.endpoint);
        um.preferred = (m.record_id == id);
        um.host_preferred = (!prof->host_preferred_record_id.empty() &&
                             m.record_id == prof->host_preferred_record_id);
        check_method_status(m.record_id, um.connected, um.online,
                            um.presence_known);
        if (m.record_id == id) active_label = m.label;
        ui_methods.push_back(std::move(um));
      }
      if (active_label.empty()) active_label = prof->methods.front().label;
      tile.method_label = UiText(active_label);
      tile.method_count = static_cast<int>(ui_methods.size());
      tile.methods =
          std::make_shared<slint::VectorModel<ui::GalleryConnectionMethod>>(
              std::move(ui_methods));
    } else {
      static const auto kEmptyMethods =
          std::make_shared<slint::VectorModel<ui::GalleryConnectionMethod>>();
      const auto cm = gallery::ClassifyConnectionMethod(id, active_ep, false);
      tile.method_label = UiText(cm.label);
      tile.method_count = 1;
      tile.methods = kEmptyMethods;
    }
    tile.status = UiText(
        tile.connected ? tr("等待画面")
                       : tr("未连接"));
    const bool queued = !tile.connected && std::any_of(
        ui_->batch_operations.begin(), ui_->batch_operations.end(),
        [&](const auto& operation) {
          return operation.id == id && operation.action == "connect" &&
                 operation.state == OperationState::Queued;
        });
    // A queued retry takes precedence over errors from the previous session.
    if (pending_reconnects_.count(id))
      tile.status = UiText(tr("正在清理上一次连接…"));
    else if (queued)
      tile.status = UiText(tr("队列中"));
    else if (const auto failure = reconnect_errors_.find(id); failure != reconnect_errors_.end())
      tile.status = UiText(tr(failure->second.message));
    else if (props && props->join_error_)
      tile.status = UiText(tr(props->join_error_));
    else if (props && props->connection_auth_.Get().password_required)
      tile.status = UiText(tr("需要密码"));
    else if (props && !tile.connected)
      tile.status = UiText(ConnectionStatusText(
          props->connection_status_.load(), localization_language_index_));
    if (preview && visible && tile.connected) {
      preview_ids.insert(id);
      const auto viewport = ui_->gallery_focus == id
          ? gallery_viewport : gallery_preview_viewport;
      props->gallery_preview_width_ =
          std::max({320, viewport.width, viewport.height});
      std::unique_lock lock(props->gallery_frame_mutex_);
      if (props->gallery_rgba_) {
        auto& cached = ui_->gallery_previews[id];
        if (cached.sequence != props->gallery_sequence_ ||
            cached.session.lock() != props) {
          slint::SharedPixelBuffer<slint::Rgba8Pixel> pixels(
              props->gallery_width_, props->gallery_height_);
          std::memcpy(pixels.begin(), props->gallery_rgba_->data(),
                      props->gallery_rgba_->size());
          cached.image = slint::Image(std::move(pixels));
          cached.sequence = props->gallery_sequence_;
          cached.session = props;
          submitted_previews.push_back(props->gallery_frame_timing_);
        }
        tile.frame = cached.image;
        tile.has_frame = true;
        tile.stale = now - props->gallery_frame_at_ > 5s;
        const int display = props->gallery_display_;
        lock.unlock();
        // Cursor feedback can move independently of the cached video frame.
        if (!tile.stale) cached.UpdateCursor(*props, display, use_remote_cursor, tile);
        tile.status =
            UiText(tile.stale ? tr("画面已停留")
                              : tr("只读预览"));
      }
    }
    return tile;
  };
  for (size_t i = 0; i < ids.size(); ++i) {
    const auto props = FindRemoteSession(ids[i]);
    if (props && props->connection_status_ == MiniRtcConnectionConnected &&
        !props->closing_) {
      ++connected;
    }
    if (i >= size_t(wall.page * wall.capacity) &&
        i < size_t((wall.page + 1) * wall.capacity)) {
      if (wall.selected.count(ids[i])) ++selected_on_page;
      tiles.push_back(make_tile(ids[i], true));
    }
  }
  if (ui_->gallery_model->row_count() != tiles.size())
    ui_->gallery_model->set_vector(std::move(tiles));
  else
    for (size_t i = 0; i < tiles.size(); ++i)
      ui_->gallery_model->set_row_data(i, tiles[i]);
  static const auto kEmptyFocusedTile = [] {
    ui::GalleryTile t{};
    t.methods =
        std::make_shared<slint::VectorModel<ui::GalleryConnectionMethod>>();
    return t;
  }();
  ui_->wall->set_gallery_focused(ui_->gallery_focus.empty()
                                     ? kEmptyFocusedTile
                                     : make_tile(ui_->gallery_focus, true));
  // Count each newly submitted image once, including conversion and UI queue
  // time. Slint image submission does not confirm physical screen presentation.
  for (const auto& timing : submitted_previews) timing.MarkSubmitted();
  ui_->wall->set_gallery_connected(connected);
  if (!ui_->wall->get_gallery_adding() && !ui_->wall->get_gallery_importing())
    ui_->wall->set_gallery_notice("");
  ui_->wall->set_gallery_selected(wall.selected.size());
  ui_->wall->set_gallery_hidden_selected(wall.selected.size() -
                                         selected_on_page);
  std::vector<ui::GalleryActionDevice> selected_devices;
  bool selected_audio_available = false, selected_audio_muted = true;
  for (const auto& id : ids)
    if (wall.selected.count(id)) {
      ui::GalleryActionDevice device{};
      device.id = UiText(id);
      device.name = UiText(name(id));
      const auto props = FindRemoteSession(id);
      device.endpoint = UiText(endpoint(id, props));
      device.connected = props && !props->closing_ &&
                         props->connection_status_ == MiniRtcConnectionConnected;
      if (device.connected) {
        selected_audio_available = true;
        selected_audio_muted &= !props->audio_capture_button_pressed_;
      }
      selected_devices.push_back(std::move(device));
    }
  ui_->wall->set_gallery_selected_audio_available(selected_audio_available);
  ui_->wall->set_gallery_selected_audio_muted(selected_audio_available &&
                                             selected_audio_muted);
  if (ui_->gallery_selected_model->row_count() != selected_devices.size())
    ui_->gallery_selected_model->set_vector(std::move(selected_devices));
  else
    for (size_t i = 0; i < selected_devices.size(); ++i) {
      const auto old = *ui_->gallery_selected_model->row_data(i);
      const auto& device = selected_devices[i];
      if (old.id != device.id || old.name != device.name ||
          old.connected != device.connected)
        ui_->gallery_selected_model->set_row_data(i, device);
    }
  auto& pending_previews = ui_->gallery_pending_previews;
  std::vector<std::pair<std::shared_ptr<RemoteSession>, int>> legacy_refreshes;
  auto& bandwidth_demands = ui_->gallery_bandwidth_demands;
  pending_previews.clear();
  bandwidth_demands.clear();
  {
    std::shared_lock lock(remote_sessions_mutex_);
    pending_previews.reserve(remote_sessions_.size());
    bandwidth_demands.reserve(remote_sessions_.size());
    for (const auto& [id, props] : remote_sessions_) {
      if (!props || props->closing_) continue;
      const auto& gallery_id = props->DeviceRecordId();
      if (!preview_ids.count(gallery_id)) {
        props->gallery_preview_width_ = 0;
        std::unique_lock conversion_lock(props->gallery_conversion_mutex_,
                                         std::try_to_lock);
        if (conversion_lock.owns_lock()) {
          std::vector<unsigned char>().swap(props->gallery_nv12_);
          std::vector<unsigned char>().swap(props->gallery_scaled_);
          std::vector<unsigned char>().swap(props->gallery_scratch_);
        }
        std::lock_guard frame_lock(props->gallery_frame_mutex_);
        props->gallery_rgba_.reset();
      }
      const bool connected = props->connection_status_ == MiniRtcConnectionConnected;
      const auto* view = FindStreamView(id);
      if (!view) props->selected_display_ = props->display_windows_.Poll(now).current;
      const bool stream_visible = view && view->Visible() && props->stream_window_open_;
      const bool preview_visible = preview_ids.count(gallery_id);
      const bool primary_visible = stream_visible || preview_visible;
      const auto cached = ui_->gallery_previews.find(gallery_id);
      const bool primary_presented = (!stream_visible || view->window->get_has_frame()) &&
          (!preview_visible || (cached != ui_->gallery_previews.end() && cached->second.session.lock() == props));
      if (!connected || !props->preview_subscription_supported_) {
        const int slot = PrimaryFrameRefreshTarget(*props, connected && primary_visible, primary_presented, now);
        if (slot >= 0) legacy_refreshes.emplace_back(props, slot);
      } else {
        if (wall_mode && !ui_->gallery_hidden_active_ids.count(gallery_id))
          props->wall_managed_ = true;
        // Keep session quality and audio; wall bandwidth, resolution and
        // cadence requests never overwrite session preferences.
        PreviewSubscription demand;
        {
          std::lock_guard settings_lock(props->video_settings_mutex_);
          demand = PreviewSubscription::Interactive(
              props->video_settings_.quality, props->video_settings_.frame_rate,
              props->video_settings_.preference, props->audio_allowed_.load());
        }
        if (props->wall_managed_)
          wall.stream_settings.ApplyFrameRate(demand, props->preview_fps15_supported_);
        if (!props->high_frame_rate_supported_) demand.frame_rate = std::min(demand.frame_rate, 60);
        const bool needs_sync = props->preview_needs_sync_.exchange(false);
        const bool stream_needs_video = view && props->stream_window_open_ &&
            (stream_visible || !view->subscribed_displays.empty() || !config_center_->IsPauseVideoWhenMinimized());
        if (props->preview_resolution_supported_) {
          const auto wall_viewport = !preview_ids.count(gallery_id)
              ? gallery::PreviewResolution{}
              : ui_->gallery_focus == gallery_id ? gallery_viewport
                                        : gallery_preview_viewport;
          const auto resolution = props->preview_resolution_.Update(
              wall.stream_settings.Resolution(
                  props->wall_managed_, wall_viewport,
                  stream_visible ? gallery::PreviewResolution::Viewport(
                      view->window->get_video_area_width(), view->window->get_video_area_height(),
                      view->window->window().scale_factor()) : gallery::PreviewResolution{}),
              now, needs_sync);
          demand.version = 2;
          demand.width = resolution.width;
          demand.height = resolution.height;
        }
        if (!preview_ids.count(gallery_id) && !stream_needs_video)
          demand.fps = 0;
        gallery::PreviewBandwidthDemand bandwidth;
        if (props->preview_bandwidth_supported_) {
          demand.max_bitrate_bps = 0;
          if (props->wall_managed_ && demand.fps > 0) {
            bandwidth = {
                demand.width, demand.height,
                demand.fps == 60 ? std::max(1, demand.frame_rate) : demand.fps,
                static_cast<MiniRtcVideoQuality>(demand.quality),
                stream_visible || (visible && ui_->gallery_focus == gallery_id)};
          }
        }
        bandwidth_demands.push_back(bandwidth);
        pending_previews.push_back({props, demand, needs_sync, primary_visible, primary_presented});
      }
    }
  }
  const auto& allocations = ui_->gallery_bandwidth_allocator.Allocate(
      bandwidth_demands, wall.stream_settings.bandwidth_mbps * 1'000'000);
  for (const auto& [props, slot] : legacy_refreshes) RequestDisplayKeyFrame(*props, slot);
  for (size_t i = 0; i < pending_previews.size(); ++i) {
    if (bandwidth_demands[i].fps == 0) continue;
    auto& demand = pending_previews[i].demand;
    // Quantize down to avoid resending subscriptions for sub-kbit rounding.
    const int bitrate = allocations[i] / 1000 * 1000;
    demand.max_bitrate_bps = bitrate;
    if (!bitrate) demand.fps = 0;
  }
  for (auto& pending : pending_previews) {
    auto& props = pending.props;
    auto& demand = pending.demand;
    const int slot = PrimaryFrameRefreshTarget(*props, demand.fps > 0 && pending.primary_visible,
                                               pending.primary_presented, now);
    if (slot >= 0) RequestDisplayKeyFrame(*props, slot);
    std::lock_guard lock(props->video_settings_mutex_);
    const bool acknowledged = props->confirmed_frame_rate_.PreviewAcknowledged(props->preview_request_);
    if (pending.needs_sync || !demand.SameSettings(props->preview_requested_) ||
        (!acknowledged && now - props->preview_request_at_ > 5s)) {
      demand.request_id = ++props->preview_request_;
      if (!demand.request_id) demand.request_id = ++props->preview_request_;
      const auto message = demand.ToJson().dump();
      if (MiniRtcSendReliableDataFrame(props->peer_, message.data(), message.size(),
                                props->control_data_label_.c_str()) == 0) {
        props->preview_requested_ = demand;
        props->confirmed_frame_rate_.PreviewSent(demand);
      }
      props->preview_request_at_ = now;
    }
  }
  // Reuse capacity without retaining disconnected sessions between refreshes.
  pending_previews.clear();
  std::erase_if(ui_->gallery_previews, [&](const auto& item) {
    return !preview_ids.count(item.first);
  });
}

void GuiApplication::SyncHostApprovalUi() {
  if (!ui_) return;
  auto pending = CurrentPendingApproval();
  std::string source_address;
  bool without_password = false;
  if (!pending) {
    pending = PendingIdApproval();
    if (pending) {
      pending->remote_id.insert(0, kIdApprovalPrefix);
      without_password = true;
    } else if (lan_) {
      if (const auto lan_request = lan_->PendingApproval()) {
        pending = PendingApprovalRequest{
            .remote_id = std::string(kLanApprovalPrefix) + lan_request->key,
            .remaining_seconds = lan_request->remaining_seconds,
        };
        source_address = lan_request->address;
        without_password = true;
      }
    }
  }
  if (pending) {
    if (last_approval_prompt_id_ != pending->remote_id) {
      last_approval_prompt_id_ = pending->remote_id;
      ShowMainWindow();
    }
    for (const auto& window : {ui_->main, ui_->wall}) {
      window->set_approval_dialog_open(true);
      window->set_approval_remote_id(UiText(pending->remote_id));
      window->set_approval_visible_remote_id(UiText(pending->visible_remote_id));
      window->set_approval_temporary_remote_id(pending->temporary_remote_id);
      window->set_approval_controller_name(UiText(pending->display_name));
      window->set_approval_remaining_seconds(pending->remaining_seconds);
      window->set_approval_without_password(without_password);
      window->set_approval_source_address(UiText(source_address));
    }
  } else {
    last_approval_prompt_id_.clear();
    for (const auto& window : {ui_->main, ui_->wall}) {
      window->set_approval_dialog_open(false);
    }
  }
}

namespace {

constexpr std::string_view kSupportQueueTypes[] = {"", "general", "software", "hardware", "network"};

std::string_view SupportQueueTypeAt(int index) {
  if (index < 1 || index >= static_cast<int>(std::size(kSupportQueueTypes))) return {};
  return kSupportQueueTypes[index];
}

}  // namespace

void GuiApplication::SetSupportHelpRequested(bool requested) {
  if (!support_config_.enabled || support_config_.call_home_url.empty() ||
      support_help_requested_ == requested || support_help_cancellation_.valid())
    return;
  if (requested && !ui_->controller_ids.empty()) return;
  if (requested) {
    const auto queue_type = SupportQueueTypeAt(ui_->main->get_support_queue_type_index());
    const auto note = Trim(std::string(ui_->main->get_support_note()));
    if (queue_type.empty() && note.empty()) {
      support_request_missing_details_ = true;
      return;
    }
    support_request_missing_details_ = false;
    const auto codepoints = std::count_if(note.begin(), note.end(),
        [](unsigned char byte) { return (byte & 0xc0) != 0x80; });
    if (codepoints > 256) return;
    support_request_queue_type_ = queue_type.empty() ? "auto" : queue_type;
    {
      std::lock_guard lock(ui_->support_identity_mutex);
      ui_->support_identity_snapshot.queue_type = support_request_queue_type_;
      ui_->support_identity_snapshot.user_name = settings_.LocalDisplayName();
    }
    auto request_config = support_config_;
    request_config.default_note = note;
    support_call_home_.SetNote(note);
    support_help_requested_ = true;
    support_call_home_.StartHostBeacon(request_config, [this] {
      std::lock_guard lock(ui_->support_identity_mutex);
      return ui_->support_identity_snapshot;
    });
  } else {
    support_help_requested_ = false;
    support_help_cancellation_ = std::async(std::launch::async, [this] {
      support_call_home_.Stop();
    });
  }
}

void GuiApplication::SetSupportAiOpen(bool open) {
  if (!support_config_.enabled) return;
  if (open) {
    OpenHostHelpSidebar(false);
  } else if (ui_->host_help_sidebar) {
    StopLocalAiLive("");
    (*ui_->host_help_sidebar)->set_expanded(false);
    PositionHostHelpSidebar(false);
  }
}

void GuiApplication::SyncSupportModeUi() {
  if (!ui_ || !support_config_.enabled) return;
  auto& main = ui_->main;
  if (support_help_cancellation_.valid() &&
      support_help_cancellation_.wait_for(0s) == std::future_status::ready)
    support_help_cancellation_.get();
  if (!ui_->controller_ids.empty()) SetSupportHelpRequested(false);
  if (HasActiveSession() || ui_->main->get_approval_dialog_open()) StopLocalAiLive("");
  support_ai_.Tick();
  const auto ai = support_ai_.Get();
  main->set_support_ai_available(support_ai_.Available());
  main->set_support_ai_sending(ai.sending);
  main->set_support_ai_live(ai.live);
  main->set_support_ai_muted(ai.muted);
  main->set_support_ai_error(UiText(ai.error));
  if (main->get_support_ai_open()) {
    std::vector<ui::SupportAiMessage> messages;
    messages.reserve(ai.messages.size());
    for (const auto& message : ai.messages)
      messages.push_back({UiText(message.role), UiText(message.text)});
    ui::UpdateModelRows(*ui_->support_ai_messages, std::move(messages));
  }
  SupportHostIdentity snapshot;
  snapshot.device_id = client_id_;
  snapshot.password = password_saved_;
  snapshot.host_name = GetHostName();
  snapshot.user_name = settings_.LocalDisplayName();
  snapshot.self_hosted = config_center_->IsSelfHosted();
  snapshot.gateway_host = snapshot.self_hosted
      ? config_center_->GetSignalServerHost()
      : config_center_->GetDefaultServerHost();
  snapshot.gateway_port = snapshot.self_hosted
      ? config_center_->GetSignalServerPort()
      : config_center_->GetDefaultSignalServerPort();
#ifdef _WIN32
  snapshot.platform = "windows";
#elif defined(__APPLE__)
  snapshot.platform = "macos";
#elif defined(__linux__)
  snapshot.platform = "linux";
#endif
  snapshot.version = CROSSDESK_VERSION;
  snapshot.signal_online = signal_connected_.load();
  snapshot.queue_type = support_request_queue_type_;
  {
    std::lock_guard lock(ui_->support_identity_mutex);
    ui_->support_identity_snapshot = std::move(snapshot);
  }
  const auto call_home = support_call_home_.Status();
  main->set_support_requested(support_help_requested_);
  main->set_support_cancelling(support_help_cancellation_.valid());
  if (support_request_missing_details_ &&
      (!SupportQueueTypeAt(main->get_support_queue_type_index()).empty() ||
       !Trim(std::string(main->get_support_note())).empty())) {
    support_request_missing_details_ = false;
  }
  std::string status = support_config_.configuration_error;
  if (support_request_missing_details_) {
    status = "Select a queue or describe what you need help with.";
  } else if (support_help_requested_ ||
             (call_home.state == CallHomeState::Error && !support_help_cancellation_.valid())) {
    status = call_home.status_text;
  }
  main->set_support_call_home_status(UiText(status));
  main->set_support_call_home_online(
      support_help_requested_ && call_home.state == CallHomeState::Online);
}

void GuiApplication::PollSupportQueue(bool force) {
  if (!ui_ || !config_center_ || support_config_.enabled || unattended_host_) return;
#if defined(__linux__) && !defined(__OHOS__)
  if (HeadlessConsole::Instance().active() || std::getenv("CROSSDESK_HEADLESS_ACTIVE")) return;
#endif
  auto& wall = ui_->wall;
  const bool visible = wall->window().is_visible() && !wall->window().is_minimized();
  std::pair<std::string, std::string> config;
  if (visible) {
    config = {config_center_->GetSupportCallHomeUrl(), config_center_->GetSupportCallHomeToken()};
  }
  if (visible != support_queue_polling_visible_ || config != support_queue_config_) {
    support_queue_polling_visible_ = visible;
    support_queue_config_ = config;
    support_queue_poll_obsolete_ = true;
    last_support_queue_poll_ = {};
    support_queue_entries_.clear();
    ui_->support_queue_model->set_vector({});
    wall->set_support_queue_total_count(-1);
    wall->set_support_queue_configured(false);
    wall->set_support_queue_error("");
    wall->set_support_queue_loading(visible);
  }

  if (visible && wall->get_support_queue_filter() != support_queue_filter_) {
    support_queue_filter_ = wall->get_support_queue_filter();
    SyncSupportQueueRows();
  }

  if (support_queue_poll_.valid()) {
    if (support_queue_poll_.wait_for(0ms) != std::future_status::ready) return;
    auto result = support_queue_poll_.get();
    if (visible && !support_queue_poll_obsolete_) {
      auto& entries = result.entries;
      std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return a.waiting_seconds > b.waiting_seconds;
      });
      support_queue_entries_ = std::move(entries);
      SyncSupportQueueRows();
      wall->set_support_queue_total_count(result.configured && result.error.empty()
          ? static_cast<int>(support_queue_entries_.size()) : -1);
      wall->set_support_queue_configured(result.configured);
      wall->set_support_queue_error(UiText(result.error));
      wall->set_support_queue_loading(false);
    }
  }
  if (!visible) return;
  const auto now = std::chrono::steady_clock::now();
  if (!force && now - last_support_queue_poll_ < std::chrono::seconds(5)) return;
  last_support_queue_poll_ = now;
  support_queue_poll_obsolete_ = false;
  if (force || support_queue_entries_.empty()) wall->set_support_queue_loading(true);

  support_queue_poll_ = std::async(std::launch::async, [config = std::move(config)] {
    SupportQueuePollResult result;
    try {
      const auto [url, token] = ResolveSupportQueueCredentials(config.first, config.second);
      result.configured = !url.empty() && !token.empty();
      if (result.configured &&
          !FetchSupportLaunchPanel(url, token, result.entries, result.error)) {
        result.entries.clear();
      }
    } catch (const std::exception&) {
      result.entries.clear();
      result.error = "The support queue is unavailable.";
    }
    return result;
  });
}

void GuiApplication::SyncSupportQueueRows() {
  const auto queue_type = SupportQueueTypeAt(support_queue_filter_);
  std::vector<ui::SupportQueueItem> rows;
  rows.reserve(support_queue_entries_.size());
  for (const auto& entry : support_queue_entries_) {
    if (!queue_type.empty() && entry.queue_type != queue_type) continue;
    const auto seconds = entry.waiting_seconds;
    const auto hours = seconds / 3600;
    const auto minutes = seconds / 60 % 60;
    const auto wait = hours > 0 ? std::to_string(hours) + "h " + std::to_string(minutes) + "m"
        : minutes > 0 ? std::to_string(minutes) + "m " + std::to_string(seconds % 60) + "s"
                      : std::to_string(seconds) + "s";
    ui::SupportQueueItem row{};
    row.device_id = UiText(entry.device_id);
    row.host_name = UiText(entry.host_name);
    row.user_name = UiText(entry.user_name);
    row.note = UiText(entry.note);
    row.gateway_label = UiText(entry.gateway_host.empty()
        ? "Official" : (entry.gateway_host + ":" + std::to_string(entry.gateway_port)));
    row.platform = UiText(entry.platform);
    row.waiting_text = UiText(wait);
    row.queue_type = UiText(std::string(SupportQueueTypeLabel(entry.queue_type)));
    row.launch_available = entry.launch_available;
    rows.push_back(std::move(row));
  }
  ui_->support_queue_model->set_vector(std::move(rows));
}

void GuiApplication::PollSupportLaunch() {
  if (!ui_ || !config_center_ || support_config_.enabled || unattended_host_) return;
#if defined(__linux__) && !defined(__OHOS__)
  if (HeadlessConsole::Instance().active() || std::getenv("CROSSDESK_HEADLESS_ACTIVE")) return;
#endif

  const auto report = [this](const char* message) {
    ShowMainWindow();
    offline_warning_text_ = message;
    show_offline_warning_window_ = true;
  };
  const auto busy = [this] {
    return server_switching_ || lan_connecting_ || show_connection_status_window_ ||
        !ui_->batch_operations.empty() || SessionWorkPending();
  };

  if (support_launch_redemption_.valid() || support_launch_target_) {
    const auto finish = [this] {
      CancelSupportIdentity();
      support_launch_target_.reset();
      support_launch_queue_config_.reset();
      support_launch_url_.clear();
    };
    if (support_launch_redemption_.valid()) {
      if (support_launch_redemption_.wait_for(0ms) != std::future_status::ready) return;
      auto result = support_launch_redemption_.get();
      const bool queue = support_launch_queue_config_.has_value();
      if (result.error == SupportLaunchError::Expired) {
        finish();
        LOG_INFO("Support queue launch request expired or already used");
        report(queue ? "This support request is no longer available in your queue."
                     : "This support link has expired or has already been used. Open a new link from the queue.");
        return;
      }
      if (result.error != SupportLaunchError::None) {
        finish();
        report(queue ? "CrossDesk could not start this support request."
                     : "This support link is unavailable. Open a new link from the queue.");
        return;
      }
      support_launch_target_ = std::move(result.target);
    }
    if (support_launch_url_ != config_center_->GetSupportCallHomeUrl() ||
        (support_launch_queue_config_ &&
         support_launch_queue_config_->second != config_center_->GetSupportCallHomeToken())) {
      finish();
      report("The support queue settings changed. Open the queue to try again.");
      return;
    }
    if (!IdConnectionsAllowed() || !config_center_->HasValidSignalingProxy()) {
      finish();
      report("Device ID connections are unavailable in this CrossDesk configuration.");
      return;
    }
    if (busy() || settings_.HasPendingPasswordChange()) {
      const bool queue = support_launch_queue_config_.has_value();
      finish();
      report(queue ? "CrossDesk is busy. Open the queue to try again."
                   : "CrossDesk is busy. Open a new support link when it is available.");
      return;
    }
    const auto& pending = *support_launch_target_;
    const auto gateway = SignalServer::Parse(pending.gateway_host, pending.gateway_port);
    if (!pending.self_hosted || !gateway) {
      finish();
      report("The support connection has an invalid gateway.");
      return;
    }
    const auto identity = PollSupportIdentity(*gateway);
    if (identity == SwitchState::Connecting) return;
    if (identity != SwitchState::Idle) {
      const bool timed_out = support_identity_trial_ &&
          std::chrono::steady_clock::now() >= support_identity_deadline_;
      finish();
      if (timed_out) {
        report("Registration with the support gateway timed out. Open a new support link to try again.");
      } else if (identity == SwitchState::Tls) {
        report("CrossDesk could not verify the support gateway certificate. Open a new support link to try again.");
      } else if (identity == SwitchState::Storage) {
        report("CrossDesk could not store its support gateway identity.");
      } else {
        report("CrossDesk could not register with the support gateway. Open a new support link to try again.");
      }
      return;
    }
    auto target = std::move(*support_launch_target_);
    finish();
    ShowMainWindow();
    if (ConnectTo(target.device_id, target.password.c_str(), false, true, {.support_queue = true},
                  gateway->host, gateway->port, true) != 0) {
      report("CrossDesk could not start the support connection.");
    }
    return;
  }

  auto ticket = TakeSupportLaunch();
  if (!ticket) return;
  LOG_INFO("Received support queue launch request");
  if (!IdConnectionsAllowed()) {
    report("Device ID connections are unavailable in this CrossDesk configuration.");
    return;
  }
  if (busy()) {
    report("CrossDesk is busy with another session. Open the support link after it ends.");
    return;
  }
  support_launch_url_ = config_center_->GetSupportCallHomeUrl();
  support_launch_redemption_ = std::async(std::launch::async,
      [ticket = std::move(*ticket), url = support_launch_url_] {
        try {
          return RedeemSupportLaunch(ticket, url);
        } catch (const std::exception&) {
          return SupportLaunchResult{};
        }
      });
}

void GuiApplication::ConnectSupportQueueDevice(const std::string& device_id) {
  if (support_config_.enabled || unattended_host_ || !ui_->wall->window().is_visible() ||
      !ui_->wall->get_support_queue_open())
    return;
  if (support_queue_config_ != std::pair(config_center_->GetSupportCallHomeUrl(),
                                         config_center_->GetSupportCallHomeToken())) {
    PollSupportQueue(true);
    return;
  }
  const auto target = std::find_if(support_queue_entries_.begin(), support_queue_entries_.end(),
      [&](const SupportQueueEntry& entry) { return entry.device_id == device_id; });
  if (target == support_queue_entries_.end()) return;
  if (!IdConnectionsAllowed() || !target->launch_available ||
      support_launch_redemption_.valid() || support_launch_target_ ||
      server_switching_ || lan_connecting_ ||
      show_connection_status_window_ || !ui_->batch_operations.empty() || SessionWorkPending()) {
    offline_warning_text_ = "CrossDesk cannot start this support connection.";
    show_offline_warning_window_ = true;
    return;
  }
  const auto entry = *target;
  support_launch_queue_config_ = support_queue_config_;
  support_launch_url_ = support_queue_config_.first;
  ui_->wall->set_support_queue_open(false);
  PollSupportQueue();
  support_launch_redemption_ = std::async(std::launch::async,
      [entry, config = *support_launch_queue_config_] {
        try {
          const auto [url, token] = ResolveSupportQueueCredentials(config.first, config.second);
          return LaunchSupportQueueEntry(url, token, entry);
        } catch (const std::exception&) {
          return SupportLaunchResult{};
        }
      });
}

#ifdef _WIN32
void GuiApplication::JoinWindowsServiceActionThread() {
  if (windows_service_action_thread_.joinable()) {
    windows_service_action_thread_.join();
  }
}

void GuiApplication::RefreshWindowsServiceModeUi(bool force) {
  if (!ui_ || support_config_.enabled) return;
  const auto now = std::chrono::steady_clock::now();
  if (force || now - last_windows_service_poll_ >= std::chrono::seconds(2)) {
    last_windows_service_poll_ = now;
    if (!windows_service_action_busy_.load()) {
      const auto queried = QueryWindowsServiceModeStatus();
      std::lock_guard lock(windows_service_ui_mutex_);
      windows_service_status_ = queried;
    }
  }
  WindowsServiceModeStatus status;
  std::string err;
  {
    std::lock_guard lock(windows_service_ui_mutex_);
    status = windows_service_status_;
    err = windows_service_error_;
  }
  const bool busy = windows_service_action_busy_.load();
  for (const auto& main : {ui_->main, ui_->wall}) {
    main->set_windows_service_supported(status.supported);
    main->set_windows_service_installed(status.installed);
    main->set_windows_service_running(status.running);
    main->set_windows_service_enabled(status.service_mode_enabled);
    main->set_windows_service_online(status.host_online);
    main->set_windows_service_needs_repair(status.needs_repair);
    main->set_windows_service_busy(busy);
    main->set_windows_service_status_text(UiText(status.detail));
    main->set_windows_service_error(UiText(err));
  }
}

void GuiApplication::HandleWindowsServiceAction(const std::string& action) {
  if (support_config_.enabled || !SupportsServiceAutostart()) return;
  if (action == "refresh") {
    {
      std::lock_guard lock(windows_service_ui_mutex_);
      windows_service_error_.clear();
    }
    RefreshWindowsServiceModeUi(true);
    return;
  }
  if (windows_service_action_busy_.exchange(true)) return;
  {
    std::lock_guard lock(windows_service_ui_mutex_);
    windows_service_error_.clear();
  }
  if (action == "enable" && settings_.Save() != 0) {
    {
      std::lock_guard lock(windows_service_ui_mutex_);
      windows_service_error_ = "Cannot save local settings";
    }
    windows_service_action_busy_.store(false);
    RefreshWindowsServiceModeUi(true);
    return;
  }
  JoinWindowsServiceActionThread();
  RefreshWindowsServiceModeUi(false);
  windows_service_action_thread_ = std::thread([this, action]() {
    std::string error;
    bool ok = false;
    if (IsAdministratorProcess()) {
      if (action == "enable") {
        ok = SetWindowsServiceMode(true, std::nullopt, error);
      } else if (action == "disable") {
        ok = SetWindowsServiceMode(false, std::nullopt, error);
      } else if (action == "repair") {
        ok = RepairWindowsServiceMode(error);
      } else if (action == "uninstall") {
        ok = UninstallWindowsServiceMode(error);
      }
    } else {
      const wchar_t* flag = nullptr;
      if (action == "enable") flag = L"--service-mode-enable";
      else if (action == "disable") flag = L"--service-mode-disable";
      else if (action == "repair") flag = L"--service-mode-repair";
      else if (action == "uninstall") flag = L"--service-mode-uninstall";
      if (flag) {
        const std::filesystem::path exe(platform::CurrentExecutablePath());
        if (exe.empty()) {
          error = "Could not locate CrossDesk executable.";
        } else {
          const std::wstring dir = exe.parent_path().wstring();
          const std::wstring exe_w = exe.wstring();
          SHELLEXECUTEINFOW info{};
          info.cbSize = sizeof(info);
          info.fMask = SEE_MASK_NOCLOSEPROCESS;
          info.lpVerb = L"runas";
          info.lpFile = exe_w.c_str();
          info.lpParameters = flag;
          info.lpDirectory = dir.c_str();
          info.nShow = SW_HIDE;
          if (!ShellExecuteExW(&info)) {
            error = "Administrator permission was cancelled or denied.";
          } else {
            WaitForSingleObject(info.hProcess, INFINITE);
            DWORD exit_code = 1;
            GetExitCodeProcess(info.hProcess, &exit_code);
            CloseHandle(info.hProcess);
            ok = exit_code == 0;
            if (!ok) error = "Service configuration command failed.";
          }
        }
      }
    }
    const auto status = QueryWindowsServiceModeStatus();
    {
      std::lock_guard lock(windows_service_ui_mutex_);
      windows_service_status_ = status;
      windows_service_error_ = ok ? std::string{} : error;
    }
    windows_service_action_busy_.store(false);
  });
}
#endif

void GuiApplication::Cleanup() {
  EndVoiceCall();
  support_ai_.StopLive();
  if (ui_ && ui_->host_ai_cancel) ui_->host_ai_cancel->store(true);
  if (ui_ && ui_->host_help_sidebar) (*ui_->host_help_sidebar)->hide();
  if (support_help_cancellation_.valid()) support_help_cancellation_.get();
  support_call_home_.Stop();
  if (support_queue_poll_.valid()) support_queue_poll_.wait();
  if (support_launch_redemption_.valid()) support_launch_redemption_.wait();
  CancelSupportIdentity();
  if (support_identity_cleanup_.valid()) support_identity_cleanup_.wait();
#if _WIN32
  JoinWindowsServiceActionThread();
#endif
  drain_keyboard_.reset();
  // Deactivate queued presentation work before sessions/renderers are released.
  // This covers every platform: the wakeup may be invoked from a decoder thread
  // that outlives the window.
  video_present_enabled_.store(false, std::memory_order_relaxed);
  std::atomic_store_explicit(&video_frame_wakeup_,
      std::shared_ptr<const std::function<void()>>{}, std::memory_order_release);
#if defined(__APPLE__)
  if (ui_) ui_->video_scheduler.Stop();
#endif
  BeginShutdown();
  while (!ShutdownDrained())
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  virtual_microphone_.Close();
  remote_input_.Stop();
#if _WIN32
  windows_rdp_handoff_allowed_->store(false, std::memory_order_relaxed);
  windows_rdp_handoff_connected_->store(false, std::memory_order_relaxed);
  if (windows_service_worker_) windows_service_worker_->Reset();
#endif
#if defined(__linux__) && !defined(__OHOS__)
  HeadlessConsole::Instance().BindServers({});
  HeadlessConsole::Instance().BindSettings(nullptr, {}, {});
#endif
  if (!ui_) {
    SDL_Quit();
    return;
  }
  if (ui_->fork_updates_pending.valid()) {
    ui_->fork_updates_pending.wait();
  }
  ui_->file_dialog_lifetime.reset();
#if _WIN32
  CancelReceiveFolderDialog();
#endif
#if defined(__APPLE__)
  CancelNativeFileDialog();
#endif
  SaveGalleryWindowState();
#if defined(__APPLE__)
  SetGalleryWindowFullscreen(false);
#endif
  ui_->wall->hide();
  if (ui_->transfer_window) (*ui_->transfer_window)->hide();
  ui_->transfer_window.reset();
  ui_->transfer_notifications.clear();
  if (ui_->clipboard_notification) (*ui_->clipboard_notification)->hide();
  ui_->clipboard_notification.reset();
  ui_->timer.stop();
  ui_->video_timer.stop();
#if _WIN32 && CROSSDESK_PORTABLE
  JoinPortableWindowsServiceInstallThread();
#endif
  privacy_.Disable();
  clipboard_.Shutdown();
  ReleaseControl();
  keyboard_.ReleaseAllRemotePressedKeys("application_exit");
  devices_.DestroyDevices();
  privacy_.Shutdown();
  HandleScreenLock();
  devices_.DestroyFactories();
  CloseAllRemoteSessions();
  WaitForSessionCleanup();
  devices_.DestroyAudioOutput();
  for (auto& [_, view] : ui_->streams) view.SaveSize(*config_center_);
  ui_->streams.clear();
#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
  if (ui_->tray) {
    ui_->tray->RemoveTrayIcon();
    ui_->tray.reset();
  }
#endif
  ui_.reset();
  if (update_checker_) {
    update_checker_->Stop();
  }
#if CROSSDESK_HAS_UPDATER
  updater_.reset();
#endif
  SDL_Quit();
}

}  // namespace crossdesk
