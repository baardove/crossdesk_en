/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#ifndef CROSSDESK_GUI_FEATURES_SETTINGS_SSH_TERMINAL_SESSION_H_
#define CROSSDESK_GUI_FEATURES_SETTINGS_SSH_TERMINAL_SESSION_H_

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace crossdesk {

struct TerminalLine {
  uint64_t number = 0;  // 1-based monotonic line number
  std::string text;
};

struct TerminalCellSpan {
  int row = 0;
  int col = 0;
  int cell_count = 0;
  std::string text;
  uint32_t fg_argb = 0xffe2e8f0u;
  uint32_t bg_argb = 0x00000000u;
  bool has_bg = false;
  bool bold = false;
  bool italic = false;
  bool underline = false;
};

struct TerminalViewportSnapshot {
  int cols = 100;
  int rows = 30;
  int cursor_col = 0;
  int cursor_row = 0;
  int cursor_style = 1;  // 0=bar, 1=block, 2=underline, 3=hollow
  bool cursor_visible = true;
  bool cursor_blinking = true;
  std::vector<TerminalCellSpan> spans;
  std::vector<std::string> plain_rows;
};

struct TerminalReadResult {
  bool running = false;
  std::string target;
  std::string mode;
  std::string output;
  std::string current_prompt;
  uint64_t total_lines = 0;
  uint64_t returned_from_line = 0;
  uint64_t returned_to_line = 0;
  size_t new_lines_count = 0;
  bool truncated = false;
};

// Interactive PTY-backed SSH terminal session with bounded line history and
// per-consumer incremental pull cursors for MCP / AI tools.
class SshTerminalSession {
 public:
  SshTerminalSession() = default;
  ~SshTerminalSession();

  SshTerminalSession(const SshTerminalSession&) = delete;
  SshTerminalSession& operator=(const SshTerminalSession&) = delete;

  bool Start(const std::string& host, const std::string& user, int port,
             int cols = 100, int rows = 30, std::string* error_out = nullptr);
  void Stop();

  bool IsRunning() const { return running_.load(); }
  uint64_t Revision() const { return revision_.load(); }
  int64_t IdleMs() const;
  std::string Target() const;
  std::string CurrentLine() const;
  bool ContainsRecentOutputCaseInsensitive(uint64_t since_line_exclusive,
                                           const std::string& needle) const;

  static bool HasGhosttyVtSupport();
  static std::string ResolveControlSequence(
      const std::string& control, std::string* canonical_name_out = nullptr);
  void SetUseGhosttyVt(bool enabled);
  bool IsUsingGhosttyVt() const;

  bool WriteInput(const std::string& text, bool press_enter = true);
  bool SendControl(const std::string& control);
  bool SendKeyOrChar(const std::string& token,
                     std::string* canonical_name_out = nullptr);
  void Resize(int cols, int rows);
  void ScrollViewport(int delta_rows);
  void ScrollToBottom();
  void Clear();
  void SetOnOutputCallback(std::function<void()> callback);

  // Captures the current styled viewport (colors, bold/italic/underline, exact
  // cursor position & visual style) from libghostty-vt RenderState (or fallback).
  TerminalViewportSnapshot SnapshotViewport() const;

  // Extracts plain text between two 0-based (row, col) viewport coordinates.
  std::string ExtractSelection(int start_row, int start_col,
                               int end_row, int end_col) const;

  // Reads terminal output:
  // - mode == "since_last_pull": only lines after the cursor for |cursor_id|
  //   (capped to |last_lines| if > 0), advancing the cursor.
  // - mode == "last_lines": the last |last_lines| lines (default 50),
  //   advancing the cursor.
  // - mode == "history": up to |last_lines| lines (default 200) from history,
  //   advancing the cursor.
  TerminalReadResult Read(const std::string& mode = "since_last_pull",
                          int last_lines = 0,
                          const std::string& cursor_id = "default");

  // Returns current cursor snapshot without advancing it.
  uint64_t TotalLines() const;

  // Returns formatted text for rendering on the Terminal Window screen.
  std::string ScreenText(int max_lines = 400) const;

 private:
  void ReaderLoop();
  void AppendBytesLocked(const char* data, size_t len);
  void PushLineLocked(std::string line);
  void InitGhosttyVtLocked(int cols, int rows);
  void FreeGhosttyVtLocked();

  static constexpr size_t kMaxHistoryLines = 5000;

  mutable std::mutex mutex_;
  std::deque<TerminalLine> history_;
  std::string current_line_;
  uint64_t next_line_number_ = 1;
  std::unordered_map<std::string, uint64_t> pull_cursors_;
  std::unordered_map<std::string, uint64_t> prompt_revisions_;
  std::string target_;
  bool use_ghostty_vt_ = false;
  void* ghostty_terminal_ = nullptr;
  void* ghostty_formatter_ = nullptr;
  mutable void* ghostty_render_state_ = nullptr;
  mutable void* ghostty_row_iter_ = nullptr;
  mutable void* ghostty_row_cells_ = nullptr;
  int last_cols_ = 100;
  int last_rows_ = 30;
  std::function<void()> on_output_callback_;
  std::atomic<bool> output_notify_pending_{false};

  // ANSI escape parser state (protected by mutex_)
  enum class AnsiState { Normal, Esc, Csi, Osc, OscEsc };
  AnsiState ansi_state_ = AnsiState::Normal;

  std::atomic<bool> running_{false};
  std::atomic<bool> stop_requested_{false};
  std::atomic<uint64_t> revision_{0};
  std::atomic<int64_t> last_output_steady_ms_{0};

#ifdef _WIN32
  void* child_process_ = nullptr;
  void* stdin_write_ = nullptr;
  void* stdout_read_ = nullptr;
#else
  int master_fd_ = -1;
  int child_pid_ = -1;
#endif
  std::thread reader_thread_;
};

}  // namespace crossdesk

#endif  // CROSSDESK_GUI_FEATURES_SETTINGS_SSH_TERMINAL_SESSION_H_
