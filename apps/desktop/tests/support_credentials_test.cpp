#include "support_credentials.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#ifdef __APPLE__
#include <sys/acl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

using crossdesk::ResolveSupportQueueCredentials;

void Require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

#ifdef __APPLE__
void TestInstalledToken() {
  char temporary_home[] = "/tmp/crossdesk-credentials.XXXXXX";
  Require(mkdtemp(temporary_home) != nullptr, "could not create test home");
  struct TestHome {
    std::filesystem::path path;
    ~TestHome() {
      std::error_code error;
      std::filesystem::remove_all(path, error);
    }
  } home{temporary_home};
  Require(setenv("HOME", temporary_home, 1) == 0, "could not set test home");
  const auto support = home.path / ".config" / "crossdesk-support";
  std::filesystem::create_directories(support);
  const auto token_file = support / "technician-token.txt";
  const std::string token(64, 'a');
  const std::string url = "https://crossdesk.45webs.com/support";
  auto write = [&](const std::string& content, mode_t mode) {
    std::ofstream(token_file) << content;
    Require(chmod(token_file.c_str(), mode) == 0, "could not set token file mode");
  };
  Require(ResolveSupportQueueCredentials("", "").first.empty(), "missing file accepted");
  write(token + "\n", 0600);
  Require(ResolveSupportQueueCredentials("", "") == std::pair{url, token},
          "valid installed token rejected");
  Require(ResolveSupportQueueCredentials("https://other.example", "").first.empty(),
          "installed token used for an explicit URL");
  const acl_t acl = acl_from_text("!#acl 1\ngroup:ABCDEFAB-CDEF-ABCD-EFAB-CDEF0000000C:everyone:12:allow:read\n");
  Require(acl != nullptr, "could not create test ACL");
  const auto acl_result = acl_set_file(token_file.c_str(), ACL_TYPE_EXTENDED, acl);
  acl_free(acl);
  Require(acl_result == 0, "could not write test ACL");
  Require(ResolveSupportQueueCredentials("", "").first.empty(), "ACL token accepted");
  Require(std::filesystem::remove(token_file), "could not remove test token with ACL");
  write(token, 0640);
  Require(ResolveSupportQueueCredentials("", "").first.empty(), "group-readable token accepted");
  write(token + "\n\n", 0600);
  Require(ResolveSupportQueueCredentials("", "").first.empty(), "oversized file accepted");
  write(std::string(64, 'z'), 0600);
  Require(ResolveSupportQueueCredentials("", "").first.empty(), "nonhex token accepted");
  write(token, 0600);
  const auto real_file = support / "target";
  std::filesystem::rename(token_file, real_file);
  std::filesystem::create_symlink(real_file, token_file);
  Require(ResolveSupportQueueCredentials("", "").first.empty(), "symlink accepted");
  std::filesystem::remove(token_file);
  Require(mkfifo(token_file.c_str(), 0600) == 0, "could not create test FIFO");
  Require(ResolveSupportQueueCredentials("", "").first.empty(), "FIFO accepted");
}
#endif

}  // namespace

int main() {
  try {
    const std::string url = "https://queue.example/support/";
    const std::string token = "synthetic-token";
    Require(ResolveSupportQueueCredentials(url, token) == std::pair{url, token},
            "explicit configuration changed");
    Require(ResolveSupportQueueCredentials("http://127.0.0.1:9090", token).second == token,
            "loopback configuration rejected");
    Require(ResolveSupportQueueCredentials("http://outside.example", token).first.empty(),
            "cleartext remote configuration accepted");
    Require(ResolveSupportQueueCredentials(" http://127.0.0.1", token).first.empty(),
            "URL with whitespace accepted");
    Require(ResolveSupportQueueCredentials(url, "bad\ntoken").first.empty(),
            "token with control character accepted");
    Require(ResolveSupportQueueCredentials("", token).first.empty(),
            "partial configuration accepted");
#ifdef __APPLE__
    TestInstalledToken();
#endif
    return 0;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
