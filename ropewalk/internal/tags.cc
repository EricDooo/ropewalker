// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/tags.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "ropewalk/format.h"
#include "ropewalk/internal/undo.h"
#include "ropewalk/internal/utf8.h"

namespace ropewalk::internal {
namespace {

// An opening tag is `kOpen number kNext author kNext name kNext value kEnd`. A
// closing tag starts with one of the other two, and ends after the author.
constexpr std::string_view kOpen = "\uFDD0";
constexpr std::string_view kClose = "\uFDD1";
constexpr std::string_view kCloseGrowing = "\uFDD2";
constexpr std::string_view kNext = "\uFDD3";
constexpr std::string_view kEnd = "\uFDD4";

// Each of them starts with these bytes.
constexpr std::string_view kFirstBytes = kOpen.substr(0, 2);

// Returns the byte where the next of these letters starts, from `from` on.
size_t FindTagLetter(std::string_view text, size_t from) {
  while (true) {
    from = text.find(kFirstBytes, from);
    if (from == std::string_view::npos) {
      return from;
    }
    const std::string_view letter = text.substr(from, kOpen.size());
    if (letter >= kOpen && letter <= kEnd) {
      return from;
    }
    ++from;
  }
}

std::string_view LetterAt(std::string_view text, size_t byte) {
  return text.substr(byte, kOpen.size());
}

// Returns the parts of the tag that a text starts with, or nothing if the tag
// is not whole. Sets `bytes` to its length.
std::vector<std::string_view> CutUp(std::string_view text, size_t& bytes) {
  std::vector<std::string_view> parts;
  bytes = kOpen.size();
  if (LetterAt(text, 0) == kNext || LetterAt(text, 0) == kEnd) {
    return {};
  }
  for (size_t from = kOpen.size();;) {
    const size_t to = FindTagLetter(text, from);
    if (to == std::string_view::npos) {
      return {};
    }
    parts.push_back(text.substr(from, to - from));
    from = to + kOpen.size();
    if (LetterAt(text, to) == kEnd) {
      bytes = from;
      return parts;
    }
    if (LetterAt(text, to) != kNext) {
      return {};
    }
  }
}

std::optional<FormatId> ReadId(std::string_view number,
                               std::string_view author) {
  const char* const end = number.data() + number.size();
  int value = 0;
  const auto [stop, error] = std::from_chars(number.data(), end, value);
  if (error != std::errc() || stop != end) {
    return std::nullopt;
  }
  return FormatId(value, author);
}

std::string Join(std::initializer_list<std::string_view> parts) {
  std::string all;
  for (std::string_view part : parts) {
    all += part;
  }
  return all;
}

// Adds an edit that takes letters out, or makes the last one do that too.
void TakeOut(int from, int to, std::vector<OwnEdit>& edits) {
  if (from >= to) {
    return;
  }
  if (!edits.empty() && edits.back().at + edits.back().erased == from) {
    edits.back().erased += to - from;
    return;
  }
  edits.push_back({.at = from, .erased = to - from, .inserted = {}});
}

}  // namespace

bool HasTagLetters(std::string_view text) {
  // Most texts are a single key press, which is too short for one.
  return text.size() >= kOpen.size() &&
         FindTagLetter(text, 0) != std::string_view::npos;
}

void Tags::Read(std::string_view text) {
  tags_.clear();
  formats_.clear();
  hidden_ = 0;
  is_outdated_ = false;
  std::map<FormatId, int> numbers;  // Of the formats.
  int place = 0;
  for (size_t done = 0;;) {
    const size_t start = FindTagLetter(text, done);
    if (start == std::string_view::npos) {
      return;
    }
    place += static_cast<int>(CountLetters(text.substr(done, start - done)));
    size_t bytes = 0;
    const auto parts = CutUp(text.substr(start), bytes);
    const std::string_view kind = LetterAt(text, start);
    done = start + bytes;

    const int number = static_cast<int>(tags_.size());
    const auto letters = CountLetters(text.substr(start, bytes));
    Tag tag = {.place = place,
               .letters = static_cast<int>(letters),
               .hidden_before = hidden_,
               .format = -1,
               .grows = kind == kCloseGrowing};
    const std::optional<FormatId> id = parts.size() == (kind == kOpen ? 4 : 2)
                                           ? ReadId(parts[0], parts[1])
                                           : std::nullopt;
    if (id && kind == kOpen) {
      const auto [format, is_new] =
          numbers.try_emplace(*id, static_cast<int>(formats_.size()));
      if (is_new) {
        formats_.push_back({.id = *id,
                            .name = std::string(parts[2]),
                            .value = std::string(parts[3]),
                            .first = number});
      }
      tag.format = format->second;
    } else if (id && numbers.contains(*id)) {
      tag.format = numbers[*id];
      formats_[tag.format].last = number;
    }
    tags_.push_back(tag);
    hidden_ += tag.letters;
    place += tag.letters;
  }
}

void Tags::Note(int place, int erased, std::string_view inserted) {
  if (HasTagLetters(inserted)) {
    is_outdated_ = true;
  }
  if (is_outdated_ || tags_.empty()) {
    return;
  }
  const auto next = std::ranges::upper_bound(tags_, place, {}, &Tag::end);
  if (next != tags_.end() && next->place < place + erased) {
    is_outdated_ = true;
    return;
  }
  const int change = static_cast<int>(CountLetters(inserted)) - erased;
  for (auto tag = next; tag != tags_.end(); ++tag) {
    tag->place += change;
  }
}

int Tags::PlaceAfterLetterBefore(int at) const {
  const auto next = std::ranges::lower_bound(tags_, at, {}, &Tag::position);
  return at + (next == tags_.end() ? hidden_ : next->hidden_before);
}

int Tags::PlaceBeforeLetter(int at) const {
  const auto next = std::ranges::upper_bound(tags_, at, {}, &Tag::position);
  return at + (next == tags_.end() ? hidden_ : next->hidden_before);
}

// New letters belong to the one before them. So they go right after it, except
// that they go past the end of a format that does not grow.
int Tags::PlaceToType(int at) const {
  int place = PlaceAfterLetterBefore(at);
  const auto next = std::ranges::lower_bound(tags_, at, {}, &Tag::position);
  for (auto tag = next; tag != tags_.end() && tag->position() == at; ++tag) {
    if (tag->grows || tag->format < 0) {
      continue;
    }
    const Format& format = formats_[tag->format];
    if (format.last == tag - tags_.begin() &&
        tags_[format.first].position() < at) {
      place = tag->end();
    }
  }
  return place;
}

int Tags::PositionOf(int place) const {
  const auto next = std::ranges::upper_bound(tags_, place, {}, &Tag::end);
  if (next == tags_.end()) {
    return place - hidden_;
  }
  return std::min(place, next->place) - next->hidden_before;
}

bool Tags::IsWithin(const Format& format, int at, int count) const {
  return format.last >= 0 && tags_[format.first].position() >= at &&
         tags_[format.last].position() <= at + count;
}

std::vector<OwnEdit> Tags::Erase(int at, int count) const {
  std::vector<OwnEdit> edits;
  int next = PlaceBeforeLetter(at);
  auto tag = std::ranges::lower_bound(tags_, at, {}, &Tag::position);
  for (; tag != tags_.end() && tag->position() <= at + count; ++tag) {
    TakeOut(next, tag->place, edits);
    if (tag->format >= 0 && IsWithin(formats_[tag->format], at, count)) {
      TakeOut(tag->place, tag->end(), edits);
    }
    next = std::max(next, tag->end());
  }
  TakeOut(next, PlaceAfterLetterBefore(at + count), edits);
  std::ranges::reverse(edits);  // So the earlier places stay right.
  return edits;
}

bool Tags::HasAlready(const NewFormat& added) const {
  const int from = PlaceBeforeLetter(added.at);
  const int to = PlaceAfterLetterBefore(added.at + added.count);
  return std::ranges::all_of(Stretches(to), [&](const Stretch& stretch) {
    const auto value = stretch.formats.find(added.name);
    return stretch.place + stretch.count <= from ||
           (value == stretch.formats.end() ? added.value.empty()
                                           : added.value == value->second);
  });
}

std::vector<OwnEdit> Tags::Add(const NewFormat& added) const {
  if (HasAlready(added)) {
    return {};
  }
  std::vector<OwnEdit> edits;
  bool is_needed = !added.value.empty();
  const int end = added.at + added.count;
  for (const Tag& tag : tags_) {
    if (tag.format < 0 || formats_[tag.format].name != added.name) {
      continue;
    }
    const Format& format = formats_[tag.format];
    if (IsWithin(format, added.at, added.count)) {
      edits.push_back({.at = tag.place, .erased = tag.letters, .inserted = {}});
    } else if (format.last >= 0 && tags_[format.first].position() < end &&
               tags_[format.last].position() > added.at) {
      is_needed = true;  // To take a format off, there has to be one.
    }
  }
  if (is_needed) {
    const bool grows = added.edge == Edge::kGrows;
    const std::string number = std::to_string(added.id.first);
    const std::string_view author = added.id.second;
    edits.push_back({.at = PlaceToType(end),
                     .erased = 0,
                     .inserted = Join({grows ? kCloseGrowing : kClose, number,
                                       kNext, author, kEnd})});
    edits.push_back({.at = PlaceBeforeLetter(added.at),
                     .erased = 0,
                     .inserted = Join({kOpen, number, kNext, author, kNext,
                                       added.name, kNext, added.value, kEnd})});
  }
  // From the last to the first, so the earlier places stay right.
  std::ranges::stable_sort(edits, std::greater(), &OwnEdit::at);
  return edits;
}

std::vector<Stretch> Tags::Stretches(int size) const {
  std::vector<Stretch> stretches;
  // The formats around the current place. Of each name, the last one counts.
  std::map<std::string_view, std::map<FormatId, std::string_view>> around;
  int next = 0;
  const auto add_until = [&](int end) {
    if (next >= end) {
      return;
    }
    Formats formats;
    for (const auto& [name, values] : around) {
      if (!values.empty() && !values.rbegin()->second.empty()) {
        formats.emplace(name, values.rbegin()->second);
      }
    }
    stretches.push_back({next, end - next, std::move(formats)});
  };

  for (int i = 0; i < static_cast<int>(tags_.size()); ++i) {
    add_until(std::min(tags_[i].place, size));
    next = tags_[i].end();
    if (tags_[i].format < 0) {
      continue;
    }
    const Format& format = formats_[tags_[i].format];
    if (i == format.first && format.last >= 0) {
      around[format.name].emplace(format.id, format.value);
    } else if (i == format.last) {
      around[format.name].erase(format.id);
    }
  }
  add_until(size);
  return stretches;
}

}  // namespace ropewalk::internal
