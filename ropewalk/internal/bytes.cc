// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/bytes.h"

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace ropewalk::internal {

void PutNumber(uint32_t number, std::string& out) {
  for (; number >= 0x80; number >>= 7) {
    out.push_back(static_cast<char>(number | 0x80));
  }
  out.push_back(static_cast<char>(number));
}

// The lowest bit says which way to go.
void PutDifference(int from, int to, std::string& out) {
  const uint32_t up = static_cast<uint32_t>(to) - static_cast<uint32_t>(from);
  PutNumber(to >= from ? up << 1 : (~up << 1) | 1, out);
}

void PutText(std::string_view text, std::string& out) {
  PutNumber(static_cast<uint32_t>(text.size()), out);
  out += text;
}

uint32_t Reader::Bits() {
  uint64_t number = 0;
  for (int shift = 0; shift < 35 && !bytes_.empty(); shift += 7) {
    const uint8_t byte = static_cast<uint8_t>(bytes_.front());
    bytes_.remove_prefix(1);
    number |= uint64_t{byte & 0x7Fu} << shift;
    if (byte >= 0x80) {
      continue;
    }
    if (number > std::numeric_limits<uint32_t>::max()) {
      break;
    }
    return static_cast<uint32_t>(number);
  }
  Fail();
  return 0;
}

int Reader::Number() {
  const uint32_t number = Bits();
  if (std::in_range<int>(number)) {
    return static_cast<int>(number);
  }
  Fail();
  return 0;
}

int Reader::Difference(int from) {
  const uint32_t bits = Bits();
  const uint32_t up = bits % 2 == 0 ? bits >> 1 : ~(bits >> 1);
  const uint32_t to = static_cast<uint32_t>(from) + up;
  if (std::in_range<int>(to)) {
    return static_cast<int>(to);
  }
  Fail();
  return 0;
}

std::string_view Reader::Text() { return Bytes(Bits()); }

std::string_view Reader::Bytes(uint32_t count) {
  if (count > bytes_.size()) {
    Fail();
  }
  if (!ok_) {
    return {};
  }
  const std::string_view bytes = bytes_.substr(0, count);
  bytes_.remove_prefix(count);
  return bytes;
}

std::string_view Reader::Rest() {
  return Bytes(static_cast<uint32_t>(bytes_.size()));
}

void Reader::Fail() {
  ok_ = false;
  bytes_ = {};
}

}  // namespace ropewalk::internal
