// Licensed under the MIT License. See the LICENSE file.

// Documents recorded with other programs. Replaying their history must arrive
// at the same text. Run `python tests/get_test_data.py` first to get them.

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/document.h"
#include "tests/testing.h"

namespace ropewalk::testing {
namespace {

std::string ReadData(const std::string& name) {
  std::ifstream file("tests/data/" + name, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

void Replay(const std::string& saved, const std::string& name) {
  const std::optional<Document> document = Document::Open(saved, "reader");
  Check(document.has_value(), name + " opens");
  if (!document) {
    return;
  }
  Document copy("reader");
  GetNews(copy, *document);
  CheckText(copy, document->text(), name + " in one go");
}

// Merges a document a few changes at a time.
void ReplayInParts(const std::string& saved, const std::string& name,
                   size_t part) {
  const std::optional<Document> document = Document::Open(saved, "reader");
  if (!document) {
    return;
  }
  const std::vector<Change> changes = document->ChangesSince();
  const std::span<const Change> all = changes;
  Document copy("reader");
  for (size_t from = 0; from < all.size(); from += part) {
    copy.Merge(all.subspan(from, std::min(part, all.size() - from)));
  }
  CheckText(copy, document->text(), name + " in parts");
}

void KnownAnswers(const std::string& cases) {
  int number = 0;
  for (size_t at = 0; at < cases.size(); ++number) {
    const size_t line = cases.find('\n', at);
    const size_t size = static_cast<size_t>(std::atoi(&cases[at]));
    const std::string saved = cases.substr(line + 1, size);
    const std::string name = "case " + std::to_string(number);
    Replay(saved, name);
    ReplayInParts(saved, name, 1);
    ReplayInParts(saved, name, 7);
    at = line + 1 + size;
  }
  Check(number == 1000, "all the cases ran");
}

void RunAll() {
  const std::string cases = ReadData("conformance.bin");
  if (cases.empty()) {
    std::cout << "skipped: run python tests/get_test_data.py first\n";
    return;
  }
  RunTest("1,000 known answers", [&cases] { KnownAnswers(cases); });
  for (const char* name :
       {"automerge-paper", "ff", "git-makefile", "node_nodecc", "rustcode",
        "seph-blog1", "sveltecomponent"}) {
    RunTest(name,
            [name] { Replay(ReadData(std::string(name) + ".rope"), name); });
  }
}

}  // namespace
}  // namespace ropewalk::testing

int main() {
  ropewalk::testing::RunAll();
  return ropewalk::testing::ExitCode();
}
