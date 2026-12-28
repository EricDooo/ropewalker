// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_INTERNAL_HISTORY_H_
#define ROPEWALK_INTERNAL_HISTORY_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ropewalk/change.h"

namespace ropewalk::internal {

// One letter typed or deleted. An event's number is its place in the History,
// so the events its author had seen always have smaller numbers.
using Event = int;
inline constexpr int kMostEvents = std::numeric_limits<int>::max() - 1;
inline constexpr int kMostParents = std::numeric_limits<int16_t>::max();

struct Range {
  Event from;
  Event to;  // Not included.

  int count() const { return to - from; }
};

// Returns where the letter that comes `steps` after the first one of a change
// was typed or deleted, if the first one was at `at`.
inline int PositionAfter(Kind kind, int at, int steps) {
  if (kind == Kind::kInsert) {
    return at + steps;
  }
  if (kind == Kind::kBackspace) {
    return at - steps;
  }
  return at;
}

// Neighbouring events that continue each other, which keeps ordinary typing
// tiny.
struct Run {
  Event start;
  int count;
  int author;  // A number from History::FindAuthor.
  int seq;     // The author's own number for the first event.
  int at;
  int text;    // Where its letters start in the inserted text, in bytes.
  int parent;  // The only parent, or where the parents start in the shared
               // list.
  int16_t parents;
  Kind kind;
  int known;   // Its author had seen at least this many of the first events.
  Event line;  // From this event up to here, each one was made right after the
               // one before.

  Event end() const { return start + count; }
  bool saw_everything() const { return known == start; }
  int Position(Event event) const {
    return PositionAfter(kind, at, event - start);
  }
};

struct NewRun {
  int author;
  std::vector<Event> parents;
  Kind kind;
  int at;
  int count;
  std::string_view text;
};

// Edits that are not in the history any more, because everyone had them.
struct Forgotten {
  Seen edits;                  // How many there were by each author.
  std::vector<EditId> latest;  // The ones that nobody had built on yet.
};

// Every edit ever made, in the order this copy learned about them. Nothing here
// is ever rewritten, but the newest edits can be taken back, and the oldest can
// be forgotten. That does not change the numbers of the others. The last event
// before `start` stands for everything that is forgotten.
class History {
 public:
  // The state at some moment, to go back to.
  struct Mark {
    int size;
    Kind last_kind;
    size_t authors;
    size_t shared_parents;
    size_t inserted;
    std::vector<Event> heads;
  };

  std::optional<int> FindAuthor(std::string_view name) const;
  int AddAuthor(std::string_view name);
  const std::string& author_name(int author) const {
    return authors_[author].name;
  }
  int author_count() const { return static_cast<int>(authors_.size()); }
  int edits_by(int author) const { return authors_[author].edits; }

  // Between an edit's number here and its name for everyone. All forgotten
  // edits have the same number.
  bool Has(const EditId& edit) const;
  Event EventOf(const EditId& edit) const;
  std::vector<Event> EventsOf(std::span<const EditId> edits) const;
  std::vector<EditId> IdsOf(std::span<const Event> events) const;

  // Returns the author's runs from the one holding edit `from_seq` on, as far
  // as they are still here.
  std::span<const int> RunsBy(int author, int from_seq) const;

  // Decides the order of letters typed at the same spot. It only looks at names
  // and numbers, so it is the same on every copy.
  bool ComesFirst(Event a, Event b) const;

  // Returns whether this much more can be added.
  bool HasRoom(int64_t events, size_t bytes) const;
  void Add(const NewRun& added);

  Mark TakeMark() const;
  void GoBackTo(const Mark& mark);

  // Forgets every event that no copy will ever need again. Takes what each of
  // the others has seen.
  void Forget(const std::vector<Seen>& others);
  void StartAfter(const Forgotten& forgotten);
  Forgotten forgotten() const;

  // Returns whether somebody had seen everything that is forgotten here, if
  // these were the latest edits they had seen.
  bool KnowsForgotten(std::span<const EditId> latest) const;

  int size() const { return runs_.empty() ? start_ : runs_.back().end(); }
  const std::vector<Run>& runs() const { return runs_; }

  // Everything that was ever typed, one run after another.
  const std::string& letters() const { return inserted_; }

  // The events nobody has built on yet.
  const std::vector<Event>& heads() const { return heads_; }

  int RunHolding(Event event) const;
  std::span<const Event> ParentsOf(const Run& run) const;
  std::string_view LettersOf(const Run& run, Range events) const;

  // Returns how many of the first events were seen by the author of everything
  // that came after them, looking back from `start`. The events from `start` on
  // had all seen the first `known`.
  int SettledBefore(Event start, int known) const;

  // Returns how many of the first events somebody had seen if these were the
  // last ones they knew. It can say too few, which only makes merging look back
  // further than it has to.
  int KnownTo(std::span<const Event> version) const;

  // Adds the events known to only one of two versions to `only_a` and `only_b`.
  // A version is the last events somebody had seen. Both know everything before
  // `settled`.
  void Compare(std::span<const Event> a, std::span<const Event> b, int settled,
               std::vector<Range>& only_a, std::vector<Range>& only_b) const;

 private:
  struct Author {
    std::string name;
    int edits = 0;
    int forgotten = 0;
    std::vector<int> runs;
  };

  // Grows the last run if the new one simply carries on from it.
  bool ExtendLast(const NewRun& added);

  // Returns how many of the first events can be forgotten.
  int CountForgettable(const std::vector<Seen>& others) const;

  // Replaces forgotten events by the single one that stands for all of them.
  std::vector<Event> JoinForgotten(std::span<const Event> events) const;

  // Returns the events before `end` that no other event before it builds on.
  std::vector<Event> LatestBefore(Event end) const;

  // Cuts off the first part of a run, so it starts with `event`.
  void CutStart(Run& run, Event event);

  std::vector<Run> runs_;
  std::vector<Author> authors_;
  std::map<std::string, int, std::less<>> numbers_;  // Of the authors.
  std::vector<Event> heads_;
  std::vector<Event> shared_parents_;
  std::string inserted_;
  int start_ = 0;
  std::vector<EditId> latest_forgotten_;
};

// Returns whether these events of a run are inside the text their author was
// looking at, which had `size` letters.
bool FitsInText(const Run& run, Range events, int size);

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_HISTORY_H_
