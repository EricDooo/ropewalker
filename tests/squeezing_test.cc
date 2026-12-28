// Licensed under the MIT License. See the LICENSE file.

// Making bytes smaller and getting the same ones back. An optional number says
// how many random rounds to do.

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/internal/bytes.h"
#include "ropewalk/internal/squeeze.h"
#include "tests/testing.h"

namespace ropewalk::testing {
namespace {

// Returns how many bytes it took.
int CheckRoundTrip(const std::string& bytes, const std::string& known) {
  std::string out = "before";
  internal::PutSqueezed(bytes, known, out);
  const int size = static_cast<int>(out.size()) - 6;
  out += "after";
  internal::Reader in(out);
  in.Bytes(6);
  Check(internal::ReadSqueezed(known, in) == bytes, "the same bytes come back");
  Check(in.ok() && in.Rest() == "after", "it reads exactly its own bytes");
  Check(size <= std::ssize(bytes) + 5, "it never gets much bigger");
  return size;
}

void ExtremeBytes() {
  CheckRoundTrip("", "");
  CheckRoundTrip("x", "x");
  CheckRoundTrip(std::string("\0\xFF\x80", 3), "");
  Check(CheckRoundTrip(std::string(100000, 'a'), "") < 1000,
        "one letter over and over gets tiny");

  // Each letter is much rarer than the one before, which asks for very long
  // codes.
  std::string skewed;
  for (int i = 0, count = 1, next = 1; i < 24; ++i) {
    skewed.append(count, static_cast<char>('a' + i));
    next = std::exchange(count, next) + next;
  }
  CheckRoundTrip(skewed, "");

  std::string every_byte;
  for (int i = 0; i < 1024; ++i) {
    every_byte.push_back(static_cast<char>(i * 77 + i / 256));
  }
  CheckRoundTrip(every_byte, "");
  Check(CheckRoundTrip(every_byte, every_byte) < 40,
        "bytes that the reader already has cost next to nothing");
}

// Returns bytes with some repetition in them, from very plain to very random.
std::string SomeBytes(Random& random, int size) {
  const int variety = 1 + random.Below(random.OneIn(3) ? 256 : 8);
  std::string bytes;
  while (std::ssize(bytes) < size) {
    if (!bytes.empty() && random.OneIn(6)) {
      const int from = random.Below(static_cast<int>(bytes.size()));
      bytes += bytes.substr(from, 1 + random.Below(2000));
    } else {
      bytes.push_back(static_cast<char>(random.Below(variety) * 7));
    }
  }
  bytes.resize(size);
  return bytes;
}

void RandomBytes(int seed) {
  Random random(seed);
  const std::string known = SomeBytes(random, random.Below(5000));
  std::string bytes = SomeBytes(random, random.Below(5000));
  if (random.OneIn(2) && !known.empty()) {
    bytes += known.substr(random.Below(static_cast<int>(known.size())));
  }
  CheckRoundTrip(bytes, known);

  // Damaged ones may give anything, but must never crash or get huge.
  std::string out;
  internal::PutSqueezed(bytes, known, out);
  for (int i = 0; i < 20; ++i) {
    std::string damaged = out;
    for (int left = 1 + random.Below(3); left > 0; --left) {
      damaged[random.Below(static_cast<int>(damaged.size()))] =
          static_cast<char>(random.Below(256));
    }
    internal::Reader in(damaged);
    const std::string back = internal::ReadSqueezed(known, in);
    Check(back.size() <= damaged.size() * 8 * 512, "it never gets huge");
  }
}

// Changes of every kind, including ones that nobody would really send.
void OddChanges(int seed) {
  Random random(seed);
  const auto number = [&random] {
    return random.OneIn(4) ? 0x7FFFFFFF - random.Below(3) : random.Below(50);
  };
  const std::vector<std::string> names = {"", "ann", "b\u00f6b", "zoe"};
  std::vector<Change> changes;
  for (int i = random.Below(60); i > 0; --i) {
    Change change = {.first = {names[random.Below(4)], number()},
                     .parents = {},
                     .kind = static_cast<Kind>(random.Below(3)),
                     .at = number(),
                     .count = number(),
                     .text = {}};
    if (change.kind == Kind::kInsert) {
      change.count = random.Below(9);
      change.text = std::string("\u00e9l\u00e8ve").substr(0, change.count);
      change.count = static_cast<int>(std::ranges::count_if(
          change.text, [](char byte) { return (byte & 0xC0) != 0x80; }));
    }
    for (int left = random.Below(4); left > 0; --left) {
      change.parents.push_back({names[random.Below(4)], number()});
    }
    if (random.OneIn(2) && change.first.seq > 0) {
      change.parents = {{change.first.author, change.first.seq - 1}};
    }
    changes.push_back(change);
  }
  const std::optional<std::vector<Change>> back = Unpack(Pack(changes));
  Check(back && *back == changes, "the same changes come back");
}

void RunAll(int rounds) {
  RunTest("extreme bytes", ExtremeBytes);
  RunRounds("random bytes", rounds, RandomBytes);
  RunRounds("odd changes", rounds * 5, OddChanges);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 200);
  return ropewalk::testing::ExitCode();
}
