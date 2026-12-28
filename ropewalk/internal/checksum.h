// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_INTERNAL_CHECKSUM_H_
#define ROPEWALK_INTERNAL_CHECKSUM_H_

#include <optional>
#include <string>
#include <string_view>

namespace ropewalk::internal {

// Adds a checksum to the end, so damage on the way gets noticed.
std::string Seal(std::string bytes);

// How many bytes that adds.
inline constexpr int kSealSize = 4;

// Takes the checksum off again. Returns nothing if the bytes were damaged.
std::optional<std::string_view> Unseal(std::string_view sealed);

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_CHECKSUM_H_
