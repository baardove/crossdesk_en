/*
 * @Author: DI JUNKUN
 * @Date: 2026-09-04
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _GUI_APPLICATION_H_
#define _GUI_APPLICATION_H_

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <remote_action.h>

#include "application/signal_connection_indicator.h"
#include "features/support/support_launch.h"
#ifdef _WIN32
#include "platform/windows/service/autostart_control.h"
#endif
#include "rendering/video_geometry.h"
#include "runtime/cursor_state_provider.h"
#include "runtime/cursor_image.h"
#include "runtime/gui_runtime.h"

namespace crossdesk {

struct AiToolResult;
struct TerminalTabSession;
struct AiToolExecContext {
  std::string owner_tab_id;
  std::shared_ptr<std::atomic<bool>> cancel_flag;
  std::function<void(const std::string&)> on_status;
  int inter_session_depth = 0;
};
class UpdateChecker;
class UnattendedPower;
namespace updater { class Controller; }

// Slint application shell. GuiRuntime remains the owner of transport, media,
// device, clipboard, transfer and settings behavior.
class GuiApplication final : private GuiRuntime {
public:
  explicit GuiApplication(std::unique_ptr<ConfigCenter> config = nullptr);
  ~GuiApplication();

  int Run(bool login_launch = false,
          const SupportConfig& support_config = {});
#ifdef _WIN32
  int RunUnattended(void* stop_event, UnattendedPower& power);
#endif

private:
  struct SlintUi;
  struct StreamView;
  StreamView* FindStreamView(const std::string& id);
  struct CursorDeliveryState {
    CursorState last_sent{};
    uint64_t connection_epoch = 0;
    CursorImageCache<bool> sent_images;
    bool has_sent = false;
    bool feedback_pending = false;
    std::chrono::steady_clock::time_point last_sent_time{};
  };

  void InitializeLogger();
  bool InitializeSettings();
  void LoadHistoryWorkspace();
  bool InitializeSDL();
  void InitializeModules();
  void InitializeUi();
  void ApplyWindowThemes();
  void InitializeSystemTray();
  void PresentInitialMainWindow();
  void ShowMainWindow(const std::string& activation_token = {});
  bool MinimizeMainWindowToTray();
  void BindMainCallbacks(bool gallery_window = false);
  void BindTrustedDeviceCallbacks(bool gallery_window = false);
#ifndef __OHOS__
  bool HandleFileDrag(StreamView& view, int button, int kind, VideoPoint position);
  void FinishFileDrag(StreamView& view);
  void CancelFileDrag(StreamView& view, bool escape_pressed = false);
  void CancelRemoteDrag();
#endif
  void BindStreamCallbacks(StreamView& view);
  void Tick();
  void UpdateTickInterval();
#ifdef _WIN32
  bool stop_service_on_tray_exit_ = false;
  void TickLocalHost();
  // Host thread only. Preserve the original expiry across retries.
  struct DeferredRelay {
    nlohmann::json packet;
    uint64_t expires;
  };
  std::vector<DeferredRelay> deferred_relays_;
  uint64_t relay_generation_ = 0;
  void FinishHostProxySave(uint64_t request, bool accepted);
  uint64_t host_proxy_save_request_ = 0;
  bool host_proxy_save_gallery_ = false;
  int host_proxy_draft_version_ = 0;
  std::string previous_host_proxy_;
  void PollHostPresence(uint64_t now);
  std::unique_ptr<ServiceQueryWorker> host_presence_worker_;
  uint64_t next_host_presence_query_ = 0;
  std::optional<bool> service_host_online_;
  bool service_host_restarting_ = false;
  bool service_host_in_other_session_ = false;
#endif
  void PollUpdateCheck();
  bool SessionWorkPending();
#if CROSSDESK_HAS_UPDATER
  bool IdleForUpdate();
#endif
  std::string DiagnosticReport(bool failure) const;
  void ExportDiagnosticLogs();
  void PollDiagnosticExport();
  void ShareLocalCursorState();
  bool RequestPasswordChange(const std::string &password);
  void HandlePasswordChangeResult();
  void HandleCredentialRecovery();
  void SyncMainWindow();
  void ManageInvite(bool lan, const std::string& action, int minutes = 0,
                    int uses = TemporaryPassword::unlimited);
  void SyncTemporaryPassword();
  bool invite_was_online_ = false;
  void ShowGalleryWindow();
  void CloseGalleryWindow();
  void SyncWindowGeometry(bool gallery_window);
  void ToggleGalleryFullscreen();
  void RestoreWindowGeometry(bool before_show = false,
                             bool gallery_window = false);
  void SyncGallery();
  bool SyncGalleryInputFocus();
  void GalleryAction(const std::string& action, const std::string& value,
                     bool gallery_window = true);
  bool AddGalleryDevice(const std::string& id, const std::string& password,
                        const std::string& group, bool remember_password, bool direct = false);
  bool ImportGalleryRecent(const std::string& group);
  void DeviceGroupAction(const std::string& action, const std::string& value,
                         bool gallery_window);
  bool SaveDeviceGroups(const std::string& new_group, bool gallery_window);
  bool RenameGroup(const std::string& old_name, const std::string& new_name,
                   bool gallery_window);
  bool DeleteGroup(const std::string& name);
  void ReleasePressedInput(bool preserve_local_ui = false);
  void ReleasePressedMouseButtons(bool relative = false, int only_button = 0);
  void EndGameMouse(StreamView& view);
  bool FlushGameMouseMotion(StreamView& view);
  void ReleaseInput(bool preserve_local_ui = false);
  void ReleaseControl(bool preserve_local_ui = false);
  void SyncAudioPlayback();
  void SaveGalleryWindowState();
  void SyncAnnouncements();
  void SyncConnectionDialog();
  void SyncPlatformDialogs();
  void SyncStreamWindows();
  void InitializeStreamWindow(StreamView& view);
  void SetStreamFullscreen(StreamView& view, bool fullscreen);
  void SyncStreamWindow(StreamView& view);
  std::string ResolveRemoteHostAddress(const RemoteSession& session) const;
  void SyncStreamToolsState(StreamView& view);
  void SyncStreamChat(StreamView& view);
  void EnsureStreamToolsSettingsWindow(StreamView& view);
  void OpenStreamToolsSettings(StreamView& view, int tab);
  void PrepareStreamToolsSettings(StreamView& view, int tab);
  void ApplyAiModelList(StreamView& view, std::vector<std::string> models,
                        const std::string& preferred_model);
  void ApplyAiLiveModelList(StreamView& view,
                            std::optional<std::string_view> configured_model = std::nullopt);
  void FetchStreamAiModels(StreamView& view, bool force_refresh);
  void SaveStreamToolsSettings(StreamView& view);
  void OpenStreamSshTerminal(StreamView& view);
  std::shared_ptr<TerminalTabSession> FindTerminalTab(StreamView& view,
                                                      const std::string& tab_id);
  std::shared_ptr<TerminalTabSession> ActiveHumanTerminalTab(StreamView& view);
  std::shared_ptr<TerminalTabSession> CreateTerminalTab(
      StreamView& view, const std::string& title = "",
      const std::string& user_override = "", int port_override = 0,
      bool inherit_ai_control = false, bool select_for_human = true,
      bool show_window = true, std::string* error_out = nullptr);
  bool SelectHumanTerminalTab(StreamView& view, const std::string& tab_id,
                              const std::string& notice = "");
  void CloseTerminalTab(StreamView& view, const std::string& tab_id);
  void ReapRetiringTerminalTabs(StreamView& view);
  void SyncTerminalTabsModel(StreamView& view);
  void SyncActiveTerminalAiUi(StreamView& view);
  void EnsureStreamTerminalWindow(StreamView& view, bool show_window);
  bool EnsureStreamTerminalStarted(StreamView& view, bool show_window,
                                   const std::string& user_override = "",
                                   int port_override = 0,
                                   std::string* error_out = nullptr);
  void SyncStreamTerminalWindow(StreamView& view);
  void StartTerminalAiChatTurn(StreamView& view, const std::string& tab_id,
                               const std::string& prompt,
                               int inter_session_depth = 0);
  void StopTerminalAiChatTurn(StreamView& view, const std::string& tab_id);
  void OpenStreamBrowserBookmark(StreamView& view, int index);
  void StartAiChatTurn(StreamView& view, const std::string& prompt);
  void StopAiChatTurn(StreamView& view);
  AiToolResult ExecuteAiTool(const std::string& remote_id,
                             const std::string& tool_name,
                             const std::string& args_json,
                             const AiToolExecContext& ctx = {});
#if defined(__APPLE__)
  void SyncMacStreamTitlebar(StreamView& view);
#endif
  void SyncStreamDisplayTabs(StreamView& view, bool connected);
  void SyncDisplayWindows(StreamView& view);
  void BindDisplayWindowInput(StreamView& view, int slot);
  bool SwitchStreamDisplay(StreamView& view, int slot);
  void SyncSessionUnlock(StreamView& view);
  void SyncStreamCursor(StreamView& view);
  void ShowStreamWindow(const std::shared_ptr<RemoteSession>& session);
#if defined(__APPLE__)
  void ShowWindowForDockReopen();
#endif
  void SyncStreamVideoFrame(StreamView& view, std::optional<double> timer_lateness_ms);
  void SyncSessionVideoStats();
  void ScheduleNextVideoFrame();
  void PresentPendingVideoFrame(std::optional<double> timer_lateness_ms = std::nullopt);
  // Posted from a decoder thread when a frame becomes presentable. Coalesces
  // multiple wakeups into one event-loop task so a busy UI cannot queue work
  // faster than it drains it.
  void RequestVideoPresent();
  void UpdateVideoFrameScheduler();
  void SyncStreamKeyboardFocus();
  bool RequestWindowFullscreen(StreamView& view);
  bool WindowFullscreenKeyDown();
  void SetStreamKeyboardFocus(StreamView& view, bool focused, int slot = -1);
  void CaptureClipboard(const std::shared_ptr<RemoteSession>& viewer,
                        RemoteSession::ClipboardTarget target);
  void RestoreClipboardFocus(RemoteSession& session);
  bool UpdateStreamKeyboardCapture(StreamView& view);
  bool AcceptStreamInput(StreamView& view, int slot = -1);
  void SyncHostVoiceWindow();
  void SyncHostHelpSidebar();
  void OpenHostHelpSidebar(bool chat);
  void PositionHostHelpSidebar(bool animate);
  void SelectHostChatPeer(int index);
  bool SendHostAiMessage(std::string text);
  void ConfigureLocalGeminiLive(const ConfigCenter::AiLlmConfig& config);
  void StartLocalAiLive(std::string owner);
  void StopLocalAiLive(std::string_view owner);
  void ToggleLocalAiMute(std::string_view owner);
  void SyncIncomingControllers();
  void SyncTrustedDevices();
  void SyncFileTransferNotifications();
  void SyncClipboardNotification();
  void OpenFileManager(const std::string& remote, bool expand_tasks = false);
  std::string SessionDisplayName(const std::string& remote);
  void CancelFileTransfer(uint32_t file_id);
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  void SyncXWaylandWindowActivation();
#endif
  void UpdateLocalization();
  void ResetSettingsUi(bool gallery_window = false);
  bool SaveClipboardSyncSetting(bool enabled);
  bool ValidateSelfHostedSettingsFromUi(bool gallery_window = false);
  bool ApplyQuickGatewayFromUi(bool gallery_window = false);
  void SyncGatewaysUi();
  void SelectGatewayFromUi(const std::string& id);
  void ToggleOfficialGatewayEnabledFromUi(bool enabled);
  void ToggleGatewayEnabledFromUi(const std::string& id, bool enabled);
  bool SaveGatewayFromUi(const std::string& edit_id, const std::string& name,
                         const std::string& host, const std::string& port_text,
                         bool gallery_window = false);
  void DeleteGatewayFromUi(const std::string& id);
  void ConfirmConnectGateway(const std::string& host, int port,
                             bool self_hosted);
  void CancelConnectGateway();
  void StartForkUpdatesFetch();
  void PollForkUpdates();
  void SyncForkUpdatesUi();
  void OpenForkUpdate(const std::string& id);
  void ReadAllForkUpdates();
  void LoadForkUpdatesReadIds();
  void SaveForkUpdatesReadIds();
  bool SaveSettingsFromUi(bool gallery_window = false);
  bool PersistSettingsFromUi(bool gallery_window);
  void StopIdConnections();
  bool CanChangeIpOnlyPolicy() const;
  bool SaveNetworkAccess(bool enable_ip, bool only);
  void SyncIpOnlyPolicyUi();
#if _WIN32
  uint64_t next_ip_only_conflict_check_ = 0;
  bool ip_only_conflict_ = false;
#endif
  void ApplySettingsFromConfig(bool reconnect);
  void ExportConnectionsWithPasswords();
  void ImportConnectionsWithPasswords();
  void ProcessPendingConnectModes();

  enum class SwitchState { Idle, Confirm, Connecting, Rejected, Tls, Failed, Busy, Storage, Recovery };
  enum class SwitchAction { Select, Reuse, Register };
  struct ServerTrial;
  struct ServerSwitch {
    SwitchState state = SwitchState::Idle;
    SignalServer target;
    std::string from, expected_id;
    SwitchAction action = SwitchAction::Select;
    uint64_t request = 0;
    bool sent = false;
    std::chrono::steady_clock::time_point deadline;
    std::shared_ptr<ServerTrial> trial;
  } server_switch_;
  uint64_t next_switch_request_ = 0;
  bool legacy_check_done_ = false;
  bool ServerBusy();
  void SwitchServer(SignalServer target, SwitchAction action = SwitchAction::Select,
                    std::string expected_id = {}, uint64_t request = 0);
  void CancelServerSwitch();
  void FinishServerSwitch(SwitchState state);
  void TickServerSwitch();
  void ResetServerDraft(bool gallery);
  void SelectDraftServer(bool gallery, int index);
  void SyncServerControls();
  std::vector<SignalServer> server_drafts_[2];
  std::string draft_server_key_[2];
  bool server_draft_dirty_[2]{};
  void EditDraftServer(bool gallery, int index);
  void RefreshServerDraft(bool gallery, int index);
  std::string ServerCommand(const std::string& command);
#if _WIN32 && CROSSDESK_PORTABLE
  void CheckPortableWindowsService();
  void StartPortableWindowsServiceInstall();
  void JoinPortableWindowsServiceInstallThread();
#endif
  void ConnectFromUi(const std::string& remote_id, int mode = 0, bool view_only = false,
                     const std::string& history_key = {});
  void SetSessionViewOnly(const std::shared_ptr<RemoteSession>& session, bool view_only);
  void DisconnectSession(const std::string &remote_id);
  // True defers disconnect until SyncStreamWindow consumes the lock result.
  bool TryRequestDisconnectLock(StreamView& view);
  uint32_t next_disconnect_lock_request_ = 0;
  void CloseDisconnectedSessions();
  void ResetPointerMotion();
  bool PrepareSensitivityCapture(StreamView& view, VideoPoint local, bool pressed);
  bool FlushSensitivityCapture(StreamView& view);
  void EndSensitivityCapture(StreamView& view, std::optional<VideoPoint> handoff = {},
                             std::optional<VideoEdge> edge = {}, bool keep_drag = false);
  std::optional<VideoPoint> MapRemotePointer(RemoteSession& session, float x, float y,
                                             bool apply_sensitivity = true);
  void SyncPointerShift(bool shift);
  void FlushPointerMove();
  void SendPointerInput(int button, int kind, float x, float y, bool shift,
                        bool relative = false);
  void SendScrollInput(float delta_x, float delta_y, float x, float y, bool shift,
                       bool precise, bool relative = false);
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  KeyboardLayoutMode CurrentKeyboardLayoutMode();
#endif
  void SendKeyInput(const std::string &text, bool pressed, bool control,
                    bool alt, bool shift, bool meta);
  void Cleanup();

  void OpenFileDialog(const std::string& title,
                      std::function<void(std::string)> completion);
#if _WIN32
  void PollReceiveFolderDialog();
  void CancelReceiveFolderDialog();
  void RefreshWindowsServiceModeUi(bool force = false);
  void HandleWindowsServiceAction(const std::string& action);
  void JoinWindowsServiceActionThread();
  std::atomic<bool> windows_service_action_busy_{false};
  std::mutex windows_service_ui_mutex_;
  WindowsServiceModeStatus windows_service_status_;
  std::string windows_service_error_;
  std::chrono::steady_clock::time_point last_windows_service_poll_{};
  std::thread windows_service_action_thread_;
#endif
  void SyncHostApprovalUi();
  void SyncSupportModeUi();
  void SetSupportHelpRequested(bool requested);
  void SetSupportAiOpen(bool open);
  void PollSupportQueue(bool force = false);
  void SyncSupportQueueRows();
  void PollSupportLaunch();
  SwitchState PollSupportIdentity(const SignalServer& gateway);
  void CancelSupportIdentity();
  std::shared_ptr<ServerTrial> support_identity_trial_;
  std::future<void> support_identity_cleanup_;
  std::chrono::steady_clock::time_point support_identity_deadline_;
  std::optional<SupportQueueEntry> support_launch_target_;
  std::string support_launch_url_;
  std::future<SupportLaunchResult> support_launch_redemption_;
  std::optional<std::pair<std::string, std::string>> support_launch_queue_config_;
  void ConnectSupportQueueDevice(const std::string& device_id);
  SupportCallHomeClient support_call_home_;
  bool support_help_requested_ = false;
  bool support_request_missing_details_ = false;
  std::string support_request_queue_type_;
  std::future<void> support_help_cancellation_;
  std::string last_approval_prompt_id_;
  struct SupportQueuePollResult {
    bool configured = false;
    std::vector<SupportQueueEntry> entries;
    std::string error;
  };
  std::vector<SupportQueueEntry> support_queue_entries_;
  std::future<SupportQueuePollResult> support_queue_poll_;
  std::pair<std::string, std::string> support_queue_config_;
  bool support_queue_polling_visible_ = false;
  int support_queue_filter_ = 0;
  bool support_queue_poll_obsolete_ = false;
  std::chrono::steady_clock::time_point last_support_queue_poll_{};
  bool OpenUrl(const std::string &url);

  std::unique_ptr<SlintUi> ui_;
  std::shared_ptr<std::function<void()>> drain_keyboard_;
  std::unique_ptr<UpdateChecker> update_checker_;
#if CROSSDESK_HAS_UPDATER
  std::unique_ptr<updater::Controller> updater_;
#endif
  CursorStateProvider cursor_state_provider_;
  std::unordered_map<std::string, CursorDeliveryState>
      cursor_delivery_states_;
  std::shared_ptr<const CapturedCursorImage> last_captured_cursor_image_;
  CursorImageCache<std::string> encoded_cursor_images_;
  uint64_t last_captured_cursor_image_id_ = 0;
  uint32_t cursor_state_sequence_ = 0;
  std::chrono::steady_clock::time_point next_video_frame_time_{};
  std::chrono::steady_clock::time_point last_video_frame_gap_log_time_{};
  std::atomic<bool> video_present_queued_{false};
  std::atomic<bool> video_present_enabled_{false};
  SignalConnectionIndicator signal_connection_indicator_;
#if (defined(__linux__) && !defined(__OHOS__)) && !defined(__APPLE__)
  bool use_xwayland_gui_ = false;
  bool use_x11_custom_titlebar_ = false;
#endif
};

} // namespace crossdesk

#endif
