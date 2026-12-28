// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/merger.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/internal/history.h"
#include "ropewalk/internal/text.h"
#include "ropewalk/internal/utf8.h"
#include "ropewalk/internal/walker.h"

namespace ropewalk::internal {
namespace {

// Returns whether a change could ever be right, whatever the text is.
bool MakesSense(const Change& change) {
  const auto is_number = [](int64_t number) {
    return number >= 0 && number <= kMostEvents;
  };
  if (change.count <= 0 || change.first.seq < 0 || change.at < 0) {
    return false;
  }
  if (!is_number(int64_t{change.first.seq} + change.count)) {
    return false;
  }
  if (!is_number(int64_t{change.at} + change.count)) {
    return false;
  }
  if (change.parents.size() > kMostParents) {
    return false;
  }
  for (const EditId& parent : change.parents) {
    if (!is_number(parent.seq)) {
      return false;
    }
  }
  if (change.kind == Kind::kInsert) {
    return IsUtf8(change.text) && CountLetters(change.text) == change.count;
  }
  return change.kind <= Kind::kBackspace && change.text.empty();
}

// Returns, for each run from `first` on, how many of the first events it and
// every later run know. There is one more at the end, for no runs at all.
std::vector<int> KnownFromHereOn(const History& history, int first) {
  const std::vector<Run>& runs = history.runs();
  std::vector<int> known(runs.size() - first + 1, history.size());
  for (int i = static_cast<int>(runs.size()) - 1; i >= first; --i) {
    known[i - first] = std::min(known[i - first + 1], runs[i].known);
  }
  return known;
}

// Returns what events do to the text if their author had seen all of it.
TextEdit DirectEdit(const History& history, const Run& run, Range events) {
  const int at = run.Position(events.from);
  if (run.kind == Kind::kInsert) {
    return {.at = at, .erased = 0, .inserted = history.LettersOf(run, events)};
  }
  const int count = events.count();
  return {.at = run.kind == Kind::kBackspace ? at - (count - 1) : at,
          .erased = count,
          .inserted = {}};
}

}  // namespace

void Merger::AddOwn(Kind kind, int at, int count, std::string_view text) {
  history_.Add({.author = me_,
                .parents = history_.heads(),
                .kind = kind,
                .at = at,
                .count = count,
                .text = text});
}

bool Merger::Merge(std::span<const Change> changes, int size,
                   std::vector<TextEdit>& edits, std::vector<Change>& early) {
  const History::Mark before = history_.TakeMark();
  edits.clear();
  bool is_possible = true;
  for (const Change& change : changes) {
    const Outcome outcome = Add(change);
    if (outcome == Outcome::kEarly) {
      early.push_back(change);
    }
    if (outcome == Outcome::kRefused) {
      is_possible = false;
      break;
    }
  }
  if (is_possible && WorkOut(before.size, size, edits)) {
    DropIdleWalker();
    return true;
  }
  history_.GoBackTo(before);
  walker_.reset();
  return false;
}

bool Merger::IsEarly(const Change& change) const {
  const std::optional<int> author = history_.FindAuthor(change.first.author);
  const int have = author ? history_.edits_by(*author) : 0;
  return have < change.first.seq ||
         !std::ranges::all_of(
             change.parents,
             [this](const EditId& parent) { return history_.Has(parent); });
}

Merger::Outcome Merger::Add(const Change& change) {
  if (!MakesSense(change)) {
    return Outcome::kRefused;
  }
  if (IsEarly(change)) {
    return Outcome::kEarly;
  }
  const std::optional<int> author = history_.FindAuthor(change.first.author);
  const int have = author ? history_.edits_by(*author) : 0;
  const int skip = std::min(have - change.first.seq, change.count);
  if (skip > 0 && !IsRepeat(change, *author, skip)) {
    return Outcome::kRefused;
  }
  if (skip == change.count) {
    return Outcome::kAlreadyHere;
  }

  std::vector<EditId> parents = change.parents;
  if (skip > 0) {
    parents.assign(1, EditId{change.first.author, have - 1});
  }
  const std::string_view letters =
      std::string_view(change.text).substr(ByteOfLetter(change.text, skip));
  if (!history_.KnowsForgotten(parents) ||
      !history_.HasRoom(change.count - skip, letters.size())) {
    return Outcome::kRefused;
  }
  std::vector<Event> events = history_.EventsOf(parents);
  history_.Add(
      {.author = author ? *author : history_.AddAuthor(change.first.author),
       .parents = std::move(events),
       .kind = change.kind,
       .at = PositionAfter(change.kind, change.at, skip),
       .count = change.count - skip,
       .text = letters});
  return Outcome::kAdded;
}

bool Merger::IsRepeat(const Change& change, int author, int count) const {
  const int end = change.first.seq + count;
  for (int number : history_.RunsBy(author, change.first.seq)) {
    const Run& run = history_.runs()[number];
    const int from = std::max(run.seq, change.first.seq);
    const int to = std::min(run.seq + run.count, end);
    if (from >= to) {
      break;
    }
    const Range events = {run.start + (from - run.seq),
                          run.start + (to - run.seq)};
    const int skip = from - change.first.seq;
    // Deleting a single letter is the same in both directions.
    const bool is_same_kind =
        run.kind == change.kind ||
        (events.count() == 1 && run.kind != Kind::kInsert &&
         change.kind != Kind::kInsert);
    if (!is_same_kind || run.Position(events.from) !=
                             PositionAfter(change.kind, change.at, skip)) {
      return false;
    }
    if (run.kind == Kind::kInsert) {
      const std::string_view letters =
          std::string_view(change.text).substr(ByteOfLetter(change.text, skip));
      if (!letters.starts_with(history_.LettersOf(run, events))) {
        return false;
      }
    }

    const Event previous = events.from - 1;
    const std::span<const Event> parents = events.from == run.start
                                               ? history_.ParentsOf(run)
                                               : std::span(&previous, 1);
    std::vector<EditId> expected = change.parents;
    if (skip > 0) {
      expected.assign(1, EditId{change.first.author, from - 1});
    }
    if (!std::ranges::is_permutation(parents, history_.EventsOf(expected))) {
      return false;
    }
  }
  return true;
}

bool Merger::Load(const Forgotten& forgotten, std::span<const Change> changes) {
  history_.StartAfter(forgotten);
  return std::ranges::all_of(changes, [this](const Change& change) {
    return Add(change) == Outcome::kAdded;
  });
}

Seen Merger::seen() const {
  Seen seen;
  for (int author = 0; author < history_.author_count(); ++author) {
    if (history_.edits_by(author) > 0) {
      seen[history_.author_name(author)] = history_.edits_by(author);
    }
  }
  return seen;
}

std::vector<Change> Merger::ChangesSince(const Seen& seen) const {
  std::vector<int> have(history_.author_count(), 0);
  std::vector<int> missing;  // The numbers of the runs to send.
  for (int author = 0; author < history_.author_count(); ++author) {
    const auto known = seen.find(history_.author_name(author));
    if (known != seen.end()) {
      have[author] = std::max(known->second, 0);
    }
    const std::span<const int> runs = history_.RunsBy(author, have[author]);
    missing.insert(missing.end(), runs.begin(), runs.end());
  }
  std::ranges::sort(missing);  // Back in the order this copy learned them.

  std::vector<Change> changes;
  for (int number : missing) {
    const Run& run = history_.runs()[number];
    const int skip = std::max(have[run.author] - run.seq, 0);
    const Range events = {run.start + skip, run.end()};
    const Event previous = events.from - 1;
    Change change = {
        .first = {history_.author_name(run.author), run.seq + skip},
        .parents = history_.IdsOf(skip > 0 ? std::span(&previous, 1)
                                           : history_.ParentsOf(run)),
        .kind = run.kind,
        .at = run.Position(events.from),
        .count = events.count(),
        .text = {}};
    if (run.kind == Kind::kInsert) {
      change.text = history_.LettersOf(run, events);
    }
    changes.push_back(std::move(change));
  }
  return changes;
}

std::optional<int> Merger::Find(const Cursor& cursor, int size) {
  const auto is_here = [this](const EditId& edit) {
    return edit.seq >= 0 && history_.Has(edit);
  };
  if (!std::ranges::all_of(cursor.parents, is_here) ||
      !history_.KnowsForgotten(cursor.parents)) {
    return std::nullopt;
  }
  const std::vector<Event> version = history_.EventsOf(cursor.parents);
  if (std::ranges::is_permutation(version, history_.heads())) {
    return cursor.at >= 0 && cursor.at <= size ? std::optional(cursor.at)
                                               : std::nullopt;
  }
  if (!ReadyWalker(history_.size(), history_.KnownTo(version), size)) {
    return std::nullopt;
  }
  return walker_->Find(version, cursor.at);
}

void Merger::Forget(const std::vector<Seen>& others) {
  history_.Forget(others);
  walker_.reset();
}

bool Merger::WorkOut(Event from, int size, std::vector<TextEdit>& edits) {
  if (history_.size() == from) {
    return true;
  }
  const int first = history_.RunHolding(from);
  const std::vector<int> known = KnownFromHereOn(history_, first);
  bool is_ready = false;  // Whether the walker is where it needs to be.
  for (int i = first; i < std::ssize(history_.runs()); ++i) {
    const Run& run = history_.runs()[i];
    const int known_later = known[i - first + 1];
    Range events = {std::max(run.start, from), run.end()};

    // Up to here nobody was typing at the same time, so the events can go
    // straight in.
    const Event settled =
        run.saw_everything() ? std::min(known_later, run.end()) : 0;
    if (settled > events.from) {
      const Range direct = {events.from, settled};
      if (!FitsInText(run, direct, size)) {
        return false;
      }
      edits.push_back(DirectEdit(history_, run, direct));
      size += run.kind == Kind::kInsert ? direct.count() : -direct.count();
      events.from = settled;
      is_ready = false;
    }
    if (events.count() == 0) {
      continue;
    }

    if (!is_ready) {
      const int known_here = run.saw_everything() ? events.from : run.known;
      const int known_to_rest = std::min(known_here, known_later);
      if (!ReadyWalker(events.from, known_to_rest, size)) {
        return false;
      }
      is_ready = true;
    }
    if (!walker_->WalkTo(events.to, &edits)) {
      return false;
    }
    size = walker_->size();
  }
  return true;
}

// Carrying on with the walker from last time is usually quickest. But if people
// have caught up with each other since, a new one has less to replay and less
// to remember.
bool Merger::ReadyWalker(Event from, int known, int size) {
  const int settled = history_.SettledBefore(from, known);
  const bool can_carry_on =
      walker_ && walker_->settled() <= settled && settled < walker_->end();
  if (!can_carry_on ||
      from - settled < (walker_->end() - walker_->settled()) / 2) {
    walker_.emplace(&history_, settled);
  }
  return walker_->WalkTo(from, nullptr) && walker_->SetSize(size);
}

void Merger::DropIdleWalker() {
  if (walker_ &&
      history_.size() - walker_->end() > walker_->end() - walker_->settled()) {
    walker_.reset();
  }
}

}  // namespace ropewalk::internal
