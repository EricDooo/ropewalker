// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_INTERNAL_MERGER_H_
#define ROPEWALK_INTERNAL_MERGER_H_

#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/internal/history.h"
#include "ropewalk/internal/text.h"
#include "ropewalk/internal/walker.h"

namespace ropewalk::internal {

// Keeps the history, and works out what changes from others do to the text. It
// never sees the text itself, only how long it is.
class Merger {
 public:
  explicit Merger(std::string_view author) : me_(history_.AddAuthor(author)) {}

  const History& history() const { return history_; }
  std::string_view author() const { return history_.author_name(me_); }

  // Adds an edit by this copy's own author, who has seen everything.
  void AddOwn(Kind kind, int at, int count, std::string_view text);

  // Adds changes, and sets `edits` to what they do to a text of `size` letters.
  // Leaves out changes that build on missing ones, and adds those to `early`.
  // Returns false if any change is impossible. Then nothing is added.
  bool Merge(std::span<const Change> changes, int size,
             std::vector<TextEdit>& edits, std::vector<Change>& early);

  // Returns whether a change builds on edits that are not here yet.
  bool IsEarly(const Change& change) const;

  // Fills an empty history. Returns false if something is wrong.
  bool Load(const Forgotten& forgotten, std::span<const Change> changes);

  Seen seen() const;
  std::vector<Change> ChangesSince(const Seen& seen = {}) const;

  // Returns where the cursor is in the current text, which has `size` letters.
  std::optional<int> Find(const Cursor& cursor, int size);

  void Forget(const std::vector<Seen>& others);

 private:
  enum class Outcome { kAdded, kAlreadyHere, kEarly, kRefused };

  Outcome Add(const Change& change);

  // Returns whether the first `count` edits of a change are the same as the
  // ones by that author that are already here.
  bool IsRepeat(const Change& change, int author, int count) const;

  // Adds what every event from `from` on does to the text. Returns false if any
  // of them is impossible.
  bool WorkOut(Event from, int size, std::vector<TextEdit>& edits);

  // Gets the walker up to `from`, where the text has `size` letters. Everything
  // from there on had seen the first `known` events.
  bool ReadyWalker(Event from, int known, int size);

  // Lets go of a walker that nobody has needed for a while.
  void DropIdleWalker();

  History history_;
  int me_;

  // This is kept between merges, so the next one can carry on from it.
  std::optional<Walker> walker_;
};

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_MERGER_H_
