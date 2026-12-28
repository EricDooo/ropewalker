// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/utf8.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ropewalk::internal {

bool IsUtf8(std::string_view text) {
  // The smallest letter that needs this many bytes after the first one.
  constexpr uint32_t kSmallest[] = {0, 0x80, 0x800, 0x10000};

  for (size_t i = 0; i < text.size(); ++i) {
    const uint8_t first = static_cast<uint8_t>(text[i]);
    if (first < 0x80) {
      continue;
    }
    if (first < 0xC2 || first > 0xF4) {
      return false;
    }
    const int following = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : 1;
    uint32_t letter = first & (0x3Fu >> following);
    for (int left = following; left > 0; --left) {
      if (++i == text.size() || StartsLetter(text[i])) {
        return false;
      }
      letter = letter << 6 | (static_cast<uint8_t>(text[i]) & 0x3F);
    }
    const bool is_surrogate = letter >= 0xD800 && letter < 0xE000;
    if (letter < kSmallest[following] || letter > 0x10FFFF || is_surrogate) {
      return false;
    }
  }
  return true;
}

}  // namespace ropewalk::internal
