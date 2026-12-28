// Licensed under the MIT License. See the LICENSE file.

// Cursors that stay at the same letter. An optional number says how many random
// rounds to do.

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/document.h"
#include "tests/testing.h"

namespace ropewalk::testing {
namespace {

void Simple() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "hello world");
  Sync(ann, bob);
  const Cursor cursor = ann.CursorAt(5);
  Check(ann.Find(cursor) == 5, "nothing has changed yet");
  bob.Insert(0, "oh, ");
  bob.Erase(9, 6);
  Sync(ann, bob);
  CheckText(ann, "oh, hello", "bob's edits are in");
  Check(ann.Find(cursor) == 9, "it is still behind the same letter");
  Check(UnpackCursor(PackCursor(cursor)) == cursor, "cursors can be sent");
  Check(bob.Find(cursor) == 9, "others find the same place");

  Document kim("kim");
  Check(!kim.Find(cursor), "kim does not know that text yet");
  Check(!ann.Find({cursor.parents, 12}), "that is past the end");
  Check(!ann.Find({cursor.parents, -1}), "that is before the start");
  Check(!ann.Find({{{"ann", -1}}, 0}), "there is no such edit");
  Check(!UnpackCursor("") && !UnpackCursor(Pack(ann.ChangesSince())),
        "other bytes are not cursors");
}

struct Marked {
  Cursor cursor;
  std::string before;  // The letter right before it, or nothing at the start.
};

// Every letter is different, so it is easy to see where a cursor has to be.
void RandomTracking(int seed) {
  Random random(seed);
  Letters letters(0x4E00);
  std::vector<Document> people;
  for (const char* name : {"zoe", "bob", "ann", "kim"}) {
    people.emplace_back(name);
  }
  std::vector<Marked> marks;
  const auto check = [&](Document& person, const Marked& mark) {
    const std::optional<int> at = person.Find(mark.cursor);
    if (!at) {
      return;  // This person has not got those edits yet.
    }
    const std::vector<std::string> now = Split(person.text());
    const auto place = std::ranges::find(now, mark.before);
    if (mark.before.empty()) {
      Check(*at == 0, "the start stays the start");
    } else if (place != now.end()) {
      Check(*at == place - now.begin() + 1, "it is behind the same letter");
    } else {
      Check(*at >= 0 && *at <= std::ssize(now), "it is inside the text");
    }
  };

  for (int step = 0; step < 150; ++step) {
    Document& person = people[random.Below(4)];
    const int at = random.Below(person.size() + 1);
    if (random.OneIn(3)) {
      person.Erase(at, std::min(person.size() - at, random.Below(5)));
    } else {
      person.Insert(at, letters.Take(1 + random.Below(4)));
    }
    if (random.OneIn(4)) {
      GetNews(people[random.Below(4)], person);
    }
    if (random.OneIn(4)) {
      const int here = random.Below(person.size() + 1);
      marks.push_back(
          {person.CursorAt(here),
           here == 0 ? std::string() : Split(person.text())[here - 1]});
    }
    if (!marks.empty() && random.OneIn(2)) {
      check(people[random.Below(4)],
            marks[random.Below(static_cast<int>(marks.size()))]);
    }
  }
  SyncAll(people);
  for (const Marked& mark : marks) {
    const std::optional<int> at = people[0].Find(mark.cursor);
    Check(at.has_value(), "everyone has all the edits now");
    for (Document& person : people) {
      check(person, mark);
      Check(person.Find(mark.cursor) == at, "everyone finds the same place");
    }
  }
  // Looking must not change anything.
  people[0].Insert(0, letters.Take(1));
  SyncAll(people);
  for (const Document& person : people) {
    CheckText(person, people[0].text(), "everyone ends up the same");
  }
}

void RunAll(int rounds) {
  RunTest("simple cursors", Simple);
  RunRounds("random cursors", rounds, RandomTracking);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 200);
  return ropewalk::testing::ExitCode();
}
