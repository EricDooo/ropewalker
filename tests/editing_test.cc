// Licensed under the MIT License. See the LICENSE file.

// Several people editing the same text. An optional number says how many rounds
// of random editing to do.

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/document.h"
#include "tests/testing.h"

namespace ropewalk::testing {
namespace {

void TwoPeople() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "Helo");
  Sync(ann, bob);
  ann.Insert(3, "l");
  bob.Insert(4, "!");
  Sync(ann, bob);
  CheckText(ann, "Hello!", "the paper's example");
  CheckText(bob, "Hello!", "the paper's example");
}

void SameSpot() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "[]");
  Sync(ann, bob);
  ann.Insert(1, "one ");
  ann.Insert(5, "two");
  bob.Insert(1, "three ");
  bob.Insert(7, "four");
  Sync(ann, bob);
  CheckText(ann, "[one twothree four]",
            "words typed at the same spot stay whole");
  CheckText(bob, ann.text(), "both copies agree");
}

void OverlappingDeletes() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "abcdef");
  Sync(ann, bob);
  ann.Erase(1, 3);
  bob.Erase(2, 3);
  bob.Insert(2, "X");
  Sync(ann, bob);
  CheckText(ann, "aXf", "letters deleted twice are deleted once");
  CheckText(bob, "aXf", "letters deleted twice are deleted once");
}

// Ann deletes "cdef" out of "abcdefgh", one letter at a time. Bob only sees the
// first `seen_part` of that, and types right next to it.
void HalfSeenDeletes(Kind kind, int seen_part) {
  const bool backwards = kind == Kind::kBackspace;
  Document ann("ann");
  Document bob("bob");
  Document kim("kim");
  Document zoe("zoe");
  ann.Insert(0, "abcdefgh");
  for (Document* other : {&bob, &kim, &zoe}) {
    Sync(ann, *other);
  }
  kim.Insert(4, "K");  // Between "d" and "e". Nobody sees it until the end.
  zoe.Insert(0, "Z");
  for (int i = 0; i < 4; ++i) {
    if (i == seen_part) {
      GetNews(bob, ann);
    }
    ann.Erase(backwards ? 5 - i : 2, 1);
  }
  if (seen_part == 4) {
    GetNews(bob, ann);
  }
  const std::string left =
      std::string("cdef").substr(backwards ? 0 : seen_part, 4 - seen_part);
  CheckText(bob, "ab" + left + "gh", "bob sees part of the deleting");

  const std::string typed = std::string("1234").substr(0, left.size());
  for (int i = 0; i < std::ssize(typed); ++i) {
    bob.Insert(3 + 2 * i, typed.substr(i, 1));
  }
  Sync(ann, bob);
  CheckText(ann, "ab" + typed + "gh", "typing between deleted letters stays");
  CheckText(bob, "ab" + typed + "gh", "both copies agree");

  // Zoe's own typing overlaps with all of it, and Kim's reaches her last.
  Sync(ann, zoe);
  Sync(kim, zoe);
  const auto before_kim =
      std::ranges::count_if(left, [](char letter) { return letter <= 'd'; });
  CheckText(zoe,
            "Zab" + typed.substr(0, before_kim) + "K" +
                typed.substr(before_kim) + "gh",
            "everyone's typing is next to the letters they typed it at");
}

void MissingChanges() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "first ");
  const std::vector<Change> first = ann.ChangesSince();
  const Seen seen = ann.seen();
  ann.Insert(6, "second");
  const std::vector<Change> second = ann.ChangesSince(seen);
  Check(bob.Merge(second) == MergeResult::kWaiting,
        "a change that comes too early has to wait");
  CheckText(bob, "", "a change that waits does nothing yet");
  Check(bob.seen().empty(), "it does not count as seen, so it gets sent again");
  Check(bob.Merge(first) == MergeResult::kMerged, "the first change goes in");
  CheckText(bob, "first second", "so the second one does too");
  Check(bob.Merge(second) == MergeResult::kMerged, "getting it twice is fine");
  CheckText(bob, "first second", "it still only counts once");
}

void MadeUpNames() {
  Document ann;
  Document bob;
  Check(ann.author() != bob.author() && !ann.author().empty(),
        "everyone gets a name of their own");
  ann.Insert(0, "ab");
  bob.Insert(0, "cd");
  Sync(ann, bob);
  Check(ann.size() == 4 && ann.text() == bob.text(), "both copies agree");
  std::optional<Document> opened = Document::Open(ann.Save());
  Check(opened && opened->author() != ann.author(),
        "an opened copy gets a new name");
}

// Several people type, delete, save and swap changes at random. All copies must
// end up the same.
void RandomEditing(int seed) {
  Random random(seed);
  const std::vector<std::string> words = {"a",           "bc",     "\u00e9",
                                          "\U0001F600x", "hello ", "\n"};
  const std::vector<std::string> names = {"zoe", "bob", "ann", "kim"};
  std::vector<Document> people;
  for (const std::string& name : names) {
    people.emplace_back(name);
  }

  for (int step = 0; step < 300; ++step) {
    const int who = random.Below(4);
    Document& person = people[who];
    const int size = person.size();
    const int action = random.Below(10);
    if (action < 5 || size == 0) {
      const int at = random.OneIn(3) ? 0 : random.Below(size + 1);
      person.Insert(at, words[random.Below(6)]);
    } else if (action < 7) {
      const int at = random.Below(size);
      person.Erase(at, 1 + random.Below(std::min(size - at, 5)));
    } else if (action < 8) {
      const int at = random.Below(size);
      const int count = 1 + random.Below(4);
      for (int i = 0; i < count && at - i >= 0; ++i) {
        person.Erase(at - i, 1);
      }
    } else if (action < 9) {
      GetNews(people[random.Below(4)], person);
    } else {
      std::optional<Document> opened =
          Document::Open(person.Save(), names[who]);
      Check(opened && opened->text() == person.text(),
            "a saved document opens the same");
      if (opened) {
        person = std::move(*opened);
      }
    }
  }
  for (int round = 0; round < 2; ++round) {
    for (Document& to : people) {
      for (const Document& from : people) {
        GetNews(to, from);
      }
    }
  }
  for (const Document& person : people) {
    CheckText(person, people[0].text(), "everyone ends up the same");
    Check(person.seen() == people[0].seen(), "everyone has seen the same");
  }
}

// People who type a lot and rarely share. The first only watches, and the
// second stays away until the end.
void RareSyncing(int seed) {
  Random random(seed);
  std::vector<Document> people;
  for (const char* name :
       {"watcher", "away", "zoe", "bob", "ann", "kim", "lee"}) {
    people.emplace_back(name);
  }
  people[2].Insert(0, "the text everyone starts with");
  for (Document& person : people) {
    GetNews(person, people[2]);
  }

  for (int step = 0; step < 400; ++step) {
    const int who = 1 + random.Below(6);
    Document& person = people[who];
    const int at = random.Below(person.size() + 1);
    if (random.OneIn(4)) {
      const int count = std::min(at, 1 + random.Below(6));
      for (int i = 1; i <= count; ++i) {
        person.Erase(at - i, 1);
      }
    } else {
      const char letter = static_cast<char>('a' + who);
      person.Insert(at, std::string(1 + random.Below(6), letter));
    }
    if (who > 1 && random.OneIn(8)) {
      GetNews(person, people[2 + random.Below(5)]);
    }
    if (random.OneIn(8)) {
      GetNews(people[0], people[2 + random.Below(5)]);
    }
    if (!random.OneIn(40)) {
      continue;
    }
    // Now and then, almost everyone has everything.
    for (int round = 0; round < 2; ++round) {
      for (int i = 2; i < 7; ++i) {
        GetNews(people[i], people[2 + (i - 1) % 5]);
      }
    }
  }
  for (int round = 0; round < 2; ++round) {
    for (Document& to : people) {
      for (const Document& from : people) {
        GetNews(to, from);
      }
    }
  }
  Document fresh("fresh");
  GetNews(fresh, people[0]);
  for (const Document& person : people) {
    CheckText(person, fresh.text(), "everyone ends up the same");
  }
}

void RunAll(int rounds) {
  RunTest("two people", TwoPeople);
  RunTest("typing at the same spot", SameSpot);
  RunTest("overlapping deletes", OverlappingDeletes);
  RunRounds("half-seen deleting", 5,
            [](int seen) { HalfSeenDeletes(Kind::kDelete, seen); });
  RunRounds("half-seen backspacing", 5,
            [](int seen) { HalfSeenDeletes(Kind::kBackspace, seen); });
  RunTest("missing changes", MissingChanges);
  RunTest("made-up names", MadeUpNames);
  RunRounds("random editing", rounds, RandomEditing);
  RunRounds("rare syncing", rounds, RareSyncing);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 200);
  return ropewalk::testing::ExitCode();
}
