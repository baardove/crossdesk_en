#ifndef CROSSDESK_GUI_FEATURES_SETTINGS_DISPLAY_NAME_H_
#define CROSSDESK_GUI_FEATURES_SETTINGS_DISPLAY_NAME_H_

#include <cstdint>
#include <string>

namespace crossdesk {

// Names are untrusted labels, never identities. Keep them on one line and
// prevent directional overrides from disguising the adjacent connection ID.
inline std::string SanitizeDisplayName(const std::string& input) {
  constexpr size_t kMaxCharacters = 40;
  std::string result;
  size_t count = 0;
  bool space = false;
  for (size_t i = 0; i < input.size() && count < kMaxCharacters;) {
    const size_t start = i;
    const auto first = static_cast<unsigned char>(input[i++]);
    uint32_t cp = first;
    if (first >= 0x80) {
      if (first < 0xc2 || first > 0xf4) return {};
      const int extra = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
      cp &= 0x7f >> (extra + 1);
      for (int j = 0; j < extra; ++j) {
        if (i == input.size()) return {};
        const auto byte = static_cast<unsigned char>(input[i++]);
        if ((byte & 0xc0) != 0x80) return {};
        cp = (cp << 6) | (byte & 0x3f);
      }
      if ((extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) ||
          (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return {};
    }
    if (cp == 0x061c || cp == 0x200b || cp == 0x200e || cp == 0x200f ||
        (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) ||
        cp == 0xfeff) continue;
    if (cp <= 0x20 || (cp >= 0x7f && cp <= 0xa0) || cp == 0x1680 ||
        (cp >= 0x2000 && cp <= 0x200a) || cp == 0x2028 || cp == 0x2029 ||
        cp == 0x202f || cp == 0x205f || cp == 0x3000) {
      space = !result.empty();
      continue;
    }
    if (space) {
      if (++count == kMaxCharacters) break;
      result += ' ';
      space = false;
    }
    result.append(input, start, i - start);
    ++count;
  }
  return result;
}

}  // namespace crossdesk
#endif
