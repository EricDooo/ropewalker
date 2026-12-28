// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/checksum.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace ropewalk::internal {
namespace {

constexpr std::array<uint32_t, 256> MakeTable() {
  std::array<uint32_t, 256> table = {};
  for (uint32_t i = 0; i < table.size(); ++i) {
    uint32_t bits = i;
    for (int step = 0; step < 8; ++step) {
      bits = (bits >> 1) ^ (bits % 2 == 1 ? 0xEDB88320 : 0);
    }
    table[i] = bits;
  }
  return table;
}

// This is the usual CRC-32, the same one that zip files use.
uint32_t Crc32(std::string_view bytes) {
  static constexpr std::array<uint32_t, 256> kTable = MakeTable();
  uint32_t crc = 0xFFFFFFFF;
  for (char byte : bytes) {
    crc = (crc >> 8) ^ kTable[(crc ^ static_cast<uint8_t>(byte)) & 0xFF];
  }
  return ~crc;
}

}  // namespace

std::string Seal(std::string bytes) {
  const uint32_t crc = Crc32(bytes);
  for (int i = 0; i < kSealSize; ++i) {
    bytes.push_back(static_cast<char>(crc >> (8 * i)));
  }
  return bytes;
}

std::optional<std::string_view> Unseal(std::string_view sealed) {
  if (sealed.size() < kSealSize) {
    return std::nullopt;
  }
  const std::string_view bytes = sealed.substr(0, sealed.size() - kSealSize);
  const uint32_t crc = Crc32(bytes);
  for (int i = 0; i < kSealSize; ++i) {
    if (sealed[bytes.size() + i] != static_cast<char>(crc >> (8 * i))) {
      return std::nullopt;
    }
  }
  return bytes;
}

}  // namespace ropewalk::internal
