// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_INTERNAL_WALKER_H_
#define ROPEWALK_INTERNAL_WALKER_H_

#include <optional>
#include <span>
#include <vector>

#include "ropewalk/internal/history.h"
#include "ropewalk/internal/pieces.h"
#include "ropewalk/internal/text.h"

namespace ropewalk::internal {

// Works out where overlapping edits belong.
//
// An edit's position only makes sense in the text its author was looking at. So
// before replaying an edit, the walker takes back whatever its author had not
// seen and puts back whatever they had. It can then find the exact letters they
// meant, and where those are in the merged text.
//
// Everything before `settled` is one block of letters it never looks into,
// because everyone had already agreed on it. A walker can be kept to carry on
// from when more edits arrive.
class Walker {
 public:
  // The walker keeps using `history`, which must not be null.
  Walker(const History* history, int settled);

  // Replays every event up to `to` that it has not replayed yet. Adds what that
  // does to the merged text to `edits`, unless it is null. Returns false if an
  // edit is outside the text its author had, and can't be used any more then.
  bool WalkTo(Event to, std::vector<TextEdit>* edits);

  // Says how many letters the merged text has after everything replayed so far.
  // Until then the walker can't notice edits past the end. Returns false if
  // there can't be that many.
  bool SetSize(int size);
  int size() const { return pieces_.shown() - imagined_; }

  // Returns where a place in the text of somebody who had seen `version` is in
  // the merged text. Returns nothing if their text was not that long.
  std::optional<int> Find(std::span<const Event> version, int at);

  int settled() const { return settled_; }
  Event end() const { return end_; }  // It has replayed everything before this.

 private:
  struct Deletion {
    Range events;
    Event first;  // The first of the letters they deleted.
    bool backwards;
  };

  void GoTo(std::span<const Event> version);
  void Shift(Range events, int by);
  void Insert(const Run& run, Range events, std::vector<TextEdit>* edits);
  void Erase(const Run& run, Range events, std::vector<TextEdit>* edits);
  Pieces::Found PlaceAmongUnseen(const Piece& piece, Pieces::Found start) const;

  const History* history_;
  int settled_;
  Event end_;
  std::vector<Event> version_;  // The last events the replayed author had seen.
  Pieces pieces_;
  int imagined_ = 0;  // Letters at the very end that are not really there.
  std::vector<Deletion> deletions_;  // In the order they happened.
  std::vector<Range> take_back_;
  std::vector<Range> put_back_;
};

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_WALKER_H_
