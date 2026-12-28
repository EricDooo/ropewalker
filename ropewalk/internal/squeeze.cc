// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/squeeze.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/internal/bytes.h"

namespace ropewalk::internal {
namespace {

// Fewer bytes than this are not worth squeezing.
constexpr int kTooSmall = 64;

// There are two sets of symbols, each with its own codes. The first has every
// byte, and after those the lengths of copies. The second says how far back a
// copy starts. Lengths and distances are grouped by how many bits they have,
// and the exact number follows its symbol.
constexpr int kBytes = 256;
constexpr int kLengthGroups = 9;
constexpr int kSymbols = kBytes + kLengthGroups;
constexpr int kDistanceGroups = 31;
constexpr int kDistances = kDistanceGroups + 1;
constexpr int kSameDistance = kDistanceGroups;  // As far as the last copy.

// The longest copy is short on purpose. Otherwise a few hostile bytes could
// fill up the whole memory.
constexpr int kShortestCopy = 4;
constexpr int kLongestCopy = (1 << kLengthGroups) - 1;
constexpr int kLongestCode = 12;
constexpr int kCodeSpace = 1 << kLongestCode;

// Part of the bytes that was there before.
struct Copy {
  int at;
  int length;
  int distance;
};

int GroupOf(int number) {
  return std::bit_width(static_cast<uint32_t>(number)) - 1;
}

// Finds copies in `all` from `start` on.
class CopyFinder {
 public:
  CopyFinder(std::string_view all, int start);

  std::vector<Copy> FindAll();

 private:
  static constexpr int kMostTries = 24;

  // Returns the copy at `at` that saves the most, with length 0 if none does.
  Copy FindBest(int at) const;
  double Savings(const Copy& copy) const;
  int LengthOfCopy(int at, int distance) const;
  size_t Hash(int at) const;
  void Remember(int at);
  bool CanHash(int at) const { return at + kShortestCopy <= std::ssize(all_); }

  std::string_view all_;
  int start_;
  int last_distance_ = 0;
  int hash_bits_;             // More of them for longer texts.
  double bits_per_byte_;      // What a byte costs without copying.
  std::vector<int> newest_;   // The last place with this hash, or -1.
  std::vector<int> earlier_;  // For each place, the one before with that hash.
};

CopyFinder::CopyFinder(std::string_view all, int start)
    : all_(all),
      start_(start),
      hash_bits_(
          std::clamp(static_cast<int>(std::bit_width(all.size())), 8, 16)),
      newest_(size_t{1} << hash_bits_, -1),
      earlier_(all.size(), -1) {
  for (int at = 0; at < start; ++at) {
    Remember(at);
  }
  std::array<int, kBytes> counts = {};
  for (char byte : all.substr(start)) {
    ++counts[static_cast<uint8_t>(byte)];
  }
  const double size = static_cast<double>(all.size() - start);
  double bits = 0;
  for (int count : counts) {
    if (count > 0) {
      bits += count / size * std::log2(size / count);
    }
  }
  bits_per_byte_ = std::max(bits, 1.0);  // The shortest code has one bit.
}

std::vector<Copy> CopyFinder::FindAll() {
  std::vector<Copy> copies;
  Copy next = FindBest(start_);
  for (int at = start_; at < std::ssize(all_);) {
    const Copy copy = next;
    Remember(at);
    next = FindBest(at + 1);
    // Sometimes waiting for one more byte gives a much better copy.
    if (copy.length == 0 || Savings(next) > Savings(copy) + bits_per_byte_) {
      ++at;
      continue;
    }
    copies.push_back(copy);
    last_distance_ = copy.distance;
    for (int i = at + 1; i < at + copy.length; ++i) {
      Remember(i);
    }
    at += copy.length;
    next = FindBest(at);
  }
  return copies;
}

Copy CopyFinder::FindBest(int at) const {
  Copy best = {at, 0, 0};
  if (!CanHash(at)) {
    return best;
  }
  const auto consider = [&](int distance) {
    const Copy copy = {at, LengthOfCopy(at, distance), distance};
    if (copy.length >= kShortestCopy && Savings(copy) > Savings(best)) {
      best = copy;
    }
  };
  if (last_distance_ > 0) {
    consider(last_distance_);
  }
  int place = newest_[Hash(at)];
  for (int tries = 0; tries < kMostTries && place >= 0; ++tries) {
    consider(at - place);
    place = earlier_[place];
  }
  return best;
}

// Returns roughly how many bits a copy saves.
double CopyFinder::Savings(const Copy& copy) const {
  if (copy.length == 0) {
    return 0;
  }
  const int distance_bits =
      copy.distance == last_distance_ ? 1 : 4 + GroupOf(copy.distance);
  const int length_bits = 5 + GroupOf(copy.length);
  return copy.length * bits_per_byte_ - distance_bits - length_bits;
}

int CopyFinder::LengthOfCopy(int at, int distance) const {
  const auto end = all_.begin() + at +
                   std::min<ptrdiff_t>(kLongestCopy, std::ssize(all_) - at);
  const auto differs =
      std::mismatch(all_.begin() + at, end, all_.begin() + at - distance);
  return static_cast<int>(differs.first - all_.begin()) - at;
}

size_t CopyFinder::Hash(int at) const {
  uint32_t bytes = 0;
  std::memcpy(&bytes, &all_[at], sizeof(bytes));
  return (bytes * 0x9E3779B1u) >> (32 - hash_bits_);
}

void CopyFinder::Remember(int at) {
  if (CanHash(at)) {
    const size_t hash = Hash(at);
    earlier_[at] = std::exchange(newest_[hash], at);
  }
}

// Returns how many bits the code of each symbol gets, or 0 if it is not used.
// This is Huffman's method: keep joining the two rarest groups of symbols, and
// every time a symbol's group is joined, its code gets one bit longer.
std::vector<int> CodeLengths(std::vector<int> counts) {
  struct Group {
    int64_t count;
    std::vector<int> symbols;
    bool operator>(const Group& other) const { return count > other.count; }
  };
  while (true) {
    std::priority_queue<Group, std::vector<Group>, std::greater<>> groups;
    for (int symbol = 0; symbol < std::ssize(counts); ++symbol) {
      if (counts[symbol] > 0) {
        groups.push({counts[symbol], {symbol}});
      }
    }
    std::vector<int> lengths(counts.size(), 0);
    if (groups.size() == 1) {
      lengths[groups.top().symbols.front()] = 1;
    }
    while (groups.size() > 1) {
      Group joined = groups.top();
      groups.pop();
      joined.count += groups.top().count;
      joined.symbols.insert(joined.symbols.end(), groups.top().symbols.begin(),
                            groups.top().symbols.end());
      groups.pop();
      for (int symbol : joined.symbols) {
        ++lengths[symbol];
      }
      groups.push(std::move(joined));
    }
    if (std::ranges::max(lengths) <= kLongestCode) {
      return lengths;
    }
    // Some codes are too long. Making the counts more alike shortens those.
    for (int& count : counts) {
      count = (count + 1) / 2;
    }
  }
}

// Codes are handed out in order of length. Think of all the possible codes of
// the longest length: a code that is one bit shorter takes up two of them, one
// that is two bits shorter takes four, and so on. Returns the first one that
// each symbol takes, or nothing if they don't fit.
std::optional<std::vector<int>> CodePlaces(const std::vector<int>& lengths) {
  std::vector<int> places(lengths.size(), 0);
  int next = 0;
  for (int length = 1; length <= kLongestCode; ++length) {
    for (int symbol = 0; symbol < std::ssize(lengths); ++symbol) {
      if (lengths[symbol] == length) {
        places[symbol] = next;
        next += kCodeSpace >> length;
      }
    }
  }
  return next <= kCodeSpace ? std::optional(places) : std::nullopt;
}

class BitWriter {
 public:
  explicit BitWriter(std::string& out) : out_(out) {}

  void Put(uint32_t bits, int count) {
    waiting_ = waiting_ << count | bits;
    for (count_ += count; count_ >= 8; count_ -= 8) {
      out_.push_back(static_cast<char>(waiting_ >> (count_ - 8)));
    }
  }

  void Finish() { Put(0, (8 - count_) % 8); }

 private:
  std::string& out_;
  uint64_t waiting_ = 0;
  int count_ = 0;
};

class BitReader {
 public:
  explicit BitReader(std::string_view bytes) : bytes_(bytes) {}

  // Returns the next bits, without going past them. There can be up to 32.
  uint32_t Look(int count) {
    while (count_ < count) {
      const bool more = next_ < bytes_.size();
      waiting_ =
          waiting_ << 8 | (more ? static_cast<uint8_t>(bytes_[next_]) : 0);
      ++next_;
      count_ += 8;
    }
    return static_cast<uint32_t>(waiting_ >> (count_ - count) &
                                 ((uint64_t{1} << count) - 1));
  }

  void Skip(int count) { count_ -= count; }

  uint32_t Take(int count) {
    const uint32_t bits = Look(count);
    Skip(count);
    return bits;
  }

  // Returns whether it was asked for more bits than there are.
  bool ran_out() const { return next_ - count_ / 8 > bytes_.size(); }

 private:
  std::string_view bytes_;
  size_t next_ = 0;
  uint64_t waiting_ = 0;
  int count_ = 0;
};

// Writes symbols, after a table with the length of every code.
class Encoder {
 public:
  Encoder(const std::vector<int>& counts, BitWriter& out)
      : lengths_(CodeLengths(counts)),
        places_(CodePlaces(lengths_).value()),
        out_(out) {
    for (int i = 0; i < std::ssize(lengths_); ++i) {
      out_.Put(lengths_[i], 4);
      if (lengths_[i] > 0) {
        continue;
      }
      // Most tables have long stretches of unused symbols.
      int more = 0;
      while (more < 15 && i + 1 < std::ssize(lengths_) &&
             lengths_[i + 1] == 0) {
        ++more;
        ++i;
      }
      out_.Put(more, 4);
    }
  }

  void Put(int symbol) {
    out_.Put(places_[symbol] >> (kLongestCode - lengths_[symbol]),
             lengths_[symbol]);
  }

 private:
  std::vector<int> lengths_;
  std::vector<int> places_;
  BitWriter& out_;
};

class Decoder {
 public:
  Decoder(int symbols, BitReader& in) : in_(in), entries_(kCodeSpace) {
    std::vector<int> lengths(symbols, 0);
    for (int i = 0; i < symbols; ++i) {
      lengths[i] = static_cast<int>(in_.Take(4));
      if (lengths[i] == 0) {
        i += static_cast<int>(in_.Take(4));
      }
    }
    const std::optional<std::vector<int>> places = CodePlaces(lengths);
    for (int symbol = 0; places && symbol < symbols; ++symbol) {
      const int length = lengths[symbol];
      if (length > 0 && length <= kLongestCode) {
        std::fill_n(
            entries_.begin() + (*places)[symbol], kCodeSpace >> length,
            Entry{static_cast<int16_t>(symbol), static_cast<int16_t>(length)});
      }
    }
  }

  // Returns -1 if there is no such code.
  int Take() {
    const Entry entry = entries_[in_.Look(kLongestCode)];
    in_.Skip(entry.length);
    return entry.symbol;
  }

 private:
  struct Entry {
    int16_t symbol = -1;
    int16_t length = 0;
  };

  BitReader& in_;
  std::vector<Entry> entries_;  // One for every possible longest code.
};

// Calls `put_byte` and `put_copy` for everything in `all` from `start` on.
template <typename PutByte, typename PutCopy>
void GoThrough(std::string_view all, int start, const std::vector<Copy>& copies,
               const PutByte& put_byte, const PutCopy& put_copy) {
  int at = start;
  int last_distance = 0;
  const auto put_bytes_up_to = [&](int end) {
    for (; at < end; ++at) {
      put_byte(static_cast<uint8_t>(all[at]));
    }
  };
  for (const Copy& copy : copies) {
    put_bytes_up_to(copy.at);
    put_copy(copy, copy.distance == last_distance ? kSameDistance
                                                  : GroupOf(copy.distance));
    last_distance = copy.distance;
    at += copy.length;
  }
  put_bytes_up_to(static_cast<int>(all.size()));
}

std::string Squeeze(std::string_view bytes, std::string_view known) {
  const std::string all = std::string(known) + std::string(bytes);
  const int start = static_cast<int>(known.size());
  const std::vector<Copy> copies = CopyFinder(all, start).FindAll();

  std::vector<int> symbols(kSymbols, 0);
  std::vector<int> distances(kDistances, 0);
  GoThrough(
      all, start, copies, [&](int byte) { ++symbols[byte]; },
      [&](const Copy& copy, int distance) {
        ++symbols[kBytes + GroupOf(copy.length)];
        ++distances[distance];
      });

  std::string out;
  PutNumber(static_cast<uint32_t>(bytes.size()), out);
  BitWriter bits(out);
  Encoder symbol_codes(symbols, bits);
  Encoder distance_codes(distances, bits);
  const auto put_rest = [&](int number, int group) {
    bits.Put(static_cast<uint32_t>(number) - (1u << group), group);
  };
  GoThrough(
      all, start, copies, [&](int byte) { symbol_codes.Put(byte); },
      [&](const Copy& copy, int distance) {
        const int group = GroupOf(copy.length);
        symbol_codes.Put(kBytes + group);
        put_rest(copy.length, group);
        distance_codes.Put(distance);
        if (distance != kSameDistance) {
          put_rest(copy.distance, distance);
        }
      });
  bits.Finish();
  return out;
}

std::optional<std::string> Unsqueeze(std::string_view squeezed,
                                     std::string_view known) {
  Reader in(squeezed);
  const size_t size = known.size() + in.Bits();
  BitReader bits(in.Rest());
  Decoder symbol_codes(kSymbols, bits);
  Decoder distance_codes(kDistances, bits);
  const auto take_rest = [&bits](int group) {
    return (size_t{1} << group) + bits.Take(group);
  };

  std::string all(known);
  size_t distance = 0;
  while (all.size() < size && !bits.ran_out()) {
    const int symbol = symbol_codes.Take();
    if (symbol < 0) {
      return std::nullopt;
    }
    if (symbol < kBytes) {
      all.push_back(static_cast<char>(symbol));
      continue;
    }
    const size_t length = take_rest(symbol - kBytes);
    const int group = distance_codes.Take();
    if (group >= 0 && group != kSameDistance) {
      distance = take_rest(group);
    }
    if (group < 0 || distance == 0 || distance > all.size() ||
        length > size - all.size()) {
      return std::nullopt;
    }
    // A copy can overlap itself, which repeats the last few bytes.
    for (size_t left = length; left > 0;) {
      const size_t part = std::min(left, distance);
      all.append(all, all.size() - distance, part);
      left -= part;
    }
  }
  if (!in.ok() || all.size() != size || bits.ran_out()) {
    return std::nullopt;
  }
  all.erase(0, known.size());
  return all;
}

}  // namespace

// The lowest bit of the length says whether the bytes are squeezed.
void PutSqueezed(std::string_view bytes, std::string_view known,
                 std::string& out) {
  if (bytes.size() >= kTooSmall) {
    const std::string squeezed = Squeeze(bytes, known);
    if (squeezed.size() < bytes.size()) {
      PutNumber(static_cast<uint32_t>(squeezed.size()) << 1 | 1, out);
      out += squeezed;
      return;
    }
  }
  PutNumber(static_cast<uint32_t>(bytes.size()) << 1, out);
  out += bytes;
}

std::string ReadSqueezed(std::string_view known, Reader& in) {
  const uint32_t head = in.Bits();
  const std::string_view bytes = in.Bytes(head >> 1);
  if (head % 2 == 0) {
    return std::string(bytes);
  }
  std::optional<std::string> whole = Unsqueeze(bytes, known);
  if (!whole) {
    in.Fail();
    return {};
  }
  return std::move(*whole);
}

}  // namespace ropewalk::internal
