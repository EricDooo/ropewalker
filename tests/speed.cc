// Licensed under the MIT License. See the LICENSE file.

// Shows how fast Ropewalk is on this computer. Run
// `python tests/get_test_data.py` first.

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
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

// Measures five times and returns the middle one, so one hiccup doesn't count.
double UsualTime(const std::function<double()>& measure) {
  std::vector<double> times;
  for (int i = 0; i < 5; ++i) {
    times.push_back(measure());
  }
  std::ranges::sort(times);
  return times[2];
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

int CountEdits(const Document& document) {
  int edits = 0;
  for (const auto& [author, count] : document.seen()) {
    edits += count;
  }
  return edits;
}

// Makes the same edits again, one letter at a time. Makes the last 20 letters
// bold after every `format_every` edits, or never if that is 0.
Document TypeAgain(const std::vector<Change>& changes, int format_every = 0) {
  Document typed("author");
  int until_format = format_every;
  for (const Change& change : changes) {
    const std::string_view text = change.text;
    const int step = change.kind == Kind::kDelete      ? 0
                     : change.kind == Kind::kBackspace ? -1
                                                       : 1;
    for (int i = 0; i < change.count; ++i) {
      const int at = change.at + i * step;
      if (change.kind == Kind::kInsert) {
        typed.Insert(at, text.substr(i, 1));
      } else {
        typed.Erase(at, 1);
      }
      if (format_every > 0 && --until_format == 0) {
        until_format = format_every;
        typed.Format(std::max(at - 20, 0), std::min(at, 20), "bold");
      }
    }
  }
  return typed;
}

// Types a real research paper.
void TimeTyping(const Document& paper) {
  const std::vector<Change> changes = paper.ChangesSince();
  CheckSame(TypeAgain(changes), paper);

  // An idle computer needs a moment to get up to speed.
  for (double warm_up = 0; warm_up < 2000;) {
    warm_up += Milliseconds([&] { TypeAgain(changes); });
  }
  const double time =
      UsualTime([&] { return Milliseconds([&] { TypeAgain(changes); }); });
  std::cout << "typing a paper, " << CountEdits(paper)
            << " edits: " << Fixed(time, 1) << " ms\n";
}

// Types it again, but now with bold parts.
void TimeFormatting(const Document& paper) {
  const std::vector<Change> changes = paper.ChangesSince();
  const Document formatted = TypeAgain(changes, 260);
  CheckSame(formatted, paper);
  const double typing =
      UsualTime([&] { return Milliseconds([&] { TypeAgain(changes, 260); }); });
  size_t parts = 0;
  const double reading = UsualTime([&] {
    return Milliseconds([&] { parts = formatted.formatted().size(); });
  });
  std::cout << "making parts of it bold 1000 times: " << Fixed(typing, 1)
            << " ms, "
            << Fixed(static_cast<double>(formatted.Save().size()) / 1000, 0)
            << " KB saved\nreading its " << parts
            << " parts: " << Fixed(reading, 2) << " ms\n";
}

void TimeOpening(const Document& paper) {
  const std::string saved = paper.Save();
  std::string text;
  const double time = UsualTime([&] {
    return Milliseconds(
        [&] { text = Document::Open(saved, "reader").value().text(); });
  });
  std::cout << "opening that paper: " << Fixed(time, 1) << " ms, "
            << Fixed(static_cast<double>(saved.size()) / 1000, 0)
            << " KB saved\n";
}

// Merges a real history with many people in it into an empty document.
void TimeHistory(const std::string& name) {
  const Document original = Recorded(name);
  const std::vector<Change> changes = original.ChangesSince();
  const double time = UsualTime([&] {
    Document copy("reader");
    const double once = Milliseconds([&] { copy.Merge(changes); });
    CheckSame(copy, original);
    return once;
  });
  std::cout << "merging all of " << name << ", " << CountEdits(original)
            << " edits: " << Fixed(time, 1) << " ms\n";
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
  TimeFormatting(paper);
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
