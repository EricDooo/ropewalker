// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/history.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <queue>
#include <span>
#include <string_view>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/utf8.h"

namespace ropewalk::internal {
namespace {

// Who knows an event, when comparing versions a and b.
constexpr int kOnlyA = 1;
constexpr int kOnlyB = 2;
constexpr int kBoth = kOnlyA | kOnlyB;

struct Visit {
  Event event;
  int known_to;
};

struct IsOlder {
  bool operator()(const Visit& a, const Visit& b) const {
    return a.event < b.event;
  }
};

}  // namespace

bool FitsInText(const Run& run, Range events, int size) {
  const int at = run.Position(events.from);
  if (run.kind == Kind::kInsert) {
    return at <= size;
  }
  if (run.kind == Kind::kDelete) {
    return at <= size - events.count();
  }
  return at < size && events.count() - 1 <= at;
}

std::optional<int> History::FindAuthor(std::string_view name) const {
  for (int i = 0; i < author_count(); ++i) {
    if (authors_[i].name == name) {
      return i;
    }
  }
  return std::nullopt;
}

int History::AddAuthor(std::string_view name) {
  authors_.emplace_back().name = name;
  return author_count() - 1;
}

Event History::EventOf(int author, int seq) const {
  const Run& run = runs_[RunsBy(author, seq).front()];
  return run.start + (seq - run.seq);
}

std::span<const int> History::RunsBy(int author, int from_seq) const {
  if (from_seq >= edits_by(author)) {
    return {};
  }
  const std::vector<int>& own = authors_[author].runs;
  const auto after = std::ranges::upper_bound(
      own, from_seq, {}, [this](int run) { return runs_[run].seq; });
  return {after - 1, own.end()};
}

bool History::ComesFirst(Event a, Event b) const {
  const Run& first = runs_[RunHolding(a)];
  const Run& second = runs_[RunHolding(b)];
  if (first.author != second.author) {
    return author_name(first.author) < author_name(second.author);
  }
  return first.seq + (a - first.start) < second.seq + (b - second.start);
}

bool History::HasRoom(int64_t events, size_t bytes) const {
  return events <= kMostEvents - size() &&
         bytes <= std::numeric_limits<int>::max() - inserted_.size();
}

void History::Add(const NewRun& added) {
  const Event start = size();
  const Event end = start + added.count;
  if (!ExtendLast(added)) {
    const bool saw_everything =
        std::ranges::is_permutation(added.parents, heads_);
    const bool carries_on =
        added.parents.size() == 1 && added.parents.front() == start - 1;
    Run run = {.start = start,
               .count = added.count,
               .author = added.author,
               .seq = edits_by(added.author),
               .at = added.at,
               .text = static_cast<int>(inserted_.size()),
               .parent = static_cast<int>(shared_parents_.size()),
               .parents = static_cast<int16_t>(added.parents.size()),
               .kind = added.kind,
               .known = saw_everything ? start : KnownTo(added.parents),
               .line = carries_on ? runs_.back().line : start};
    if (added.parents.size() == 1) {
      run.parent = added.parents.front();
    } else {
      shared_parents_.insert(shared_parents_.end(), added.parents.begin(),
                             added.parents.end());
    }
    authors_[added.author].runs.push_back(static_cast<int>(runs_.size()));
    runs_.push_back(run);
  }

  inserted_ += added.text;
  authors_[added.author].edits += added.count;
  std::erase_if(heads_, [&added](Event head) {
    return std::ranges::find(added.parents, head) != added.parents.end();
  });
  heads_.push_back(end - 1);
}

bool History::ExtendLast(const NewRun& added) {
  if (runs_.empty()) {
    return false;
  }
  Run& last = runs_.back();
  if (last.author != added.author) {
    return false;
  }
  if (added.parents.size() != 1) {
    return false;
  }
  if (added.parents.front() != last.end() - 1) {
    return false;
  }

  // A single deleted letter can be the start of either way of deleting.
  const bool deleted_one = last.count == 1 && last.kind != Kind::kInsert;
  const bool deletes_on = added.kind == Kind::kDelete && added.at == last.at &&
                          (last.kind == Kind::kDelete || deleted_one);
  const bool deletes_back =
      (added.kind == Kind::kBackspace ||
       (added.kind == Kind::kDelete && added.count == 1)) &&
      added.at == last.at - last.count &&
      (last.kind == Kind::kBackspace || deleted_one);
  const bool types_on = added.kind == Kind::kInsert &&
                        last.kind == Kind::kInsert &&
                        added.at == last.at + last.count;
  if (deletes_on) {
    last.kind = Kind::kDelete;
  } else if (deletes_back) {
    last.kind = Kind::kBackspace;
  } else if (!types_on) {
    return false;
  }
  last.count += added.count;
  return true;
}

History::Mark History::TakeMark() const {
  return {.size = size(),
          .last_kind = runs_.empty() ? Kind::kInsert : runs_.back().kind,
          .authors = authors_.size(),
          .shared_parents = shared_parents_.size(),
          .inserted = inserted_.size(),
          .heads = heads_};
}

void History::GoBackTo(const Mark& mark) {
  while (size() > mark.size) {
    Run& last = runs_.back();
    Author& author = authors_[last.author];
    const int extra = std::min(last.count, size() - mark.size);
    author.edits -= extra;
    last.count -= extra;
    last.kind = mark.last_kind;  // This matters if part of the run stays.
    if (last.count > 0) {
      continue;
    }
    author.runs.pop_back();
    runs_.pop_back();
  }
  authors_.erase(authors_.begin() + static_cast<ptrdiff_t>(mark.authors),
                 authors_.end());
  shared_parents_.resize(mark.shared_parents);
  inserted_.resize(mark.inserted);
  heads_ = mark.heads;
}

int History::RunHolding(Event event) const {
  const auto after = std::ranges::upper_bound(runs_, event, {}, &Run::start);
  return static_cast<int>(after - runs_.begin()) - 1;
}

std::span<const Event> History::ParentsOf(const Run& run) const {
  if (run.parents == 1) {
    return {&run.parent, 1};
  }
  return std::span(shared_parents_).subspan(run.parent, run.parents);
}

int History::KnownTo(std::vector<Event> version) const {
  std::ranges::sort(version);
  int known = 0;
  for (Event event : version) {
    known = std::max(known, runs_[RunHolding(event)].known);
  }
  for (Event event : version) {
    if (runs_[RunHolding(event)].line <= known) {
      known = std::max(known, event + 1);
    }
  }
  return known;
}

std::string_view History::LettersOf(const Run& run, Range events) const {
  const std::string_view all = std::string_view(inserted_).substr(run.text);
  const std::string_view rest =
      all.substr(ByteOfLetter(all, events.from - run.start));
  return rest.substr(0, ByteOfLetter(rest, events.count()));
}

int History::SettledBefore(Event start, int known) const {
  int settled = std::min(start, known);
  while (start > settled) {
    start = runs_[RunHolding(start - 1)].line;
    const Run& first = runs_[RunHolding(start)];
    if (!first.saw_everything()) {
      settled = std::min(settled, first.known);
    }
  }
  return settled;
}

// Walks back from the newest events. Once only events that both know are left,
// they also both know everything older.
void History::Compare(std::span<const Event> a, std::span<const Event> b,
                      int settled, std::vector<Range>& only_a,
                      std::vector<Range>& only_b) const {
  std::priority_queue<Visit, std::vector<Visit>, IsOlder> visits;
  int undecided = 0;  // Visits to events that only one of them knows so far.
  const auto add_visit = [&](Event event, int known_to) {
    if (event < settled) {
      return;
    }
    visits.push({event, known_to});
    if (known_to != kBoth) {
      ++undecided;
    }
  };
  const auto next_visit = [&] {
    const Visit visit = visits.top();
    visits.pop();
    if (visit.known_to != kBoth) {
      --undecided;
    }
    return visit;
  };
  const auto note = [&](Range events, int known_to) {
    if (events.count() == 0 || known_to == kBoth) {
      return;
    }
    (known_to == kOnlyA ? only_a : only_b).push_back(events);
  };
  for (Event event : a) {
    add_visit(event, kOnlyA);
  }
  for (Event event : b) {
    add_visit(event, kOnlyB);
  }

  while (undecided > 0) {
    auto [event, known_to] = next_visit();
    const Event line = runs_[RunHolding(event)].line;
    Event end = event + 1;
    while (!visits.empty() && visits.top().event >= line) {
      const Visit other = next_visit();
      if ((known_to | other.known_to) == known_to) {
        continue;
      }
      note({other.event + 1, end}, known_to);
      end = other.event + 1;
      known_to |= other.known_to;
    }
    note({std::max(line, settled), end}, known_to);
    for (Event parent : ParentsOf(runs_[RunHolding(line)])) {
      add_visit(parent, known_to);
    }
  }
}

}  // namespace ropewalk::internal
