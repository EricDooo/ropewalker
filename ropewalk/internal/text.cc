// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/text.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/internal/utf8.h"

namespace ropewalk::internal {
namespace {

constexpr size_t kBiggestBlock = 4096;

// Returns the byte where a letter starts, without looking when every letter is
// one byte long.
size_t FindByte(const std::string& bytes, int letters, int letter) {
  const bool one_byte_each = static_cast<size_t>(letters) == bytes.size();
  return one_byte_each ? static_cast<size_t>(letter)
                       : ByteOfLetter(bytes, letter);
}

}  // namespace

int Text::FindBlock(int& at) const {
  int block = 0;
  for (; at > blocks_[block].letters; ++block) {
    at -= blocks_[block].letters;
  }
  return block;
}

std::string_view Text::PartOf(const Block& block, int at, int count) {
  const size_t from = FindByte(block.bytes, block.letters, at);
  const size_t to = FindByte(block.bytes, block.letters, at + count);
  return std::string_view(block.bytes).substr(from, to - from);
}

bool Text::Insert(int at, std::string_view added) {
  if (at < 0 || at > size_) {
    return false;
  }
  const int block = FindBlock(at);
  const int letters = static_cast<int>(CountLetters(added));
  Block& here = blocks_[block];
  here.bytes.insert(FindByte(here.bytes, here.letters, at), added);
  here.letters += letters;
  size_ += letters;
  SplitIfBig(block);
  return true;
}

bool Text::Erase(int at, int count) {
  if (at < 0 || count < 0 || at > size_ - count) {
    return false;
  }
  size_ -= count;
  int block = FindBlock(at);
  while (count > 0) {
    Block& here = blocks_[block];
    const int taken = std::min(count, here.letters - at);
    const std::string_view part = PartOf(here, at, taken);
    here.bytes.erase(static_cast<size_t>(part.data() - here.bytes.data()),
                     part.size());
    here.letters -= taken;
    count -= taken;
    if (count > 0) {
      ++block;
      at = 0;
    }
  }
  JoinIfSmall(block);
  return true;
}

void Text::SplitIfBig(int block) {
  if (blocks_[block].bytes.size() <= kBiggestBlock) {
    return;
  }
  const std::string bytes = std::move(blocks_[block].bytes);
  std::vector<Block> parts;
  for (size_t from = 0; from < bytes.size();) {
    size_t to = std::min(from + kBiggestBlock / 2, bytes.size());
    while (to < bytes.size() && !StartsLetter(bytes[to])) {
      ++to;
    }
    std::string part = bytes.substr(from, to - from);
    const int letters = static_cast<int>(CountLetters(part));
    parts.push_back({std::move(part), letters});
    from = to;
  }
  blocks_[block] = std::move(parts.front());
  blocks_.insert(blocks_.begin() + block + 1,
                 std::make_move_iterator(parts.begin() + 1),
                 std::make_move_iterator(parts.end()));
}

// Joins a block with the ones before it while they are nearly empty, so
// deleting leaves no crumbs.
void Text::JoinIfSmall(int block) {
  for (; block > 0; --block) {
    Block& before = blocks_[block - 1];
    const Block& here = blocks_[block];
    if (before.bytes.size() + here.bytes.size() >= kBiggestBlock / 2) {
      return;
    }
    before.bytes += here.bytes;
    before.letters += here.letters;
    blocks_.erase(blocks_.begin() + block);
  }
}

std::string Text::Part(int at, int count) const {
  if (at < 0 || count <= 0 || at > size_ - count) {
    return {};
  }
  std::string part;
  for (int block = FindBlock(at); count > 0; ++block, at = 0) {
    const Block& here = blocks_[block];
    const int taken = std::min(count, here.letters - at);
    part += PartOf(here, at, taken);
    count -= taken;
  }
  return part;
}

std::string Text::ToString() const {
  std::string all;
  for (const Block& block : blocks_) {
    all += block.bytes;
  }
  return all;
}

}  // namespace ropewalk::internal
