// Licensed under the MIT License. See the LICENSE file.

// The few things the tests need, so they don't depend on a testing library.

#ifndef ROPEWALK_TESTS_TESTING_H_
#define ROPEWALK_TESTS_TESTING_H_

#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <string_view>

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
