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
    CHECK(snap.error == MiniRtcJoinFailureKindRemoteUnavailable);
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
    CHECK(snap.error == MiniRtcJoinFailureKindNoSuchTransmission);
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

void TestApprovalRequiresAnExplicitBooleanCapabilityAndCanOnlyBeConsumedOnce() {
  crossdesk::ConnectionAuthState auth;
  nlohmann::json reply{{"type", "user_join_transmission"}, {"status", "failed"},
                       {"error_code", "PASSWORD_REQUIRED"}};
  CHECK(auth.BeginHandshake());
  auth.Rejected(reply);
  CHECK(!auth.ConsumeApproval());

  reply["approval_available"] = "true";
  auth.Rejected(reply);
  CHECK(!auth.Get().approval_available);

  reply["approval_available"] = true;
  reply["error_code"] = "AUTHENTICATION_FAILED";
  auth.Rejected(reply);
  CHECK(!auth.Get().approval_available);

  reply["error_code"] = "PASSWORD_REQUIRED";
  auth.Rejected(reply);
  CHECK(auth.Get().approval_available);
  CHECK(auth.ConsumeApproval());
  CHECK(!auth.Get().approval_available);
  CHECK(!auth.ConsumeApproval());
}

void TestApprovalFailureShowsReasonAndRespectsRateLimit() {
  using Clock = crossdesk::ConnectionAuthState::Clock;
  const auto now = Clock::time_point{};
  crossdesk::ConnectionAuthState auth;
  CHECK(auth.BeginHandshake(now));
  auth.Rejected(nlohmann::json{{"error_code", "APPROVAL_DECLINED"}}, now);
  auto snap = auth.Get(now);
  CHECK(snap.approval_error != nullptr);
  CHECK(!snap.password_required);
  CHECK(!snap.approval_available);

  auth.Rejected(nlohmann::json{{"error_code", "APPROVAL_RATE_LIMITED"}, {"retry_after", 5}}, now);
  snap = auth.Get(now);
  CHECK(snap.approval_error != nullptr);
  CHECK(snap.retry_after == 5);
  CHECK(!auth.BeginHandshake(now));
  CHECK(auth.BeginHandshake(now + std::chrono::seconds(5)));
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
  TestApprovalRequiresAnExplicitBooleanCapabilityAndCanOnlyBeConsumedOnce();
  TestApprovalFailureShowsReasonAndRespectsRateLimit();
  TestCompleteClearsValidationAndHandshake();
  std::cout << "All connection_auth_state_test checks passed.\n";
  return 0;
}
