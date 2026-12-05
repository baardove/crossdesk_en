/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#ifndef CROSSDESK_PLATFORM_MACOS_GUI_STREAM_TITLEBAR_TOOLBAR_H_
#define CROSSDESK_PLATFORM_MACOS_GUI_STREAM_TITLEBAR_TOOLBAR_H_

#include <functional>
#include <string>
#include <vector>

namespace crossdesk {

struct StreamTitlebarBookmark {
  std::string name;
  std::string tooltip;
  bool operator==(const StreamTitlebarBookmark&) const = default;
};

struct StreamTitlebarState {
  bool tools_collapsed = false;
  int display_number = 1;
  bool secure_attention_supported = false;
  bool mouse_control_enabled = true;
  bool privacy_visible = true;
  bool privacy_active = false;
  bool privacy_off = false;
  bool privacy_unsupported = false;
  bool privacy_can_toggle = false;
  std::string privacy_tooltip;
  bool audio_enabled = true;
  bool video_menu_open = false;
  bool stats_visible = false;
  bool ai_sidebar_open = false;
  bool fullscreen_enabled = false;
  bool disconnect_menu_open = false;
  std::vector<StreamTitlebarBookmark> bookmarks;

  bool operator==(const StreamTitlebarState&) const = default;
};

struct StreamTitlebarCallbacks {
  std::function<void()> on_toggle_tools_collapsed;
  std::function<void()> on_display;
  std::function<void()> on_shortcut;
  std::function<void()> on_mouse;
  std::function<void()> on_privacy;
  std::function<void()> on_audio;
  std::function<void()> on_file_transfer;
  std::function<void()> on_video_settings;
  std::function<void()> on_stats;
  std::function<void()> on_ssh_terminal;
  std::function<void()> on_browser_menu;
  std::function<void(int)> on_browser_bookmark;
  std::function<void()> on_ai_sidebar;
  std::function<void()> on_tools_settings;
  std::function<void()> on_fullscreen;
  std::function<void()> on_disconnect;
};

// Attaches or updates the right-aligned titlebar toolbar accessory on the
// macOS NSWindow owning |slint_view| (same row as close/minimize/maximize).
bool AttachMacStreamTitlebarToolbar(void* slint_view,
                                    StreamTitlebarCallbacks callbacks);
void UpdateMacStreamTitlebarToolbar(void* slint_view,
                                    const StreamTitlebarState& state);
void DetachMacStreamTitlebarToolbar(void* slint_view);

}  // namespace crossdesk

#endif  // CROSSDESK_PLATFORM_MACOS_GUI_STREAM_TITLEBAR_TOOLBAR_H_
