#include "credential_store.h"
#include "lan_identity.h"
#include "private_file.h"
#include "temporary_password.h"
#include "thumbnail.h"
#include "windows_unlock_credentials.h"

#include <openssl/evp.h>
#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using crossdesk::Thumbnail;
using crossdesk::TemporaryPassword;
namespace fs = std::filesystem;
using Json = nlohmann::json;

std::map<std::string, std::string> vault;
bool vault_locked = true;

struct Profile {
  fs::path directory = fs::temp_directory_path() / crossdesk::lan::RandomHex(12);
  ~Profile() {
    std::error_code error;
    fs::remove_all(directory, error);
  }
  std::array<unsigned char, 16> key{};
  std::array<unsigned char, 16> iv{};
};

bool Expect(bool condition, const char* message) {
  if (!condition) std::cerr << message << '\n';
  return condition;
}

std::string Hex(const unsigned char* bytes, size_t count) {
  std::string hex;
  for (size_t i = 0; i < count; ++i) {
    constexpr char digits[] = "0123456789abcdef";
    hex += digits[bytes[i] >> 4];
    hex += digits[bytes[i] & 15];
  }
  return hex;
}

std::string EncryptFixture(const std::string& password, const unsigned char* key,
                           const unsigned char* iv, const EVP_CIPHER* algorithm,
                           const std::string& binding = {}) {
  const bool gcm = EVP_CIPHER_get_mode(algorithm) == EVP_CIPH_GCM_MODE;
  // Synthetic fixtures use a fixed nonce for reproducible test input.
  const unsigned char nonce[12] = {1, 2, 3};
  unsigned char data[32] = {}, tag[16] = {};
  std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> cipher(
      EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
  int written = 0, final = 0;
  if (!cipher || !EVP_EncryptInit_ex(cipher.get(), algorithm, nullptr, key, gcm ? nonce : iv) ||
      (!binding.empty() && !EVP_EncryptUpdate(cipher.get(), nullptr, &written,
          reinterpret_cast<const unsigned char*>(binding.data()), binding.size())) ||
      !EVP_EncryptUpdate(cipher.get(), data, &written,
                         reinterpret_cast<const unsigned char*>(password.data()), password.size()) ||
      !EVP_EncryptFinal_ex(cipher.get(), data + written, &final))
    throw std::runtime_error("Cannot generate credential fixture");
  if (!gcm) return Hex(data, written + final);
  if (!EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_GET_TAG, sizeof(tag), tag))
    throw std::runtime_error("Cannot generate credential fixture tag");
  return "gcm1:" + Hex(nonce, sizeof(nonce)) + ":" + Hex(data, written + final) +
         ":" + Hex(tag, sizeof(tag));
}

std::string EncryptFixture(const Profile& profile, const std::string& password, bool gcm) {
  return EncryptFixture(password, profile.key.data(), profile.iv.data(),
                        gcm ? EVP_aes_128_gcm() : EVP_aes_128_cbc());
}

Json Read(const fs::path& path) {
  return Json::parse(std::ifstream(path));
}

void Write(const fs::path& path, const Json& value) {
  std::ofstream(path) << value.dump();
}

Json GatewayFixture(const std::string& password, const std::string& host) {
  return {{"version", 3}, {"remote_id", "123456789"}, {"host_name", "Original host"},
          {"gateway", {{"host", host}, {"port", 9099}, {"self_hosted", true}}},
          {"password", password}};
}
}  // namespace

namespace crossdesk::credential_store {
bool Load(Purpose, const std::string& target, Secret& result, bool* missing) {
  if (vault_locked) return false;
  const auto found = vault.find(target);
  if (missing) *missing = found == vault.end();
  if (found == vault.end()) return false;
  result.text = found->second;
  return true;
}

bool Save(Purpose, const std::string& target, const Secret& value) {
  if (vault_locked) return false;
  vault[target] = value.text;
  return true;
}

bool Remove(Purpose, const std::string& target) {
  if (vault_locked) return false;
  vault.erase(target);
  return true;
}

#ifdef __APPLE__
bool PrepareMacKeychain(const std::string&, const std::vector<std::string>&) {
  return !vault_locked;
}
#endif
}  // namespace crossdesk::credential_store

namespace crossdesk::unlock {
bool ForgetPassword(const std::string&) { return !vault_locked; }
}  // namespace crossdesk::unlock

int main() {
  using Origin = Thumbnail::ConnectionOrigin;
  const std::string public_id = "123456789";
  Profile profile;
  const auto first = profile.directory / "first" / "thumbnails";
  const auto second = profile.directory / "second" / "thumbnails";
  Thumbnail history(first.string(), profile.key.data(), profile.iv.data());
  Thumbnail other(second.string(), profile.key.data(), profile.iv.data());
  const auto first_record = first / (public_id + ".json");
  const auto second_record = second / (public_id + ".json");
  Write(first_record, GatewayFixture(EncryptFixture(profile, "AbC123", true), "first.test"));
  Write(second_record, GatewayFixture(EncryptFixture(profile, "ZyX987", false), "second.test"));

  bool ok = Expect(history.LoadConnectionPassword(public_id, Origin::Background) == "AbC123" &&
                       Read(first_record).at("version") == 3 && vault.empty(),
                   "A locked vault must preserve the authenticated legacy record for retry");
  vault_locked = false;
  ok &= Expect(history.LoadConnectionPassword(public_id, Origin::Foreground) == "AbC123" &&
                   other.LoadConnectionPassword(public_id, Origin::Foreground) == "ZyX987" &&
                   history.LoadConnectionPassword(public_id, Origin::Foreground) == "AbC123" &&
                   Read(first_record).at("version") == 4 && !Read(first_record).contains("password") &&
                   Read(first_record).at("gateway").at("host") == "first.test" && vault.size() == 2,
               "GCM and CBC must migrate with gateway-scoped credentials and metadata");

  const std::string misplaced_id = "987654321";
  auto misplaced = GatewayFixture(EncryptFixture(profile, "AbC987", true), "second.test");
  misplaced["remote_id"] = misplaced_id;
  Write(first / (misplaced_id + ".json"), misplaced);
  const Thumbnail::GatewayTarget destination{"second.test", 9099, true};
  vault_locked = true;
  ok &= Expect(!history.MoveCloudRecord(misplaced_id, destination, other) &&
                   fs::exists(first / (misplaced_id + ".json")) &&
                   !fs::exists(second / (misplaced_id + ".json")),
               "An unavailable vault must leave a misfiled legacy record retryable");
  vault_locked = false;
  ok &= Expect(history.MoveCloudRecord(misplaced_id, destination, other) &&
                   !fs::exists(first / (misplaced_id + ".json")) &&
                   other.LoadConnectionPassword(misplaced_id, Origin::Foreground) == "AbC987",
               "Moving history to its recorded gateway must verify the new credential before removal");

  const std::string pin(64, 'a');
  const std::string hostname = "remote.test";
  const unsigned port = 9099;
  const auto direct_id = Thumbnail::LanRecordId(hostname, port);
  const auto direct_record = first / (direct_id + ".json");
  Write(direct_record, {{"version", 3}, {"remote_id", direct_id}, {"kind", "lan_direct"},
      {"lan", {{"address", hostname}, {"port", port}}},
      {"domain_credential", {{"version", 1}, {"target", direct_id}, {"spki_sha256", pin},
                              {"password", EncryptFixture(profile, "ABC123", true)}}}});
  ok &= Expect(history.LoadConnectionPassword(direct_id, Origin::Foreground, std::string(64, 'b')).empty() &&
                   history.LoadConnectionPassword(direct_id, Origin::Foreground, pin) == "ABC123" &&
                   Read(direct_record).at("spki_sha256") == pin,
               "A migrated DNS password must remain bound to the approved TLS fingerprint");

  const std::string longer_id = "111222333";
  auto longer = GatewayFixture(EncryptFixture(profile, "ABCD2345", true), "first.test");
  longer["remote_id"] = longer_id;
  Write(first / (longer_id + ".json"), longer);
  std::vector<std::pair<std::string, Thumbnail::RecentConnection>> rows;
  history.LoadThumbnail(rows);
  bool found = false;
  for (const auto& [id, row] : rows) {
    if (id == longer_id)
      found = !row.remember_password && row.gateway.host == "first.test";
  }
  ok &= Expect(found && history.LoadConnectionPassword(longer_id, Origin::Foreground).empty() &&
                   Read(first / (longer_id + ".json")).at("version") == 3 &&
                   !crossdesk::lan::ValidPassword("ABCD2345") &&
                   TemporaryPassword::Normalize("abcd-2345") == "ABCD2345",
               "A longer legacy credential matching the invitation alphabet must not be autofilled");

  TemporaryPassword invitation;
  invitation.id = "test-invitation";
  invitation.expires = TemporaryPassword::Clock::now() + std::chrono::minutes(1);
  invitation.wall_expires = TemporaryPassword::WallClock::now() + std::chrono::minutes(1);
  ok &= Expect(invitation.Remaining() > 0 && TemporaryPassword::ValidUses(1) &&
                   !TemporaryPassword::ValidUses(0),
               "An active invitation can have a single remaining use");
  invitation.wall_expires = TemporaryPassword::WallClock::now() - std::chrono::seconds(1);
  ok &= Expect(invitation.Remaining() == 0, "The wall-clock deadline must also expire an invitation");
  invitation.wall_expires = TemporaryPassword::WallClock::now() + std::chrono::minutes(1);
  invitation.id.clear();
  ok &= Expect(invitation.Remaining() == 0, "A revoked invitation must have no remaining lifetime");

  const auto revision = history.PasswordRevision(public_id);
  const auto generation = history.RecordGeneration(public_id);
  ok &= Expect(history.SaveToThumbnail(nullptr, 0, 0, public_id, "New name", "",
                                        crossdesk::HostPlatform::Unknown, nullptr,
                                        generation, revision, true) == 0 &&
                   history.LoadConnectionPassword(public_id, Origin::Foreground) == "AbC123",
               "An invitation connection must preserve an existing permanent credential");
  ok &= Expect(history.EditConnectionPassword(public_id, "ABC456") == Thumbnail::PasswordEditResult::Saved &&
                   history.SaveToThumbnail(nullptr, 0, 0, public_id, "Later name", "AbC123",
                                           crossdesk::HostPlatform::Unknown, nullptr,
                                           generation, revision) == 0 &&
                   history.LoadConnectionPassword(public_id, Origin::Foreground) == "ABC456",
               "An older open session must not overwrite an edited password");
  const auto identity_path = profile.directory / "host";
  crossdesk::lan::Identity host(identity_path);
  host.Load();
  const auto host_id = host.id();
  host.SetPassword("Pre678", crossdesk::lan::Identity::RegisterPassword("Pre678"));
  auto host_record = Read(identity_path / "identity.json");
  const auto key = crossdesk::private_file::Read(identity_path / "password-key");
  const auto encrypted = EncryptFixture("AbC23456", reinterpret_cast<const unsigned char*>(key.data()),
      nullptr, EVP_aes_256_gcm(),
      "crossdesk.lan.password.v1:" + host_id + ":" + host.verifier().dump());
  const auto separator = encrypted.find(':', 30);
  host_record["password"]["nonce"] = encrypted.substr(5, 24);
  host_record["password"]["data"] = encrypted.substr(30, separator - 30);
  host_record["password"]["tag"] = encrypted.substr(separator + 1);
  crossdesk::private_file::Write(identity_path / "identity.json", host_record.dump());
  host.Load();
  ok &= Expect(host.ReadPassword() == "AbC23456" &&
                   !crossdesk::lan::Identity::VerifyPassword(host.verifier(), "AbC23456"),
               "An authenticated longer host password must load for recovery without authenticating");
  auto [replacement, verifier] = crossdesk::lan::Identity::GeneratePassword();
  host.SetPassword(replacement, verifier);
  host.Load();
  ok &= Expect(host.id() == host_id && host.ReadPassword() == replacement &&
                   crossdesk::lan::Identity::VerifyPassword(host.verifier(), replacement),
               "Rotating an unsupported host password must preserve the identity");
  return ok ? 0 : 1;
}
