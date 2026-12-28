// Counting letters in UTF-8 text.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ropewalk {

inline bool starts_letter(char byte) { return (static_cast<unsigned char>(byte) & 0xC0) != 0x80; }

inline std::uint32_t count_letters(std::string_view text) {
    std::uint32_t letters = 0;
    for (char byte : text) letters += starts_letter(byte);
    return letters;
}

// The byte where letter number `letter` starts.
inline std::size_t byte_of_letter(std::string_view text, std::uint32_t letter) {
    std::size_t byte = 0;
    for (; byte < text.size(); ++byte)
        if (starts_letter(text[byte]) && letter-- == 0) break;
    return byte;
}

}  // namespace ropewalk
