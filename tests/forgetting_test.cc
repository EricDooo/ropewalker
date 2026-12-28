// Licensed under the MIT License. See the LICENSE file.

// Forgetting the history that everyone has. An optional number says how many
// random rounds to do.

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

void Simple() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, std::string(1000, 'a'));
  ann.Erase(3, 990);
  Sync(ann, bob);
  const Cursor old_cursor = ann.CursorAt(2);
  ann.Insert(0, "x");
  const Seen seen = bob.seen();
  const Cursor cursor = ann.CursorAt(2);
  ann.Forget({seen});
  CheckText(ann, "xaaaaaaaaaa", "the text stays");
  Check(ann.ChangesSince().size() == 1, "only the new edit is left");
  Check(ann.Remembers(seen) && !ann.Remembers({}), "bob can still catch up");
  Check(ann.Find(cursor) == 2, "cursors still work");
  Check(ann.Find(old_cursor) == 3, "even from right before");
  Sync(ann, bob);
  CheckText(bob, ann.text(), "both copies agree");

  bob.Insert(0, "b");
  Sync(ann, bob);
  bob.Forget({ann.seen()});
  Check(bob.ChangesSince().empty(), "everything can be forgotten");
  ann.Insert(1, "c");
  bob.Insert(1, "d");
  Sync(ann, bob);
  CheckText(ann, "bcdxaaaaaaaaaa", "they can go on together");
  CheckText(bob, ann.text(), "both copies agree");
  Check(!bob.Find(old_cursor), "that moment is forgotten");
}

// Bob saw only part of what ann typed or deleted in one go.
void HalfForgotten() {
  for (const bool types : {true, false}) {
    Document ann("ann");
    Document bob("bob");
    ann.Insert(0, "0123456789");
    ann.Insert(5, "ab");
    if (!types) {
      ann.Erase(9, 1);
      ann.Erase(8, 1);
    }
    Sync(ann, bob);
    if (types) {
      ann.Insert(7, "cd");
    } else {
      ann.Erase(7, 1);
    }
    bob.Insert(2, "B");
    ann.Forget({bob.seen()});  // Bob's letter is still on its way.
    Check(ann.Remembers({}), "nothing can be forgotten yet");
    bob.Undo();
    Document late("late");
    GetNews(late, ann);
    Seen seen = ann.seen();
    seen["ann"] -= types ? 2 : 1;
    ann.Forget({seen});
    Check(ann.ChangesSince().size() == 1, "only the last part is left");
    Sync(ann, bob);
    CheckText(ann, late.text(), "bob's undone letter changes nothing");
    CheckText(bob, late.text(), "both copies agree");
  }
}

void TooOld() {
  Document ann("ann");
  Document bob("bob");
  Document kim("kim");
  ann.Insert(0, "abc");
  Sync(ann, bob);
  Sync(ann, kim);
  kim.Insert(1, "K");  // Nobody told the others that she is still typing.
  ann.Insert(3, "d");
  Sync(ann, bob);
  ann.Forget({bob.seen()});
  const std::string before = ann.Save();
  Check(ann.Merge(kim.ChangesSince(ann.seen())) == MergeResult::kRefused,
        "her edit builds on something forgotten");
  Check(ann.Save() == before, "a refused change leaves no trace");
  Check(!ann.Remembers(kim.seen()), "she can't catch up either");
  Check(bob.Merge(kim.ChangesSince(bob.seen())) == MergeResult::kMerged,
        "bob still remembers");
}

// Kim has seen everything, but made an edit before that. While it has not
// arrived, it could still need old history.
void OnItsWay() {
  Document ann("ann");
  Document kim("kim");
  ann.Insert(0, "abc");
  Sync(ann, kim);
  kim.Insert(1, "K");
  ann.Insert(3, "d");
  GetNews(kim, ann);
  ann.Forget({kim.seen()});
  Check(ann.ChangesSince().size() == 1 && ann.Remembers({}),
        "nothing is forgotten yet");
  Sync(ann, kim);
  CheckText(ann, "aKbcd", "kim's edit still goes in");
  ann.Forget({kim.seen()});
  Check(ann.ChangesSince().empty(), "now it can all go");
}

// Some people forget, others don't, and everyone still has to agree.
void RandomForgetting(int seed) {
  Random random(seed);
  Letters letters(0x4E00);
  const std::vector<std::string> names = {"zoe", "bob", "ann", "kim"};
  std::vector<Document> people;
  for (const std::string& name : names) {
    people.emplace_back(name);
  }
  std::vector<int> places(people.size(), 0);
  int forgot = 0;
  // The last one never forgets anything.
  const auto forget = [&](int who) {
    Document& person = people[who];
    std::vector<Seen> others;
    for (const Document& other : people) {
      if (&other != &person) {
        others.push_back(other.seen());
      }
    }
    const size_t before = person.ChangesSince().size();
    const std::string text = person.text();
    const Seen seen = person.seen();
    person.Forget(others);
    forgot += person.ChangesSince().size() < before ? 1 : 0;
    CheckText(person, text, "forgetting does not change the text");
    Check(person.seen() == seen, "it still counts as seen");
  };
  for (int step = 0; step < 250; ++step) {
    const int who = random.Below(4);
    Document& person = people[who];
    int& at = places[who];  // Often right after the last edit.
    at = random.OneIn(2) ? random.Below(person.size() + 1)
                         : std::min(at, person.size());
    if (random.OneIn(3)) {
      const int count = std::min(at, random.Below(4));
      for (int i = 0; i < count; ++i) {
        person.Erase(--at, 1);
      }
    } else if (random.OneIn(8)) {
      person.Undo();
    } else {
      const int count = 1 + random.Below(3);
      person.Insert(at, letters.Take(count));
      at += count;
    }
    if (random.OneIn(2)) {
      GetNews(people[random.Below(4)], person);
    }
    if (random.OneIn(25)) {
      SyncAll(people);
      forget(random.Below(3));
    }
    if (random.OneIn(6)) {
      forget(random.Below(3));
    }
    if (random.OneIn(10)) {
      std::optional<Document> opened =
          Document::Open(person.Save(), names[who]);
      Check(opened && opened->text() == person.text() &&
                opened->seen() == person.seen() &&
                opened->ChangesSince() == person.ChangesSince(),
            "a saved document opens the same");
      if (opened) {
        person = std::move(*opened);
      }
    }
  }
  SyncAll(people);
  Check(forgot > 0, "somebody forgot something");
  Document fresh("fresh");
  GetNews(fresh, people[3]);
  for (const Document& person : people) {
    CheckText(person, fresh.text(), "everyone ends up the same");
    Check(person.seen() == fresh.seen(), "everyone has seen the same");
  }
}

void RunAll(int rounds) {
  RunTest("simple forgetting", Simple);
  RunTest("half forgotten", HalfForgotten);
  RunTest("too old", TooOld);
  RunTest("on its way", OnItsWay);
  RunRounds("random forgetting", rounds, RandomForgetting);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 200);
  return ropewalk::testing::ExitCode();
}
