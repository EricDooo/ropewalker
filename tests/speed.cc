// Licensed under the MIT License. See the LICENSE file.

// Shows how fast Ropewalk is on this computer. Run
// `python tests/get_test_data.py` first.

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/document.h"

namespace ropewalk {
namespace {

double Milliseconds(const std::function<void()>& run) {
  const auto start = std::chrono::steady_clock::now();
  run();
  const std::chrono::duration<double> seconds =
      std::chrono::steady_clock::now() - start;
  return seconds.count() * 1000;
}

// Writes a number with this many digits after the point.
std::string Fixed(double number, int digits) {
  char text[32];
  const auto result = std::to_chars(std::begin(text), std::end(text), number,
                                    std::chars_format::fixed, digits);
  return {text, result.ptr};
}

// Stops everything if the text is wrong, since the times mean nothing then.
void CheckSame(const Document& a, const Document& b) {
  if (a.text() == b.text()) {
    return;
  }
  std::cout << "wrong text\n";
  std::exit(1);
}

Document Recorded(const std::string& name) {
  std::ifstream file("tests/data/" + name + ".rope", std::ios::binary);
  std::optional<Document> document = Document::Open(
      std::string(std::istreambuf_iterator<char>(file), {}), "reader");
  if (document) {
    return std::move(*document);
  }
  std::cout << "run python tests/get_test_data.py first\n";
  std::exit(1);
}

// Types a real research paper again, one letter at a time.
void TimeTyping(const Document& paper) {
  const std::vector<Change> changes = paper.ChangesSince();
  Document typed("author");
  int edits = 0;
  const double time = Milliseconds([&] {
    for (const Change& change : changes) {
      const std::string_view text = change.text;
      const int step = change.kind == Kind::kDelete      ? 0
                       : change.kind == Kind::kBackspace ? -1
                                                         : 1;
      for (int i = 0; i < change.count; ++i, ++edits) {
        const int at = change.at + i * step;
        if (change.kind == Kind::kInsert) {
          typed.Insert(at, text.substr(i, 1));
        } else {
          typed.Erase(at, 1);
        }
      }
    }
  });
  CheckSame(typed, paper);
  std::cout << "typing a paper, " << edits << " edits: " << Fixed(time, 1)
            << " ms\n";
}

void TimeOpening(const Document& paper) {
  const std::string saved = paper.Save();
  std::string text;
  const double time = Milliseconds(
      [&] { text = Document::Open(saved, "reader").value().text(); });
  std::cout << "opening that paper: " << Fixed(time, 1) << " ms, "
            << saved.size() / 1000 << " KB saved\n";
}

// Merges a real history with many people in it into an empty document.
void TimeHistory(const std::string& name) {
  const Document original = Recorded(name);
  const std::vector<Change> changes = original.ChangesSince();
  std::vector<double> times;
  for (int i = 0; i < 5; ++i) {
    Document copy("reader");
    times.push_back(Milliseconds([&] { copy.Merge(changes); }));
    CheckSame(copy, original);
  }
  std::ranges::sort(times);
  int edits = 0;
  for (const auto& [author, count] : original.seen()) {
    edits += count;
  }
  std::cout << "merging all of " << name << ", " << edits
            << " edits: " << Fixed(times[2], 1) << " ms\n";
}

struct Person {
  Document document;
  int at = 0;
  int left = 0;  // How much is left of this burst of typing or deleting.
  bool typing = true;
};

// People type in short bursts. Now and then, one of them gets what another one
// has, about once every `share_every` edits.
void TimeTogether(int people, int share_every, int edits) {
  std::mt19937 generator(5);
  const auto below = [&generator](int limit) {
    return static_cast<int>(generator() % static_cast<uint32_t>(limit));
  };
  std::vector<Person> group;
  for (int i = 0; i < people; ++i) {
    group.push_back({.document = Document("person " + std::to_string(i))});
  }

  std::vector<double> merges;
  for (int i = 0; i < edits; ++i) {
    Person& person = group[below(people)];
    const Person& other = group[below(people)];
    Document& document = person.document;
    if (&person != &other && below(share_every) == 0) {
      const std::vector<Change> news =
          other.document.ChangesSince(document.seen());
      merges.push_back(Milliseconds([&] { document.Merge(news); }));
      person.left = 0;
    }
    if (person.left == 0) {
      person.at = below(document.size() + 1);
      person.left = 1 + below(20);
      person.typing = below(5) != 0 || person.at < person.left;
    }
    --person.left;
    if (person.typing) {
      document.Insert(person.at, "x");
      ++person.at;
    } else {
      --person.at;
      document.Erase(person.at, 1);
    }
  }

  Document& first = group[0].document;
  for (const Person& person : group) {
    first.Merge(person.document.ChangesSince(first.seen()));
  }
  for (Person& person : group) {
    person.document.Merge(first.ChangesSince(person.document.seen()));
    CheckSame(person.document, first);
  }
  double total = 0;
  for (double time : merges) {
    total += time;
  }
  std::cout << people << " people sharing every " << share_every
            << " edits: " << Fixed(total / std::ssize(merges), 3)
            << " ms per merge, slowest "
            << Fixed(*std::ranges::max_element(merges), 1) << " ms\n";
}

void TimeAll() {
  const Document paper = Recorded("automerge-paper");
  TimeTyping(paper);
  TimeOpening(paper);
  for (const char* name : {"ff", "git-makefile", "node_nodecc"}) {
    TimeHistory(name);
  }
  TimeTogether(2, 5, 50000);
  TimeTogether(4, 50, 50000);
  TimeTogether(8, 50, 50000);
  TimeTogether(16, 200, 50000);
}

}  // namespace
}  // namespace ropewalk

int main() { ropewalk::TimeAll(); }
