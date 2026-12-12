#include "version_checker.h"

#include <nlohmann/json.hpp>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

bool ExpectEqual(const std::string& name, bool actual, bool expected) {
  if (actual == expected) {
    return true;
  }

  std::cerr << name << " mismatch\n"
            << "  expected: " << expected << "\n"
            << "  actual:   " << actual << "\n";
  return false;
}

}  // namespace

int main() {
  bool ok = true;

  ok &= ExpectEqual("new patch-before-date is newer",
                    crossdesk::IsNewerVersionWithMetadata(
                        "v1.3.5-20260529", "v1.3.5-1-20260529", "", -1),
                    true);
  ok &= ExpectEqual("larger patch wins regardless of date",
                    crossdesk::IsNewerVersionWithMetadata(
                        "v1.3.5-2-20260530", "v1.3.5-3-20260529", "", -1),
                    true);
  ok &= ExpectEqual("smaller patch loses regardless of date",
                    crossdesk::IsNewerVersionWithMetadata(
                        "v1.3.5-3-20260529", "v1.3.5-2-20260530", "", -1),
                    false);
  ok &= ExpectEqual("old date-before-patch remains supported",
                    crossdesk::IsNewerVersionWithMetadata(
                        "v1.3.5-20260529-1", "v1.3.5-20260529-2", "", -1),
                    true);
  ok &= ExpectEqual("metadata patch overrides date",
                    crossdesk::IsNewerVersionWithMetadata(
                        "v1.3.5-9-20260530", "v1.3.5", "2026-05-31", 10),
                    true);
  ok &= ExpectEqual("date alone does not update same version",
                    crossdesk::IsNewerVersionWithMetadata(
                        "v1.3.5-20260529", "v1.3.5-20260530", "", -1),
                    false);
  ok &= ExpectEqual("numeric version still wins",
                    crossdesk::IsNewerVersionWithMetadata(
                        "v1.3.5-9-20260529", "v1.3.6-1-20260529", "", -1),
                    true);

  const auto info =
      crossdesk::ParseVersionInfo({{"latest_version", "v1.3.5-20260529"},
                                   {"patch", "10"},
                                   {"releaseName", "Release"},
                                   {"releaseNotes", "Changes"},
                                   {"releaseDate", "2026-05-29"}});
  ok &= ExpectEqual("valid metadata is normalized and retained",
                    info && info->version == "1.3.5-20260529" &&
                        info->patch == 10 && info->release_name == "Release" &&
                        info->release_notes == "Changes" &&
                        info->release_date == "2026-05-29",
                    true);
  const auto legacy = crossdesk::ParseVersionInfo({{"version", "1.3.6"}});
  ok &= ExpectEqual("legacy version field is supported",
                    legacy && legacy->version == "1.3.6" && legacy->patch == -1,
                    true);
  for (const auto& json :
       std::vector<nlohmann::json>{nullptr,
                                   nlohmann::json::array(),
                                   nlohmann::json::object(),
                                   {{"version", false}},
                                   {{"version", ""}},
                                   {{"version", "unknown"}},
                                   {{"version", "1..2"}},
                                   {{"version", ".1.2"}},
                                   {{"version", "1.2."}},
                                   {{"version", "1.2-"}},
                                   {{"version", "999999999999999999999.2"}}}) {
    ok &= ExpectEqual("invalid response is a failed check: " + json.dump(),
                      crossdesk::ParseVersionInfo(json).has_value(), false);
  }
  const auto malformed_optional = crossdesk::ParseVersionInfo(
      {{"version", "1.3.5"},
       {"patch", std::numeric_limits<uint64_t>::max()},
       {"releaseName", nullptr},
       {"releaseNotes", 123}});
  ok &= ExpectEqual("bad optional metadata does not leak into later checks",
                    malformed_optional && malformed_optional->patch == -1 &&
                        malformed_optional->release_name.empty() &&
                        malformed_optional->release_notes.empty(),
                    true);
  ok &= ExpectEqual("plain comparison has no hidden metadata from prior checks",
                    crossdesk::IsNewerVersion("1.3.5", "1.3.5"), false);

  const auto release = crossdesk::ParseVersionInfoJSON(
      R"({"latest_version":"v1.5.3-20260928","patch":2})");
  ok &= ExpectEqual("shared release JSON parser",
                    release.has_value(), true);
  if (release) {
    for (const auto& version : {"1.5.3-2-20260927", "1.5.3-3-20260928", "1.6.0"}) {
      ok &= ExpectEqual(std::string("no remote update for ") + version,
                        crossdesk::AvailableAppUpdate(version, *release).has_value(),
                        false);
    }
    for (const auto& version : {"", " ", "unknown", "ios-native", "1..5", "1.5-"}) {
      ok &= ExpectEqual(std::string("unavailable peer version is legacy: ") + version,
                        !crossdesk::IsValidAppVersion(version) &&
                            crossdesk::AvailableAppUpdate(version, *release) == "1.5.3-2",
                        true);
    }
    for (const auto& version : {"1.5.2", "v1.5.3-20260928", "1.5.3-1-20260929",
                               "1.5.3-20260928-1"}) {
      ok &= ExpectEqual(std::string("remote update includes metadata patch for ") + version,
                        crossdesk::AvailableAppUpdate(version, *release) == "1.5.3-2",
                        true);
    }
  }
  ok &= ExpectEqual("legacy peer cannot supply a missing latest release label",
                    crossdesk::AvailableAppUpdate("", crossdesk::VersionInfo{}).has_value(),
                    false);
  for (const auto& response : {"", "not JSON", "{}", "[]",
                               R"({"version":null})", R"({"version":"unknown"})"}) {
    ok &= ExpectEqual("invalid release response gives no update",
                      crossdesk::ParseVersionInfoJSON(response).has_value(), false);
  }

  const auto mobile_manifest = R"({"latest_version":"99.0.0","patch":99,
    "downloads":{"ios-arm64":{"version":"0.0.2-20261002"},
                 "android-arm64":{"version":"1.6.0-2-20261002"}}})";
  ok &= ExpectEqual("iOS uses its own release", crossdesk::CheckPlatformAppUpdate(
      "0.0.1", mobile_manifest, "ios-arm64") == "0.0.2", true);
  ok &= ExpectEqual("Android uses its own release and inline patch",
      crossdesk::CheckPlatformAppUpdate("1.6.0", mobile_manifest, "android-arm64") == "1.6.0-2", true);
  for (const auto& version : {"1.6.0-2", "1.6.0-3", "1.7.0"}) {
    ok &= ExpectEqual("desktop patch cannot affect mobile comparison",
        crossdesk::CheckPlatformAppUpdate(version, mobile_manifest, "android-arm64") == "", true);
  }
  ok &= ExpectEqual("mobile build date does not count as update",
      crossdesk::CheckPlatformAppUpdate("0.0.2-20261001", mobile_manifest, "ios-arm64") == "", true);
  ok &= ExpectEqual("invalid installed version is a failed local check",
      crossdesk::CheckPlatformAppUpdate("", mobile_manifest, "ios-arm64").has_value(), false);
  for (const auto& response : {"not JSON", "[]", R"({"version":"99.0.0"})",
      R"({"downloads":[]})", R"({"downloads":{"ios-arm64":null}})",
      R"({"downloads":{"android-arm64":{"version":"99.0.0"}}})",
      R"({"downloads":{"ios-arm64":{"url":"https://example.com/app.zip"}}})",
      R"({"downloads":{"ios-arm64":{"version":"invalid"}}})"}) {
    ok &= ExpectEqual("missing mobile metadata never falls back to desktop",
        crossdesk::CheckPlatformAppUpdate("0.0.1", response, "ios-arm64").has_value(), false);
  }
  ok &= ExpectEqual("platform patch metadata follows desktop rules",
      crossdesk::CheckPlatformAppUpdate("1.6.0-2",
          R"({"downloads":{"android-arm64":{"version":"1.6.0","patch":3}}})",
          "android-arm64") == "1.6.0-3", true);

  // Fork branch version comparisons (-BOM-branch-X.Y)
  ok &= ExpectEqual("branch minor bump is newer",
                    crossdesk::IsNewerVersion("1.7.7-BOM-branch-0.3",
                                              "1.7.7-BOM-branch-0.4"),
                    true);
  ok &= ExpectEqual("branch double-digit minor bump is newer",
                    crossdesk::IsNewerVersion("1.7.7-BOM-branch-0.9",
                                              "1.7.7-BOM-branch-0.10"),
                    true);
  ok &= ExpectEqual("branch major bump is newer",
                    crossdesk::IsNewerVersion("1.7.7-BOM-branch-0.9",
                                              "1.7.7-BOM-branch-1.0"),
                    true);
  ok &= ExpectEqual("same branch version is not newer",
                    crossdesk::IsNewerVersion("1.7.7-BOM-branch-0.3",
                                              "v1.7.7-BOM-branch-0.3"),
                    false);
  ok &= ExpectEqual("older branch version is not newer",
                    crossdesk::IsNewerVersion("1.7.7-BOM-branch-0.4",
                                              "1.7.7-BOM-branch-0.3"),
                    false);
  ok &= ExpectEqual("branch version is newer than plain base version",
                    crossdesk::IsNewerVersion("1.7.7",
                                              "1.7.7-BOM-branch-0.1"),
                    true);
  ok &= ExpectEqual("higher base version beats higher branch suffix",
                    crossdesk::IsNewerVersion("1.7.7-BOM-branch-9.9",
                                              "1.7.8-BOM-branch-0.1"),
                    true);

  // GitHub release parsing & platform asset selection
  const nlohmann::json gh_release = {
      {"tag_name", "v1.7.7-BOM-branch-0.4"},
      {"name", "CrossDesk 1.7.7-BOM-branch-0.4"},
      {"body", "Fork release notes"},
      {"published_at", "2026-12-05T08:19:09Z"},
      {"draft", false},
      {"prerelease", false},
      {"html_url", "https://github.com/baardove/crossdesk_en/releases/tag/v1.7.7-BOM-branch-0.4"},
      {"assets", {
          {{"name", "crossdesk-macos-arm64-1.7.7-BOM-branch-0.4.pkg"},
           {"browser_download_url", "https://github.com/baardove/crossdesk_en/releases/download/v1.7.7-BOM-branch-0.4/crossdesk-macos-arm64-1.7.7-BOM-branch-0.4.pkg"}},
          {{"name", "crossdesk-win-x64-v1.7.7-BOM-branch-0.4.exe"},
           {"browser_download_url", "https://github.com/baardove/crossdesk_en/releases/download/v1.7.7-BOM-branch-0.4/crossdesk-win-x64-v1.7.7-BOM-branch-0.4.exe"}}
      }}
  };
  const auto parsed_mac =
      crossdesk::ParseGitHubReleaseInfo(gh_release, "macos-arm64");
  ok &= ExpectEqual(
      "GitHub release parses macOS arm64 pkg asset",
      parsed_mac && parsed_mac->version == "1.7.7-BOM-branch-0.4" &&
          parsed_mac->release_date == "2026-12-05" &&
          parsed_mac->release_notes == "Fork release notes" &&
          parsed_mac->download_url.find("crossdesk-macos-arm64-1.7.7-BOM-branch-0.4.pkg") !=
              std::string::npos,
      true);
  auto windows_release = gh_release;
  for (const std::string name : {"crossdesk-win-x64-portable-1.zip",
                                 "crossdesk-win-x86-portable-1.zip",
                                 "crossdesk-win-x86-1.exe"}) {
    windows_release["assets"].push_back({{"name", name},
        {"browser_download_url", "https://github.com/baardove/crossdesk_en/releases/download/v1/" + name}});
  }
  for (const std::string platform : {"x86", "x64", "x86-portable", "x64-portable"}) {
    const auto parsed = crossdesk::ParseGitHubReleaseInfo(windows_release, "windows-" + platform);
    ok &= ExpectEqual("GitHub release selects matching Windows edition " + platform,
        parsed && parsed->download_url.find("crossdesk-win-" + platform + "-") != std::string::npos, true);
  }
  ok &= ExpectEqual("invalid proxy never falls back to a direct update check",
      std::holds_alternative<crossdesk::UpdateCheckError>(
          crossdesk::CheckUpdateViaProxy({"", "", "", false})), true);
  const auto parsed_linux =
      crossdesk::ParseGitHubReleaseInfo(gh_release, "linux-amd64");
  ok &= ExpectEqual(
      "GitHub release falls back to html_url when platform asset missing",
      parsed_linux &&
          parsed_linux->download_url ==
              "https://github.com/baardove/crossdesk_en/releases/tag/v1.7.7-BOM-branch-0.4",
      true);
  const nlohmann::json gh_list = {
      {{"tag_name", "v1.7.7-BOM-branch-0.5"}, {"draft", true}},
      {{"tag_name", "v1.7.7-BOM-branch-0.4"}, {"draft", false}, {"prerelease", true},
       {"html_url", "https://github.com/baardove/crossdesk_en/releases/tag/v1.7.7-BOM-branch-0.4"}}
  };
  const auto parsed_list =
      crossdesk::ParseGitHubReleaseList(gh_list, "macos-arm64");
  ok &= ExpectEqual(
      "GitHub release list skips draft and falls back to prerelease",
      parsed_list && parsed_list->version == "1.7.7-BOM-branch-0.4", true);

  const auto mixed_list = nlohmann::json::array({
      {{"tag_name", "ios-v1.7.10"}},
      {{"tag_name", "latest"}},
      {{"tag_name", false}},
      {{"tag_name", "v1.7.10-BOM-branch-0.2"}, {"draft", "false"}},
      {{"tag_name", "v1.7.10-BOM-branch-0.2"}, {"prerelease", nullptr}},
      {{"tag_name", "v1.7.10-BOM-branch-0.2"}, {"prerelease", true}},
      gh_release,
  });
  for (size_t i = 0; i < 5; ++i) {
    ok &= ExpectEqual("non-desktop or malformed latest release is unusable",
        crossdesk::ParseGitHubReleaseInfo(mixed_list.at(i), "macos-arm64").has_value(),
        false);
  }
  const auto parsed_mixed = crossdesk::ParseGitHubReleaseList(mixed_list, "macos-arm64");
  ok &= ExpectEqual("mixed releases list prefers the valid stable desktop release",
      parsed_mixed && parsed_mac && parsed_mixed->version == parsed_mac->version &&
          parsed_mixed->download_url == parsed_mac->download_url,
      true);

  // Fork updates JSON feed parsing
  const nlohmann::json fork_feed = {
      {"schema", 1},
      {"updates", {
          {{"id", "fork-0.4"},
           {"version", "1.7.7-BOM-branch-0.4"},
           {"title", "Fork Update 0.4"},
           {"date", "2026-12-05"},
           {"body", "Added multi-gateway popup and fork updates tab."}}
      }}
  };
  const auto parsed_feed = crossdesk::ParseForkUpdates(fork_feed);
  ok &= ExpectEqual("fork updates feed parses cleanly",
                    parsed_feed && parsed_feed->size() == 1 &&
                        (*parsed_feed)[0].id == "fork-0.4" &&
                        (*parsed_feed)[0].title == "Fork Update 0.4",
                    true);

  return ok ? 0 : 1;
}
