// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/pieces.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

#include "ropewalk/internal/history.h"

namespace ropewalk::internal {
namespace {

constexpr int kBiggestBlock = 32;

}  // namespace

Pieces::Pieces(const Piece& old_letters, Event first_new)
    : blocks_{{.pieces = {old_letters},
               .seen = old_letters.seen(),
               .shown = old_letters.shown()}},
      place_{0},
      seen_(old_letters.seen()),
      shown_(old_letters.shown()),
      first_new_(first_new),
      old_home_{{old_letters.id, 0}} {}

void Pieces::SetHome(const Piece& piece, int block_name) {
  if (piece.id < 0) {
    old_home_[piece.id] = block_name;
    return;
  }
  const int from = piece.id - first_new_;
  const int to = from + piece.count;
  if (std::ssize(new_home_) < to) {
    new_home_.resize(static_cast<size_t>(to));
  }
  std::fill(new_home_.begin() + from, new_home_.begin() + to, block_name);
}

bool Pieces::Settle(Spot& spot) const {
  while (spot.piece >= std::ssize(blocks_[spot.block].pieces)) {
    if (spot.block + 1 == std::ssize(blocks_)) {
      return false;
    }
    spot = {spot.block + 1, 0};
  }
  return true;
}

Pieces::Spot Pieces::Find(Event letter) const {
  const int name = letter < 0 ? std::prev(old_home_.upper_bound(letter))->second
                              : new_home_[letter - first_new_];
  const int block = place_[name];
  const std::vector<Piece>& pieces = blocks_[block].pieces;
  int i = 0;
  while (!pieces[i].Holds(letter)) {
    ++i;
  }
  return {block, i};
}

int64_t Pieces::OrderOf(Event letter) const {
  const Spot spot = Find(letter);
  return int64_t{spot.block} << 32 | spot.piece;
}

Pieces::Found Pieces::FindAfter(int letters) {
  assert(letters <= seen_);
  if (letters == 0) {
    return {{0, 0}, 0};
  }
  int shown = 0;
  int block = 0;
  for (; blocks_[block].seen < letters; ++block) {
    letters -= blocks_[block].seen;
    shown += blocks_[block].shown;
  }
  const std::vector<Piece>& pieces = blocks_[block].pieces;
  int piece = 0;
  for (; pieces[piece].seen() < letters; ++piece) {
    letters -= pieces[piece].seen();
    shown += pieces[piece].shown();
  }
  if (pieces[piece].count > letters) {
    Split({block, piece}, letters);
  }
  shown += pieces[piece].shown();
  return {{block, piece + 1}, shown};
}

Pieces::Found Pieces::FindLetter(int letter) {
  assert(letter < seen_);
  Found found = FindAfter(letter);
  while (Settle(found.spot) && (*this)[found.spot].seen() == 0) {
    found.shown += (*this)[found.spot].shown();
    ++found.spot.piece;
  }
  return found;
}

void Pieces::Insert(Spot spot, const Piece& piece) {
  Block& block = blocks_[spot.block];
  block.pieces.insert(block.pieces.begin() + spot.piece, piece);
  block.seen += piece.seen();
  block.shown += piece.shown();
  seen_ += piece.seen();
  shown_ += piece.shown();
  SetHome(piece, block.name);
  if (std::ssize(block.pieces) > kBiggestBlock) {
    Halve(spot.block);
  }
}

void Pieces::Split(Spot spot, int keep) {
  Block& block = blocks_[spot.block];
  Piece& first = block.pieces[spot.piece];
  Piece rest = first;
  first.count = keep;
  rest.id += keep;
  rest.count -= keep;
  rest.left = first.last();
  rest.right = kNowhere;
  if (rest.id < 0) {
    old_home_.emplace(rest.id, block.name);
  }
  block.pieces.insert(block.pieces.begin() + spot.piece + 1, rest);
}

void Pieces::Halve(int block) {
  Block& first = blocks_[block];
  Block second;
  second.name = static_cast<int>(place_.size());
  const auto middle = first.pieces.begin() + std::ssize(first.pieces) / 2;
  second.pieces.assign(middle, first.pieces.end());
  first.pieces.erase(middle, first.pieces.end());
  for (const Piece& piece : second.pieces) {
    second.seen += piece.seen();
    second.shown += piece.shown();
    SetHome(piece, second.name);
  }
  first.seen -= second.seen;
  first.shown -= second.shown;
  blocks_.insert(blocks_.begin() + block + 1, std::move(second));
  place_.push_back(0);
  for (int i = block + 1; i < std::ssize(blocks_); ++i) {
    place_[blocks_[i].name] = i;
  }
}

void Pieces::MarkDeleted(Spot spot) {
  Block& block = blocks_[spot.block];
  Piece& piece = block.pieces[spot.piece];
  block.seen -= piece.seen();
  block.shown -= piece.shown();
  seen_ -= piece.seen();
  shown_ -= piece.shown();
  ++piece.state;
  piece.deleted = true;
}

void Pieces::Shift(Event first, int count, int by) {
  while (count > 0) {
    Spot spot = Find(first);
    if (const int before = first - (*this)[spot].id; before > 0) {
      Split(spot, before);
      ++spot.piece;
    }
    if ((*this)[spot].count > count) {
      Split(spot, count);
    }
    Block& block = blocks_[spot.block];
    Piece& piece = block.pieces[spot.piece];
    const int seen_before = piece.seen();
    piece.state += by;
    block.seen += piece.seen() - seen_before;
    seen_ += piece.seen() - seen_before;
    first += piece.count;
    count -= piece.count;
  }
}

}  // namespace ropewalk::internal
