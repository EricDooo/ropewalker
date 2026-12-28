// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/change.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/checksum.h"
#include "ropewalk/utf8.h"

namespace ropewalk {
namespace {

// Each change starts with its kind and its number of parents. This stands for
// the most common case, where the only parent is the author's previous edit.
constexpr int kOwnPrevious = 0;
constexpr int kKinds = 3;

// Small numbers take one byte, bigger ones up to five.
void PutNumber(int number, std::string& out) {
  uint32_t bits = static_cast<uint32_t>(number);
  for (; bits >= 0x80; bits >>= 7) {
    out.push_back(static_cast<char>(bits | 0x80));
  }
  out.push_back(static_cast<char>(bits));
}

void PutText(std::string_view text, std::string& out) {
  PutNumber(static_cast<int>(text.size()), out);
  out += text;
}

// Reads bytes from front to back. Once something is wrong, `ok` stays false and
// everything it reads is 0 or empty.
class Reader {
 public:
  explicit Reader(std::string_view bytes) : bytes_(bytes) {}

  int Number() {
    uint64_t number = 0;
    for (int shift = 0; shift < 35 && !bytes_.empty(); shift += 7) {
      const uint8_t byte = static_cast<uint8_t>(bytes_.front());
      bytes_.remove_prefix(1);
      number |= uint64_t{byte & 0x7Fu} << shift;
      if (byte >= 0x80) {
        continue;
      }
      if (number > std::numeric_limits<int>::max()) {
        break;
      }
      return static_cast<int>(number);
    }
    Fail();
    return 0;
  }

  std::string_view Text() {
    const size_t size = static_cast<size_t>(Number());
    if (size > bytes_.size()) {
      Fail();
    }
    if (!ok_) {
      return {};
    }
    const std::string_view text = bytes_.substr(0, size);
    bytes_.remove_prefix(size);
    return text;
  }

  void Fail() {
    ok_ = false;
    bytes_ = {};
  }

  bool ok() const { return ok_; }
  bool done() const { return bytes_.empty(); }

 private:
  std::string_view bytes_;
  bool ok_ = true;
};

std::string ReadAuthor(const std::vector<std::string>& authors, Reader& in) {
  const int number = in.Number();
  if (number < std::ssize(authors)) {
    return authors[number];
  }
  in.Fail();
  return {};
}

Change ReadChange(const std::vector<std::string>& authors, Reader& in) {
  Change change;
  const int head = in.Number();
  const int parents = head / kKinds;
  change.kind = static_cast<Kind>(head % kKinds);
  change.first.author = ReadAuthor(authors, in);
  change.first.seq = in.Number();
  if (parents == kOwnPrevious) {
    if (change.first.seq == 0) {
      in.Fail();
    }
    change.parents.push_back({change.first.author, change.first.seq - 1});
  }
  for (int left = parents; left > 1 && in.ok(); --left) {
    std::string author = ReadAuthor(authors, in);
    change.parents.push_back({std::move(author), in.Number()});
  }
  change.at = in.Number();
  if (change.kind == Kind::kInsert) {
    change.text = in.Text();
    change.count = static_cast<int>(internal::CountLetters(change.text));
  } else {
    change.count = in.Number();
  }
  return change;
}

}  // namespace

std::string Pack(std::span<const Change> changes) {
  std::vector<std::string_view> authors;
  std::string body;
  const auto put_author = [&](std::string_view name) {
    const auto place = std::ranges::find(authors, name);
    PutNumber(static_cast<int>(place - authors.begin()), body);
    if (place == authors.end()) {
      authors.push_back(name);
    }
  };

  for (const Change& change : changes) {
    const EditId& first = change.first;
    const bool own_previous = change.parents.size() == 1 &&
                              change.parents[0].author == first.author &&
                              change.parents[0].seq == first.seq - 1;
    const int parents = own_previous
                            ? kOwnPrevious
                            : static_cast<int>(change.parents.size()) + 1;
    PutNumber(parents * kKinds + static_cast<int>(change.kind), body);
    put_author(first.author);
    PutNumber(first.seq, body);
    if (!own_previous) {
      for (const EditId& parent : change.parents) {
        put_author(parent.author);
        PutNumber(parent.seq, body);
      }
    }
    PutNumber(change.at, body);
    if (change.kind == Kind::kInsert) {
      PutText(change.text, body);
    } else {
      PutNumber(change.count, body);
    }
  }

  std::string out;
  PutNumber(static_cast<int>(authors.size()), out);
  for (std::string_view author : authors) {
    PutText(author, out);
  }
  return internal::Seal(out + body);
}

std::optional<std::vector<Change>> Unpack(std::string_view bytes) {
  const std::optional<std::string_view> unsealed = internal::Unseal(bytes);
  if (!unsealed) {
    return std::nullopt;
  }
  Reader in(*unsealed);
  std::vector<std::string> authors;
  for (int left = in.Number(); left > 0 && in.ok(); --left) {
    authors.emplace_back(in.Text());
  }
  std::vector<Change> changes;
  while (!in.done()) {
    changes.push_back(ReadChange(authors, in));
  }
  if (!in.ok()) {
    return std::nullopt;
  }
  return changes;
}

}  // namespace ropewalk
