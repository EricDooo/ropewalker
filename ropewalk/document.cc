// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/document.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/checksum.h"
#include "ropewalk/history.h"
#include "ropewalk/text.h"
#include "ropewalk/utf8.h"
#include "ropewalk/walker.h"

namespace ropewalk {

using internal::Event;
using internal::History;
using internal::Range;
using internal::Run;
using internal::Text;
using internal::TextEdit;
using internal::Walker;

namespace {

// Returns whether a change could ever be right, whatever the text is.
bool MakesSense(const Change& change) {
  const auto is_number = [](int64_t number) {
    return number >= 0 && number <= internal::kMostEvents;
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
  if (change.parents.size() > internal::kMostParents) {
    return false;
  }
  for (const EditId& parent : change.parents) {
    if (!is_number(parent.seq)) {
      return false;
    }
  }
  if (change.kind == Kind::kInsert) {
    return internal::IsUtf8(change.text) &&
           internal::CountLetters(change.text) == change.count;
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

class Document::Impl {
 public:
  explicit Impl(std::string_view author) : me_(history_.AddAuthor(author)) {}

  bool Insert(int at, std::string_view text);
  bool Erase(int at, int count);
  MergeResult Merge(std::span<const Change> changes);

  // Fills an empty document. Returns false if the history has gaps.
  bool Load(std::string_view text, std::span<const Change> changes);

  const History& history() const { return history_; }
  const Text& text() const { return text_; }

 private:
  enum class Outcome { kAdded, kAlreadyHere, kTooEarly, kRefused };

  // Adds a change to the history, without touching the text yet.
  Outcome Add(const Change& change);

  // Fills `edits_` with what every event from `from` on does to the text.
  // Returns false if any of them is impossible.
  bool WorkOutEdits(Event from);

  // Gets the walker up to `from`, where the text has `size` letters. Everything
  // from there on had seen the first `known` events.
  bool ReadyWalker(Event from, int known, int size);

  // Lets go of a walker that nobody has needed for a while.
  void DropIdleWalker();

  History history_;
  int me_;
  Text text_;
  std::vector<TextEdit> edits_;  // What a merge is about to do to the text.

  // This is kept between merges, so the next one can carry on from it.
  std::optional<Walker> walker_;
};

bool Document::Impl::Insert(int at, std::string_view text) {
  if (text.empty()) {
    return at >= 0 && at <= text_.size();
  }
  const int64_t letters = internal::CountLetters(text);
  if (!internal::IsUtf8(text) || !history_.HasRoom(letters, text.size())) {
    return false;
  }
  if (!text_.Insert(at, text)) {
    return false;
  }
  history_.Add({.author = me_,
                .parents = history_.heads(),
                .kind = Kind::kInsert,
                .at = at,
                .count = static_cast<int>(letters),
                .text = text});
  return true;
}

bool Document::Impl::Erase(int at, int count) {
  if (!history_.HasRoom(count, 0) || !text_.Erase(at, count)) {
    return false;
  }
  if (count == 0) {
    return true;
  }
  history_.Add({.author = me_,
                .parents = history_.heads(),
                .kind = Kind::kDelete,
                .at = at,
                .count = count,
                .text = {}});
  return true;
}

// The text is only touched at the very end, once every edit has turned out to
// be possible.
MergeResult Document::Impl::Merge(std::span<const Change> changes) {
  const History::Mark before = history_.TakeMark();
  MergeResult result = MergeResult::kMerged;
  edits_.clear();
  for (const Change& change : changes) {
    const Outcome outcome = Add(change);
    if (outcome == Outcome::kRefused) {
      result = MergeResult::kRefused;
      break;
    }
    if (outcome == Outcome::kTooEarly) {
      result = MergeResult::kIncomplete;
    }
  }
  if (result == MergeResult::kRefused || !WorkOutEdits(before.size)) {
    history_.GoBackTo(before);
    walker_.reset();
    return MergeResult::kRefused;
  }
  DropIdleWalker();
  for (const TextEdit& edit : edits_) {
    if (edit.erased > 0) {
      text_.Erase(edit.at, edit.erased);
    } else {
      text_.Insert(edit.at, edit.inserted);
    }
  }
  return result;
}

bool Document::Impl::Load(std::string_view text,
                          std::span<const Change> changes) {
  for (const Change& change : changes) {
    if (Add(change) != Outcome::kAdded) {
      return false;
    }
  }
  return text_.Insert(0, text);
}

Document::Impl::Outcome Document::Impl::Add(const Change& change) {
  if (!MakesSense(change)) {
    return Outcome::kRefused;
  }
  const std::optional<int> author = history_.FindAuthor(change.first.author);
  const int have = author ? history_.edits_by(*author) : 0;
  if (have < change.first.seq) {
    return Outcome::kTooEarly;
  }
  const int skip = have - change.first.seq;
  if (skip >= change.count) {
    return Outcome::kAlreadyHere;
  }

  std::vector<Event> parents;
  if (skip > 0) {
    parents.push_back(history_.EventOf(*author, have - 1));
  } else {
    for (const EditId& parent : change.parents) {
      const std::optional<int> other = history_.FindAuthor(parent.author);
      if (!other || parent.seq >= history_.edits_by(*other)) {
        return Outcome::kTooEarly;
      }
      parents.push_back(history_.EventOf(*other, parent.seq));
    }
  }

  const std::string_view letters =
      std::string_view(change.text)
          .substr(internal::ByteOfLetter(change.text, skip));
  if (!history_.HasRoom(change.count - skip, letters.size())) {
    return Outcome::kRefused;
  }
  history_.Add(
      {.author = author ? *author : history_.AddAuthor(change.first.author),
       .parents = std::move(parents),
       .kind = change.kind,
       .at = internal::PositionAfter(change.kind, change.at, skip),
       .count = change.count - skip,
       .text = letters});
  return Outcome::kAdded;
}

bool Document::Impl::WorkOutEdits(Event from) {
  if (history_.size() == from) {
    return true;
  }
  const int first = history_.RunHolding(from);
  const std::vector<int> known = KnownFromHereOn(history_, first);
  int size = text_.size();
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
      edits_.push_back(DirectEdit(history_, run, direct));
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
    if (!walker_->WalkTo(events.to, &edits_)) {
      return false;
    }
    size = walker_->size();
  }
  return true;
}

// Carrying on with the walker from last time is usually quickest. But if people
// have caught up with each other since, a new one has less to replay and less
// to remember.
bool Document::Impl::ReadyWalker(Event from, int known, int size) {
  const int settled = history_.SettledBefore(from, known);
  const bool can_carry_on =
      walker_ && walker_->settled() <= settled && settled < walker_->end();
  if (!can_carry_on ||
      from - settled < (walker_->end() - walker_->settled()) / 2) {
    walker_.emplace(&history_, settled);
  }
  return walker_->WalkTo(from, nullptr) && walker_->SetSize(size);
}

void Document::Impl::DropIdleWalker() {
  if (walker_ &&
      history_.size() - walker_->end() > walker_->end() - walker_->settled()) {
    walker_.reset();
  }
}

std::optional<Document> Document::Open(std::string_view saved,
                                       std::string_view author) {
  size_t size = 0;
  const char* const end = saved.data() + saved.size();
  const auto [after, error] = std::from_chars(saved.data(), end, size);
  if (error != std::errc() || after == end || *after != '\n') {
    return std::nullopt;
  }
  saved.remove_prefix(static_cast<size_t>(after + 1 - saved.data()));
  if (size > saved.size() || saved.size() - size < internal::kSealSize) {
    return std::nullopt;
  }
  size += internal::kSealSize;
  const std::optional<std::string_view> text =
      internal::Unseal(saved.substr(0, size));
  const std::optional<std::vector<Change>> changes = Unpack(saved.substr(size));
  Document document(author);
  if (!text || !internal::IsUtf8(*text) || !changes ||
      !document.impl_->Load(*text, *changes)) {
    return std::nullopt;
  }
  return document;
}

Document::Document(std::string_view author)
    : impl_(std::make_unique<Impl>(author)) {}
Document::Document(Document&&) noexcept = default;
Document& Document::operator=(Document&&) noexcept = default;
Document::~Document() = default;

bool Document::Insert(int at, std::string_view text) {
  return impl_->Insert(at, text);
}

bool Document::Erase(int at, int count) { return impl_->Erase(at, count); }

std::string Document::text() const { return impl_->text().ToString(); }

int Document::size() const { return impl_->text().size(); }

Seen Document::seen() const {
  const History& history = impl_->history();
  Seen seen;
  for (int author = 0; author < history.author_count(); ++author) {
    if (history.edits_by(author) > 0) {
      seen[history.author_name(author)] = history.edits_by(author);
    }
  }
  return seen;
}

std::vector<Change> Document::ChangesSince(const Seen& seen) const {
  const History& history = impl_->history();
  std::vector<int> have(history.author_count(), 0);
  std::vector<int> missing;  // The numbers of the runs to send.
  for (int author = 0; author < history.author_count(); ++author) {
    const auto known = seen.find(history.author_name(author));
    if (known != seen.end()) {
      have[author] = std::max(known->second, 0);
    }
    const std::span<const int> runs = history.RunsBy(author, have[author]);
    missing.insert(missing.end(), runs.begin(), runs.end());
  }
  std::ranges::sort(missing);  // Back in the order this copy learned them.

  const auto id_of = [&history](Event event) -> EditId {
    const Run& run = history.runs()[history.RunHolding(event)];
    return {history.author_name(run.author), run.seq + (event - run.start)};
  };
  std::vector<Change> changes;
  for (int number : missing) {
    const Run& run = history.runs()[number];
    const int skip = std::max(have[run.author] - run.seq, 0);
    const Range events = {run.start + skip, run.end()};
    Change change = {.first = id_of(events.from),
                     .parents = {},
                     .kind = run.kind,
                     .at = run.Position(events.from),
                     .count = events.count(),
                     .text = {}};
    if (skip > 0) {
      change.parents.push_back(id_of(events.from - 1));
    } else {
      for (Event parent : history.ParentsOf(run)) {
        change.parents.push_back(id_of(parent));
      }
    }
    if (run.kind == Kind::kInsert) {
      change.text = history.LettersOf(run, events);
    }
    changes.push_back(std::move(change));
  }
  return changes;
}

MergeResult Document::Merge(std::span<const Change> changes) {
  return impl_->Merge(changes);
}

// The finished text comes first, so opening a document never has to replay its
// history.
std::string Document::Save() const {
  const std::string text = this->text();
  return std::to_string(text.size()) + '\n' + internal::Seal(text) +
         Pack(ChangesSince());
}

}  // namespace ropewalk
