#include "crossdesk_ui.h"
#include "ui/model_update.h"

#include <slint-platform.h>

#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
// Match the retained software buffer used by the Harmony desktop adapter.
// A full window snapshot would conceal missing damage/redraw notifications.
class TestWindow : public slint::platform::WindowAdapter {
 public:
  slint::platform::SoftwareRenderer software{
      slint::platform::SoftwareRenderer::RepaintBufferType::ReusedBuffer};
  std::vector<slint::Rgb8Pixel> pixels = std::vector<slint::Rgb8Pixel>(1280 * 720);
  bool dirty = true;
  slint::PhysicalSize extent{{1280, 720}};
  slint::PhysicalSize size() override { return extent; }
  void ResizeForTest(slint::PhysicalSize size) {
    extent = size;
    dirty = true;
    window().dispatch_resize_event(slint::LogicalSize(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)}));
  }
  slint::platform::AbstractRenderer& renderer() override { return software; }
  void request_redraw() override { dirty = true; }
  void Render() {
    if (!dirty && !window().has_active_animations()) return;
    dirty = false;
    software.render(pixels, 1280);
  }
};

class TestPlatform : public slint::platform::Platform {
 public:
  TestWindow* adapter = nullptr;
  std::unique_ptr<slint::platform::WindowAdapter> create_window_adapter() override {
    auto result = std::make_unique<TestWindow>();
    adapter = result.get();
    return result;
  }
};

// Exercise the Windows 10 caption even on hosts with native caption buttons.
bool VerifyWindowsCaption(TestPlatform& backend) {
  auto stream = crossdesk::ui::StreamWindow::create();
  auto& window = stream->window();
  stream->set_windows_titlebar(true);
  stream->global<crossdesk::ui::WindowsTitlebarTheme>().set_native_buttons(false);
  stream->set_displays(std::make_shared<slint::VectorModel<slint::SharedString>>(
      std::vector{slint::SharedString("Display 1"), slint::SharedString("Display 2")}));
  window.dispatch_resize_event(slint::LogicalSize({1280, 720}));
  stream->show();
  std::vector<std::string> actions;
  stream->on_minimize_stream_window([&] { actions.emplace_back("minimize"); });
  stream->on_toggle_maximize_stream_window([&] { actions.emplace_back("toggle"); });
  stream->on_close_stream_window([&] { actions.emplace_back("close"); });
  for (bool maximized : {false, true}) {
    const float height = maximized ? 23.f : 31.f;
    stream->set_window_maximized(maximized);
    stream->set_windows_caption_height(height);
    backend.adapter->Render();
    if (stream->get_video_area_top() != height) {
      std::cerr << "Video starts at " << stream->get_video_area_top() << " instead of " << height << '\n';
      return false;
    }
    const float width = stream->get_windows_buttons_width() / 3;
    for (int i = 0; i < 3; ++i) {
      const float x = 1280 - (2.5f - i) * width;
      const int offset = int(height / 2) * 1280 + int(x);
      // All three icons cross the centerline. Green also distinguishes a
      // white glyph from the red Close button after a pointer click.
      const auto& pixels = backend.adapter->pixels;
      bool visible = false;
      for (int dx = -5; dx <= 5; ++dx)
        visible |= std::abs(pixels[offset + dx].g - pixels[offset - 10].g) > 64;
      if (!visible) {
        std::cerr << "Missing caption glyph " << i << " at height " << height << '\n';
        return false;
      }
      const slint::LogicalPosition center({x, height / 2});
      window.dispatch_pointer_press_event(center, slint::PointerEventButton::Left);
      window.dispatch_pointer_release_event(center, slint::PointerEventButton::Left);
    }
    if (actions != std::vector<std::string>{"minimize", "toggle", "close"}) {
      std::cerr << "Unexpected caption actions at height " << height << '\n';
      return false;
    }
    actions.clear();
  }
  stream->set_fullscreen_enabled(true);
  const bool hidden = stream->get_video_area_top() == 0 && stream->get_windows_tabs_width() == 0;
  if (!hidden) std::cerr << "Fullscreen caption must not occupy space\n";
  stream->hide();
  return hidden;
}

bool VerifyIndependentAiModels(TestPlatform& backend) {
  const auto click = [](slint::Window& window, float x, float y) {
    const slint::LogicalPosition point({x, y});
    window.dispatch_pointer_move_event(point);
    window.dispatch_pointer_press_event(point, slint::PointerEventButton::Left);
    window.dispatch_pointer_release_event(point, slint::PointerEventButton::Left);
  };
  const auto type_at = [&](slint::Window& window, float x, float y, const std::string& value) {
    click(window, x, y);
    for (const char character : value) {
      const slint::SharedString key(std::string(1, character).c_str());
      window.dispatch_key_press_event(key);
      window.dispatch_key_release_event(key);
    }
  };
  const auto verify_edits = [&](const auto& settings, const char* surface,
                                float x, float custom_x, float top) {
    const auto fail = [&](const char* stage) {
      std::cerr << surface << " settings failed after " << stage
                << ": text=" << settings->get_ai_custom_model().data()
                << ", live=" << settings->get_ai_live_model().data()
                << ", model index=" << settings->get_ai_live_model_index()
                << ", voice=" << settings->get_ai_live_voice_name().data()
                << ", voice index=" << settings->get_ai_live_voice_index() << '\n';
      return false;
    };
    auto& window = settings->window();
    // Body starts at 98px; the group heading and first two rows precede Model ID.
    constexpr float text_model_y = 98 + 24 + 2 * 36 + 18;
    constexpr float live_model_y = text_model_y + 36;
    backend.adapter->Render();
    type_at(window, x, top + text_model_y, "local-text");
    if (settings->get_ai_custom_model() != "local-text" ||
        settings->get_ai_live_model() != "") return fail("editing the text model");
    settings->set_ai_live_model_options(std::make_shared<slint::VectorModel<slint::SharedString>>(
        std::vector{slint::SharedString("gemini-4-live"), slint::SharedString("gemini-3.8-live"),
                    slint::SharedString("Other…")}));
    const auto choose_model = [&](int index) {
      click(window, x, top + live_model_y);
      for (int frame = 0; frame < 14; ++frame) {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        slint::platform::update_timers_and_animations();
        backend.adapter->Render();
      }
      // Popup begins 4px below a 28px field, with 4px padding and 23px rows.
      click(window, x, top + live_model_y + 14 + 4 + 4 + index * 23 + 11);
    };
    choose_model(1);
    if (settings->get_ai_live_model_index() != 1 ||
        settings->get_ai_live_model() != "" ||
        settings->get_ai_custom_model() != "local-text") return fail("selecting the Live preset");
    choose_model(2);
    if (settings->get_ai_live_model_index() != 2) return fail("selecting Other for the Live model");
    type_at(window, custom_x, top + live_model_y, "local-live");
    if (settings->get_ai_custom_model() != "local-text" ||
        settings->get_ai_live_model() != "local-live") return fail("editing the Live model");

    settings->set_ai_live_voice_options(std::make_shared<slint::VectorModel<slint::SharedString>>(
        std::vector{slint::SharedString("Default"), slint::SharedString("Kore"),
                    slint::SharedString("Other…")}));
    settings->set_ai_live_voice_index(2);
    backend.adapter->Render();
    type_at(window, custom_x, top + live_model_y + 36, "Puck");
    if (settings->get_ai_live_voice_index() != 2 ||
        settings->get_ai_live_voice_name() != "Puck" ||
        settings->get_ai_custom_model() != "local-text" ||
        settings->get_ai_live_model() != "local-live") return fail("editing the voice name");
    return true;
  };

  auto detached = crossdesk::ui::StreamToolsSettingsWindow::create();
  detached->set_active_tab(1);
  detached->set_ai_provider_index(0);  // The Live field is available with OpenAI for text.
  detached->show();
  backend.adapter->ResizeForTest(slint::PhysicalSize({540, 460}));
  const bool detached_ok = verify_edits(detached, "Detached", 330, 415, 0);
  detached->hide();

  auto stream = crossdesk::ui::StreamWindow::create();
  stream->set_native_display_tabs(true);
  stream->set_tools_settings_tab(1);
  stream->set_tools_settings_open(true);
  stream->set_ai_provider_index(1);
  stream->window().dispatch_resize_event(slint::LogicalSize({1280, 720}));
  stream->show();
  // The 560px-tall inline dialog is centered in the native-tab stream window.
  const bool inline_ok = verify_edits(stream, "Inline", 680, 800, 80);
  stream->hide();
  if (!detached_ok || !inline_ok)
    std::cerr << "The text model, Gemini Live model and custom Live voice must be independently editable in both settings surfaces\n";
  return detached_ok && inline_ok;
}

bool VerifyAiQuickPrompts(TestPlatform& backend) {
  auto stream = crossdesk::ui::StreamWindow::create();
  auto& window = stream->window();
  stream->set_native_display_tabs(true);
  stream->set_ai_sidebar_open(true);
  stream->set_ai_has_api_key(true);
  window.dispatch_resize_event(slint::LogicalSize({1280, 438}));
  stream->show();
  backend.adapter->Render();

  if (!stream->get_chat_tab_selected()) {
    std::cerr << "The remote Chat tab must open first\n";
    return false;
  }
  const slint::LogicalPosition ai_tab({1280.0f - stream->get_ai_sidebar_width() + 120.0f, 18.0f});
  window.dispatch_pointer_move_event(ai_tab);
  window.dispatch_pointer_press_event(ai_tab, slint::PointerEventButton::Left);
  window.dispatch_pointer_release_event(ai_tab, slint::PointerEventButton::Left);
  if (stream->get_chat_tab_selected()) {
    std::cerr << "The AI Assistant tab must open independently of remote Chat\n";
    return false;
  }

  std::vector<std::string> prompts;
  std::vector<int> hits;
  stream->on_ai_send_message([&](slint::SharedString text) {
    const std::string prompt(text);
    if (prompts.empty() || prompts.back() != prompt) {
      prompts.push_back(prompt);
      hits.push_back(0);
    }
    ++hits.back();
  });

  // Sample the center of the prompt column above the 54 px composer.
  // Scan vertically so wrapping the introductory text cannot shift the clicks off the prompts.
  const float x = 1280 - stream->get_ai_sidebar_width() / 2;
  for (float y = 84; y < 438 - 54; y += 4) {
    const slint::LogicalPosition point({x, y});
    window.dispatch_pointer_move_event(point);
    window.dispatch_pointer_press_event(point, slint::PointerEventButton::Left);
    window.dispatch_pointer_release_event(point, slint::PointerEventButton::Left);
  }
  stream->hide();
  if (prompts != std::vector<std::string>{
                     "Take a screenshot and describe what's on screen",
                     "Check disk & memory usage via SSH",
                     "List files in the remote home folder",
                     "Open the File Transfer window",
                 }) {
    std::cerr << "All four quick prompts must be clickable above the composer in a 360 x 438 AI sidebar\n";
    return false;
  }
  for (int count : hits) {
    // A 32 px button should take at least seven hits, allowing for rounded edges.
    if (count < 7) {
      std::cerr << "A quick prompt is partially clipped in a 360 x 438 AI sidebar\n";
      return false;
    }
  }
  return true;
}

bool VerifyAiHeaderLive(TestPlatform& backend) {
  auto stream = crossdesk::ui::StreamWindow::create();
  auto& window = stream->window();
  stream->set_native_display_tabs(true);
  stream->set_ai_sidebar_open(true);
  stream->set_ai_has_api_key(true);  // Text AI can work without a Gemini Live key.
  auto history = std::make_shared<slint::VectorModel<crossdesk::ui::AiChatItem>>(
      std::vector<crossdesk::ui::AiChatItem>{{"user", "Can you help?", ""},
                                            {"assistant", "Yes.", ""}});
  stream->set_ai_messages(history);
  window.dispatch_resize_event(slint::LogicalSize({1280, 438}));
  stream->show();
  backend.adapter->Render();

  std::vector<std::string> actions;
  stream->on_prepare_tools_settings([&](int tab) {
    actions.push_back(tab == 1 ? "AI settings" : "other settings");
  });
  stream->on_ai_start_live([&] { actions.emplace_back("start"); });
  stream->on_ai_stop_live([&] { actions.emplace_back("end"); });
  stream->on_ai_clear_chat([&] { actions.emplace_back("clear"); });
  const float sidebar_left = 1280.0f - stream->get_ai_sidebar_width();
  const auto click = [&](float x, float y) {
    const slint::LogicalPosition point({sidebar_left + x, y});
    window.dispatch_pointer_move_event(point);
    window.dispatch_pointer_press_event(point, slint::PointerEventButton::Left);
    window.dispatch_pointer_release_event(point, slint::PointerEventButton::Left);
  };
  click(120, 18);  // Select AI Assistant.
  click(256, 61);
  stream->set_ai_live_available(true);
  click(256, 61);
  stream->set_ai_live(true);
  click(256, 61);
  click(338, 61);  // The gear remains the way to open AI settings.
  stream->hide();

  if (actions != std::vector<std::string>{"start", "start", "end", "AI settings"}) {
    std::cerr << "The AI header Live button must start regardless of availability, end Live, and leave settings to the gear\n";
    return false;
  }
  return true;
}

bool VerifyAiToolGroups(TestPlatform& backend) {
  auto stream = crossdesk::ui::StreamWindow::create();
  auto& window = stream->window();
  stream->set_native_display_tabs(true);
  stream->set_ai_sidebar_open(true);
  stream->set_ai_has_api_key(true);
  auto history = std::make_shared<slint::VectorModel<crossdesk::ui::AiChatItem>>(
      std::vector<crossdesk::ui::AiChatItem>{
          {"user", "Before", ""},
          {"tool", "screenshot: Captured desktop\nfiles: Listed home\nstatus: Checked connection", "3"},
          {"user", "After", ""},
      });
  stream->set_ai_messages(history);
  window.dispatch_resize_event(slint::LogicalSize({1280, 438}));
  stream->show();
  backend.adapter->Render();
  const float sidebar_left = 1280.0f - stream->get_ai_sidebar_width();
  const auto click = [&](float x, float y) {
    const slint::LogicalPosition point({sidebar_left + x, y});
    window.dispatch_pointer_move_event(point);
    window.dispatch_pointer_press_event(point, slint::PointerEventButton::Left);
    window.dispatch_pointer_release_event(point, slint::PointerEventButton::Left);
    backend.adapter->Render();
  };
  const auto user_rows = [&] {
    std::vector<int> rows;
    bool inside = false;
    // The band's leading edge tracks each right-aligned blue message bubble,
    // independent of text metrics or the exact height of the expanded group.
    for (int y = 84; y < 384; ++y) {
      bool blue = false;
      for (int x = 1246; x <= 1257; ++x) {
        const auto pixel = backend.adapter->pixels[y * 1280 + x];
        blue |= pixel.r == 44 && pixel.g == 107 && pixel.b == 224;
      }
      if (blue && !inside) rows.push_back(y);
      inside = blue;
    }
    return rows;
  };

  click(120, 18);
  const auto collapsed = user_rows();
  click(66, 148);
  const auto expanded = user_rows();
  history->set_row_data(1, {"tool",
      "screenshot: Captured desktop\nfiles: Listed home\nstatus: Checked connection\n"
      "system: Checked disk space\nnetwork: Checked link quality", "5"});
  backend.adapter->Render();
  const auto extended = user_rows();
  click(66, 148);
  const auto closed_again = user_rows();
  history->set_row_data(1, {"tool", "Details changed while collapsed", "6"});
  backend.adapter->Render();
  const auto still_collapsed = user_rows();
  stream->hide();
  if (collapsed.size() != 2 || expanded.size() != 2 ||
      expanded.front() != collapsed.front() || expanded.back() <= collapsed.back() + 24 ||
      closed_again != collapsed) {
    std::cerr << "The AI tool group must expand and collapse while preserving surrounding messages\n";
    return false;
  }
  if (extended.size() != 2 || extended.front() != expanded.front() ||
      extended.back() <= expanded.back() || still_collapsed != collapsed) {
    std::cerr << "Updates to a tool group must preserve its expanded or collapsed state\n";
    return false;
  }
  return true;
}
}  // namespace

int main() {
  auto platform = std::make_unique<TestPlatform>();
  auto* backend = platform.get();
  slint::platform::set_platform(std::move(platform));
  if (!VerifyWindowsCaption(*backend)) {
    std::cerr << "Windows caption buttons and video must follow the current caption height\n";
    return 1;
  }
  if (!VerifyIndependentAiModels(*backend)) return 1;
  if (!VerifyAiQuickPrompts(*backend)) return 1;
  if (!VerifyAiHeaderLive(*backend)) return 1;
  if (!VerifyAiToolGroups(*backend)) return 1;
  auto stream = crossdesk::ui::StreamWindow::create();
  auto& adapter = *backend->adapter;
  stream->window().dispatch_resize_event(slint::LogicalSize({1280, 720}));
  stream->show();
  stream->set_voice_available(true);
  const float video_width = stream->get_video_area_width();
  stream->invoke_toggle_voice_sidebar();
  if (!stream->get_voice_sidebar_open() || stream->get_voice_sidebar_width() <= 0 ||
      stream->get_video_area_width() != video_width - stream->get_voice_sidebar_width()) {
    std::cerr << "Opening voice must resize the remote video and input surface together\n";
    return 1;
  }
  stream->set_voice_phase(crossdesk::ui::VoicePhase::Active);
  stream->invoke_toggle_ai_sidebar();
  if (stream->get_voice_sidebar_open() || !stream->get_ai_sidebar_open() ||
      stream->get_voice_phase() != crossdesk::ui::VoicePhase::Active) {
    std::cerr << "Switching sidebars must preserve the active voice call\n";
    return 1;
  }
  stream->invoke_toggle_ai_sidebar();
  if (stream->get_video_area_width() != video_width) {
    std::cerr << "Closing the sidebar must restore the original video width\n";
    return 1;
  }
  stream->set_voice_available(false);
  stream->set_voice_phase(crossdesk::ui::VoicePhase::Idle);
  stream->set_privacy_visible(true);
  auto rows = std::make_shared<slint::VectorModel<crossdesk::ui::NetworkStatsRow>>();
  stream->set_stats_rows(rows);
  std::vector<crossdesk::ui::NetworkStatsRow> stats(4);
  unsigned samples = 0;
  bool stats_visible = false;
  stream->on_toggle_stats([&] { stats_visible = !stats_visible; });
  // Synchronize inside a Slint timer, exactly as GuiApplication does. Updating
  // before update_timers_and_animations would use the previous animation tick.
  slint::Timer sync;
  sync.start(slint::TimerMode::Repeated, std::chrono::milliseconds(16), [&] {
    stream->set_stats_visible(stats_visible);
    // Keep values changing while the panel animates, as during a live session.
    stats[0].inbound = slint::SharedString(std::to_string(++samples) + " kbps");
    crossdesk::ui::UpdateModelRows(*rows, stats);
  });
  const auto tick = [&] {
    slint::platform::update_timers_and_animations();
    adapter.Render();
  };
  const auto settle = [&](int frames = 12) {
    for (int i = 0; i < frames; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(16));
      tick();
    }
  };
  settle();
  const float top = stream->get_video_area_top();
  // The initial control is only the logo. Wait for the toolbar reveal before
  // clicking network status, just as a user does in a new session.
  const slint::LogicalPosition logo({19, top + 19});
  stream->window().dispatch_pointer_move_event(logo);
  stream->window().dispatch_pointer_press_event(logo, slint::PointerEventButton::Left);
  stream->window().dispatch_pointer_release_event(logo, slint::PointerEventButton::Left);
  settle(20);
  for (bool dock_right : {false, true}) {
    if (dock_right) {
      stream->invoke_begin_control_drag(5, 20);
      stream->invoke_move_control_drag(1275, 20);
      stream->invoke_end_control_drag();
      settle();
    }
    // The fork toolbar includes SSH, browser, AI and tools settings actions.
    // Its logo moves to the trailing edge when docked on the right.
    constexpr int toolbar_width = 472;
    const int control_x = dock_right ? int(stream->get_video_area_width()) - toolbar_width : 0;
    const slint::LogicalPosition button({float(control_x + (dock_right ? 214 : 250)), top + 19});
    stream->window().dispatch_pointer_move_event(button);
    settle(35); // Include the tooltip that appears before the click.
    for (bool expanded : {true, false, true, false}) {
      stream->window().dispatch_pointer_press_event(button, slint::PointerEventButton::Left);
      stream->window().dispatch_pointer_release_event(button, slint::PointerEventButton::Left);
      settle(); // No pointer movement: animation must finish on its own.
      if (stats_visible != expanded) {
        std::cerr << "Network status button did not toggle the panel; dock_right="
                  << dock_right << '\n';
        return 1;
      }
      for (int y : {65, 195}) {
        const auto pixel = adapter.pixels[(int(top) + y) * 1280 + control_x + 4];
        const bool painted = pixel.r >= 240 && pixel.g >= 240 && pixel.b >= 240;
        const bool cleared = pixel.r == 0 && pixel.g == 0 && pixel.b == 0;
        if (expanded ? !painted : !cleared) {
          std::cerr << "Stats must fully " << (expanded ? "expand" : "collapse")
                    << " without pointer movement; dock_right=" << dock_right
                    << ", y=" << y << ", pixel=" << int(pixel.r) << ','
                    << int(pixel.g) << ',' << int(pixel.b) << '\n';
          return 1;
        }
        if (stream->invoke_is_local_control_area(control_x + 4, y) != expanded) {
          std::cerr << "Stats input area must match the rendered panel\n";
          return 1;
        }
      }
    }
  }
  // A 4:3 source in the 16:9 window produces pillarboxes.
  stream->set_has_frame(true);
  stream->set_remote_cursor_active(true);
  stream->set_remote_cursor_frame_width(1920);
  stream->set_remote_cursor_frame_height(1440);
  constexpr float scale = 21.f / 32.f;
  stream->set_remote_cursor_bitmap_scale(scale);
  stream->set_remote_cursor_image_width(32);
  stream->set_remote_cursor_image_height(32);
  stream->set_remote_cursor_hotspot_x(12);
  stream->set_remote_cursor_hotspot_y(8);
  slint::SharedPixelBuffer<slint::Rgba8Pixel> cursor_pixels(32, 32);
  for (auto& pixel : cursor_pixels) pixel = {255, 0, 0, 255};
  stream->set_remote_cursor_image(slint::Image(std::move(cursor_pixels)));
  stream->set_remote_cursor_use_bitmap(true);
  const auto red = [&](int x, int y) {
    const auto pixel = adapter.pixels[(int(top) + y) * 1280 + x];
    return pixel.r == 255 && pixel.g == 0 && pixel.b == 0;
  };
  stream->window().dispatch_pointer_move_event(slint::LogicalPosition({640, top + 320}));
  tick();
  if (std::abs(stream->get_remote_cursor_draw_x() - (640 - 12 * scale)) > 0.01f ||
      std::abs(stream->get_remote_cursor_draw_y() - (320 - 8 * scale)) > 0.01f ||
      std::abs(stream->get_remote_cursor_draw_width() - 32 * scale) > 0.01f ||
      !red(640, 320)) {
    std::cerr << "Remote bitmap must align its scaled hotspot with the pointer\n";
    return 1;
  }
  stream->set_remote_cursor_frame_width(3840);
  stream->set_remote_cursor_frame_height(2880);
  tick();
  if (std::abs(stream->get_remote_cursor_draw_width() - 32 * scale) > 0.01f) {
    std::cerr << "Changing stream resolution must preserve the on-screen cursor size\n";
    return 1;
  }
  const slint::LogicalPosition first({640, top + 320});
  const slint::LogicalPosition dragged({700, top + 350});
  stream->window().dispatch_pointer_press_event(first, slint::PointerEventButton::Left);
  stream->window().dispatch_pointer_move_event(dragged);
  tick();
  if (!red(700, 350) || red(640, 320)) {
    std::cerr << "Remote bitmap must track the pointer throughout a captured drag\n";
    return 1;
  }
  stream->window().dispatch_pointer_release_event(dragged, slint::PointerEventButton::Left);
  stream->set_use_remote_cursor(false);
  tick();
  if (red(700, 350)) {
    std::cerr << "Disabling the setting must clear the displayed bitmap immediately\n";
    return 1;
  }
  stream->set_use_remote_cursor(true);
  tick();
  if (!red(700, 350)) {
    std::cerr << "Re-enabling the setting must restore the bitmap without a pointer move\n";
    return 1;
  }
  stream->set_remote_cursor_suppressed(true);
  tick();
  if (red(700, 350)) {
    std::cerr << "An embedded/hidden remote cursor must suppress a cached bitmap\n";
    return 1;
  }
  stream->set_remote_cursor_suppressed(false);
  stream->window().dispatch_pointer_move_event(slint::LogicalPosition({60, top + 320}));
  tick();
  if (red(60, 320) || red(700, 350)) {
    std::cerr << "Remote cursor must clear when the pointer leaves the contained frame\n";
    return 1;
  }
  // Exercise native-mode arbitration with the same retained software buffer.
  stream->set_native_cursor_supported(true);
  stream->window().dispatch_pointer_move_event(dragged);
  tick();
  if (!stream->get_native_cursor_wants_bitmap() || red(700, 350)) {
    std::cerr << "Normal remote control must request a native cursor without a software duplicate\n";
    return 1;
  }
  stream->set_native_cursor_active(true);
  stream->set_window_active(false);
  tick();
  if (stream->get_native_cursor_wants_bitmap() || stream->get_native_cursor_wants_transparent() ||
      red(700, 350)) {
    std::cerr << "Focus loss must release cursor ownership and clear the overlay\n";
    return 1;
  }
  stream->set_native_cursor_active(false);
  stream->set_window_active(true);
  tick();
  if (!stream->get_native_cursor_wants_bitmap() || red(700, 350)) {
    std::cerr << "Returning to the video must reacquire only the native cursor\n";
    return 1;
  }

  auto& adjusted = stream->global<crossdesk::ui::RemoteCursor>();
  adjusted.set_adjusted_x(720);
  adjusted.set_adjusted_y(350);
  tick();
  if (red(720, 350)) {
    std::cerr << "Software cursor must wait for the transparent native cursor\n";
    return 1;
  }
  stream->set_native_cursor_transparent(true);
  tick();
  if (stream->get_native_cursor_wants_bitmap() || !stream->get_native_cursor_wants_transparent() ||
      !red(720, 350) || red(700, 350)) {
    std::cerr << "Adjusted control needs one overlay at the virtual hotspot and a transparent local cursor\n";
    return 1;
  }
  stream->set_use_remote_cursor(false);
  tick();
  const auto arrow = adapter.pixels[(int(top) + 355) * 1280 + 723];
  const auto unadjusted = adapter.pixels[(int(top) + 355) * 1280 + 703];
  if (stream->get_native_cursor_wants_bitmap() || !stream->get_native_cursor_wants_transparent() ||
      red(720, 350) || arrow.r != 32 || arrow.g != 32 || arrow.b != 32 ||
      unadjusted.r != 0 || unadjusted.g != 0 || unadjusted.b != 0) {
    std::cerr << "Disabling the remote cursor must keep a local arrow at the adjusted hotspot\n";
    return 1;
  }
  stream->window().dispatch_pointer_move_event(slint::LogicalPosition({60, top + 350}));
  tick();
  const auto bounds = stream->get_remote_cursor_frame();
  if (!stream->get_native_cursor_wants_transparent() || bounds.x != 0 ||
      bounds.width != stream->get_video_area_width()) {
    std::cerr << "A hotspot inside the frame must keep the adjusted cursor when the native pointer crosses a black bar\n";
    return 1;
  }
  stream->window().dispatch_pointer_move_event(dragged);
  stream->set_use_remote_cursor(true);
  stream->set_native_cursor_transparent(false);
  stream->set_sensitivity_capture_active(true);
  stream->window().dispatch_pointer_move_event(slint::LogicalPosition({60, top + 350}));
  tick();
  if (stream->get_native_cursor_wants_bitmap() || stream->get_native_cursor_wants_transparent() ||
      !red(720, 350)) {
    std::cerr << "Relative capture must draw its bitmap at the virtual hotspot independently of native hover\n";
    return 1;
  }
  unsigned captured_presses = 0;
  stream->on_pointer_input([&](slint::PointerEventButton, slint::PointerEventKind kind, float, float) {
    if (kind == slint::PointerEventKind::Down) ++captured_presses;
  });
  const slint::LogicalPosition toolbar({1270, top + 19});
  stream->window().dispatch_pointer_press_event(toolbar, slint::PointerEventButton::Left);
  stream->window().dispatch_pointer_release_event(toolbar, slint::PointerEventButton::Left);
  tick();
  if (captured_presses != 1 || !red(720, 350)) {
    std::cerr << "The captured pointer must take clicks even when the physical pointer is over the toolbar\n";
    return 1;
  }
  stream->set_use_remote_cursor(false);
  tick();
  if (red(720, 350) || adapter.pixels[(int(top) + 355) * 1280 + 723].r != 32) {
    std::cerr << "Relative capture must draw the local arrow when remote cursors are disabled\n";
    return 1;
  }
  stream->set_sensitivity_capture_active(false);
  stream->set_use_remote_cursor(true);
  stream->window().dispatch_pointer_move_event(dragged);
  stream->set_native_cursor_transparent(true);
  stream->set_native_cursor_active(true);
  tick();
  if (red(720, 350)) {
    std::cerr << "A native bitmap and a software overlay must never be drawn together\n";
    return 1;
  }
  stream->set_native_cursor_active(false);
  adjusted.invoke_reset();
  stream->set_native_cursor_transparent(false);
  stream->set_remote_cursor_suppressed(true);
  tick();
  if (stream->get_native_cursor_wants_bitmap() || !stream->get_native_cursor_wants_transparent() ||
      red(700, 350)) {
    std::cerr << "An embedded cursor must request a transparent native cursor without an overlay\n";
    return 1;
  }
  stream->window().dispatch_pointer_move_event(slint::LogicalPosition({60, top + 320}));
  tick();
  if (stream->get_native_cursor_wants_bitmap() || stream->get_native_cursor_wants_transparent()) {
    std::cerr << "The video black bars must remain under system cursor control\n";
    return 1;
  }
  // Dividing then multiplying the width in float rounds up for this ratio.
  stream->set_remote_cursor_frame_width(1058);
  stream->set_remote_cursor_frame_height(500);
  const auto full_width = stream->get_video_frame();
  if (full_width.x != 0 || full_width.width != stream->get_video_area_width()) {
    std::cerr << "Aspect-ratio rounding must keep the left cursor edge inside the video surface\n";
    return 1;
  }
  auto detached = crossdesk::ui::DisplayWindow::create();
  detached->window().dispatch_resize_event(slint::LogicalSize({1280, 720}));
  detached->set_frame(slint::Image(slint::SharedPixelBuffer<slint::Rgba8Pixel>(144, 256)));
  detached->set_control_enabled(true);
  detached->set_owns_pointer(true);
  detached->set_suppress_local_cursor(true);
  detached->show();
  const auto move = [&](float x, float y) {
    detached->window().dispatch_pointer_move_event(slint::LogicalPosition({x, y}));
    return detached->get_local_cursor_hidden();
  };
  if (!move(640, 360) || move(50, 360) || move(1250, 360)) {
    std::cerr << "A detached portrait stream must hide the local cursor only over its picture\n";
    return 1;
  }
  move(640, 360);
  detached->set_status("Waiting");
  if (detached->get_local_cursor_hidden()) return 1;
  detached->set_status("");
  detached->set_control_enabled(false);
  if (detached->get_local_cursor_hidden()) return 1;
  detached->set_control_enabled(true);
  detached->set_suppress_local_cursor(false);
  if (detached->get_local_cursor_hidden()) return 1;
  // A separate bitmap follows the local hotspot immediately, including when
  // the video stays static.
  detached->set_remote_cursor_image(stream->get_remote_cursor_image());
  detached->set_remote_cursor_hotspot_x(8);
  detached->set_remote_cursor_hotspot_y(8);
  detached->set_remote_cursor_bitmap_scale(scale);
  auto& display_adapter = *backend->adapter;
  const auto display_red = [&](int x, int y) {
    const auto pixel = display_adapter.pixels[y * 1280 + x];
    return pixel.r == 255 && pixel.g == 0 && pixel.b == 0;
  };
  move(640, 360);
  display_adapter.Render();
  if (!detached->get_native_cursor_wants_bitmap() || !display_red(636, 356) || display_red(631, 351)) {
    std::cerr << "The detached cursor bitmap must use its scaled hotspot\n";
    return 1;
  }
  move(690, 360);
  display_adapter.Render();
  if (!display_red(686, 356) || display_red(636, 356)) return 1;
  detached->set_native_cursor_active(true);
  display_adapter.Render();
  if (display_red(686, 356)) return 1;
  detached->set_native_cursor_active(false);
  detached->set_control_enabled(false);
  auto position = detached->get_host_cursor();
  position.valid = true;
  position.x = position.y = 0.25f;
  detached->set_host_cursor(position);
  display_adapter.Render();
  if (detached->get_local_cursor_hidden() || !display_red(538, 180) || display_red(686, 356)) {
    std::cerr << "A view-only detached window must draw the host position without capturing input\n";
    return 1;
  }
  position.valid = false;
  detached->set_host_cursor(position);
  display_adapter.Render();
  if (display_red(538, 180)) return 1;
  // Merging a screen routes its reported position to the main window. The
  // same bitmap must be visible there even when mouse input is disabled.
  stream->set_mouse_control_enabled(false);
  stream->set_remote_cursor_suppressed(false);
  stream->set_remote_cursor_frame_width(144);
  stream->set_remote_cursor_frame_height(256);
  position.valid = true;
  position.x = position.y = 0.5f;
  stream->set_host_cursor(position);
  tick();
  const auto merged_frame = stream->get_video_frame();
  const int mx = int(merged_frame.x + merged_frame.width / 2);
  const int my = int(merged_frame.y + merged_frame.height / 2);
  if (!red(mx, my)) return 1;
  position.valid = false;
  stream->set_host_cursor(position);
  tick();
  if (red(mx, my)) return 1;
  std::cout << "Stream stats and cursor retained-buffer rendering passed.\n";
}
