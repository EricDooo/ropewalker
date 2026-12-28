// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/change.h"

#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/bytes.h"
#include "ropewalk/checksum.h"
#include "ropewalk/squeeze.h"
#include "ropewalk/utf8.h"

namespace ropewalk {
namespace {

using internal::PutDifference;
using internal::PutNumber;
using internal::PutText;
using internal::Reader;

// Goes first, so a later version can tell the difference.
constexpr char kFormat = 1;

// Most changes are what you would expect after the one before: the same author
// types on, somewhere near the last spot. So only the surprises are written
// down. A change starts with its kind, plus these.
constexpr int kKind = 3;           // The bits that hold the kind.
constexpr int kOtherAuthor = 4;    // Not the author of the change before.
constexpr int kOtherNumber = 8;    // Some of their edits are not in here.
constexpr int kOtherParents = 16;  // Not just their own previous edit.
constexpr int kHeads = 32;

// What the writer and the reader both know about the changes so far.
class Known {
 public:
  // Returns the author's number, or the first free one if they are new.
  int NumberOf(std::string_view author) const {
    const auto place = numbers_.find(author);
    return place == numbers_.end() ? author_count() : place->second;
  }
  void AddAuthor(std::string_view name) {
    numbers_.emplace(name, author_count());
    authors_.push_back({.name = std::string(name)});
  }

  int author_count() const { return static_cast<int>(authors_.size()); }
  const std::string& name(int author) const { return authors_[author].name; }
  int next_seq(int author) const { return authors_[author].next_seq; }
  int last_author() const { return last_author_; }
  int next_at() const { return next_at_; }

  void Follow(int author, const Change& change) {
    last_author_ = author;
    authors_[author].next_seq = Add(change.first.seq, change.count);
    next_at_ = change.kind == Kind::kInsert ? Add(change.at, change.count)
               : change.kind == Kind::kDelete
                   ? change.at
                   : Add(change.at, 1 - change.count);
  }

 private:
  struct Author {
    std::string name;
    int next_seq = 0;
  };

  // Damaged or senseless changes can go too far. Any number is fine for those,
  // as long as the writer and the reader agree.
  static int Add(int a, int b) {
    const int64_t sum = int64_t{a} + b;
    return sum < 0 || sum > std::numeric_limits<int>::max()
               ? 0
               : static_cast<int>(sum);
  }

  std::vector<Author> authors_;
  std::map<std::string, int, std::less<>> numbers_;
  int last_author_ = -1;
  int next_at_ = 0;
};

bool FollowsItself(const Change& change) {
  return change.parents.size() == 1 &&
         change.parents[0] == EditId{change.first.author, change.first.seq - 1};
}

// Numbers that mean the same kind of thing are kept together, since those look
// alike and squeeze well.
class Writer {
 public:
  void Put(const Change& change);
  std::string Finish() const;

 private:
  int PutAuthor(std::string_view name);

  Known known_;
  std::string names_;
  std::string versions_;  // Everything about who made it after what.
  std::string kinds_;
  std::string places_;
  std::string counts_;
  std::string letters_;
};

void Writer::Put(const Change& change) {
  const auto& [first, parents, kind, at, count, text] = change;
  int head = static_cast<int>(kind);
  const int last_author = known_.last_author();
  int author = known_.NumberOf(first.author);
  if (author != last_author) {
    head += kOtherAuthor;
    author = PutAuthor(first.author);
  }
  if (first.seq != known_.next_seq(author)) {
    head += kOtherNumber;
    PutDifference(known_.next_seq(author), first.seq, versions_);
  }
  if (!FollowsItself(change)) {
    head += kOtherParents;
    PutNumber(static_cast<uint32_t>(parents.size()), versions_);
    for (const EditId& parent : parents) {
      const int other = PutAuthor(parent.author);
      PutDifference(known_.next_seq(other), parent.seq, versions_);
    }
  }
  PutNumber(static_cast<uint32_t>(head), kinds_);
  PutDifference(known_.next_at(), at, places_);
  PutNumber(
      static_cast<uint32_t>(kind == Kind::kInsert ? std::ssize(text) : count),
      counts_);
  letters_ += text;
  known_.Follow(author, change);
}

int Writer::PutAuthor(std::string_view name) {
  const int number = known_.NumberOf(name);
  PutNumber(static_cast<uint32_t>(number), versions_);
  if (number == known_.author_count()) {
    known_.AddAuthor(name);
    PutText(name, names_);
  }
  return number;
}

std::string Writer::Finish() const {
  std::string out(1, kFormat);
  for (const std::string* column :
       {&names_, &versions_, &kinds_, &places_, &counts_, &letters_}) {
    internal::PutSqueezed(*column, {}, out);
  }
  return internal::Seal(out);
}

// One of the Writer's columns.
struct Column {
  explicit Column(Reader& from)
      : bytes(internal::ReadSqueezed({}, from)), in(bytes) {}
  Column(const Column&) = delete;
  Column& operator=(const Column&) = delete;

  std::string bytes;
  Reader in;
};

// Reads what a Writer wrote, without its checksum. Once something is wrong,
// `ok` stays false.
class ChangeReader {
 public:
  explicit ChangeReader(std::string_view bytes) : in_(SkipFormat(bytes)) {}

  Change Take();
  bool ok() const;
  bool done() const { return kinds_.in.done(); }

 private:
  static Reader SkipFormat(std::string_view bytes) {
    Reader in(bytes);
    if (in.Bytes(1) != std::string_view(&kFormat, 1)) {
      in.Fail();
    }
    return in;
  }

  // Returns -1, and fails, if there is no such author.
  int TakeAuthor();

  Known known_;
  Reader in_;
  Column names_{in_};
  Column versions_{in_};
  Column kinds_{in_};
  Column places_{in_};
  Column counts_{in_};
  Column letters_{in_};
};

Change ChangeReader::Take() {
  const int head = kinds_.in.Number();
  const int author =
      (head & kOtherAuthor) != 0 ? TakeAuthor() : known_.last_author();
  if (author < 0 || head >= kHeads) {
    kinds_.in.Fail();
    return {};
  }

  Reader& versions = versions_.in;
  Change change = {.first = {known_.name(author), known_.next_seq(author)},
                   .parents = {},
                   .kind = static_cast<Kind>(head & kKind),
                   .at = places_.in.Difference(known_.next_at()),
                   .count = counts_.in.Number(),
                   .text = {}};
  if ((head & kOtherNumber) != 0) {
    change.first.seq = versions.Difference(change.first.seq);
  }
  if ((head & kOtherParents) == 0) {
    change.parents.push_back({change.first.author, change.first.seq - 1});
  } else {
    for (int left = versions.Number(); left > 0 && versions.ok(); --left) {
      const int other = TakeAuthor();
      if (other >= 0) {
        change.parents.push_back(
            {known_.name(other), versions.Difference(known_.next_seq(other))});
      }
    }
  }
  if (change.kind == Kind::kInsert) {
    change.text = letters_.in.Bytes(static_cast<uint32_t>(change.count));
    change.count = static_cast<int>(internal::CountLetters(change.text));
  }
  known_.Follow(author, change);
  return change;
}

int ChangeReader::TakeAuthor() {
  const int number = versions_.in.Number();
  if (number == known_.author_count() && versions_.in.ok()) {
    known_.AddAuthor(names_.in.Text());
  }
  if (number < known_.author_count()) {
    return number;
  }
  versions_.in.Fail();
  return -1;
}

bool ChangeReader::ok() const {
  return in_.ok() && names_.in.ok() && versions_.in.ok() && kinds_.in.ok() &&
         places_.in.ok() && counts_.in.ok() && letters_.in.ok();
}

}  // namespace

std::string Pack(std::span<const Change> changes) {
  Writer writer;
  for (const Change& change : changes) {
    writer.Put(change);
  }
  return writer.Finish();
}

std::optional<std::vector<Change>> Unpack(std::string_view bytes) {
  const std::optional<std::string_view> unsealed = internal::Unseal(bytes);
  if (!unsealed) {
    return std::nullopt;
  }
  ChangeReader reader(*unsealed);
  std::vector<Change> changes;
  while (reader.ok() && !reader.done()) {
    changes.push_back(reader.Take());
  }
  return reader.ok() ? std::optional(std::move(changes)) : std::nullopt;
}

// A cursor has the same parts as a change that types nothing.
std::string PackCursor(const Cursor& cursor) {
  const Change change = {.first = {},
                         .parents = cursor.parents,
                         .kind = Kind::kInsert,
                         .at = cursor.at,
                         .count = 0,
                         .text = {}};
  return Pack({&change, 1});
}

std::optional<Cursor> UnpackCursor(std::string_view bytes) {
  std::optional<std::vector<Change>> changes = Unpack(bytes);
  if (!changes || changes->size() != 1 || changes->front().count != 0) {
    return std::nullopt;
  }
  return Cursor{std::move(changes->front().parents), changes->front().at};
}

}  // namespace ropewalk
