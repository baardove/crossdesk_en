#pragma once

#include <slint.h>

#if defined(__linux__) && !defined(__OHOS__)
#include <filesystem>
#include <initializer_list>
#include <string>
#endif

#if defined(_WIN32)
#include <windows.h>

#include <algorithm>
#include <cmath>
#endif

namespace crossdesk {

#if defined(__linux__) && !defined(__OHOS__)
// On Linux, Slint/fontconfig can fall back to a serif default font if no
// explicit sans-serif font family is specified. Probe common desktop sans-serif
// fonts (matching macOS/Windows visual style), register their weight files with
// the Slint window, and return the resolved family name (falling back to the
// generic "sans-serif" alias).
inline std::string ConfigureLinuxSansSerifFont(slint::Window& window) {
  struct LinuxFontCandidate {
    const char* family;
    std::initializer_list<const char*> paths;
  };
  static const LinuxFontCandidate kCandidates[] = {
      {"Inter",
       {"/usr/share/fonts/truetype/inter/Inter-Regular.ttf",
        "/usr/share/fonts/truetype/inter/Inter-Medium.ttf",
        "/usr/share/fonts/truetype/inter/Inter-SemiBold.ttf",
        "/usr/share/fonts/truetype/inter/Inter-Bold.ttf",
        "/usr/share/fonts/opentype/inter/Inter-Regular.otf",
        "/usr/share/fonts/opentype/inter/Inter-Medium.otf",
        "/usr/share/fonts/opentype/inter/Inter-SemiBold.otf",
        "/usr/share/fonts/opentype/inter/Inter-Bold.otf"}},
      {"Ubuntu",
       {"/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-M.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu[wdth,wght].ttf"}},
      {"Noto Sans",
       {"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Medium.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-SemiBold.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Medium.ttf",
        "/usr/share/fonts/noto/NotoSans-Bold.ttf"}},
      {"Cantarell",
       {"/usr/share/fonts/cantarell/Cantarell-Regular.otf",
        "/usr/share/fonts/cantarell/Cantarell-Bold.otf",
        "/usr/share/fonts/cantarell/Cantarell-VF.otf",
        "/usr/share/fonts/opentype/cantarell/Cantarell-Regular.otf",
        "/usr/share/fonts/opentype/cantarell/Cantarell-Bold.otf"}},
      {"Liberation Sans",
       {"/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf"}},
      {"DejaVu Sans",
       {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"}},
      {"FreeSans",
       {"/usr/share/fonts/truetype/freefont/FreeSans.ttf",
        "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf"}},
  };
  std::error_code ec;
  for (const auto& candidate : kCandidates) {
    bool loaded_any = false;
    for (const char* path : candidate.paths) {
      if (std::filesystem::is_regular_file(path, ec)) {
        if (!window.window_handle().register_font_from_path(path)) {
          loaded_any = true;
        }
      }
    }
    if (loaded_any) {
      return candidate.family;
    }
  }
  return "sans-serif";
}
#endif

#if defined(_WIN32)
inline bool PositionWindowsStreamWindow(const slint::Window& window, const slint::Window& anchor,
                                        float logical_width, float logical_height) {
  const HWND hwnd = window.win32_hwnd();
  if (!hwnd) return false;
  const HWND anchor_hwnd = anchor.win32_hwnd();
  const auto target = MonitorFromWindow(anchor_hwnd ? anchor_hwnd : hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO monitor{sizeof(monitor)};
  RECT frame{}, client{};
  if (!GetMonitorInfoW(target, &monitor) || !GetWindowRect(hwnd, &frame) ||
      !GetClientRect(hwnd, &client)) return false;

  // The first placement moves the hidden HWND to the target monitor. Recompute
  // from the saved client size after its DPI and custom frame have settled.
  const auto& work = monitor.rcWork;
  const LONG available_width = work.right - work.left;
  const LONG available_height = work.bottom - work.top;
  const float scale = window.scale_factor();
  if (available_width <= 0 || available_height <= 0 || !(scale > 0)) return false;
  const LONG border_width = (frame.right - frame.left) - client.right;
  const LONG border_height = (frame.bottom - frame.top) - client.bottom;
  const LONG width = std::min(available_width, std::lround(logical_width * scale) + border_width);
  const LONG height = std::min(available_height, std::lround(logical_height * scale) + border_height);
  return SetWindowPos(hwnd, nullptr, work.left + (available_width - width) / 2,
                      work.top + (available_height - height) / 2, width, height,
                      SWP_NOZORDER | SWP_NOACTIVATE) != 0;
}

// The resizable DeskHub window uses winit's standard overlapped frame.
inline slint::LogicalSize WindowsGalleryClientSize(const slint::Window& window,
                                                  slint::LogicalSize outer) {
  const HWND hwnd = window.win32_hwnd();
  const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : GetDpiForSystem();
  RECT frame{};
  if (dpi && AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE,
                                      WS_EX_WINDOWEDGE, dpi)) {
    const float scale = static_cast<float>(dpi) / USER_DEFAULT_SCREEN_DPI;
    outer.width -= static_cast<float>(frame.right - frame.left) / scale;
    outer.height -= static_cast<float>(frame.bottom - frame.top) / scale;
  }
  return outer;
}
#endif

// Winit creates hidden native windows on a later event-loop turn. Wait for
// that window before applying geometry that depends on its frame or DPI.
inline bool NativeWindowReady([[maybe_unused]] const slint::Window& window) {
#if defined(_WIN32)
  return window.win32_hwnd() != nullptr;
#elif defined(__APPLE__)
  return window.appkit_view() != nullptr;
#else
  // Other backends accept initial geometry before show(); Wayland placement
  // is controlled by the compositor and must not wait for a mapped surface.
  return true;
#endif
}

}  // namespace crossdesk
