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
  const uint16_t safe_rows = static_cast<uint16_t>(std::clamp(rows, 10, 100));
  GhosttyTerminal term = nullptr;
  if (ghostty_terminal_new(nullptr, &term, safe_cols, safe_rows) ==
          GHOSTTY_SUCCESS &&
      term != nullptr) {
    GhosttyFormatter fmt = nullptr;
    if (ghostty_formatter_terminal_new(nullptr, &fmt, term) ==
            GHOSTTY_SUCCESS &&
        fmt != nullptr) {
      bool trim = true;
      bool unwrap = false;
      ghostty_formatter_set(fmt, GHOSTTY_FORMATTER_OPT_TRIM, &trim);
      ghostty_formatter_set(fmt, GHOSTTY_FORMATTER_OPT_UNWRAP, &unwrap);
      ghostty_terminal_ = term;
      ghostty_formatter_ = fmt;
    } else {
      ghostty_terminal_free(term);
    }
  }
#else
  (void)cols;
  (void)rows;
#endif
}

void SshTerminalSession::FreeGhosttyVtLocked() {
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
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

bool SshTerminalSession::SendControl(const std::string& control) {
  if (control == "ctrl_c") return WriteInput("\x03", false);
  if (control == "ctrl_d") return WriteInput("\x04", false);
  if (control == "ctrl_l") return WriteInput("\x0c", false);
  if (control == "tab") return WriteInput("\t", false);
  return false;
}

void SshTerminalSession::Resize(int cols, int rows) {
  {
    std::lock_guard lock(mutex_);
    last_cols_ = std::clamp(cols, 40, 240);
    last_rows_ = std::clamp(rows, 10, 100);
#if defined(CROSSDESK_HAS_LIBGHOSTTY_VT) && CROSSDESK_HAS_LIBGHOSTTY_VT
    if (ghostty_terminal_) {
      ghostty_terminal_resize(static_cast<GhosttyTerminal>(ghostty_terminal_),
                              static_cast<uint16_t>(last_cols_),
                              static_cast<uint16_t>(last_rows_), 8, 16);
    }
#endif
  }
#ifndef _WIN32
  if (master_fd_ < 0) return;
  struct winsize ws{};
  ws.ws_col = static_cast<unsigned short>(std::clamp(cols, 40, 240));
  ws.ws_row = static_cast<unsigned short>(std::clamp(rows, 10, 100));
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
        std::lock_guard lock(mutex_);
        AppendBytesLocked(buf.data(), static_cast<size_t>(n));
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
  {
    std::lock_guard lock(mutex_);
    if (!current_line_.empty()) {
      PushLineLocked(std::move(current_line_));
      current_line_.clear();
    }
    PushLineLocked("[CrossDesk SSH] Session ended.");
  }
  revision_.fetch_add(1);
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
