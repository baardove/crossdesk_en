/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#include "features/settings/ssh_terminal_session.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <vector>

#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
#include <ghostty/vt.h>
#endif

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <util.h>
#else
#include <pty.h>
#endif
#endif

namespace crossdesk {
namespace {

std::string TrimToken(std::string value) {
  auto not_space = [](unsigned char c) { return !std::isspace(c); };
  value.erase(value.begin(),
              std::find_if(value.begin(), value.end(), not_space));
  value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(),
              value.end());
  return value;
}

bool IsSafeHostOrUser(const std::string& value) {
  if (value.empty() || value.size() > 255 || value.front() == '-') return false;
  for (unsigned char c : value) {
    if (c < 32 || c == 127 || std::isspace(c) || c == ';' || c == '&' ||
        c == '|' || c == '`' || c == '$' || c == '(' || c == ')' ||
        c == '\'' || c == '"' || c == '\\' || c == '<' || c == '>') {
      return false;
    }
  }
  return true;
}

int64_t NowSteadyMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

std::string ToLowerAsciiStr(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return s;
}

bool ContainsCaseInsensitive(const std::string& haystack,
                             const std::string& needle) {
  if (needle.empty()) return true;
  if (haystack.size() < needle.size()) return false;
  auto it = std::search(
      haystack.begin(), haystack.end(), needle.begin(), needle.end(),
      [](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
      });
  return it != haystack.end();
}

}  // namespace

SshTerminalSession::~SshTerminalSession() { Stop(); }

bool SshTerminalSession::HasGhosttyVtSupport() {
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  return true;
#else
  return false;
#endif
}

void SshTerminalSession::SetUseGhosttyVt(bool enabled) {
  std::lock_guard lock(mutex_);
  const bool next = enabled && HasGhosttyVtSupport();
  if (use_ghostty_vt_ == next) return;
  use_ghostty_vt_ = next;
  if (use_ghostty_vt_ && running_.load() && !ghostty_terminal_) {
    InitGhosttyVtLocked(last_cols_, last_rows_);
  }
  revision_.fetch_add(1);
}

bool SshTerminalSession::IsUsingGhosttyVt() const {
  std::lock_guard lock(mutex_);
  return use_ghostty_vt_ && HasGhosttyVtSupport();
}

void SshTerminalSession::InitGhosttyVtLocked(int cols, int rows) {
  FreeGhosttyVtLocked();
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  const uint16_t safe_cols = static_cast<uint16_t>(std::clamp(cols, 40, 240));
  const uint16_t safe_rows = static_cast<uint16_t>(std::clamp(rows, 10, 120));
  GhosttyTerminal term = nullptr;
  if (ghostty_terminal_new(nullptr, &term, safe_cols, safe_rows) ==
          GHOSTTY_SUCCESS &&
      term != nullptr) {
    // Configure crisp Ghostty dark theme default colors and cursor style.
    GhosttyColorRgb default_bg{11, 17, 32};    // #0b1120
    GhosttyColorRgb default_fg{226, 232, 240}; // #e2e8f0
    ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &default_bg);
    ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &default_fg);

    GhosttyFormatter fmt = nullptr;
    if (ghostty_formatter_terminal_new(nullptr, &fmt, term) ==
            GHOSTTY_SUCCESS &&
        fmt != nullptr) {
      bool trim = true;
      bool unwrap = false;
      ghostty_formatter_set(fmt, GHOSTTY_FORMATTER_OPT_TRIM, &trim);
      ghostty_formatter_set(fmt, GHOSTTY_FORMATTER_OPT_UNWRAP, &unwrap);
      ghostty_formatter_ = fmt;
    }
    GhosttyRenderState rs = nullptr;
    if (ghostty_render_state_new(nullptr, &rs) == GHOSTTY_SUCCESS && rs) {
      ghostty_render_state_ = rs;
    }
    GhosttyRenderStateRowIterator ri = nullptr;
    if (ghostty_render_state_row_iterator_new(nullptr, &ri) == GHOSTTY_SUCCESS && ri) {
      ghostty_row_iter_ = ri;
    }
    GhosttyRenderStateRowCells rc = nullptr;
    if (ghostty_render_state_row_cells_new(nullptr, &rc) == GHOSTTY_SUCCESS && rc) {
      ghostty_row_cells_ = rc;
    }
    ghostty_terminal_ = term;
  }
#else
  (void)cols;
  (void)rows;
#endif
}

void SshTerminalSession::FreeGhosttyVtLocked() {
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  if (ghostty_row_cells_) {
    ghostty_render_state_row_cells_free(
        static_cast<GhosttyRenderStateRowCells>(ghostty_row_cells_));
    ghostty_row_cells_ = nullptr;
  }
  if (ghostty_row_iter_) {
    ghostty_render_state_row_iterator_free(
        static_cast<GhosttyRenderStateRowIterator>(ghostty_row_iter_));
    ghostty_row_iter_ = nullptr;
  }
  if (ghostty_render_state_) {
    ghostty_render_state_free(
        static_cast<GhosttyRenderState>(ghostty_render_state_));
    ghostty_render_state_ = nullptr;
  }
  if (ghostty_formatter_) {
    ghostty_formatter_free(static_cast<GhosttyFormatter>(ghostty_formatter_));
    ghostty_formatter_ = nullptr;
  }
  if (ghostty_terminal_) {
    ghostty_terminal_free(static_cast<GhosttyTerminal>(ghostty_terminal_));
    ghostty_terminal_ = nullptr;
  }
#endif
}

std::string SshTerminalSession::Target() const {
  std::lock_guard lock(mutex_);
  return target_;
}

int64_t SshTerminalSession::IdleMs() const {
  const int64_t last = last_output_steady_ms_.load();
  if (last <= 0) return 0;
  return std::max<int64_t>(0, NowSteadyMs() - last);
}

std::string SshTerminalSession::CurrentLine() const {
  std::lock_guard lock(mutex_);
  return current_line_;
}

bool SshTerminalSession::ContainsRecentOutputCaseInsensitive(
    uint64_t since_line_exclusive, const std::string& needle) const {
  if (needle.empty()) return false;
  std::lock_guard lock(mutex_);
  for (auto it = history_.rbegin(); it != history_.rend(); ++it) {
    if (it->number <= since_line_exclusive) break;
    if (ContainsCaseInsensitive(it->text, needle)) return true;
  }
  if (!current_line_.empty() &&
      ContainsCaseInsensitive(current_line_, needle)) {
    return true;
  }
  return false;
}

uint64_t SshTerminalSession::TotalLines() const {
  std::lock_guard lock(mutex_);
  return next_line_number_ > 0 ? next_line_number_ - 1 : 0;
}

bool SshTerminalSession::Start(const std::string& host, const std::string& user,
                               int port, int cols, int rows,
                               std::string* error_out) {
  Stop();

  const std::string clean_host = TrimToken(host);
  const std::string clean_user = TrimToken(user);
  const int safe_port = (port >= 1 && port <= 65535) ? port : 22;

  if (!IsSafeHostOrUser(clean_host)) {
    if (error_out) {
      *error_out = clean_host.empty()
                       ? "No remote host address available. Set a host in Settings → Tools."
                       : "Invalid remote host address for SSH.";
    }
    return false;
  }
  if (!clean_user.empty() && !IsSafeHostOrUser(clean_user)) {
    if (error_out) *error_out = "Invalid SSH username.";
    return false;
  }

  const std::string ssh_target =
      clean_user.empty() ? clean_host : (clean_user + "@" + clean_host);
  const std::string display_target =
      safe_port == 22 ? ssh_target
                      : (ssh_target + ":" + std::to_string(safe_port));

  {
    std::lock_guard lock(mutex_);
    target_ = display_target;
    last_cols_ = std::clamp(cols, 40, 240);
    last_rows_ = std::clamp(rows, 10, 100);
    ansi_state_ = AnsiState::Normal;
    current_line_.clear();
    if (use_ghostty_vt_) {
      InitGhosttyVtLocked(last_cols_, last_rows_);
    } else {
      FreeGhosttyVtLocked();
    }
    PushLineLocked("[CrossDesk SSH] Connecting to " + display_target + " …");
  }
  last_output_steady_ms_.store(NowSteadyMs());
  stop_requested_.store(false);

#ifdef _WIN32
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;
  HANDLE in_r = nullptr, in_w = nullptr, out_r = nullptr, out_w = nullptr;
  if (!CreatePipe(&in_r, &in_w, &sa, 0) || !CreatePipe(&out_r, &out_w, &sa, 0)) {
    if (in_r) CloseHandle(in_r);
    if (in_w) CloseHandle(in_w);
    if (out_r) CloseHandle(out_r);
    if (out_w) CloseHandle(out_w);
    if (error_out) *error_out = "Failed to create SSH terminal pipes.";
    return false;
  }
  SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);

  std::string cmd = "ssh.exe -tt -o ServerAliveInterval=15";
  if (safe_port != 22) cmd += " -p " + std::to_string(safe_port);
  cmd += " " + ssh_target;

  STARTUPINFOA si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = in_r;
  si.hStdOutput = out_w;
  si.hStdError = out_w;
  PROCESS_INFORMATION pi{};
  std::vector<char> mutable_cmd(cmd.begin(), cmd.end());
  mutable_cmd.push_back('\0');
  const BOOL ok = CreateProcessA(nullptr, mutable_cmd.data(), nullptr, nullptr,
                                 TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                                 &pi);
  CloseHandle(in_r);
  CloseHandle(out_w);
  if (!ok) {
    CloseHandle(in_w);
    CloseHandle(out_r);
    if (error_out) *error_out = "Failed to start ssh.exe.";
    return false;
  }
  CloseHandle(pi.hThread);
  child_process_ = pi.hProcess;
  stdin_write_ = in_w;
  stdout_read_ = out_r;
  running_.store(true);
  revision_.fetch_add(1);
  reader_thread_ = std::thread(&SshTerminalSession::ReaderLoop, this);
  return true;
#else
  struct winsize ws{};
  ws.ws_col = static_cast<unsigned short>(std::clamp(cols, 40, 240));
  ws.ws_row = static_cast<unsigned short>(std::clamp(rows, 10, 100));

  int master = -1;
  pid_t pid = forkpty(&master, nullptr, nullptr, &ws);
  if (pid < 0) {
    if (error_out) *error_out = "Failed to allocate PTY for SSH terminal.";
    return false;
  }
  if (pid == 0) {
    setenv("TERM", "xterm-256color", 1);
    std::vector<std::string> args = {
        "ssh", "-tt", "-o", "ServerAliveInterval=15", "-o",
        "ConnectTimeout=10",
    };
    if (safe_port != 22) {
      args.push_back("-p");
      args.push_back(std::to_string(safe_port));
    }
    args.push_back(ssh_target);
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    execvp("ssh", argv.data());
    _exit(127);
  }

  const int flags = fcntl(master, F_GETFL, 0);
  if (flags >= 0) fcntl(master, F_SETFL, flags | O_NONBLOCK);

  master_fd_ = master;
  child_pid_ = static_cast<int>(pid);
  running_.store(true);
  revision_.fetch_add(1);
  reader_thread_ = std::thread(&SshTerminalSession::ReaderLoop, this);
  return true;
#endif
}

void SshTerminalSession::Stop() {
  stop_requested_.store(true);
#ifdef _WIN32
  if (stdin_write_) {
    CloseHandle(static_cast<HANDLE>(stdin_write_));
    stdin_write_ = nullptr;
  }
  if (child_process_) {
    TerminateProcess(static_cast<HANDLE>(child_process_), 0);
  }
  if (reader_thread_.joinable()) reader_thread_.join();
  if (stdout_read_) {
    CloseHandle(static_cast<HANDLE>(stdout_read_));
    stdout_read_ = nullptr;
  }
  if (child_process_) {
    WaitForSingleObject(static_cast<HANDLE>(child_process_), 500);
    CloseHandle(static_cast<HANDLE>(child_process_));
    child_process_ = nullptr;
  }
#else
  if (child_pid_ > 0) {
    kill(static_cast<pid_t>(child_pid_), SIGHUP);
  }
  if (reader_thread_.joinable()) reader_thread_.join();
  if (master_fd_ >= 0) {
    close(master_fd_);
    master_fd_ = -1;
  }
  if (child_pid_ > 0) {
    int status = 0;
    if (waitpid(static_cast<pid_t>(child_pid_), &status, WNOHANG) == 0) {
      kill(static_cast<pid_t>(child_pid_), SIGTERM);
      waitpid(static_cast<pid_t>(child_pid_), &status, 0);
    }
    child_pid_ = -1;
  }
#endif
  running_.store(false);
  {
    std::lock_guard lock(mutex_);
    FreeGhosttyVtLocked();
  }
}

bool SshTerminalSession::WriteInput(const std::string& text, bool press_enter) {
  if (!running_.load()) return false;
  std::string payload = text;
  if (press_enter) payload.push_back('\n');
  if (payload.empty()) return true;
#ifdef _WIN32
  if (!stdin_write_) return false;
  DWORD written = 0;
  return WriteFile(static_cast<HANDLE>(stdin_write_), payload.data(),
                   static_cast<DWORD>(payload.size()), &written, nullptr) != 0;
#else
  if (master_fd_ < 0) return false;
  const char* ptr = payload.data();
  size_t rem = payload.size();
  while (rem > 0) {
    ssize_t n = write(master_fd_, ptr, rem);
    if (n > 0) {
      ptr += n;
      rem -= static_cast<size_t>(n);
    } else if (n < 0 && (errno == EINTR || errno == EAGAIN)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } else {
      return false;
    }
  }
  return true;
#endif
}

std::string SshTerminalSession::ResolveControlSequence(
    const std::string& control, std::string* canonical_name_out) {
  std::string raw = TrimToken(control);
  if (raw.empty()) return "";

  auto set_name = [&](const std::string& name) {
    if (canonical_name_out) *canonical_name_out = name;
  };

  // Caret notation: ^C, ^Z, ^\, ^[, ^], ^^, ^_, ^@
  if (raw.size() == 2 && raw[0] == '^') {
    const unsigned char ch = static_cast<unsigned char>(raw[1]);
    if (ch >= 'a' && ch <= 'z') {
      set_name(std::string("ctrl_") + static_cast<char>(ch));
      return std::string(1, static_cast<char>(ch - 'a' + 1));
    }
    if (ch >= 'A' && ch <= 'Z') {
      const char lc = static_cast<char>(ch - 'A' + 'a');
      set_name(std::string("ctrl_") + lc);
      return std::string(1, static_cast<char>(ch - 'A' + 1));
    }
    if (ch == '\\') {
      set_name("ctrl_backslash");
      return "\x1c";
    }
    if (ch == '[') {
      set_name("esc");
      return "\x1b";
    }
    if (ch == ']') {
      set_name("ctrl_close_bracket");
      return "\x1d";
    }
    if (ch == '^') {
      set_name("ctrl_caret");
      return "\x1e";
    }
    if (ch == '_') {
      set_name("ctrl_underscore");
      return "\x1f";
    }
    if (ch == '@') {
      set_name("ctrl_space");
      return std::string(1, '\0');
    }
  }

  std::string norm = ToLowerAsciiStr(raw);
  for (char& c : norm) {
    if (c == '+' || c == '-') c = '_';
  }
  while (!norm.empty() && norm.front() == '_') norm.erase(norm.begin());
  while (!norm.empty() && norm.back() == '_') norm.pop_back();

  if (norm == "none") return "";

  // Aliases for signals / common Ctrl keys
  if (norm == "sigint" || norm == "interrupt" || norm == "intr") {
    norm = "ctrl_c";
  } else if (norm == "eof") {
    norm = "ctrl_d";
  } else if (norm == "sigtstp" || norm == "suspend" || norm == "tstp") {
    norm = "ctrl_z";
  } else if (norm == "sigquit" || norm == "quit" || norm == "ctrl_\\") {
    norm = "ctrl_backslash";
  } else if (norm == "ctrl_]") {
    norm = "ctrl_close_bracket";
  } else if (norm == "ctrl_[" || norm == "ctrl_open_bracket") {
    norm = "esc";
  } else if (norm == "ctrl_^") {
    norm = "ctrl_caret";
  } else if (norm == "ctrl__") {
    norm = "ctrl_underscore";
  } else if (norm == "ctrl_@" || norm == "ctrl_at") {
    norm = "ctrl_space";
  }

  // ctrl_a .. ctrl_z (including control_a .. control_z)
  if (norm.rfind("control_", 0) == 0) {
    norm = "ctrl_" + norm.substr(8);
  }
  if (norm.size() == 6 && norm.rfind("ctrl_", 0) == 0) {
    const char ch = norm[5];
    if (ch >= 'a' && ch <= 'z') {
      set_name(norm);
      return std::string(1, static_cast<char>(ch - 'a' + 1));
    }
    if (ch == '2') {
      set_name("ctrl_space");
      return std::string(1, '\0');
    }
    if (ch == '3') {
      set_name("esc");
      return "\x1b";
    }
    if (ch == '4') {
      set_name("ctrl_backslash");
      return "\x1c";
    }
    if (ch == '5') {
      set_name("ctrl_close_bracket");
      return "\x1d";
    }
    if (ch == '6') {
      set_name("ctrl_caret");
      return "\x1e";
    }
    if (ch == '7') {
      set_name("ctrl_underscore");
      return "\x1f";
    }
  }

  if (norm == "ctrl_backslash") {
    set_name(norm);
    return "\x1c";
  }
  if (norm == "ctrl_close_bracket" || norm == "ctrl_bracket") {
    set_name("ctrl_close_bracket");
    return "\x1d";
  }
  if (norm == "ctrl_caret") {
    set_name(norm);
    return "\x1e";
  }
  if (norm == "ctrl_underscore") {
    set_name(norm);
    return "\x1f";
  }
  if (norm == "ctrl_space") {
    set_name(norm);
    return std::string(1, '\0');
  }

  // Special & navigation keys
  if (norm == "esc" || norm == "escape") {
    set_name("esc");
    return "\x1b";
  }
  if (norm == "enter" || norm == "return" || norm == "cr") {
    set_name("enter");
    return "\r";
  }
  if (norm == "tab") {
    set_name("tab");
    return "\t";
  }
  if (norm == "shift_tab" || norm == "backtab") {
    set_name("shift_tab");
    return "\x1b[Z";
  }
  if (norm == "backspace" || norm == "bs") {
    set_name("backspace");
    return "\x7f";
  }
  if (norm == "delete" || norm == "del") {
    set_name("delete");
    return "\x1b[3~";
  }
  if (norm == "space") {
    set_name("space");
    return " ";
  }
  if (norm == "up" || norm == "arrow_up") {
    set_name("up");
    return "\x1b[A";
  }
  if (norm == "down" || norm == "arrow_down") {
    set_name("down");
    return "\x1b[B";
  }
  if (norm == "right" || norm == "arrow_right") {
    set_name("right");
    return "\x1b[C";
  }
  if (norm == "left" || norm == "arrow_left") {
    set_name("left");
    return "\x1b[D";
  }
  if (norm == "home") {
    set_name("home");
    return "\x1b[H";
  }
  if (norm == "end") {
    set_name("end");
    return "\x1b[F";
  }
  if (norm == "page_up" || norm == "pgup") {
    set_name("page_up");
    return "\x1b[5~";
  }
  if (norm == "page_down" || norm == "pgdn") {
    set_name("page_down");
    return "\x1b[6~";
  }

  // Function keys F1..F12
  if (norm == "f1") { set_name("f1"); return "\x1bOP"; }
  if (norm == "f2") { set_name("f2"); return "\x1bOQ"; }
  if (norm == "f3") { set_name("f3"); return "\x1bOR"; }
  if (norm == "f4") { set_name("f4"); return "\x1bOS"; }
  if (norm == "f5") { set_name("f5"); return "\x1b[15~"; }
  if (norm == "f6") { set_name("f6"); return "\x1b[17~"; }
  if (norm == "f7") { set_name("f7"); return "\x1b[18~"; }
  if (norm == "f8") { set_name("f8"); return "\x1b[19~"; }
  if (norm == "f9") { set_name("f9"); return "\x1b[20~"; }
  if (norm == "f10") { set_name("f10"); return "\x1b[21~"; }
  if (norm == "f11") { set_name("f11"); return "\x1b[23~"; }
  if (norm == "f12") { set_name("f12"); return "\x1b[24~"; }

  // alt_<char>
  if (norm.size() == 5 && norm.rfind("alt_", 0) == 0) {
    const unsigned char c = static_cast<unsigned char>(norm[4]);
    if (c >= 0x20 && c <= 0x7e) {
      set_name(norm);
      return std::string("\x1b") + static_cast<char>(c);
    }
  }

  return "";
}

bool SshTerminalSession::SendControl(const std::string& control) {
  const std::string seq = ResolveControlSequence(control);
  if (seq.empty()) return false;
  return WriteInput(seq, false);
}

bool SshTerminalSession::SendKeyOrChar(const std::string& token,
                                       std::string* canonical_name_out) {
  const std::string seq = ResolveControlSequence(token, canonical_name_out);
  if (!seq.empty()) {
    return WriteInput(seq, false);
  }
  if (token.size() == 1) {
    const unsigned char c = static_cast<unsigned char>(token[0]);
    if (c >= 0x20 && c <= 0x7e) {
      if (canonical_name_out) *canonical_name_out = token;
      return WriteInput(token, false);
    }
  }
  return false;
}

void SshTerminalSession::SetOnOutputCallback(std::function<void()> callback) {
  std::lock_guard lock(mutex_);
  on_output_callback_ = std::move(callback);
}

void SshTerminalSession::ScrollViewport(int delta_rows) {
  std::lock_guard lock(mutex_);
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  if (ghostty_terminal_ && delta_rows != 0) {
    GhosttyTerminalScrollViewport behavior{};
    behavior.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA;
    behavior.value.delta = delta_rows;
    ghostty_terminal_scroll_viewport(
        static_cast<GhosttyTerminal>(ghostty_terminal_), behavior);
    revision_.fetch_add(1);
  }
#else
  (void)delta_rows;
#endif
}

void SshTerminalSession::ScrollToBottom() {
  std::lock_guard lock(mutex_);
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  if (ghostty_terminal_) {
    GhosttyTerminalScrollViewport behavior{};
    behavior.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM;
    ghostty_terminal_scroll_viewport(
        static_cast<GhosttyTerminal>(ghostty_terminal_), behavior);
    revision_.fetch_add(1);
  }
#endif
}

void SshTerminalSession::Resize(int cols, int rows) {
  const int safe_cols = std::clamp(cols, 40, 240);
  const int safe_rows = std::clamp(rows, 10, 120);
  {
    std::lock_guard lock(mutex_);
    if (safe_cols == last_cols_ && safe_rows == last_rows_) return;
    last_cols_ = safe_cols;
    last_rows_ = safe_rows;
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
    if (ghostty_terminal_) {
      ghostty_terminal_resize(static_cast<GhosttyTerminal>(ghostty_terminal_),
                              static_cast<uint16_t>(last_cols_),
                              static_cast<uint16_t>(last_rows_), 8, 17);
    }
#endif
    revision_.fetch_add(1);
  }
#ifndef _WIN32
  if (master_fd_ < 0) return;
  struct winsize ws{};
  ws.ws_col = static_cast<unsigned short>(safe_cols);
  ws.ws_row = static_cast<unsigned short>(safe_rows);
  ioctl(master_fd_, TIOCSWINSZ, &ws);
#endif
}

void SshTerminalSession::Clear() {
  std::lock_guard lock(mutex_);
  history_.clear();
  current_line_.clear();
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  if (ghostty_terminal_) {
    ghostty_terminal_reset(static_cast<GhosttyTerminal>(ghostty_terminal_));
  }
#endif
  revision_.fetch_add(1);
}

void SshTerminalSession::PushLineLocked(std::string line) {
  history_.push_back({next_line_number_++, std::move(line)});
  while (history_.size() > kMaxHistoryLines) {
    history_.pop_front();
  }
}

void SshTerminalSession::AppendBytesLocked(const char* data, size_t len) {
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  if (ghostty_terminal_ && data && len > 0) {
    ghostty_terminal_vt_write(static_cast<GhosttyTerminal>(ghostty_terminal_),
                              reinterpret_cast<const uint8_t*>(data), len);
  }
#endif
  for (size_t i = 0; i < len; ++i) {
    const unsigned char uc = static_cast<unsigned char>(data[i]);
    const char c = static_cast<char>(uc);

    switch (ansi_state_) {
      case AnsiState::Normal:
        if (uc == 0x1B) {
          ansi_state_ = AnsiState::Esc;
        } else if (c == '\n') {
          PushLineLocked(std::move(current_line_));
          current_line_.clear();
        } else if (c == '\r') {
          // Carriage return before newline or progress bar rewrite.
          if (i + 1 < len && data[i + 1] == '\n') {
            continue;
          }
          current_line_.clear();
        } else if (c == '\b' || uc == 0x7F) {
          if (!current_line_.empty()) current_line_.pop_back();
        } else if (c == '\t' || uc >= 32) {
          if (current_line_.size() < 4096) current_line_.push_back(c);
        }
        break;
      case AnsiState::Esc:
        if (c == '[') {
          ansi_state_ = AnsiState::Csi;
        } else if (c == ']') {
          ansi_state_ = AnsiState::Osc;
        } else if (c == '(' || c == ')' || c == '*' || c == '+') {
          // Skip one charset designation byte next; consume cleanly in Csi-like step.
          ansi_state_ = AnsiState::Normal;
        } else {
          ansi_state_ = AnsiState::Normal;
        }
        break;
      case AnsiState::Csi:
        if (uc >= 0x40 && uc <= 0x7E) {
          ansi_state_ = AnsiState::Normal;
        }
        break;
      case AnsiState::Osc:
        if (uc == 0x07) {
          ansi_state_ = AnsiState::Normal;
        } else if (uc == 0x1B) {
          ansi_state_ = AnsiState::OscEsc;
        }
        break;
      case AnsiState::OscEsc:
        ansi_state_ = AnsiState::Normal;
        break;
    }
  }
  last_output_steady_ms_.store(NowSteadyMs());
  revision_.fetch_add(1);
}

void SshTerminalSession::ReaderLoop() {
  std::array<char, 4096> buf{};
#ifdef _WIN32
  while (!stop_requested_.load()) {
    DWORD available = 0;
    if (stdout_read_ &&
        PeekNamedPipe(static_cast<HANDLE>(stdout_read_), nullptr, 0, nullptr,
                      &available, nullptr) &&
        available > 0) {
      DWORD read_bytes = 0;
      const DWORD to_read =
          static_cast<DWORD>(std::min<size_t>(available, buf.size()));
      if (ReadFile(static_cast<HANDLE>(stdout_read_), buf.data(), to_read,
                   &read_bytes, nullptr) &&
          read_bytes > 0) {
        std::lock_guard lock(mutex_);
        AppendBytesLocked(buf.data(), static_cast<size_t>(read_bytes));
        continue;
      }
    }
    if (child_process_ &&
        WaitForSingleObject(static_cast<HANDLE>(child_process_), 25) ==
            WAIT_OBJECT_0) {
      break;
    }
  }
#else
  while (!stop_requested_.load() && master_fd_ >= 0) {
    struct pollfd pfd{};
    pfd.fd = master_fd_;
    pfd.events = POLLIN;
    const int pr = poll(&pfd, 1, 50);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) {
      int status = 0;
      if (child_pid_ > 0 &&
          waitpid(static_cast<pid_t>(child_pid_), &status, WNOHANG) > 0) {
        child_pid_ = -1;
        break;
      }
      continue;
    }
    if ((pfd.revents & POLLIN) != 0) {
      const ssize_t n = read(master_fd_, buf.data(), buf.size());
      if (n > 0) {
        std::function<void()> cb;
        {
          std::lock_guard lock(mutex_);
          AppendBytesLocked(buf.data(), static_cast<size_t>(n));
          size_t drained = static_cast<size_t>(n);
          // Drain immediately queued bytes (up to 64KB per frame) before waking UI once.
          while (drained < 65536) {
            const ssize_t more = read(master_fd_, buf.data(), buf.size());
            if (more > 0) {
              AppendBytesLocked(buf.data(), static_cast<size_t>(more));
              drained += static_cast<size_t>(more);
            } else {
              break;
            }
          }
          if (on_output_callback_ && !output_notify_pending_.exchange(true)) {
            cb = on_output_callback_;
          }
        }
        if (cb) {
          cb();
        }
      } else if (n == 0) {
        break;
      } else if (errno != EAGAIN && errno != EINTR) {
        break;
      }
    } else if ((pfd.revents & (POLLHUP | POLLERR)) != 0) {
      break;
    }
  }
#endif
  running_.store(false);
  std::function<void()> end_cb;
  {
    std::lock_guard lock(mutex_);
    if (!current_line_.empty()) {
      PushLineLocked(std::move(current_line_));
      current_line_.clear();
    }
    PushLineLocked("[CrossDesk SSH] Session ended.");
    end_cb = on_output_callback_;
  }
  revision_.fetch_add(1);
  if (end_cb) end_cb();
}

TerminalReadResult SshTerminalSession::Read(const std::string& mode,
                                            int last_lines,
                                            const std::string& cursor_id) {
  std::lock_guard lock(mutex_);
  TerminalReadResult res;
  res.running = running_.load();
  res.target = target_;
  res.mode = mode.empty() ? "since_last_pull" : mode;
  res.total_lines = next_line_number_ > 0 ? next_line_number_ - 1 : 0;
  res.current_prompt = current_line_;

  const std::string key = cursor_id.empty() ? "default" : cursor_id;
  const uint64_t prev_cursor = pull_cursors_.count(key) ? pull_cursors_[key] : 0;
  const uint64_t prev_rev =
      prompt_revisions_.count(key) ? prompt_revisions_[key] : 0;
  const uint64_t cur_rev = revision_.load();

  std::vector<const TerminalLine*> selected;
  if (res.mode == "since_last_pull") {
    for (const auto& line : history_) {
      if (line.number > prev_cursor) {
        selected.push_back(&line);
      }
    }
    const size_t cap =
        last_lines > 0 ? static_cast<size_t>(std::clamp(last_lines, 1, 2000))
                       : 500;
    if (selected.size() > cap) {
      selected.erase(selected.begin(),
                     selected.begin() + (selected.size() - cap));
      res.truncated = true;
    }
  } else if (res.mode == "last_lines") {
    const size_t count =
        static_cast<size_t>(std::clamp(last_lines > 0 ? last_lines : 50, 1, 2000));
    const size_t start =
        history_.size() > count ? history_.size() - count : 0;
    for (size_t i = start; i < history_.size(); ++i) {
      selected.push_back(&history_[i]);
    }
  } else {
    // "history"
    const size_t count =
        static_cast<size_t>(std::clamp(last_lines > 0 ? last_lines : 200, 1, 2000));
    const size_t start =
        history_.size() > count ? history_.size() - count : 0;
    res.truncated = start > 0;
    for (size_t i = start; i < history_.size(); ++i) {
      selected.push_back(&history_[i]);
    }
  }

  if (!selected.empty()) {
    res.returned_from_line = selected.front()->number;
    res.returned_to_line = selected.back()->number;
    res.new_lines_count = selected.size();
    for (size_t i = 0; i < selected.size(); ++i) {
      if (i > 0) res.output.push_back('\n');
      res.output += selected[i]->text;
    }
  }
  if (!current_line_.empty() &&
      (res.mode != "since_last_pull" || cur_rev != prev_rev)) {
    if (!res.output.empty()) res.output.push_back('\n');
    res.output += current_line_;
  }

  pull_cursors_[key] = res.total_lines;
  prompt_revisions_[key] = cur_rev;
  return res;
}

TerminalViewportSnapshot SshTerminalSession::SnapshotViewport() const {
  std::lock_guard lock(mutex_);
  const_cast<std::atomic<bool>&>(output_notify_pending_).store(false);
  TerminalViewportSnapshot snap;
  snap.cols = last_cols_;
  snap.rows = last_rows_;

#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  if (use_ghostty_vt_ && ghostty_terminal_ && ghostty_render_state_ &&
      ghostty_row_iter_ && ghostty_row_cells_) {
    auto* term = static_cast<GhosttyTerminal>(ghostty_terminal_);
    auto* rs = static_cast<GhosttyRenderState>(ghostty_render_state_);
    auto* row_iter =
        static_cast<GhosttyRenderStateRowIterator>(ghostty_row_iter_);
    auto* cells = static_cast<GhosttyRenderStateRowCells>(ghostty_row_cells_);

    if (ghostty_render_state_update(rs, term) == GHOSTTY_SUCCESS) {
      uint16_t cols = static_cast<uint16_t>(last_cols_);
      uint16_t rows = static_cast<uint16_t>(last_rows_);
      ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_COLS, &cols);
      ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_ROWS, &rows);
      snap.cols = cols;
      snap.rows = rows;

      GhosttyRenderStateColors colors =
          GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
      colors.background = {11, 17, 32};
      colors.foreground = {226, 232, 240};
      ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors);

      GhosttyRenderStateCursor cursor =
          GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
      if (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_CURSOR,
                                   &cursor) == GHOSTTY_SUCCESS) {
        snap.cursor_visible = cursor.visible && cursor.viewport_has_value;
        snap.cursor_blinking = cursor.blinking;
        snap.cursor_col = cursor.viewport_has_value ? cursor.viewport_x : 0;
        snap.cursor_row = cursor.viewport_has_value ? cursor.viewport_y : 0;
        switch (cursor.visual_style) {
          case GHOSTTY_CURSOR_STYLE_BAR:
            snap.cursor_style = 0;
            break;
          case GHOSTTY_CURSOR_STYLE_UNDERLINE:
            snap.cursor_style = 2;
            break;
          case GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW:
            snap.cursor_style = 3;
            break;
          default:
            snap.cursor_style = 1;
            break;
        }
      }

      const auto pack_rgb = [](GhosttyColorRgb c) -> uint32_t {
        return 0xff000000u | (static_cast<uint32_t>(c.r) << 16) |
               (static_cast<uint32_t>(c.g) << 8) | static_cast<uint32_t>(c.b);
      };
      const uint32_t def_fg = pack_rgb(colors.foreground);
      const uint32_t def_bg = pack_rgb(colors.background);

      snap.plain_rows.assign(rows, std::string{});
      if (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR,
                                   &row_iter) == GHOSTTY_SUCCESS) {
        int r = 0;
        while (ghostty_render_state_row_iterator_next(row_iter) && r < rows) {
          if (ghostty_render_state_row_get(
                  row_iter, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &cells) !=
              GHOSTTY_SUCCESS) {
            ++r;
            continue;
          }
          std::string plain_line;
          plain_line.reserve(cols);

          bool have_span = false;
          TerminalCellSpan cur;
          int c = 0;
          uint8_t utf8_buf[64];
          while (ghostty_render_state_row_cells_next(cells) && c < cols) {
            GhosttyBuffer gbuf{utf8_buf, sizeof(utf8_buf), 0};
            std::string cell_text;
            if (ghostty_render_state_row_cells_get(
                    cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8,
                    &gbuf) == GHOSTTY_SUCCESS &&
                gbuf.len > 0) {
              cell_text.assign(reinterpret_cast<const char*>(utf8_buf),
                               gbuf.len);
            } else {
              cell_text = " ";
            }

            GhosttyColorRgb fg_rgb = colors.foreground;
            const bool has_fg =
                ghostty_render_state_row_cells_get(
                    cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR,
                    &fg_rgb) == GHOSTTY_SUCCESS;
            GhosttyColorRgb bg_rgb = colors.background;
            bool has_bg =
                ghostty_render_state_row_cells_get(
                    cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR,
                    &bg_rgb) == GHOSTTY_SUCCESS;

            bool bold = false;
            bool italic = false;
            bool underline = false;
            bool inverse = false;
            bool faint = false;
            bool invisible = false;
            bool has_styling = false;
            if (ghostty_render_state_row_cells_get(
                    cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING,
                    &has_styling) == GHOSTTY_SUCCESS &&
                has_styling) {
              GhosttyStyle st{};
              if (ghostty_render_state_row_cells_get(
                      cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &st) ==
                  GHOSTTY_SUCCESS) {
                bold = (st.flags & GHOSTTY_STYLE_FLAG_BOLD) != 0;
                italic = (st.flags & GHOSTTY_STYLE_FLAG_ITALIC) != 0;
                faint = (st.flags & GHOSTTY_STYLE_FLAG_FAINT) != 0;
                inverse = (st.flags & GHOSTTY_STYLE_FLAG_INVERSE) != 0;
                invisible = (st.flags & GHOSTTY_STYLE_FLAG_INVISIBLE) != 0;
                underline = GHOSTTY_STYLE_UNDERLINE(st) != 0;
              }
            }

            uint32_t fg_argb = has_fg ? pack_rgb(fg_rgb) : def_fg;
            uint32_t bg_argb = has_bg ? pack_rgb(bg_rgb) : def_bg;
            if (inverse) {
              std::swap(fg_argb, bg_argb);
              has_bg = true;
            }
            if (faint) {
              uint8_t r8 = static_cast<uint8_t>(((fg_argb >> 16) & 0xff) * 7 / 10);
              uint8_t g8 = static_cast<uint8_t>(((fg_argb >> 8) & 0xff) * 7 / 10);
              uint8_t b8 = static_cast<uint8_t>((fg_argb & 0xff) * 7 / 10);
              fg_argb = 0xff000000u | (r8 << 16) | (g8 << 8) | b8;
            }
            if (invisible) {
              cell_text = " ";
            }
            plain_line += cell_text;

            const bool is_blank = (cell_text == " " && !has_bg && !underline);
            if (have_span && cur.fg_argb == fg_argb && cur.has_bg == has_bg &&
                (!has_bg || cur.bg_argb == bg_argb) && cur.bold == bold &&
                cur.italic == italic && cur.underline == underline &&
                cur.col + cur.cell_count == c) {
              cur.text += cell_text;
              cur.cell_count += 1;
            } else {
              if (have_span) {
                // Trim trailing unstyled spaces from non-background spans.
                if (!cur.has_bg && !cur.underline) {
                  while (!cur.text.empty() && cur.text.back() == ' ') {
                    cur.text.pop_back();
                    cur.cell_count = std::max(0, cur.cell_count - 1);
                  }
                }
                if (cur.cell_count > 0) snap.spans.push_back(std::move(cur));
                have_span = false;
              }
              if (!is_blank) {
                cur = TerminalCellSpan{};
                cur.row = r;
                cur.col = c;
                cur.cell_count = 1;
                cur.text = std::move(cell_text);
                cur.fg_argb = fg_argb;
                cur.bg_argb = has_bg ? bg_argb : 0u;
                cur.has_bg = has_bg;
                cur.bold = bold;
                cur.italic = italic;
                cur.underline = underline;
                have_span = true;
              }
            }
            ++c;
          }
          if (have_span) {
            if (!cur.has_bg && !cur.underline) {
              while (!cur.text.empty() && cur.text.back() == ' ') {
                cur.text.pop_back();
                cur.cell_count = std::max(0, cur.cell_count - 1);
              }
            }
            if (cur.cell_count > 0) snap.spans.push_back(std::move(cur));
          }
          while (!plain_line.empty() && plain_line.back() == ' ') {
            plain_line.pop_back();
          }
          snap.plain_rows[r] = std::move(plain_line);
          ++r;
        }
      }
      ghostty_render_state_clean(rs);
      return snap;
    }
  }
#endif

  // Fallback (Internal parser): render the last |rows| lines as fast spans.
  const int rows = std::clamp(last_rows_, 10, 120);
  std::vector<std::string> lines;
  const size_t avail = history_.size();
  const size_t take_hist = std::min<size_t>(
      avail, static_cast<size_t>(std::max(0, rows - 1)));
  for (size_t i = avail - take_hist; i < avail; ++i) {
    lines.push_back(history_[i].text);
  }
  lines.push_back(current_line_);
  snap.rows = rows;
  snap.plain_rows.assign(rows, std::string{});
  for (int r = 0; r < static_cast<int>(lines.size()) && r < rows; ++r) {
    snap.plain_rows[r] = lines[r];
    if (!lines[r].empty()) {
      TerminalCellSpan sp;
      sp.row = r;
      sp.col = 0;
      sp.cell_count = static_cast<int>(lines[r].size());
      sp.text = lines[r];
      sp.fg_argb = 0xffe2e8f0u;
      snap.spans.push_back(std::move(sp));
    }
  }
  snap.cursor_row = std::max(0, static_cast<int>(lines.size()) - 1);
  snap.cursor_col = static_cast<int>(current_line_.size());
  snap.cursor_style = 0;  // bar
  snap.cursor_visible = running_.load();
  snap.cursor_blinking = true;
  return snap;
}

std::string SshTerminalSession::ExtractSelection(int start_row, int start_col,
                                                 int end_row,
                                                 int end_col) const {
  const auto snap = SnapshotViewport();
  if (snap.plain_rows.empty()) return "";
  if (start_row > end_row || (start_row == end_row && start_col > end_col)) {
    std::swap(start_row, end_row);
    std::swap(start_col, end_col);
  }
  start_row = std::clamp(start_row, 0, static_cast<int>(snap.plain_rows.size()) - 1);
  end_row = std::clamp(end_row, 0, static_cast<int>(snap.plain_rows.size()) - 1);
  std::string out;
  for (int r = start_row; r <= end_row; ++r) {
    const std::string& line = snap.plain_rows[r];
    // Extract UTF-8 codepoints in [c0, c1]
    const int c0 = (r == start_row) ? std::max(0, start_col) : 0;
    const int c1 = (r == end_row) ? std::max(0, end_col) : snap.cols;
    int col = 0;
    size_t idx = 0;
    std::string seg;
    while (idx < line.size() && col <= c1) {
      const unsigned char b = static_cast<unsigned char>(line[idx]);
      size_t step = 1;
      if ((b & 0xE0) == 0xC0) step = 2;
      else if ((b & 0xF0) == 0xE0) step = 3;
      else if ((b & 0xF8) == 0xF0) step = 4;
      if (idx + step > line.size()) step = line.size() - idx;
      if (col >= c0) {
        seg.append(line, idx, step);
      }
      idx += step;
      ++col;
    }
    if (r > start_row) out.push_back('\n');
    out += seg;
  }
  return out;
}

std::string SshTerminalSession::ScreenText(int max_lines) const {
  std::lock_guard lock(mutex_);
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
  if (use_ghostty_vt_ && ghostty_formatter_) {
    uint8_t* buf = nullptr;
    size_t len = 0;
    if (ghostty_formatter_format_alloc(
            static_cast<GhosttyFormatter>(ghostty_formatter_), nullptr, &buf,
            &len) == GHOSTTY_SUCCESS) {
      std::string rendered;
      if (buf && len > 0) {
        rendered.assign(reinterpret_cast<const char*>(buf), len);
      }
      ghostty_free(nullptr, buf, len);
      if (!rendered.empty()) {
        // Cap to the last max_lines lines if scrollback is large.
        const int limit = std::clamp(max_lines, 50, 2000);
        int lines = 0;
        size_t pos = rendered.size();
        while (pos > 0) {
          --pos;
          if (rendered[pos] == '\n') {
            if (++lines >= limit) {
              return rendered.substr(pos + 1);
            }
          }
        }
        return rendered;
      }
    }
  }
#endif
  const size_t limit = static_cast<size_t>(std::clamp(max_lines, 50, 2000));
  const size_t start = history_.size() > limit ? history_.size() - limit : 0;
  std::string out;
  out.reserve((history_.size() - start) * 64 + current_line_.size() + 16);
  for (size_t i = start; i < history_.size(); ++i) {
    out += history_[i].text;
    out.push_back('\n');
  }
  if (!current_line_.empty()) {
    out += current_line_;
  }
  return out;
}

}  // namespace crossdesk
