#include "crossdesk_ui.h"
#include "slint_render_test_platform.h"
#include "ui/model_update.h"
#include "ui/ui_localization.h"

#include <algorithm>
#include <iostream>
#include <fstream>
#include <cstdlib>
#include <string>

using namespace std::chrono_literals;

namespace {
bool Check(bool value, const char* message) {
  if (!value) std::cerr << message << '\n';
  return value;
}

auto CreateMainWindow() {
  auto main = crossdesk::ui::MainWindow::create();
  // Text and language options now come from the application. Load them before
  // measuring or clicking layouts whose geometry depends on their labels.
  crossdesk::ui_localization::ApplyMainWindowStrings(main, 0);
  main->set_language_index(0);
  return main;
}

bool VerifyStreamPopups(RenderTestPlatform& platform) {
  auto stream = crossdesk::ui::StreamWindow::create();
  auto& screen = *platform.adapter;
  stream->window().set_size(slint::LogicalSize({1280, 720}));
  stream->set_video_settings_enabled(true);
  stream->set_privacy_visible(true);
  stream->show();
  const int top = int(stream->get_video_area_top());
  auto displays = std::make_shared<slint::VectorModel<slint::SharedString>>();
  auto transfers = std::make_shared<slint::VectorModel<crossdesk::ui::FileTransferEntry>>();
  stream->set_displays(displays);
  stream->set_file_transfers(transfers);
  bool file_visible = false;
  unsigned ticks = 0;
  slint::Timer sync;
  sync.start(slint::TimerMode::Repeated, 16ms, [&] {
    // Match the live session's model synchronization, including long clicks.
    crossdesk::ui::UpdateModelRows(*displays,
        std::vector<slint::SharedString>{"Display 1", "Display 2", "Display 3"});
    crossdesk::ui::FileTransferEntry entry{};
    entry.name = "test.txt"; entry.progress = (++ticks % 100) / 100.f;
    crossdesk::ui::UpdateModelRows(*transfers, std::vector(8, entry));
    stream->set_file_transfer_visible(file_visible);
  });
  int remote_presses = 0, remote_releases = 0, remote_scrolls = 0;
  stream->on_pointer_input([&](auto, auto kind, float, float) {
    if (kind == slint::PointerEventKind::Down) ++remote_presses;
    if (kind == slint::PointerEventKind::Up) ++remote_releases;
  });
  stream->on_scroll_input([&](float, float, float, float) { ++remote_scrolls; });
  int selected_display = -1;
  stream->on_switch_display([&](int index) { selected_display = index; });
  int video_changes = 0;
  stream->on_change_video_settings([&](int quality, int rate, int policy) {
    stream->set_video_quality_index(quality);
    stream->set_frame_rate_index(rate);
    stream->set_adaptation_policy_index(policy);
    ++video_changes;
  });
  stream->on_select_file([&] { file_visible = true; });
  bool close_synchronously = false;
  stream->on_close_file_transfer([&] {
    // The real application hides this on its next synchronization tick.
    file_visible = false;
    if (close_synchronously) stream->set_file_transfer_visible(false);
  });
  screen.Settle();
  // New sessions start with only the logo. Reveal the toolbar through its
  // normal gesture before testing the buttons to the right of the logo.
  screen.Click(19, top + 19);
  // View-only occupies one toolbar slot before the file and video controls.
  constexpr int file_x = 171, video_x = 235;
  for (int repeat = 0; repeat < 2; ++repeat) {
    screen.Click(124, top / 2, 4);
    if (!Check(selected_display == 1, "Title bar display selection must survive live refresh")) return false;
    screen.Click(video_x + 14, top + 19);
    if (!Check(stream->get_video_menu_open() && screen.Light(video_x + 4, top + 210),
               "Video settings menu must fully open without pointer movement")) return false;
    screen.Click(video_x + 41, top + 80, 4);
    screen.Click(900, top + 300);
    if (!Check(!stream->get_video_menu_open() && video_changes == repeat + 1,
               "Video selection and outside dismissal must respond immediately")) return false;
  }
  if (!Check(remote_presses == 0 && remote_releases == 0 && remote_scrolls == 0,
             "Menu gestures must not be forwarded to the peer")) return false;
  screen.Click(file_x + 14, top + 19);
  const int panel_y = top + int(stream->get_video_area_height()) - 210;
  if (!Check(file_visible && screen.Light(20, panel_y + 25),
             "File progress must appear without pointer movement")) return false;
  // Header/padding is outside the list's own input handler.
  screen.Click(25, panel_y + 20, 4);
  stream->window().dispatch_pointer_scroll_event(
      slint::LogicalPosition({25, float(panel_y + 20)}), 0, -60);
  screen.Settle();
  if (!Check(remote_presses == 0 && remote_releases == 0 && remote_scrolls == 0,
             "File progress header and padding must consume input locally")) return false;
  const slint::LogicalPosition panel_point({25, float(panel_y + 20)});
  const slint::LogicalPosition outside({900, float(top + 300)});
  stream->window().dispatch_pointer_press_event(panel_point, slint::PointerEventButton::Left);
  screen.Settle(4);
  stream->window().dispatch_pointer_move_event(outside);
  stream->window().dispatch_pointer_release_event(outside, slint::PointerEventButton::Left);
  screen.Settle();
  if (!Check(remote_presses == 0 && remote_releases == 0,
             "Dragging out of the file panel must not release a button on the peer")) return false;
  screen.Click(430, panel_y + 16, 4);
  if (!Check(!file_visible && screen.Black(20, panel_y + 25),
             "File progress close must clear its pixels without pointer movement")) return false;
  if (!Check(remote_presses == 0 && remote_releases == 0,
             "Closing file progress must not send an orphan pointer release")) return false;
  close_synchronously = true;
  screen.Click(file_x + 14, top + 19);
  screen.Click(430, panel_y + 16, 4);
  if (!Check(!file_visible && screen.Black(20, panel_y + 25) && remote_releases == 0,
             "Synchronous file panel dismissal must consume its closing release")) return false;
  screen.Click(900, top + 300);
  return Check(remote_presses == 1 && remote_releases == 1,
               "Closing local menus must restore remote input");
}

bool VerifySupportNames(RenderTestPlatform& platform) {
  auto main = CreateMainWindow();
  auto& screen = *platform.adapter;
  main->set_support_mode(true);
  main->set_support_display_name("Alex");
  main->set_local_id("123 456 789");
  main->set_password_visible(false);
  std::string copied_password;
  main->on_copy_password([&](slint::SharedString value) {
    copied_password = std::string(value);
    return true;
  });
  const auto fit_minimum = [&] {
    main->window().set_size(slint::LogicalSize({main->get_minimum_window_width(),
                                               main->get_minimum_window_height()}));
  };
  main->show();
  const auto verify_support_password = [&](bool queue, bool dedicated, bool ai) {
    main->set_support_queue_enabled(queue);
    main->set_support_dedicated(dedicated);
    main->set_support_ai_open(ai);
    fit_minimum();

    // Find the password ink in the left column by changing only the fake
    // password. This keeps the test independent of platform font metrics.
    main->set_local_password("TEST42");
    screen.Settle();
    std::vector<uint64_t> first_rows;
    for (unsigned y = 0; y < screen.extent.height; ++y)
      first_rows.push_back(screen.Region(48, y, 115, 1));
    main->set_local_password("FAKE12");
    screen.Settle();
    int first = -1, last = -1;
    for (unsigned y = 0; y < screen.extent.height; ++y) {
      if (first_rows[y] == screen.Region(48, y, 115, 1)) continue;
      if (first < 0) first = static_cast<int>(y);
      last = static_cast<int>(y);
    }
    if (!Check(first >= 0 && last - first < 38,
               "The Support password must render visibly by default")) return false;
    const int password_center = (first + last) / 2;
    const int field_right = screen.extent.width - 38 - (ai ? 340 : 0);
    const auto visible = screen.Region(48, first - 4, 115, last - first + 9);
    screen.Click(field_right - 13 - (queue || dedicated ? 0 : 26), password_center - 33);
    if (!Check(visible != screen.Region(48, first - 4, 115, last - first + 9),
               "The Support eye must hide the password")) return false;
    copied_password.clear();
    screen.Click(field_right - 20, password_center);
    if (!Check(copied_password == "FAKE12", "Support must copy the current password")) return false;
    screen.Click(field_right - 13 - (queue || dedicated ? 0 : 26), password_center - 33);
    return Check(visible == screen.Region(48, first - 4, 115, last - first + 9) &&
                     !main->get_password_visible(),
                 "The Support eye must reveal the password independently of the main preference");
  };
  if (!verify_support_password(false, false, false) ||
      !verify_support_password(false, true, false) ||
      !verify_support_password(true, true, true)) return false;
  main->set_support_ai_open(false);
  fit_minimum();
  const auto snapshot = [&](const std::string& label) {
    screen.Settle();
    if (const char* prefix = std::getenv("CROSSDESK_SUPPORT_UI_SNAPSHOT")) {
      std::ofstream out(std::string(prefix) + label + ".ppm", std::ios::binary);
      out << "P6\n" << screen.extent.width << ' ' << screen.extent.height << "\n255\n";
      for (const auto pixel : screen.pixels) { out.put(pixel.r); out.put(pixel.g); out.put(pixel.b); }
    }
  };
  snapshot("request");
  main->set_support_requested(true);
  main->set_support_call_home_online(true);
  main->set_support_call_home_status("You are in the queue: Software - you are number 2 in the line.");
  snapshot("waiting");
  main->set_approval_remote_id("C-123456789");
  main->set_approval_visible_remote_id("123456789");
  main->set_approval_remaining_seconds(54);
  main->set_approval_dialog_open(true);
  screen.Settle();
  const auto unnamed = screen.Region(60, 210, 320, 110);
  main->set_approval_controller_name("Bård");
  snapshot("approval");
  if (!Check(unnamed != screen.Region(60, 210, 320, 110),
             "The approval prompt must update when the name arrives")) return false;
  std::string declined, accepted;
  main->on_respond_host_approval([&](slint::SharedString key, bool accept) {
    (accept ? accepted : declined) = std::string(key);
  });
  screen.Click(91, main->get_minimum_window_height() / 2 + 46);
  if (!Check(declined == "C-123456789", "Decline must address the original connection")) return false;
  screen.Click(190, main->get_minimum_window_height() / 2 + 46);
  return Check(accepted == "C-123456789", "Accept must address the original connection");
}

bool VerifyWorkbenchPopups(RenderTestPlatform& platform) {
  auto main = CreateMainWindow();
  auto& screen = *platform.adapter;
  const float width = main->get_minimum_window_width();
  const float height = main->get_minimum_window_height();
  main->window().set_size(slint::LogicalSize({width, height}));
  main->show();
  auto groups = std::make_shared<slint::VectorModel<slint::SharedString>>(
      std::vector<slint::SharedString>{"All", "Ungrouped", "Lab"});
  main->set_recent_groups(groups);
  int selected_group = -1;
  main->on_recent_group_selected([&](int index) { selected_group = index; });
  screen.Settle();
  const auto filter_closed = screen.Region(width - 170, 302, 140, 70);
  screen.Click(width - 90, 276);
  if (!Check(screen.Region(width - 170, 302, 140, 70) != filter_closed,
             "Group filter must reveal its contents while the pointer stays on the trigger")) return false;
  screen.Key(slint::platform::key_codes::Escape);
  if (!Check(screen.Region(width - 170, 302, 140, 70) == filter_closed,
             "Escape must dismiss the group filter")) return false;
  screen.Click(width - 90, 276);
  screen.Click(width - 90, 371, 4);
  if (!Check(selected_group == 2 && main->get_recent_group_index() == 2,
             "Group selection must survive a held click")) return false;
  screen.Click(width - 38, 20);
  screen.Click(width - 78, 56, 4);
  if (!Check(main->get_settings_open(), "Application menu must open settings on click")) return false;
  const float settings_y = (height - 446) / 2;
  screen.Click(width / 2 + 87, settings_y + 76, 4);
  if (!Check(main->get_settings_tab() == 1, "Settings tabs must switch without pointer movement")) return false;
  screen.Click(width / 2 - 87, settings_y + 76, 4);
  if (!Check(main->get_settings_tab() == 0, "Settings tabs must switch back immediately")) return false;
  // Edit the display name before opening the language dropdown in the next row.
  screen.Click(width / 2 + 100, settings_y + 150);
  screen.Key("A");
  if (!Check(main->get_local_display_name_edited() && main->get_local_display_name_draft() == "A",
             "The display name in Settings must be editable")) return false;
  const int combo_x = int(width / 2 + 100);
  const int combo_y = int(settings_y + 186);
  constexpr int option_height = 23, popup_padding = 4;
  const int language_count = int(main->get_language_options()->row_count());
  const int popup_height = language_count * option_height + 2 * popup_padding;
  // A full language list is shifted up to stay within the minimum-size window.
  const int popup_y = std::min(int(settings_y + 204), int(height) - popup_height);
  const int popup_sample_y = popup_y + 2 * option_height + 2 * popup_padding;
  const auto combo_closed = screen.Region(combo_x - 35, popup_sample_y, 60, 60);
  screen.Click(combo_x, combo_y);
  if (!Check(screen.Region(combo_x - 35, popup_sample_y, 60, 60) != combo_closed,
             "Settings dropdown must animate open without pointer movement")) return false;
  screen.Key(slint::platform::key_codes::Escape);
  if (!Check(screen.Region(combo_x - 35, popup_sample_y, 60, 60) == combo_closed,
             "Escape must dismiss the settings dropdown")) return false;
  screen.Click(combo_x, combo_y);
  screen.Click(combo_x, popup_y + popup_padding + option_height + option_height / 2, 4);
  if (!Check(main->get_language_index() == 1, "Settings dropdown must apply a selected row")) return false;
  // A session starting while a codec menu is open disables the setting.
  // Existing popup rows must not remain actionable after that transition.
  const auto backend_options = main->get_slint_backend_options();
  const bool has_backend_options = backend_options && backend_options->row_count() > 0;
  const int general_rows = 4 + has_backend_options + main->get_immersive_fullscreen_available();
  const int codec_y = int(settings_y + 188) + general_rows * 36;
  const int codec_popup_y = codec_y + 18;
  const auto codec_closed = screen.Region(combo_x - 20, codec_popup_y + 4, 40, 60);
  screen.Click(combo_x, codec_y);
  if (!Check(screen.Region(combo_x - 20, codec_popup_y + 4, 40, 60) != codec_closed,
             "Codec options must open before the session disables them")) return false;
  main->set_settings_session_active(true);
  screen.Settle();
  if (!Check(screen.Region(combo_x - 20, codec_popup_y + 4, 40, 60) == codec_closed,
             "A disabled codec dropdown must clear its popup without pointer movement")) return false;
  screen.Click(combo_x, codec_popup_y + popup_padding + option_height + option_height / 2, 4);
  if (!Check(main->get_codec_index() == 0,
             "A disabled codec dropdown must close and reject its stale options")) return false;
  main->set_settings_session_active(false);
  screen.Click(width / 2 + 32, settings_y + 412);
  if (!Check(!main->get_settings_open(), "Settings Cancel must close the dialog immediately")) return false;
  screen.Click(width - 38, 20);
  screen.Click(width - 78, 160, 4);
  if (!Check(main->get_messages_open(), "Messages must open directly from the application menu")) return false;
  screen.Key(slint::platform::key_codes::Escape);
  if (!Check(!main->get_messages_open(), "Escape must dismiss Messages")) return false;
  screen.Click(width - 38, 20);
  screen.Click(width - 78, 197, 4);
  if (!Check(main->get_about_open(), "About must open directly from the application menu")) return false;
  screen.Key(slint::platform::key_codes::Escape);
  return Check(!main->get_about_open(), "Escape must dismiss About");
}

bool VerifyAutostartSettings(RenderTestPlatform& platform) {
  auto main = CreateMainWindow();
  auto& screen = *platform.adapter;
  using Status = crossdesk::ui::AutostartStatus;
  const float width = main->get_minimum_window_width();
  const float height = main->get_minimum_window_height();
  main->window().set_size(slint::LogicalSize({width, height}));
  main->set_autostart_system_managed(true);
  main->set_autostart_enabled(true); // Stale app preference must not label system state.
  main->set_autostart_status(Status::Disabled);
  int refreshes = 0;
  main->on_refresh_autostart_status([&] { ++refreshes; });
  main->show(); main->set_settings_open(true); screen.Settle();
  if (!Check(refreshes == 1, "Opening managed autostart settings must query the system")) return false;
  const float top = (height - 446) / 2;
  main->window().dispatch_pointer_scroll_event(slint::LogicalPosition({width / 2, top + 260}), 0, -1200);
  screen.Settle();
  const float toggle_x = width / 2 + 144, toggle_y = top + 322;
  const auto toggle_pixels = [&] {
    return screen.Region(int(toggle_x - 18), int(toggle_y - 10), 36, 20);
  };
  const auto save_snapshot = [&](const std::string& suffix) {
    if (const char* snapshot = std::getenv("CROSSDESK_AUTOSTART_UI_SNAPSHOT")) {
      std::ofstream out(std::string(snapshot) + suffix, std::ios::binary);
      out << "P6\n" << screen.extent.width << ' ' << screen.extent.height << "\n255\n";
      for (const auto pixel : screen.pixels) { out.put(pixel.r); out.put(pixel.g); out.put(pixel.b); }
    }
  };
  const auto disabled = toggle_pixels();
  save_snapshot(".settings.ppm");
  main->set_autostart_status(Status::Enabled); screen.Settle();
  const auto enabled = toggle_pixels();
  if (!Check(enabled != disabled,
             "The autostart switch must reflect system changes while settings stay open")) return false;
  main->set_autostart_status(Status::Disabled); screen.Settle();
  screen.Click(toggle_x, toggle_y);
  if (!Check(main->get_autostart_guide_open() && main->get_autostart_status() == Status::Disabled &&
                 main->get_autostart_enabled(),
             "Clicking the disabled system switch opens guidance without changing state or preference")) return false;
  screen.Key(slint::platform::key_codes::Escape);
  if (!Check(toggle_pixels() == disabled, "The system switch must not flip when guidance closes")) return false;
  screen.Click(toggle_x, toggle_y);
  // Both actions stay below the scrollable instructions at minimum size.
  const auto button_y = [&]() {
    const int x = int(width / 2 + 120), y = int(height / 2 + 158);
    const auto p = screen.pixels.at(y * screen.extent.width + x);
    return p.b > 180 && p.r < 90 && p.g > 80 && p.g < 160 ? y : -1;
  };
  int refresh_y = button_y();
  if (!Check(refresh_y > 0, "Autostart guide buttons must fit inside the minimum window")) return false;
  save_snapshot("");
  screen.Click(width / 2 - 145, refresh_y);
  if (!Check(refreshes == 2, "Autostart guide Refresh must query the actual system")) return false;
  main->set_autostart_status(Status::Checking); screen.Settle();
  screen.Click(width / 2 - 145, button_y());
  if (!Check(refreshes == 2, "Refresh is disabled while the system query is pending")) return false;
  for (const auto status : {Status::Failed, Status::Unsupported, Status::Enabled}) {
    main->set_autostart_status(status); screen.Settle();
    if (!Check(button_y() > 0, "Error and unsupported states must remain readable and dismissible")) return false;
  }
  screen.Key(slint::platform::key_codes::Escape);
  if (!Check(!main->get_autostart_guide_open() && main->get_settings_open(),
             "Escape closes the guide without cancelling other settings")) return false;
  if (!Check(toggle_pixels() == enabled, "The switch must still follow system state after opening guidance")) return false;
  screen.Click(toggle_x, toggle_y);
  if (!Check(main->get_autostart_guide_open() && main->get_autostart_status() == Status::Enabled,
             "Clicking the enabled system switch must also open guidance without changing state")) return false;
  screen.Click(width / 2 + 160, button_y());
  if (!Check(!main->get_autostart_guide_open(), "The guide confirmation must close immediately")) return false;
  if (!Check(toggle_pixels() == enabled, "Dismissing guidance must keep the system switch enabled")) return false;
  main->set_autostart_guide_open(true); main->set_settings_open(false); screen.Settle();
  if (!Check(!main->get_autostart_guide_open(), "Closing settings must also dismiss its guide")) return false;
  main->set_autostart_system_managed(false);
  main->set_settings_open(true); screen.Settle();
  main->window().dispatch_pointer_scroll_event(slint::LogicalPosition({width / 2, top + 260}), 0, -1200);
  screen.Settle();
  screen.Click(toggle_x, toggle_y);
  return Check(refreshes == 2 && !main->get_autostart_enabled() && !main->get_autostart_guide_open(),
               "Other platforms toggle their autostart preference directly without querying Harmony or opening guidance");
}

bool VerifyRecentConnectionViews(RenderTestPlatform& platform) {
  auto main = CreateMainWindow();
  auto& screen = *platform.adapter;
  const float width = main->get_minimum_window_width();
  main->window().set_size(slint::LogicalSize({width, main->get_minimum_window_height()}));

  std::vector<crossdesk::ui::RecentConnection> outgoing(9);
  for (size_t i = 0; i < outgoing.size(); ++i) {
    outgoing[i].remote_id = slint::SharedString(std::to_string(100 + i));
    outgoing[i].record_key = outgoing[i].remote_id;
    outgoing[i].display_name = slint::SharedString("Test device " + std::to_string(i + 1));
    outgoing[i].online = true;
  }
  auto incoming = outgoing;
  for (auto& item : incoming) {
    item.incoming = true;
    item.source = "192.0.2.1";
    item.last_connected = "Today";
  }
  const auto load = [&] {
    main->set_recent_connections(
        std::make_shared<slint::VectorModel<crossdesk::ui::RecentConnection>>(
            main->get_recent_incoming() ? incoming : outgoing));
  };
  load();
  main->on_recent_direction_selected(load);
  slint::SharedString connected;
  main->on_recent_connect([&](slint::SharedString key) { connected = key; });
  main->show();
  screen.Settle();

  if (!Check(!main->get_recent_list_mode(), "Recent connections must default to Cards"))
    return false;
  screen.Click(100, 344);
  if (!Check(connected == outgoing.front().record_key, "Recent cards must still connect")) return false;
  main->window().set_size(slint::LogicalSize({width, 780}));
  screen.Settle();
  screen.Click(100, 470);
  if (!Check(connected == outgoing[3].record_key, "Growing the window must reveal another card row"))
    return false;
  screen.Click(500, 610);
  if (!Check(connected == outgoing.back().record_key,
             "The third card row must include the ninth saved connection")) return false;

  screen.Click(width - 223, 270);
  if (!Check(main->get_recent_list_mode(), "The List selector must display compact rows")) return false;
  screen.Click(100, 362);
  if (!Check(connected == outgoing[1].record_key, "The second list row must connect to its own device"))
    return false;
  screen.Click(100, 699);
  if (!Check(connected == outgoing.back().record_key,
             "The ninth saved connection must also be selectable in List view")) return false;

  screen.Click(230, 270);
  if (!Check(main->get_recent_incoming() && main->get_recent_list_mode(),
             "Incoming history must keep the selected list mode")) return false;
  connected = slint::SharedString{};
  screen.Click(100, 362);
  if (!Check(connected.empty(), "Incoming rows must remain read-only")) return false;
  screen.Click(width - 51, 363);
  screen.Key(" ");
  if (!Check(main->get_alias_open(), "Incoming list rows must keep their overflow actions")) return false;
  main->set_alias_open(false);

  screen.Click(width - 253, 270);
  return Check(main->get_recent_incoming() && !main->get_recent_list_mode(),
               "Incoming history must also support Cards");
}

bool VerifyGalleryPopups(RenderTestPlatform& platform) {
  auto wall = CreateMainWindow();
  auto& screen = *platform.adapter;
  wall->set_gallery_mode(true);
  wall->window().set_size(slint::LogicalSize({900, 600}));
  wall->set_gallery_count(8);
  wall->set_gallery_connected(8);
  wall->set_gallery_groups(std::make_shared<slint::VectorModel<slint::SharedString>>(
      std::vector<slint::SharedString>{"All", "Lab"}));
  auto network = std::make_shared<slint::VectorModel<crossdesk::ui::GalleryNetworkDevice>>();
  wall->set_gallery_network_devices(network);
  wall->show();
  unsigned ticks = 0;
  slint::Timer sync;
  sync.start(slint::TimerMode::Repeated, 16ms, [&] {
    crossdesk::ui::GalleryNetworkDevice row{};
    row.id = "123456789"; row.name = "Test device";
    row.inbound = slint::SharedString(std::to_string(++ticks) + " kbps");
    crossdesk::ui::UpdateModelRows(*network, std::vector(8, row));
  });
  screen.Settle();
  const auto baseline = screen.Region(75, 100, 740, 400);
  for (int repeat = 0; repeat < 2; ++repeat) {
    screen.Click(160, 578);
    if (!Check(wall->get_gallery_network_open() && screen.Region(75, 100, 740, 400) != baseline,
               "DeskHub network dialog must paint immediately during live refresh")) return false;
    // Eight rows fill the available height, placing the dialog 16 px from the top.
    if (repeat == 0) screen.Click(780, 46, 4);
    else screen.Key(slint::platform::key_codes::Escape);
    if (!Check(!wall->get_gallery_network_open() && screen.Region(75, 100, 740, 400) == baseline,
               "DeskHub network dialog must close completely without pointer movement")) return false;
  }
  // Open the add menu, leave the pointer on it, then select its first row.
  const auto menu_closed = screen.Region(565, 42, 210, 60);
  screen.Click(755, 24);
  if (!Check(screen.Region(565, 42, 210, 60) != menu_closed,
             "DeskHub add menu must appear without pointer movement")) return false;
  screen.Click(600, 55, 4);
  if (!Check(wall->get_gallery_adding(), "Add menu must open the device dialog")) return false;
  screen.Click(422, 421, 4);
  return Check(!wall->get_gallery_adding(), "Add dialog Cancel must respond immediately");
}

bool VerifyGalleryQueue(RenderTestPlatform& platform) {
  auto wall = CreateMainWindow();
  auto& screen = *platform.adapter;
  wall->set_gallery_mode(true);
  wall->window().set_size(slint::LogicalSize({900, 600}));
  wall->set_support_queue_configured(true);
  crossdesk::ui::SupportQueueItem request{};
  request.device_id = "123456789";
  request.host_name = "Test device";
  request.launch_available = true;
  wall->set_support_queue(std::make_shared<slint::VectorModel<crossdesk::ui::SupportQueueItem>>(
      std::vector{request}));
  int refreshes = 0;
  int closes = 0;
  slint::SharedString connected_device;
  wall->on_refresh_support_queue([&] { ++refreshes; });
  wall->on_close_main_window([&] { ++closes; });
  wall->on_connect_support_device([&](slint::SharedString id) { connected_device = id; });
  wall->show();
  screen.Settle();

  const auto gallery_region = [&] { return screen.Region(30, 60, 840, 490); };
  const auto gallery = gallery_region();
  if (!Check(!wall->get_support_queue_open() && refreshes == 0,
             "The large window must start on DeskHub")) return false;
  // Sample the full tab so the check is independent of font metrics within the badge.
  const auto queue_tab_pixels = [&] { return screen.Region(127, 12, 78, 24); };
  const auto unknown_queue = queue_tab_pixels();
  wall->set_support_queue_total_count(0);
  screen.Settle();
  const auto empty_queue = queue_tab_pixels();
  wall->set_support_queue_total_count(42);
  screen.Settle();
  if (!Check(unknown_queue != empty_queue && empty_queue != queue_tab_pixels() &&
                 !wall->get_support_queue_open() && refreshes == 0,
             "The Queue badge must distinguish unknown, zero, and a known count while DeskHub is selected"))
    return false;

  screen.Click(166, 24);
  if (!Check(wall->get_support_queue_open() && refreshes == 1 && gallery_region() != gallery,
             "The Queue tab must show and refresh the support queue")) return false;
  const auto empty_deskhub = screen.Region(29, 12, 92, 24);
  wall->set_gallery_total_count(17);
  screen.Settle();
  if (!Check(screen.Region(29, 12, 92, 24) != empty_deskhub && wall->get_support_queue_open(),
             "The DeskHub badge must update while Queue is selected")) return false;

  screen.Click(813, 80);
  if (!Check(refreshes == 2, "The Queue Refresh button must request a refresh")) return false;
  screen.Click(698, 80);
  screen.Click(698, 138);
  if (!Check(wall->get_support_queue_filter() == 1,
             "Selecting General must update the Queue filter")) return false;
  screen.Click(75, 24);
  if (!Check(!wall->get_support_queue_open() && closes == 0 && gallery_region() == gallery,
             "The DeskHub tab must restore the gallery in the same window")) return false;

  screen.Click(166, 24);
  screen.Key(slint::platform::key_codes::Escape);
  if (!Check(!wall->get_support_queue_open() && closes == 0 && gallery_region() == gallery,
             "Escape from Queue must restore DeskHub in the same window")) return false;
  screen.Key("\t");
  screen.Key(" ");
  if (!Check(wall->get_support_queue_open() && refreshes == 4,
             "Tab and Space must activate Queue after returning to DeskHub with Escape")) return false;
  screen.Click(802, 148);
  return Check(connected_device == request.device_id,
               "Connect must pass the selected support request's device ID");
}

bool VerifyUpdateRecovery(RenderTestPlatform& platform) {
  auto main = CreateMainWindow();
  auto& screen = *platform.adapter;
  const float width = main->get_minimum_window_width();
  const float height = main->get_minimum_window_height();
  main->window().set_size(slint::LogicalSize({width, height}));
  main->set_update_available(true);
  main->set_update_install_available(true);
  main->set_latest_version("v2.0.0");
  int install_requests = 0, manual_downloads = 0;
  main->on_open_download([&] { ++install_requests; main->set_update_confirm_open(true); });
  main->on_open_manual_download([&] { ++manual_downloads; });
  main->show();
  screen.Settle();
  const float button_y = height / 2 + std::min(488.f, height - 32) / 2 - 41;
  const float action_x = width / 2 + 161;
  const float manual_x = action_x - 118;
  const auto action_pixels = [&] {
    return screen.Region(int(action_x - 40), int(button_y - 12), 80, 24);
  };
  const auto install_label = action_pixels();
  main->set_update_install_failed(true);
  main->set_update_install_status(crossdesk::ui_localization::Text(
      crossdesk::localization::update_install_failed[0] + "\nDownload failed"));
  screen.Settle();
  if (!Check(action_pixels() != install_label,
             "A failed update must visibly replace Install update with Retry update")) return false;
  screen.Click(manual_x, button_y);
  if (!Check(manual_downloads == 1 && install_requests == 0 && !main->get_update_confirm_open(),
             "Manual download must remain reachable after failure without starting automatic installation")) return false;
  screen.Click(action_x, button_y);
  if (!Check(install_requests == 1 && main->get_update_confirm_open(),
             "Retry must open the installation confirmation")) return false;
  screen.Key(slint::platform::key_codes::Escape);
  if (!Check(!main->get_update_confirm_open(), "Retry confirmation must remain cancellable")) return false;
  main->set_update_install_busy(true);
  screen.Settle();
  screen.Click(action_x, button_y);
  screen.Click(manual_x, button_y);
  if (!Check(install_requests == 1 && manual_downloads == 1,
             "Recovery buttons must reject repeated clicks while an update is running")) return false;
  main->set_update_install_busy(false);
  main->set_update_install_available(false);
  main->set_update_install_status(crossdesk::ui_localization::Text(
      crossdesk::localization::update_install_failed_manual[0]));
  // The application's primary action falls back to manual download when the
  // current installation or signed manifest no longer supports automatic updates.
  main->on_open_download([&] { ++manual_downloads; });
  screen.Settle();
  screen.Click(action_x, button_y);
  return Check(manual_downloads == 2 && !main->get_update_confirm_open(),
               "An unavailable automatic retry must retain the primary manual download action");
}

bool VerifyServerPanel(RenderTestPlatform& platform) {
  auto panel = crossdesk::ui::ServerWindow::create();
  auto& screen = *platform.adapter;
  panel->set_controllers(std::make_shared<slint::VectorModel<crossdesk::ui::ControllerEntry>>(
      std::vector<crossdesk::ui::ControllerEntry>{{"1", "First"}, {"2", "Second"}}));
  panel->window().set_size(slint::LogicalSize({225, panel->get_content_height()}));
  panel->show();
  int selected = -1, disconnected = 0, picked = 0;
  panel->on_controller_selected([&](int index) { selected = index; });
  panel->on_disconnect_all([&] { ++disconnected; });
  panel->on_select_file([&] { ++picked; panel->set_file_transfer_visible(true); });
  slint::Timer sync;
  sync.start(slint::TimerMode::Repeated, 16ms, [&] {
    const auto height = unsigned(panel->get_content_height());
    if (screen.extent.height != height)
      panel->window().set_size(slint::LogicalSize({225, float(height)}));
    panel->set_file_progress(0.5);
  });
  screen.Settle();
  screen.Click(50, 84, 4);
  if (!Check(selected == 1, "Controlled-side controller selection must respond to a held click")) return false;
  const auto normal_height = screen.extent.height;
  screen.Click(180, 123, 4);
  if (!Check(panel->get_confirming_disconnect() && screen.extent.height == normal_height,
             "Disconnect confirmation must use the space reserved below the buttons")) return false;
  screen.Click(110, 123, 4);
  if (!Check(!panel->get_confirming_disconnect() && disconnected == 0 && screen.extent.height == normal_height,
             "Cancel must clear the confirmation and preserve the panel height")) return false;
  screen.Click(180, 123, 4);
  screen.Click(180, 123, 4);
  if (!Check(disconnected == 1 && !panel->get_confirming_disconnect(),
             "Disconnect all must require and accept confirmation")) return false;
  screen.Click(110, 123, 4);
  return Check(picked == 1 && screen.extent.height == normal_height + 58,
               "Controlled-side file progress must resize the panel immediately");
}
}  // namespace

int main() {
  auto platform = std::make_unique<RenderTestPlatform>();
  auto* backend = platform.get();
  slint::platform::set_platform(std::move(platform));
  if (!VerifySupportNames(*backend)) return 7;
  if (!VerifyStreamPopups(*backend)) return 1;
  if (!VerifyWorkbenchPopups(*backend)) return 2;
  if (!VerifyGalleryPopups(*backend)) return 3;
  if (!VerifyGalleryQueue(*backend)) return 8;
  if (!VerifyRecentConnectionViews(*backend)) return 9;
  if (!VerifyServerPanel(*backend)) return 4;
  if (!VerifyAutostartSettings(*backend)) return 5;
  if (!VerifyUpdateRecovery(*backend)) return 6;
  std::cout << "Slint popup rendering and local input passed.\n";
}
