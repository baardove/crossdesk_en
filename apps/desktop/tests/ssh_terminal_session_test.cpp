#include <cstdlib>
#include <iostream>
#include <string>

#include "features/settings/ssh_terminal_session.h"

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "CHECK FAILED (" << __FILE__ << ":" << __LINE__ << "): "    \
                << #cond << "\n";                                              \
      std::abort();                                                            \
    }                                                                          \
  } while (false)

namespace {

void ExpectControl(const std::string& input,
                   const std::string& expected_bytes,
                   const std::string& expected_name = "") {
  std::string canonical;
  const std::string actual =
      crossdesk::SshTerminalSession::ResolveControlSequence(input, &canonical);
  CHECK(actual == expected_bytes);
  if (!expected_name.empty()) {
    CHECK(canonical == expected_name);
  }
}

void TestCtrlLettersAndAliases() {
  for (char c = 'a'; c <= 'z'; ++c) {
    const std::string expected(1, static_cast<char>(c - 'a' + 1));
    const std::string name = std::string("ctrl_") + c;
    ExpectControl(name, expected, name);
    const std::string upper_plus =
        std::string("Ctrl+") + static_cast<char>(c - 'a' + 'A');
    ExpectControl(upper_plus, expected, name);
    const std::string caret =
        std::string("^") + static_cast<char>(c - 'a' + 'A');
    ExpectControl(caret, expected, name);
  }

  ExpectControl("sigint", "\x03", "ctrl_c");
  ExpectControl("interrupt", "\x03", "ctrl_c");
  ExpectControl("eof", "\x04", "ctrl_d");
  ExpectControl("sigtstp", "\x1a", "ctrl_z");
  ExpectControl("suspend", "\x1a", "ctrl_z");
  ExpectControl("sigquit", "\x1c", "ctrl_backslash");
  ExpectControl("ctrl_\\", "\x1c", "ctrl_backslash");
  ExpectControl("^\\", "\x1c", "ctrl_backslash");
  ExpectControl("ctrl-]", "\x1d", "ctrl_close_bracket");
  ExpectControl("^]", "\x1d", "ctrl_close_bracket");
  ExpectControl("ctrl_space", std::string(1, '\0'), "ctrl_space");
  ExpectControl("^@", std::string(1, '\0'), "ctrl_space");
}

void TestSpecialAndNavigationKeys() {
  ExpectControl("esc", "\x1b", "esc");
  ExpectControl("escape", "\x1b", "esc");
  ExpectControl("^[", "\x1b", "esc");
  ExpectControl("enter", "\r", "enter");
  ExpectControl("return", "\r", "enter");
  ExpectControl("tab", "\t", "tab");
  ExpectControl("shift_tab", "\x1b[Z", "shift_tab");
  ExpectControl("backspace", "\x7f", "backspace");
  ExpectControl("delete", "\x1b[3~", "delete");
  ExpectControl("up", "\x1b[A", "up");
  ExpectControl("down", "\x1b[B", "down");
  ExpectControl("right", "\x1b[C", "right");
  ExpectControl("left", "\x1b[D", "left");
  ExpectControl("home", "\x1b[H", "home");
  ExpectControl("end", "\x1b[F", "end");
  ExpectControl("page_up", "\x1b[5~", "page_up");
  ExpectControl("page_down", "\x1b[6~", "page_down");
  ExpectControl("f1", "\x1bOP", "f1");
  ExpectControl("f5", "\x1b[15~", "f5");
  ExpectControl("f12", "\x1b[24~", "f12");
  ExpectControl("alt_x", "\x1bx", "alt_x");
  ExpectControl("Alt+Q", "\x1bq", "alt_q");
}

void TestRejectsUnknownAndSessionIdle() {
  CHECK(crossdesk::SshTerminalSession::ResolveControlSequence("").empty());
  CHECK(crossdesk::SshTerminalSession::ResolveControlSequence("none").empty());
  CHECK(crossdesk::SshTerminalSession::ResolveControlSequence("ctrl_bogus").empty());
  CHECK(crossdesk::SshTerminalSession::ResolveControlSequence("not_a_key").empty());

  crossdesk::SshTerminalSession session;
  CHECK(!session.IsRunning());
  CHECK(session.IdleMs() == 0);
  CHECK(session.CurrentLine().empty());
  CHECK(!session.ContainsRecentOutputCaseInsensitive(0, "anything"));
}

}  // namespace

int main() {
  TestCtrlLettersAndAliases();
  TestSpecialAndNavigationKeys();
  TestRejectsUnknownAndSessionIdle();
  std::cout << "ssh_terminal_session_test passed\n";
  return 0;
}
