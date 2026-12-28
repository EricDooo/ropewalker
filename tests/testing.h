// Licensed under the MIT License. See the LICENSE file.

// The few things the tests need, so they don't depend on a testing library.

#ifndef ROPEWALK_TESTS_TESTING_H_
#define ROPEWALK_TESTS_TESTING_H_

#include <cstdint>
#include <functional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ropewalk/document.h"

namespace ropewalk::testing {

// Counts a check, and prints `what` for the first one that goes wrong in each
// test.
void Check(bool passed, std::string_view what);
void CheckText(const Document& document, std::string_view expected,
               std::string_view what);

// Runs a test and prints how it went.
void RunTest(std::string_view name, const std::function<void()>& test);

// Runs a test many times, with a different number each time.
void RunRounds(std::string_view name, int rounds,
               const std::function<void(int seed)>& test);

// Returns what `main` should: 0 if every test went well.
int ExitCode();

// Gives `to` everything it is missing.
void GetNews(Document& to, const Document& from);

// The same, both ways, as bytes.
void Sync(Document& a, Document& b);

// Makes sure that all of them have everything.
void SyncAll(std::span<Document> documents);

// Every letter from here is different, so tests can tell where each one went.
class Letters {
 public:
  explicit Letters(int first) : next_(first) {}

  // Returns the next few, as UTF-8.
  std::string Take(int count);

 private:
  int next_;
};

// Returns the letters of a text one by one.
std::vector<std::string> Split(std::string_view text);

class Random {
 public:
  explicit Random(int seed) : generator_(static_cast<uint32_t>(seed)) {}

  // Returns a number from 0 up to, but not including, `limit`.
  int Below(int limit) {
    return static_cast<int>(generator_() % static_cast<uint32_t>(limit));
  }
  bool OneIn(int chances) { return Below(chances) == 0; }

 private:
  std::mt19937 generator_;
};

}  // namespace ropewalk::testing

#endif  // ROPEWALK_TESTS_TESTING_H_
