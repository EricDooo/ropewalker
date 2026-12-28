// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_INTERNAL_PIECES_H_
#define ROPEWALK_INTERNAL_PIECES_H_

#include <cstdint>
#include <map>
#include <vector>

#include "ropewalk/internal/history.h"

namespace ropewalk::internal {

inline constexpr Event kNowhere = -1;

// Neighbouring letters that behave the same. New letters are named after the
// event that typed them. Old ones, from before the overlap, have negative
// names.
struct Piece {
  Event id;  // The first letter. The rest follow on.
  int count;
  Event left;    // The letter it was typed after, or kNowhere at the start.
  Event right;   // The letter it was typed in front of, or kNowhere if that
                 // does not matter.
  int state;     // For the author being replayed: 0 not typed yet, 1 visible,
                 // 2 or more deleted.
  bool deleted;  // In the merged text.

  int seen() const { return state == 1 ? count : 0; }
  int shown() const { return deleted ? 0 : count; }
  Event last() const { return id + (count - 1); }

  // This runs so often that one comparison instead of two makes merging faster.
  // Letters before the first one wrap around to huge numbers.
  bool Holds(Event letter) const {
    return static_cast<uint32_t>(letter) - static_cast<uint32_t>(id) <
           static_cast<uint32_t>(count);
  }
};

// The letters around an overlap, in document order, including ones that are
// deleted or that the author being replayed had not seen yet.
class Pieces {
 public:
  // A place in the list. Adding pieces can move others, so look places up again
  // afterwards.
  struct Spot {
    int block;
    int piece;
  };
  struct Found {
    Spot spot;
    int shown;  // How many letters of the merged text come before it.
  };

  // Starts with the letters from before the overlap. `first_new` is the first
  // event after them.
  Pieces(const Piece& old_letters, Event first_new);

  const Piece& operator[](Spot spot) const {
    return blocks_[spot.block].pieces[spot.piece];
  }
  int seen() const { return seen_; }    // Seen by the author being replayed.
  int shown() const { return shown_; }  // In the merged text.

  // Steps into the next block if needed. Returns false at the very end.
  bool Settle(Spot& spot) const;

  // Returns a number that is higher for letters further on in the document.
  int64_t OrderOf(Event letter) const;

  // Finds the place just after the first `letters` letters the author saw.
  // There have to be that many.
  Found FindAfter(int letters);

  // Finds the piece that starts with letter number `letter` that the author
  // saw. There has to be one.
  Found FindLetter(int letter);

  void Insert(Spot spot, const Piece& piece);
  void MarkDeleted(Spot spot);

  // Changes the state of these letters.
  void Shift(Event first, int count, int by);

  // Cuts a piece in two, keeping `keep` letters in the first part. Both parts
  // stay in the same block.
  void Split(Spot spot, int keep);

 private:
  struct Block {
    std::vector<Piece> pieces;
    int seen = 0;
    int shown = 0;
    int name = 0;
  };

  Spot Find(Event letter) const;
  void SetHome(const Piece& piece, int block_name);
  void Halve(int block);

  std::vector<Block> blocks_;
  std::vector<int> place_;  // Where the block with this name is now.
  int seen_;
  int shown_;

  // The name of the block each letter is in. New letters are looked up most, so
  // each has its own entry. The old ones only have one for the first letter of
  // each piece.
  Event first_new_;
  std::vector<int> new_home_;
  std::map<Event, int> old_home_;
};

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_PIECES_H_
