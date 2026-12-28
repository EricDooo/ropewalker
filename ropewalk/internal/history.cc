// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/history.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <queue>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/internal/utf8.h"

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
  const auto place = numbers_.find(name);
  return place == numbers_.end() ? std::nullopt : std::optional(place->second);
}

int History::AddAuthor(std::string_view name) {
  authors_.emplace_back().name = name;
  numbers_.emplace(name, author_count() - 1);
  return author_count() - 1;
}

bool History::Has(const EditId& edit) const {
  const std::optional<int> author = FindAuthor(edit.author);
  return author && edit.seq < edits_by(*author);
}

Event History::EventOf(const EditId& edit) const {
  const int author = numbers_.find(edit.author)->second;
  if (edit.seq < authors_[author].forgotten) {
    return start_ - 1;
  }
  const Run& run = runs_[RunsBy(author, edit.seq).front()];
  return run.start + (edit.seq - run.seq);
}

std::vector<Event> History::EventsOf(std::span<const EditId> edits) const {
  std::vector<Event> events;
  for (const EditId& edit : edits) {
    events.push_back(EventOf(edit));
  }
  return JoinForgotten(events);
}

std::vector<Event> History::JoinForgotten(std::span<const Event> events) const {
  std::vector<Event> joined;
  bool has_forgotten = false;
  for (Event event : events) {
    if (event >= start_) {
      joined.push_back(event);
    } else if (!has_forgotten) {
      joined.push_back(start_ - 1);
      has_forgotten = true;
    }
  }
  return joined;
}

std::vector<EditId> History::IdsOf(std::span<const Event> events) const {
  std::vector<EditId> ids;
  for (Event event : events) {
    if (event < start_) {
      ids.insert(ids.end(), latest_forgotten_.begin(), latest_forgotten_.end());
      continue;
    }
    const Run& run = runs_[RunHolding(event)];
    ids.push_back({author_name(run.author), run.seq + (event - run.start)});
  }
  return ids;
}

std::span<const int> History::RunsBy(int author, int from_seq) const {
  if (from_seq >= edits_by(author)) {
    return {};
  }
  const std::vector<int>& own = authors_[author].runs;
  const auto after = std::ranges::upper_bound(
      own, from_seq, {}, [this](int run) { return runs_[run].seq; });
  return {after == own.begin() ? after : after - 1, own.end()};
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
    const bool carries_on = !runs_.empty() && added.parents.size() == 1 &&
                            added.parents.front() == start - 1;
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
  while (authors_.size() > mark.authors) {
    numbers_.erase(authors_.back().name);
    authors_.pop_back();
  }
  shared_parents_.resize(mark.shared_parents);
  inserted_.resize(mark.inserted);
  heads_ = mark.heads;
}

bool History::KnowsForgotten(std::span<const EditId> latest) const {
  const auto is_forgotten = [this](const EditId& edit) {
    return edit.seq < authors_[numbers_.find(edit.author)->second].forgotten;
  };
  return start_ == 0 || !std::ranges::all_of(latest, is_forgotten) ||
         std::ranges::is_permutation(latest, latest_forgotten_);
}

Forgotten History::forgotten() const {
  Forgotten forgotten = {.edits = {}, .latest = latest_forgotten_};
  for (const Author& author : authors_) {
    if (author.forgotten > 0) {
      forgotten.edits[author.name] = author.forgotten;
    }
  }
  return forgotten;
}

void History::StartAfter(const Forgotten& forgotten) {
  for (const auto& [name, edits] : forgotten.edits) {
    const std::optional<int> known = FindAuthor(name);
    Author& author = authors_[known ? *known : AddAuthor(name)];
    author.edits = edits;
    author.forgotten = edits;
    start_ += edits;
  }
  latest_forgotten_ = forgotten.latest;
  if (start_ > 0) {
    heads_ = {start_ - 1};
  }
}

int History::CountForgettable(const std::vector<Seen>& others) const {
  int count = size();
  for (const Seen& seen : others) {
    for (const auto& [name, edits] : seen) {
      const std::optional<int> author = FindAuthor(name);
      if (edits > (author ? edits_by(*author) : 0)) {
        return start_;  // Edits on their way here can build on anything.
      }
    }
    for (const Author& author : authors_) {
      const auto place = seen.find(author.name);
      const int edits = place == seen.end() ? 0 : place->second;
      if (edits < author.forgotten) {
        return start_;
      }
      if (edits < author.edits) {
        count = std::min(count, EventOf({author.name, edits}));
      }
    }
  }
  // Everything that stays has to know everything that goes.
  for (int i = static_cast<int>(runs_.size()) - 1; i >= 0; --i) {
    const Run& run = runs_[i];
    if (run.end() <= count || (run.start < count && run.saw_everything())) {
      break;
    }
    count = std::min(count, run.known);
  }
  return std::max(count, start_);
}

std::vector<Event> History::LatestBefore(Event end) const {
  std::vector<Event> latest;
  if (start_ > 0) {
    latest.push_back(start_ - 1);
  }
  for (const Run& run : runs_) {
    if (run.start >= end) {
      break;
    }
    std::erase_if(latest, [&](Event event) {
      return std::ranges::count(ParentsOf(run), event) > 0;
    });
    latest.push_back(std::min(run.end(), end) - 1);
  }
  return latest;
}

void History::CutStart(Run& run, Event event) {
  const int cut = event - run.start;
  if (run.kind == Kind::kInsert) {
    run.text += static_cast<int>(
        ByteOfLetter(std::string_view(inserted_).substr(run.text), cut));
  }
  run.at = run.Position(event);
  run.start = event;
  run.count -= cut;
  run.seq += cut;
  run.parents = 1;
  run.parent = event - 1;
  run.known = event;
}

void History::Forget(const std::vector<Seen>& others) {
  const int start = CountForgettable(others);
  if (start == start_) {
    return;
  }
  latest_forgotten_ = IdsOf(LatestBefore(start));
  const int first =
      start == size() ? static_cast<int>(runs_.size()) : RunHolding(start);
  if (start < size() && runs_[first].start < start) {
    CutStart(runs_[first], start);
  }
  runs_.erase(runs_.begin(), runs_.begin() + first);
  start_ = start;

  // Number everything that stays afresh.
  std::vector<Event> shared_parents;
  for (Author& author : authors_) {
    author.runs.clear();
    author.forgotten = author.edits;
  }
  const int first_letter =
      runs_.empty() ? static_cast<int>(inserted_.size()) : runs_.front().text;
  inserted_.erase(0, first_letter);
  for (int i = 0; i < std::ssize(runs_); ++i) {
    Run& run = runs_[i];
    run.text -= first_letter;
    run.line = std::max(run.line, start_);
    if (run.parents != 1) {
      const std::vector<Event> parents = JoinForgotten(ParentsOf(run));
      run.parents = static_cast<int16_t>(parents.size());
      run.parent = parents.size() == 1
                       ? parents.front()
                       : static_cast<int>(shared_parents.size());
      if (parents.size() != 1) {
        shared_parents.insert(shared_parents.end(), parents.begin(),
                              parents.end());
      }
    }
    Author& author = authors_[run.author];
    if (author.runs.empty()) {
      author.forgotten = run.seq;
    }
    author.runs.push_back(i);
  }
  shared_parents_ = std::move(shared_parents);
  heads_ = JoinForgotten(heads_);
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

int History::KnownTo(std::span<const Event> version) const {
  std::vector<Event> events(version.begin(), version.end());
  std::ranges::sort(events);
  int known = start_;
  for (Event event : events) {
    if (event >= start_) {
      known = std::max(known, runs_[RunHolding(event)].known);
    }
  }
  for (Event event : events) {
    if (event >= start_ && runs_[RunHolding(event)].line <= known) {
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
