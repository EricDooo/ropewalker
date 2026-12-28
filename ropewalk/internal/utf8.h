// Licensed under the MIT License. See the LICENSE file.

// Counting letters in UTF-8 text.

#ifndef ROPEWALK_INTERNAL_UTF8_H_
#define ROPEWALK_INTERNAL_UTF8_H_

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ropewalk::internal {

inline bool StartsLetter(char byte) {
  return (static_cast<uint8_t>(byte) & 0xC0) != 0x80;
}

inline int64_t CountLetters(std::string_view text) {
  int64_t letters = 0;
  for (char byte : text) {
    letters += StartsLetter(byte) ? 1 : 0;
  }
  return letters;
}

// Returns the byte where letter number `letter` starts, or the end of the text.
inline size_t ByteOfLetter(std::string_view text, int letter) {
  size_t byte = 0;
  for (; byte < text.size(); ++byte) {
    if (StartsLetter(text[byte]) && letter-- == 0) {
      break;
    }
  }
  return byte;
}

// Returns whether every letter is whole and written the proper way.
bool IsUtf8(std::string_view text);

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_UTF8_H_
