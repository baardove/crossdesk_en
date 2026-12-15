#include "support_credentials.h"

#include <algorithm>

#include "support_mode.h"

#ifdef __APPLE__
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <pwd.h>
#include <sys/acl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace crossdesk {
namespace {

#ifdef __APPLE__
constexpr char kInstalledQueueUrl[] = "https://crossdesk.45webs.com/support";

class FileDescriptor {
 public:
  explicit FileDescriptor(int fd) : fd_(fd) {}
  ~FileDescriptor() {
    if (fd_ >= 0) close(fd_);
  }
  FileDescriptor(const FileDescriptor&) = delete;
  FileDescriptor& operator=(const FileDescriptor&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

std::string HomeDirectory(uid_t uid) {
  const char* home = std::getenv("HOME");
  if (home && *home) return home;

  passwd account{};
  passwd* result = nullptr;
  std::array<char, 16384> buffer{};
  if (getpwuid_r(uid, &account, buffer.data(), buffer.size(), &result) != 0 ||
      !result || !account.pw_dir) {
    return {};
  }
  return account.pw_dir;
}

bool IsOwnedDirectory(int fd, uid_t uid) {
  struct stat info{};
  return fstat(fd, &info) == 0 && S_ISDIR(info.st_mode) &&
         info.st_uid == uid && (info.st_mode & 0022) == 0;
}

std::string ReadInstalledToken() {
  const auto uid = geteuid();
  auto home_path = HomeDirectory(uid);
  while (home_path.size() > 1 && home_path.back() == '/') home_path.pop_back();
  if (home_path.empty() || home_path.front() != '/') return {};

  constexpr int kDirectoryFlags = O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW;
  const FileDescriptor home(open(home_path.c_str(), kDirectoryFlags));
  if (!IsOwnedDirectory(home.get(), uid)) return {};
  const FileDescriptor config(openat(home.get(), ".config", kDirectoryFlags));
  if (!IsOwnedDirectory(config.get(), uid)) return {};
  const FileDescriptor support(openat(config.get(), "crossdesk-support", kDirectoryFlags));
  if (!IsOwnedDirectory(support.get(), uid)) return {};

  // Non-blocking open allows rejecting a FIFO before reading.
  const FileDescriptor token(openat(support.get(), "technician-token.txt",
                                    O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
  struct stat info{};
  if (fstat(token.get(), &info) != 0 || !S_ISREG(info.st_mode) ||
      info.st_uid != uid || (info.st_mode & 07777) != 0600 ||
      info.st_nlink != 1 || (info.st_size != 64 && info.st_size != 65)) {
    return {};
  }

  // POSIX mode 0600 does not rule out another user being granted access by an ACL.
  if (acl_t acl = acl_get_fd_np(token.get(), ACL_TYPE_EXTENDED)) {
    acl_free(acl);
    return {};
  }
  if (errno != ENOENT) return {};

  std::array<char, 66> buffer{};
  size_t used = 0;
  while (used < buffer.size()) {
    const auto count = read(token.get(), buffer.data() + used, buffer.size() - used);
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) return {};
    if (count == 0) break;
    used += static_cast<size_t>(count);
  }
  if (used == 65 && buffer[64] == '\n') --used;
  if (used != 64 || !std::all_of(buffer.begin(), buffer.begin() + used, [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
               (ch >= 'A' && ch <= 'F');
      })) {
    return {};
  }
  return std::string(buffer.data(), used);
}
#endif

}  // namespace

std::pair<std::string, std::string> ResolveSupportQueueCredentials(
    const std::string& url, const std::string& token) {
  if (!url.empty() || !token.empty()) {
    std::string origin;
    std::string path;
    if ((!url.starts_with("https://") && !url.starts_with("http://")) ||
        !std::all_of(url.begin(), url.end(), [](unsigned char ch) {
          return ch > 0x20 && ch < 0x7f;
        }) ||
        token.empty() || !std::all_of(token.begin(), token.end(), [](unsigned char ch) {
          return ch > 0x20 && ch < 0x7f;
        }) ||
        !SplitCallHomeUrl(url, origin, path)) {
      return {};
    }
    return {url, token};
  }
#ifdef __APPLE__
  auto installed_token = ReadInstalledToken();
  if (!installed_token.empty()) return {kInstalledQueueUrl, std::move(installed_token)};
#endif
  return {};
}

}  // namespace crossdesk
