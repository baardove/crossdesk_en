/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#ifndef CROSSDESK_GUI_FEATURES_SETTINGS_SSH_TERMINAL_SESSION_H_
#define CROSSDESK_GUI_FEATURES_SETTINGS_SSH_TERMINAL_SESSION_H_

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace crossdesk {

struct TerminalLine {
  uint64_t number = 0;  // 1-based monotonic line number
  std::string text;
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
  std::string Target() const;

  static bool HasGhosttyVtSupport();
  void SetUseGhosttyVt(bool enabled);
  bool IsUsingGhosttyVt() const;

  bool WriteInput(const std::string& text, bool press_enter = true);
  bool SendControl(const std::string& control);
  void Resize(int cols, int rows);
  void Clear();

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
  int last_cols_ = 100;
  int last_rows_ = 30;

  // ANSI escape parser state (protected by mutex_)
  enum class AnsiState { Normal, Esc, Csi, Osc, OscEsc };
  AnsiState ansi_state_ = AnsiState::Normal;

  std::atomic<bool> running_{false};
  std::atomic<bool> stop_requested_{false};
  std::atomic<uint64_t> revision_{0};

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
