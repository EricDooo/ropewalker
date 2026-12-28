// Licensed under the MIT License. See the LICENSE file.

#include "tests/testing.h"

#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/document.h"

namespace ropewalk::testing {
namespace {

// How many checks the running test has done, and how many of them went wrong.
int checks = 0;
int wrong = 0;

// How many tests had something wrong.
int failed_tests = 0;

}  // namespace

void Check(bool passed, std::string_view what) {
  ++checks;
  if (passed) {
    return;
  }
  if (wrong == 0) {
    std::cout << "wrong: " << what << '\n';
  }
  ++wrong;
}

void CheckText(const Document& document, std::string_view expected,
               std::string_view what) {
  const std::string text = document.text();
  Check(text == expected, what);
}

void RunTest(std::string_view name, const std::function<void()>& test) {
  checks = 0;
  wrong = 0;
  test();
  std::cout << (wrong == 0 ? "ok      " : "FAILED  ") << name << " (" << checks
            << " checks, " << wrong << " wrong)\n"
            << std::flush;
  if (wrong > 0) {
    ++failed_tests;
  }
}

void RunRounds(std::string_view name, int rounds,
               const std::function<void(int seed)>& test) {
  RunTest(name, [&] {
    for (int seed = 0; seed < rounds && wrong == 0; ++seed) {
      test(seed);
      if (wrong > 0) {
        std::cout << "  in round " << seed << '\n';
      }
    }
  });
}

int ExitCode() { return failed_tests == 0 ? 0 : 1; }

void GetNews(Document& to, const Document& from) {
  Check(to.Merge(from.ChangesSince(to.seen())) == MergeResult::kMerged,
        "nothing is left out");
}

void Sync(Document& a, Document& b) {
  for (auto [from, to] : {std::pair(&a, &b), std::pair(&b, &a)}) {
    const std::optional<std::vector<Change>> news =
        Unpack(Pack(from->ChangesSince(to->seen())));
    Check(news && to->Merge(*news) == MergeResult::kMerged,
          "nothing is left out");
  }
}

}  // namespace ropewalk::testing
