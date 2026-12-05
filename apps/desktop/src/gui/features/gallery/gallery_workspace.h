/*
 * @Author: DI JUNKUN
 * @Date: 2026-10-12
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _GALLERY_WORKSPACE_H_
#define _GALLERY_WORKSPACE_H_

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "gallery_storage.h"
#include "gallery_stream_settings.h"
#include "network/lan/lan_identity.h"
#include "thumbnail.h"

namespace crossdesk::gallery {
struct Member {
  std::string id;
  std::string group;
};

struct ConnectionMethod {
  std::string record_id;
  std::string kind;      // "lan_ipv4", "vpn", "ipv6", "gateway", "lan"
  std::string label;     // "LAN", "VPN", "IPv6", "Gateway", "Direct"
  std::string endpoint;  // "" for gateway, "host:port" for direct IP
  int priority = 40;     // lower = preferred
  bool handshaked = false;
};

struct DeviceProfile {
  std::string machine_id;
  std::string host_name;
  std::string preferred_record_id;
  std::string host_preferred_record_id;
  std::vector<ConnectionMethod> methods;
};

inline std::string LowerAscii(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (unsigned char c : value) {
    if (c >= 'A' && c <= 'Z')
      out.push_back(static_cast<char>(c - 'A' + 'a'));
    else
      out.push_back(static_cast<char>(c));
  }
  return out;
}

inline bool IsMeaningfulHostName(std::string_view name) {
  if (name.empty()) return false;
  const auto lower = LowerAscii(name);
  return lower != "unknown" && lower != "localhost" &&
         lower != "localhost.localdomain";
}

inline ConnectionMethod ClassifyConnectionMethod(const std::string &record_id,
                                                 const std::string &endpoint,
                                                 bool handshaked = false) {
  ConnectionMethod m;
  m.record_id = record_id;
  m.endpoint = endpoint;
  m.handshaked = handshaked;
  if (!Thumbnail::IsLanRecordId(record_id)) {
    m.kind = "gateway";
    m.label = "Gateway";
    m.endpoint.clear();
    m.priority = 40;
    return m;
  }
  std::string host;
  try {
    host = lan::ParseEndpoint(endpoint, 52888).first;
  } catch (...) {
    host = endpoint;
  }
  if (host.find(':') != std::string::npos) {
    const auto lower = LowerAscii(host);
    m.kind = "ipv6";
    if (lower.starts_with("fe80:")) {
      m.label = "IPv6 Local";
      m.priority = 50;
    } else {
      m.label = "IPv6";
      m.priority = 30;
    }
    return m;
  }
  unsigned a = 0, b = 0, c = 0, d = 0;
  if (std::sscanf(host.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) == 4 &&
      a <= 255 && b <= 255 && c <= 255 && d <= 255) {
    if (a == 10 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b <= 31)) {
      m.kind = "lan_ipv4";
      m.label = "LAN";
      m.priority = 10;
    } else if (a == 100 && b >= 64 && b <= 127) {
      m.kind = "vpn";
      m.label = "VPN";
      m.priority = 20;
    } else {
      m.kind = "lan";
      m.label = "Direct";
      m.priority = 25;
    }
    return m;
  }
  m.kind = "lan";
  m.label = host.ends_with(".local") ? "mDNS" : "Direct";
  m.priority = 15;
  return m;
}

// Layout contains no credentials and never reconnects devices when loaded.
struct Workspace {
  // Group assignments are shared by history and the wall. Wall enrollment is
  // independent, so assigning a group alone must never add a device to it.
  std::vector<Member> members;
  std::vector<std::string> groups;
  std::set<std::string> selected;
  int page = 0;
  int capacity = 6;
  StreamSettings stream_settings;
  // Persist dialable endpoints only. Passwords and fingerprints belong to history.
  std::map<std::string, std::string> lan_endpoints;
  // Unique remote device profiles with handshaked/known connection methods.
  std::vector<DeviceProfile> device_profiles;

  static std::string NormalizeId(const std::string &input) {
    std::string result;
    for (size_t i = 0; i < input.size();) {
      const auto ch = static_cast<unsigned char>(input[i]);
      if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
        ++i;
        continue;
      }
      if (i + 2 < input.size() && ch == 0xEF &&
          static_cast<unsigned char>(input[i + 1]) == 0xBC &&
          static_cast<unsigned char>(input[i + 2]) >= 0x90 &&
          static_cast<unsigned char>(input[i + 2]) <= 0x99) {
        result += char('0' + static_cast<unsigned char>(input[i + 2]) - 0x90);
        i += 3;
      } else if (input.compare(i, 3, "\xe3\x80\x80") == 0)
        i += 3;
      else
        result += input[i++];
    }
    return result;
  }
  static bool ValidId(const std::string &id) {
    return id.size() == 9 &&
           std::all_of(id.begin(), id.end(),
                       [](unsigned char c) { return c >= '0' && c <= '9'; });
  }
  std::string RegisterLanEndpoint(const std::string &input) {
    const auto [address, port] = lan::ParseEndpoint(input, 52888);
    auto id = Thumbnail::LanRecordId(address, port);
    lan_endpoints[id] = lan::FormatEndpoint(address, port);
    return id;
  }
  static bool ValidMemberId(const std::string &id) {
    return ValidId(id) || Thumbnail::IsLanRecordId(id);
  }
  bool Contains(const std::string &id) const {
    return wall_ids_.count(id) != 0;
  }
  bool IsFavorite(const std::string &id) const {
    return favorites_.count(id) != 0;
  }
  bool ToggleFavorite(const std::string &id) {
    if (!ValidMemberId(id)) return false;
    if (!favorites_.erase(id)) favorites_.insert(id);
    return true;
  }
  const std::set<std::string> &Favorites() const { return favorites_; }
  const DeviceProfile *FindProfileForRecord(const std::string &id) const {
    for (const auto &p : device_profiles) {
      for (const auto &m : p.methods) {
        if (m.record_id == id) return &p;
      }
    }
    return nullptr;
  }
  DeviceProfile *FindMutableProfileForRecord(const std::string &id) {
    for (auto &p : device_profiles) {
      for (const auto &m : p.methods) {
        if (m.record_id == id) return &p;
      }
    }
    return nullptr;
  }
  bool IsProfileFavorite(const std::string &id) const {
    if (IsFavorite(id)) return true;
    if (const auto *p = FindProfileForRecord(id)) {
      for (const auto &m : p->methods) {
        if (IsFavorite(m.record_id)) return true;
      }
    }
    return false;
  }
  bool ToggleProfileFavorite(const std::string &id) {
    if (!ValidMemberId(id)) return false;
    const bool currently_fav = IsProfileFavorite(id);
    if (const auto *p = FindProfileForRecord(id)) {
      for (const auto &m : p->methods) favorites_.erase(m.record_id);
      if (!currently_fav) {
        const std::string key =
            !p->preferred_record_id.empty() ? p->preferred_record_id : id;
        favorites_.insert(key);
      }
      return true;
    }
    return ToggleFavorite(id);
  }
  bool ProfileContainsWall(const std::string &id) const {
    if (Contains(id)) return true;
    if (const auto *p = FindProfileForRecord(id)) {
      for (const auto &m : p->methods) {
        if (Contains(m.record_id)) return true;
      }
    }
    return false;
  }
  std::string ResolveEndpointForMethod(const std::string &record_id) const {
    if (const auto it = lan_endpoints.find(record_id); it != lan_endpoints.end())
      return it->second;
    if (const auto *p = FindProfileForRecord(record_id)) {
      for (const auto &m : p->methods) {
        if (m.record_id == record_id && !m.endpoint.empty()) return m.endpoint;
      }
    }
    return {};
  }
  bool UpsertDeviceProfile(const std::string &machine_id,
                           const std::string &host_name,
                           const std::string &host_preferred_id,
                           const std::vector<ConnectionMethod> &discovered) {
    if (discovered.empty()) return false;
    const std::string lower_host =
        IsMeaningfulHostName(host_name) ? LowerAscii(host_name) : "";
    std::vector<size_t> matched_indices;
    for (size_t i = 0; i < device_profiles.size(); ++i) {
      const auto &p = device_profiles[i];
      bool match = false;
      if (!machine_id.empty() && !p.machine_id.empty() &&
          p.machine_id == machine_id) {
        match = true;
      }
      if (!match) {
        for (const auto &dm : discovered) {
          for (const auto &em : p.methods) {
            if (em.record_id == dm.record_id) {
              match = true;
              break;
            }
          }
          if (match) break;
        }
      }
      if (!match && !lower_host.empty() && IsMeaningfulHostName(p.host_name) &&
          LowerAscii(p.host_name) == lower_host) {
        // Only merge by hostname when authoritative machine IDs do not conflict.
        const bool incoming_fp = machine_id.starts_with("fp:");
        const bool existing_fp = p.machine_id.starts_with("fp:");
        if (machine_id.empty() || p.machine_id.empty() ||
            incoming_fp || existing_fp || p.machine_id == machine_id) {
          match = true;
        }
      }
      if (match) matched_indices.push_back(i);
    }

    auto method_exists = [](const std::vector<ConnectionMethod> &list,
                            const std::string &rid) {
      return std::any_of(list.begin(), list.end(), [&](const auto &m) {
        return m.record_id == rid;
      });
    };
    auto merge_method = [&](DeviceProfile &dst, const ConnectionMethod &src) {
      if (!ValidMemberId(src.record_id)) return false;
      if (Thumbnail::IsLanRecordId(src.record_id) && !src.endpoint.empty()) {
        lan_endpoints[src.record_id] = src.endpoint;
      }
      for (auto &existing : dst.methods) {
        if (existing.record_id == src.record_id) {
          bool changed = false;
          if (!src.endpoint.empty() && existing.endpoint != src.endpoint) {
            existing.endpoint = src.endpoint;
            changed = true;
          }
          if (!src.kind.empty() &&
              (existing.kind.empty() || src.handshaked)) {
            if (existing.kind != src.kind) {
              existing.kind = src.kind;
              changed = true;
            }
          }
          if (!src.label.empty() &&
              (existing.label.empty() || src.handshaked)) {
            if (existing.label != src.label) {
              existing.label = src.label;
              changed = true;
            }
          }
          if (src.handshaked && !existing.handshaked) {
            existing.handshaked = true;
            existing.priority = src.priority;
            changed = true;
          }
          return changed;
        }
      }
      dst.methods.push_back(src);
      return true;
    };

    bool dirty = false;
    DeviceProfile merged;
    if (!matched_indices.empty()) {
      merged = device_profiles[matched_indices.front()];
      for (size_t k = 1; k < matched_indices.size(); ++k) {
        dirty = true;
        const auto &other = device_profiles[matched_indices[k]];
        if (merged.machine_id.empty() && !other.machine_id.empty())
          merged.machine_id = other.machine_id;
        if (!IsMeaningfulHostName(merged.host_name) &&
            IsMeaningfulHostName(other.host_name))
          merged.host_name = other.host_name;
        if (merged.preferred_record_id.empty() &&
            !other.preferred_record_id.empty())
          merged.preferred_record_id = other.preferred_record_id;
        if (merged.host_preferred_record_id.empty() &&
            !other.host_preferred_record_id.empty())
          merged.host_preferred_record_id = other.host_preferred_record_id;
        for (const auto &om : other.methods) merge_method(merged, om);
      }
      for (size_t k = matched_indices.size(); k-- > 1;) {
        device_profiles.erase(device_profiles.begin() +
                              static_cast<std::ptrdiff_t>(matched_indices[k]));
      }
    } else {
      dirty = true;
    }

    const bool incoming_is_auth =
        !machine_id.empty() && !machine_id.starts_with("fp:");
    const bool merged_is_auth =
        !merged.machine_id.empty() && !merged.machine_id.starts_with("fp:");
    if (!machine_id.empty() && merged.machine_id != machine_id &&
        (incoming_is_auth || !merged_is_auth)) {
      merged.machine_id = machine_id;
      dirty = true;
    }
    if (IsMeaningfulHostName(host_name) && merged.host_name != host_name) {
      merged.host_name = host_name;
      dirty = true;
    }
    for (const auto &dm : discovered) {
      if (merge_method(merged, dm)) dirty = true;
    }
    std::stable_sort(merged.methods.begin(), merged.methods.end(),
                     [](const ConnectionMethod &a, const ConnectionMethod &b) {
                       if (a.priority != b.priority)
                         return a.priority < b.priority;
                       return a.record_id < b.record_id;
                     });
    if (!host_preferred_id.empty() &&
        method_exists(merged.methods, host_preferred_id) &&
        merged.host_preferred_record_id != host_preferred_id) {
      merged.host_preferred_record_id = host_preferred_id;
      dirty = true;
    }
    if (merged.preferred_record_id.empty() ||
        !method_exists(merged.methods, merged.preferred_record_id)) {
      if (!merged.host_preferred_record_id.empty() &&
          method_exists(merged.methods, merged.host_preferred_record_id)) {
        merged.preferred_record_id = merged.host_preferred_record_id;
      } else if (!merged.methods.empty()) {
        merged.preferred_record_id = merged.methods.front().record_id;
      }
      dirty = true;
    }
    if (merged.methods.empty()) return false;
    if (!matched_indices.empty()) {
      device_profiles[matched_indices.front()] = std::move(merged);
    } else {
      device_profiles.push_back(std::move(merged));
    }
    return dirty;
  }
  bool SelectPreferredMethod(const std::string &any_record_id,
                             const std::string &target_record_id) {
    auto *p = FindMutableProfileForRecord(any_record_id);
    if (!p) p = FindMutableProfileForRecord(target_record_id);
    if (!p) return false;
    const auto it = std::find_if(p->methods.begin(), p->methods.end(),
                                 [&](const ConnectionMethod &m) {
                                   return m.record_id == target_record_id;
                                 });
    if (it == p->methods.end()) return false;
    const std::string prev = p->preferred_record_id;
    p->preferred_record_id = target_record_id;
    if (Thumbnail::IsLanRecordId(target_record_id) && !it->endpoint.empty()) {
      lan_endpoints[target_record_id] = it->endpoint;
    }
    // Preserve wall enrollment, favorites, and groups across method switches.
    bool was_on_wall = Contains(prev) || Contains(any_record_id);
    bool was_fav = IsFavorite(prev) || IsFavorite(any_record_id);
    std::vector<std::string> prev_groups;
    for (const auto &m : members) {
      if ((m.id == prev || m.id == any_record_id) && !m.group.empty()) {
        prev_groups.push_back(m.group);
      }
    }
    if (was_on_wall && !Contains(target_record_id)) {
      Add(target_record_id);
    }
    if (!prev_groups.empty() && !HasAssignments(target_record_id)) {
      SetGroups(target_record_id, prev_groups);
    }
    if (was_fav) {
      for (const auto &m : p->methods) favorites_.erase(m.record_id);
      favorites_.insert(target_record_id);
    }
    return true;
  }
  bool Add(const std::string &id, const std::string &group = {}) {
    if (!ValidId(id) && !lan_endpoints.contains(id))
      return false;
    const bool joined = wall_ids_.insert(id).second;
    // A device grouped earlier in history joins at the end when explicitly
    // added, while retaining its existing group assignments.
    if (joined)
      std::stable_partition(members.begin(), members.end(),
                            [&](const auto &m) { return m.id != id; });
    if (group.empty() && HasAssignments(id))
      return joined;
    return AddAssignment(id, group) || joined;
  }
  std::vector<std::string> Ids(const std::string &group = {}) const {
    std::vector<std::string> ids;
    std::set<std::string> seen;
    for (const auto &m : members)
      if (wall_ids_.count(m.id) && (group.empty() || m.group == group) &&
          seen.insert(m.id).second)
        ids.push_back(m.id);
    return OrderIds(ids);
  }
  // Order is independent of membership, group assignments and live sessions.
  std::vector<std::string> OrderIds(const std::vector<std::string> &ids) const {
    if (device_order_.empty())
      return ids;
    std::set<std::string> remaining(ids.begin(), ids.end());
    std::vector<std::string> ordered;
    ordered.reserve(ids.size());
    for (const auto &id : device_order_)
      if (remaining.erase(id)) ordered.push_back(id);
    for (const auto &id : ids)
      if (remaining.erase(id)) ordered.push_back(id);
    return ordered;
  }
  bool SwapPositions(const std::string &source, const std::string &target,
                     const std::vector<std::string> &visible_ids) {
    if (source == target || !ValidMemberId(source) || !ValidMemberId(target) ||
        std::find(visible_ids.begin(), visible_ids.end(), source) == visible_ids.end() ||
        std::find(visible_ids.begin(), visible_ids.end(), target) == visible_ids.end())
      return false;
    auto ordered = device_order_;
    std::set<std::string> known(ordered.begin(), ordered.end());
    // Include hidden groups before applying a swap in a filtered view.
    for (const auto &id : Ids())
      if (known.insert(id).second) ordered.push_back(id);
    // Active-only devices can be arranged without enrolling them in the wall.
    for (const auto &id : visible_ids)
      if (ValidMemberId(id) && known.insert(id).second) ordered.push_back(id);
    std::iter_swap(std::find(ordered.begin(), ordered.end(), source),
                   std::find(ordered.begin(), ordered.end(), target));
    device_order_ = std::move(ordered);
    return true;
  }
  // History filtering uses group assignments, independently of wall enrollment.
  // nullopt means all devices; an empty name means no named group.
  bool MatchesGroup(const std::string &id,
                    const std::optional<std::string> &group) const {
    if (!group)
      return true;
    if (group->empty())
      return std::none_of(members.begin(), members.end(), [&](const auto &m) {
        return m.id == id && !m.group.empty();
      });
    return std::any_of(members.begin(), members.end(), [&](const auto &m) {
      return m.id == id && m.group == *group;
    });
  }
  size_t AddMany(const std::vector<std::string> &ids,
                 const std::string &group = {}) {
    size_t added = 0;
    for (const auto &id : ids) {
      // Without a target group, an existing membership already puts the device
      // on the wall. An explicit group may reuse that same device/session.
      if (group.empty() && wall_ids_.count(id))
        continue;
      if (Add(id, group))
        ++added;
    }
    return added;
  }
  // Both editors replace the same group assignments without changing wall
  // enrollment. Keep the position of devices already on the wall untouched.
  bool SetGroups(const std::string &id, const std::vector<std::string> &names) {
    if (!ValidMemberId(id))
      return false;
    std::vector<Member> replacements;
    std::set<std::string> seen;
    for (const auto &name : names)
      if (!name.empty() && seen.insert(name).second)
        replacements.push_back({id, name});
    if (replacements.empty())
      replacements.push_back({id, ""});
    std::vector<Member> updated;
    bool inserted = false;
    for (const auto &member : members) {
      if (member.id != id) {
        updated.push_back(member);
      } else if (!inserted) {
        updated.insert(updated.end(), replacements.begin(), replacements.end());
        inserted = true;
      }
    }
    if (!inserted)
      updated.insert(updated.end(), replacements.begin(), replacements.end());
    members = std::move(updated);
    for (const auto &member : replacements)
      if (!member.group.empty() &&
          std::find(groups.begin(), groups.end(), member.group) == groups.end())
        groups.push_back(member.group);
    PruneGroups();
    return true;
  }
  bool HasAssignments(const std::string &id) const {
    return std::any_of(members.begin(), members.end(),
                       [&](const auto &m) { return m.id == id; });
  }
  static constexpr size_t kMaxGroupNameLength = 64;

  enum class GroupNameError {
    kOk,
    kEmpty,
    kTooLong,
    kReserved,
    kNotFound,
    kDuplicate,
  };

  static std::string TrimGroupName(std::string_view input) {
    // UTF-8 encodings of the Unicode White_Space property, independent of locale.
    static constexpr auto spaces = std::to_array<std::string_view>({
        " ", "\t", "\n", "\v", "\f", "\r", "\u0085", "\u00a0", "\u1680",
        "\u2000", "\u2001", "\u2002", "\u2003", "\u2004", "\u2005", "\u2006",
        "\u2007", "\u2008", "\u2009", "\u200a", "\u2028", "\u2029", "\u202f",
        "\u205f", "\u3000"});
    while (!input.empty()) {
      const auto space = std::find_if(spaces.begin(), spaces.end(),
          [&](auto s) { return input.starts_with(s); });
      if (space == spaces.end()) break;
      input.remove_prefix(space->size());
    }
    while (!input.empty()) {
      const auto space = std::find_if(spaces.begin(), spaces.end(),
          [&](auto s) { return input.ends_with(s); });
      if (space == spaces.end()) break;
      input.remove_suffix(space->size());
    }
    return std::string(input);
  }
  static size_t GroupNameLength(std::string_view name) {
    size_t count = 0;
    for (unsigned char ch : name)
      if ((ch & 0xC0) != 0x80)
        ++count;
    return count;
  }
  static bool HasControlCharacters(std::string_view name) {
    return std::any_of(name.begin(), name.end(), [](unsigned char ch) {
      return ch < 0x20 || ch == 0x7F;
    });
  }
  static bool IsReservedGroupName(
      std::string_view name,
      const std::vector<std::string> &extra_reserved = {}) {
    if (name == "全部设备" || name == "未分组" ||
        name == "All devices" || name == "Ungrouped")
      return true;
    return std::any_of(extra_reserved.begin(), extra_reserved.end(),
                       [&](const auto &reserved) {
                         return !reserved.empty() && name == reserved;
                       });
  }
  GroupNameError ValidateGroupName(
      std::string_view candidate,
      const std::vector<std::string> &extra_reserved = {}) const {
    const auto trimmed = TrimGroupName(candidate);
    if (trimmed.empty() || HasControlCharacters(trimmed))
      return GroupNameError::kEmpty;
    if (GroupNameLength(trimmed) > kMaxGroupNameLength)
      return GroupNameError::kTooLong;
    if (IsReservedGroupName(trimmed, extra_reserved))
      return GroupNameError::kReserved;
    return GroupNameError::kOk;
  }
  bool HasGroup(std::string_view name) const {
    return std::find(groups.begin(), groups.end(), name) != groups.end();
  }
  GroupNameError ResolveAssignmentGroup(
      std::string &name, const std::vector<std::string> &extra_reserved) const {
    // Reuse persisted names verbatim, including names accepted by older clients.
    if (name.empty() || HasGroup(name)) return GroupNameError::kOk;
    name = TrimGroupName(name);
    if (HasGroup(name)) return GroupNameError::kOk;
    return ValidateGroupName(name, extra_reserved);
  }
  GroupNameError ValidateRenameGroup(
      const std::string &old_name, const std::string &new_name,
      const std::vector<std::string> &extra_reserved = {}) const {
    if (old_name.empty() || !HasGroup(old_name))
      return GroupNameError::kNotFound;
    const auto name_error = ValidateGroupName(new_name, extra_reserved);
    if (name_error != GroupNameError::kOk)
      return name_error;
    const auto trimmed = TrimGroupName(new_name);
    if (trimmed != old_name && HasGroup(trimmed))
      return GroupNameError::kDuplicate;
    return GroupNameError::kOk;
  }
  bool RenameGroup(std::string old_name, const std::string &new_name) {
    if (ValidateRenameGroup(old_name, new_name) != GroupNameError::kOk)
      return false;
    const auto trimmed = TrimGroupName(new_name);
    if (trimmed == old_name)
      return true;
    const auto group_it = std::find(groups.begin(), groups.end(), old_name);
    *group_it = trimmed;
    std::vector<Member> updated;
    updated.reserve(members.size());
    std::set<std::string> seen_renamed;
    for (auto &member : members) {
      if (member.group == old_name)
        member.group = trimmed;
      if (member.group == trimmed && !seen_renamed.insert(member.id).second)
        continue;
      updated.push_back(std::move(member));
    }
    members = std::move(updated);
    return true;
  }
  bool DeleteGroup(std::string name) {
    if (name.empty() || !std::erase(groups, name)) return false;
    // The first assignment determines the default wall order. Keep its slot
    // even if the device's remaining named assignments occur further down.
    std::vector<Member> remaining;
    std::set<std::string> seen, empty_assignments;
    for (auto &member : members) {
      const bool first = seen.insert(member.id).second;
      if (member.group == name) {
        if (!first) continue;
        member.group.clear();
      }
      if (member.group.empty() && !empty_assignments.insert(member.id).second) continue;
      remaining.push_back(std::move(member));
    }
    members = std::move(remaining);
    return true;
  }
  void Forget(const std::string& id) {
    Remove(id);
    std::erase_if(members, [&](const auto& member) { return member.id == id; });
    PruneGroups();
  }
  void Remove(const std::string &id, const std::string &group = {}) {
    if (group.empty()) {
      // Removing from the wall leaves history's group assignments intact.
      wall_ids_.erase(id);
      lan_endpoints.erase(id);
      std::erase(device_order_, id);
    } else if (MatchesGroup(id, group)) {
      // Removing the last named group leaves an ungrouped wall member.
      // Reuse the editor path so enrollment and card order stay unchanged.
      std::vector<std::string> remaining;
      for (const auto &member : members)
        if (member.id == id && member.group != group)
          remaining.push_back(member.group);
      SetGroups(id, remaining);
    }
    selected.erase(id);
  }
  void ResizePage(int new_capacity, int count) {
    const int first = page * capacity;
    capacity = std::max(1, new_capacity);
    page = std::clamp(first / capacity, 0, std::max(0, (count - 1) / capacity));
  }
  // The caller supplies every ID in the current filter, across all pages.
  void ToggleSelectAll(const std::vector<std::string> &ids) {
    std::set<std::string> targets(ids.begin(), ids.end());
    if (selected == targets)
      selected.clear();
    else
      selected = std::move(targets);
  }
  bool Load(const std::filesystem::path &path) {
    try {
      if (!std::filesystem::exists(path))
        return true;
      std::ifstream file(path);
      const auto doc = nlohmann::json::parse(file);
      const int version = doc.at("version").get<int>();
      if ((version != 1 && version != 2) || !doc.at("members").is_array())
        return false;
      if (version == 2 && !doc.at("wall_ids").is_array())
        return false;
      Workspace loaded;
      if (doc.contains("lan_endpoints") && doc["lan_endpoints"].is_array()) {
        for (const auto &endpoint : doc["lan_endpoints"]) {
          if (!endpoint.is_string()) continue;
          try {
            loaded.RegisterLanEndpoint(endpoint.get<std::string>());
          } catch (const std::runtime_error &) {
            continue;
          }
        }
      }
      if (doc.contains("stream_settings"))
        loaded.stream_settings = StreamSettings::FromJson(doc["stream_settings"]);
      for (const auto &member : doc.at("members")) {
        const auto id = member.at("id").get<std::string>();
        loaded.AddAssignment(id, member.value("group", ""));
        // Every saved member in the old format was already on the wall.
        if (version == 1 && ValidId(id))
          loaded.wall_ids_.insert(id);
      }
      if (version == 2)
        for (const auto &value : doc.at("wall_ids")) {
          const auto id = value.get<std::string>();
          if ((ValidId(id) || loaded.lan_endpoints.contains(id)) && loaded.HasAssignments(id))
            loaded.wall_ids_.insert(id);
        }
      if (doc.contains("device_order") && doc["device_order"].is_array()) {
        std::set<std::string> seen;
        for (const auto &value : doc["device_order"]) {
          if (!value.is_string()) continue;
          const auto id = value.get<std::string>();
          if (ValidMemberId(id) && seen.insert(id).second)
            loaded.device_order_.push_back(id);
        }
      }
      if (doc.contains("favorites") && doc["favorites"].is_array()) {
        for (const auto &value : doc["favorites"]) {
          if (!value.is_string()) continue;
          const auto id = value.get<std::string>();
          if (ValidMemberId(id)) loaded.favorites_.insert(id);
        }
      }
      if (doc.contains("device_profiles") && doc["device_profiles"].is_array()) {
        for (const auto &pj : doc["device_profiles"]) {
          if (!pj.is_object() || !pj.contains("methods") ||
              !pj["methods"].is_array())
            continue;
          DeviceProfile prof;
          prof.machine_id = pj.value("machine_id", "");
          prof.host_name = pj.value("host_name", "");
          prof.preferred_record_id = pj.value("preferred_record_id", "");
          prof.host_preferred_record_id =
              pj.value("host_preferred_record_id", "");
          for (const auto &mj : pj["methods"]) {
            if (!mj.is_object()) continue;
            ConnectionMethod cm;
            cm.record_id = mj.value("record_id", "");
            if (!ValidMemberId(cm.record_id)) continue;
            cm.kind = mj.value("kind", "");
            cm.label = mj.value("label", "");
            cm.endpoint = mj.value("endpoint", "");
            cm.priority = mj.value("priority", 40);
            cm.handshaked = mj.value("handshaked", false);
            if (cm.kind.empty() || cm.label.empty()) {
              auto classified = ClassifyConnectionMethod(
                  cm.record_id, cm.endpoint, cm.handshaked);
              if (cm.kind.empty()) cm.kind = classified.kind;
              if (cm.label.empty()) cm.label = classified.label;
            }
            if (Thumbnail::IsLanRecordId(cm.record_id) && !cm.endpoint.empty()) {
              loaded.lan_endpoints[cm.record_id] = cm.endpoint;
            }
            prof.methods.push_back(std::move(cm));
          }
          if (!prof.methods.empty()) {
            loaded.device_profiles.push_back(std::move(prof));
          }
        }
      }
      members = std::move(loaded.members);
      groups = std::move(loaded.groups);
      lan_endpoints = std::move(loaded.lan_endpoints);
      device_profiles = std::move(loaded.device_profiles);
      wall_ids_ = std::move(loaded.wall_ids_);
      device_order_ = std::move(loaded.device_order_);
      favorites_ = std::move(loaded.favorites_);
      stream_settings = loaded.stream_settings;
      return true;
    } catch (...) {
      return false;
    }
  }
  bool Save(const std::filesystem::path &path) const {
    try {
      nlohmann::json doc{{"version", 2},
                         {"members", nlohmann::json::array()},
                         {"wall_ids", wall_ids_},
                         {"device_order", device_order_},
                         {"favorites", favorites_},
                         {"device_profiles", nlohmann::json::array()},
                         {"stream_settings", stream_settings.ToJson()}};
      for (const auto &[id, endpoint] : lan_endpoints)
        if (Contains(id)) doc["lan_endpoints"].push_back(endpoint);
      for (const auto &m : members)
        doc["members"].push_back({{"id", m.id}, {"group", m.group}});
      for (const auto &p : device_profiles) {
        if (p.methods.empty()) continue;
        nlohmann::json methods = nlohmann::json::array();
        for (const auto &cm : p.methods) {
          methods.push_back({{"record_id", cm.record_id},
                             {"kind", cm.kind},
                             {"label", cm.label},
                             {"endpoint", cm.endpoint},
                             {"priority", cm.priority},
                             {"handshaked", cm.handshaked}});
        }
        doc["device_profiles"].push_back(
            {{"machine_id", p.machine_id},
             {"host_name", p.host_name},
             {"preferred_record_id", p.preferred_record_id},
             {"host_preferred_record_id", p.host_preferred_record_id},
             {"methods", std::move(methods)}});
      }
      return WriteAtomically(path, doc.dump(2));
    } catch (...) {
      return false;
    }
  }

private:
  std::set<std::string> wall_ids_;
  std::vector<std::string> device_order_;
  std::set<std::string> favorites_;

  bool AddAssignment(const std::string &id, const std::string &group) {
    if (!ValidMemberId(id))
      return false;
    if (std::any_of(members.begin(), members.end(), [&](const auto &m) {
          return m.id == id && m.group == group;
        }))
      return false;
    if (!group.empty() &&
        std::find(groups.begin(), groups.end(), group) == groups.end())
      groups.push_back(group);
    members.push_back({id, group});
    return true;
  }
  void PruneGroups() {
    groups.erase(std::remove_if(groups.begin(), groups.end(),
                                [&](const auto &name) {
                                  return std::none_of(members.begin(),
                                                      members.end(),
                                                      [&](const auto &m) {
                                                        return m.group == name;
                                                      });
                                }),
                 groups.end());
  }
};
} // namespace crossdesk::gallery

#endif
