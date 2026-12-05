#include <cstdlib>
#include <iostream>

#include "nlohmann/json.hpp"
#include "runtime/connection_auth_state.h"

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "CHECK FAILED (" << __FILE__ << ":" << __LINE__ << "): "    \
                << #cond << "\n";                                              \
      std::abort();                                                            \
    }                                                                          \
  } while (false)

namespace {

void TestHandshakePromptsForPasswordOnlyAfterReply() {
  crossdesk::ConnectionAuthState auth;
  CHECK(auth.BeginHandshake());
  auto snap = auth.Get();
  CHECK(snap.awaiting_handshake);
  CHECK(snap.validating);
  CHECK(!snap.password_required);
  CHECK(!snap.incorrect_password);

  auth.Rejected(nlohmann::json{{"type", "user_join_transmission"},
                               {"status", "failed"},
                               {"error_code", "PASSWORD_REQUIRED"}});
  snap = auth.Get();
  CHECK(!snap.awaiting_handshake);
  CHECK(!snap.validating);
  CHECK(snap.password_required);
  CHECK(!snap.incorrect_password);
}

void TestLegacyIncorrectPasswordDuringHandshakePromptsWithoutError() {
  crossdesk::ConnectionAuthState auth;
  CHECK(auth.BeginHandshake());

  auth.Rejected(nlohmann::json{{"type", "user_join_transmission"},
                               {"status", "failed"},
                               {"reason", "Incorrect password"}});
  const auto snap = auth.Get();
  CHECK(!snap.awaiting_handshake);
  CHECK(!snap.validating);
  CHECK(snap.password_required);
  CHECK(!snap.incorrect_password);
}

void TestUnreachableDuringHandshakeDoesNotPromptForPassword() {
  {
    crossdesk::ConnectionAuthState auth;
    CHECK(auth.BeginHandshake());
    auth.Rejected(nlohmann::json{{"type", "user_join_transmission"},
                                 {"status", "failed"},
                                 {"error_code", "REMOTE_UNAVAILABLE"}});
    const auto snap = auth.Get();
    CHECK(!snap.awaiting_handshake);
    CHECK(!snap.validating);
    CHECK(!snap.password_required);
    CHECK(snap.error == MiniRtcJoinFailureKind::RemoteUnavailable);
  }
  {
    crossdesk::ConnectionAuthState auth;
    CHECK(auth.BeginHandshake());
    auth.Rejected(nlohmann::json{{"type", "user_join_transmission"},
                                 {"status", "failed"},
                                 {"reason", "No such transmission id"}});
    const auto snap = auth.Get();
    CHECK(!snap.awaiting_handshake);
    CHECK(!snap.validating);
    CHECK(!snap.password_required);
    CHECK(snap.error == MiniRtcJoinFailureKind::NoSuchTransmission);
  }
}

void TestSubmittedPasswordFailureMarksIncorrectPassword() {
  crossdesk::ConnectionAuthState auth;
  CHECK(auth.Begin("123456"));
  auto snap = auth.Get();
  CHECK(!snap.awaiting_handshake);
  CHECK(snap.validating);
  CHECK(!snap.password_required);

  auth.Rejected(nlohmann::json{{"type", "user_join_transmission"},
                               {"status", "failed"},
                               {"error_code", "AUTHENTICATION_FAILED"}});
  snap = auth.Get();
  CHECK(!snap.validating);
  CHECK(snap.password_required);
  CHECK(snap.incorrect_password);
}

void TestCompleteClearsValidationAndHandshake() {
  crossdesk::ConnectionAuthState auth;
  CHECK(auth.BeginHandshake());
  auth.Complete();
  const auto snap = auth.Get();
  CHECK(!snap.validating);
  CHECK(!snap.awaiting_handshake);
}

}  // namespace

int main() {
  TestHandshakePromptsForPasswordOnlyAfterReply();
  TestLegacyIncorrectPasswordDuringHandshakePromptsWithoutError();
  TestUnreachableDuringHandshakeDoesNotPromptForPassword();
  TestSubmittedPasswordFailureMarksIncorrectPassword();
  TestCompleteClearsValidationAndHandshake();
  std::cout << "All connection_auth_state_test checks passed.\n";
  return 0;
}
