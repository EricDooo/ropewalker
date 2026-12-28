// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/walker.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/internal/history.h"
#include "ropewalk/internal/pieces.h"
#include "ropewalk/internal/text.h"

namespace ropewalk::internal {
namespace {

// The name of the first old letter. They count up from here, and there are
// never enough of them to reach kNowhere.
constexpr Event kOldLetters = std::numeric_limits<int>::min();

}  // namespace

// The size of the old text is not known yet. It can't have more letters than
// there were events, so it starts out that long, and `SetSize` later works out
// how many of those letters were only imagined.
Walker::Walker(const History* history, int settled)
    : history_(history),
      settled_(settled),
      end_(settled),
      pieces_({.id = kOldLetters,
               .count = settled + 1,
               .left = kNowhere,
               .right = kNowhere,
               .state = 1,
               .deleted = false},
              settled) {}

bool Walker::SetSize(int size) {
  imagined_ = pieces_.shown() - size;
  return imagined_ >= 0;
}

bool Walker::WalkTo(Event to, std::vector<TextEdit>* edits) {
  if (end_ >= to) {
    return true;
  }
  for (int i = history_->RunHolding(end_); end_ < to; ++i) {
    const Run& run = history_->runs()[i];
    const Range part = {end_, std::min(run.end(), to)};
    const Event previous = part.from - 1;
    GoTo(part.from == run.start ? history_->ParentsOf(run)
                                : std::span(&previous, 1));
    if (!FitsInText(run, part, pieces_.seen() - imagined_)) {
      return false;
    }
    if (run.kind == Kind::kInsert) {
      Insert(run, part, edits);
    } else {
      Erase(run, part, edits);
    }
    version_ = {part.to - 1};
    end_ = part.to;
  }
  return true;
}

std::optional<int> Walker::Find(std::span<const Event> version, int at) {
  GoTo(version);
  version_.assign(version.begin(), version.end());
  if (at < 0 || at > pieces_.seen() - imagined_) {
    return std::nullopt;
  }
  return pieces_.FindAfter(at).shown;
}

void Walker::GoTo(std::span<const Event> version) {
  if (std::ranges::equal(version, version_)) {
    return;
  }
  take_back_.clear();
  put_back_.clear();
  history_->Compare(version_, version, settled_, take_back_, put_back_);
  for (Range events : take_back_) {
    Shift(events, -1);
  }
  for (Range events : put_back_) {
    Shift(events, +1);
  }
}

// Taking back a typed letter hides it, and taking back a deletion shows the
// letter again.
void Walker::Shift(Range events, int by) {
  for (int i = history_->RunHolding(events.from); events.count() > 0; ++i) {
    const Run& run = history_->runs()[i];
    const Range part = {events.from, std::min(run.end(), events.to)};
    events.from = part.to;
    if (run.kind == Kind::kInsert) {
      pieces_.Shift(part.from, part.count(), by);
      continue;
    }
    const auto after = std::ranges::upper_bound(
        deletions_, part.from, {},
        [](const Deletion& d) { return d.events.from; });
    auto deletion = after - 1;
    for (Event event = part.from; event < part.to; ++deletion) {
      const Event end = std::min(part.to, deletion->events.to);
      const int skipped = deletion->backwards ? deletion->events.to - end
                                              : event - deletion->events.from;
      pieces_.Shift(deletion->first + skipped, end - event, by);
      event = end;
    }
  }
}

void Walker::Insert(const Run& run, Range events,
                    std::vector<TextEdit>* edits) {
  const int at = run.Position(events.from);
  const Pieces::Found start = pieces_.FindAfter(at);

  Piece piece = {.id = events.from,
                 .count = events.count(),
                 .left = kNowhere,
                 .right = kNowhere,
                 .state = 1,
                 .deleted = false};
  if (at > 0) {
    piece.left = pieces_[{start.spot.block, start.spot.piece - 1}].last();
  }
  Pieces::Spot next = start.spot;
  while (pieces_.Settle(next) && pieces_[next].state == 0) {
    ++next.piece;
  }
  if (pieces_.Settle(next) && pieces_[next].left == piece.left) {
    piece.right = pieces_[next].id;
  }

  const Pieces::Found place = PlaceAmongUnseen(piece, start);
  pieces_.Insert(place.spot, piece);
  if (edits != nullptr) {
    edits->push_back({.at = place.shown,
                      .erased = 0,
                      .inserted = history_->LettersOf(run, events)});
  }
}

// Others may have typed at the same spot without this author knowing. This rule
// (called FugueMax) puts everyone's letters in the same order on every copy,
// without mixing two people's words.
Pieces::Found Walker::PlaceAmongUnseen(const Piece& piece,
                                       Pieces::Found start) const {
  const auto left_of = [this](const Piece& p) {
    return p.left == kNowhere ? int64_t{-1} : pieces_.OrderOf(p.left);
  };
  const auto right_of = [this](const Piece& p) {
    return p.right == kNowhere ? std::numeric_limits<int64_t>::max()
                               : pieces_.OrderOf(p.right);
  };

  Pieces::Found place = start;
  Pieces::Found scan = start;
  bool undecided = false;
  while (pieces_.Settle(scan.spot) && pieces_[scan.spot].state == 0) {
    const Piece& other = pieces_[scan.spot];
    const int64_t left = left_of(piece);
    const int64_t other_left = left_of(other);
    if (other_left < left) {
      break;
    }
    if (other_left == left) {
      const int64_t right = right_of(piece);
      const int64_t other_right = right_of(other);
      if (other_right == right && history_->ComesFirst(piece.id, other.id)) {
        break;
      }
      undecided = other_right < right;
    }
    scan.shown += other.shown();
    ++scan.spot.piece;
    if (!undecided) {
      place = scan;
    }
  }
  return place;
}

void Walker::Erase(const Run& run, Range events, std::vector<TextEdit>* edits) {
  const bool backwards = run.kind == Kind::kBackspace;
  while (events.count() > 0) {
    const int wanted = events.count();
    const int at = run.Position(events.from);
    Pieces::Found found;
    if (backwards) {
      found = pieces_.FindAfter(at + 1);
      --found.spot.piece;  // The piece that ends with the letter at `at`.
      const int count = pieces_[found.spot].count;
      if (count > wanted) {
        pieces_.Split(found.spot, count - wanted);
        ++found.spot.piece;
      }
      found.shown -= pieces_[found.spot].shown();
    } else {
      found = pieces_.FindLetter(at);
      if (pieces_[found.spot].count > wanted) {
        pieces_.Split(found.spot, wanted);
      }
    }

    const Piece piece = pieces_[found.spot];
    const Range part = {events.from, events.from + piece.count};
    if (edits != nullptr && !piece.deleted) {
      edits->push_back(
          {.at = found.shown, .erased = piece.count, .inserted = {}});
    }
    pieces_.MarkDeleted(found.spot);
    deletions_.push_back(
        {.events = part, .first = piece.id, .backwards = backwards});
    events.from = part.to;
  }
}

}  // namespace ropewalk::internal
