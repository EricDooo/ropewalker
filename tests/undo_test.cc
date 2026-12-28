// Licensed under the MIT License. See the LICENSE file.

// Undoing your own edits while others keep typing. An optional number says how
// many random rounds to do.

#include "ropewalk/internal/undo.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "ropewalk/document.h"
#include "tests/testing.h"

namespace ropewalk::testing {
namespace {

// In tests with different letters, his start at U+AC00.
bool IsBobs(const std::string& letter) {
  return static_cast<unsigned char>(letter[0]) >= 0xEA;
}

void Alone() {
  Document ann("ann");
  Check(!ann.Undo() && !ann.Redo(), "there is nothing to undo yet");
  for (int i = 0; i < 5; ++i) {
    ann.Insert(i, std::string("hello").substr(i, 1));
  }
  ann.EndUndoStep();
  for (int i = 0; i < 6; ++i) {
    ann.Insert(5 + i, std::string(" world").substr(i, 1));
  }
  ann.Erase(4, 1);
  ann.Erase(3, 1);
  ann.Erase(3, 1);
  CheckText(ann, "helworld", "letters are gone in both directions");
  Check(ann.Undo(), "deleting");
  CheckText(ann, "hello world", "deleting is one step");
  Check(ann.Undo(), "typing");
  CheckText(ann, "hello", "a step can be ended early");
  Check(ann.Redo(), "typing again");
  CheckText(ann, "hello world", "redo brings it back");
  Check(ann.Undo() && ann.Undo() && !ann.Undo(), "then nothing is left");
  CheckText(ann, "", "everything is undone");
  Check(ann.Redo() && ann.Redo() && ann.Redo() && !ann.Redo(), "all of it");
  CheckText(ann, "helworld", "everything is redone");
  ann.Undo();
  ann.Insert(0, "x");
  Check(!ann.Redo(), "a new edit ends what can be redone");
}

void WithOthers() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "one three");
  ann.EndUndoStep();
  ann.Insert(4, "two ");
  Sync(ann, bob);
  bob.Insert(6, "BOB");  // In the middle of what ann is about to undo.
  Sync(ann, bob);
  Check(ann.Undo(), "it can still be undone");
  Sync(ann, bob);
  CheckText(ann, "one BOBthree", "what bob typed stays");
  CheckText(bob, "one BOBthree", "bob sees it too");
  Check(ann.Redo(), "it can be redone");
  CheckText(ann, "one twBOBo three", "around what bob typed");
  Check(!bob.Redo() && bob.Undo(), "bob can only undo his own");
  CheckText(bob, "one three", "bob did not have ann's last step yet");
}

void RedoLater() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "one three");
  ann.EndUndoStep();
  ann.Insert(4, "two ");
  Sync(ann, bob);
  Check(ann.Undo(), "it can be undone");
  bob.Insert(0, "zero ");
  Sync(ann, bob);
  Check(ann.Redo(), "it can be redone");
  CheckText(ann, "zero one two three", "it moved along with bob's typing");
}

// Bob only types. Apart from his letters, every undo gives exactly the text
// from before.
void WhileTyping(int seed) {
  Random random(seed);
  Letters ann_letters(0x4E00);
  Letters bob_letters(0xAC00);
  Document ann("ann");
  Document bob("bob");
  const auto anns_text = [&ann] {
    std::string text;
    for (const std::string& letter : Split(ann.text())) {
      if (!IsBobs(letter)) {
        text += letter;
      }
    }
    return text;
  };
  const auto bob_types = [&] {
    if (random.OneIn(2)) {
      bob.Insert(random.Below(bob.size() + 1), bob_letters.Take(1));
      Sync(ann, bob);
    }
  };

  // Otherwise there is no telling how many steps there are.
  const bool ends_steps = random.OneIn(2);
  std::vector<std::string> texts = {""};
  int at = 0;
  for (int step = 0; step < 40; ++step) {
    at = random.OneIn(2) ? random.Below(ann.size() + 1)
                         : std::min(at, ann.size());
    if (random.OneIn(4) && at > 0) {
      ann.Erase(--at, 1);
    } else {
      const std::string typed = ann_letters.Take(1 + random.Below(2));
      ann.Insert(at, typed);
      at += static_cast<int>(Split(typed).size());
    }
    if (ends_steps) {
      ann.EndUndoStep();
      texts.push_back(anns_text());
    }
    bob_types();
  }
  const std::string last = anns_text();
  for (int round = 0; round < 2; ++round) {
    int undone = 0;
    for (; ann.Undo(); ++undone) {
      if (ends_steps) {
        Check(anns_text() == texts[texts.size() - 2 - undone],
              "undo gives the text from before");
      }
      bob_types();
    }
    Check(anns_text().empty(), "everything is undone");
    while (ann.Redo()) {
      --undone;
      if (ends_steps) {
        Check(anns_text() == texts[texts.size() - 1 - undone],
              "redo gives the text from after");
      }
      bob_types();
    }
    Check(undone == 0 && anns_text() == last, "everything is redone");
  }
}

// Without others, every undo gives exactly the text from before.
void EveryStep(int seed) {
  Random random(seed);
  Letters letters(0x4E00);
  Document ann("ann");
  std::vector<std::string> texts = {""};
  for (int step = 0; step < 60; ++step) {
    const int at = random.Below(ann.size() + 1);
    if (random.OneIn(2)) {
      ann.Erase(at, std::min(ann.size() - at, random.Below(4)));
    } else {
      ann.Insert(at, letters.Take(1 + random.Below(3)));
    }
    ann.EndUndoStep();
    if (ann.text() != texts.back()) {
      texts.push_back(ann.text());
    }
  }
  for (int round = 0; round < 3; ++round) {
    for (int i = static_cast<int>(texts.size()) - 2; i >= 0; --i) {
      Check(ann.Undo(), "there is more to undo");
      CheckText(ann, texts[i], "undo gives the text from before");
    }
    Check(!ann.Undo(), "nothing is left");
    for (int i = 1; i < std::ssize(texts); ++i) {
      Check(ann.Redo(), "there is more to redo");
      CheckText(ann, texts[i], "redo gives the text from after");
    }
    Check(!ann.Redo(), "nothing is left");
  }
}

// Bob types and undoes things at the same time, but only deletes his own
// letters. Once ann has undone everything, only her part of it is gone.
void AmongOthers(int seed) {
  Random random(seed);
  Letters old_letters(0x3400);
  Letters ann_letters(0x4E00);
  Letters bob_letters(0xAC00);
  Document start("start");
  start.Insert(0, old_letters.Take(30));
  Document ann("ann");
  Document bob("bob");
  GetNews(ann, start);
  GetNews(bob, start);
  std::set<std::string> kept;  // Bob's letters that he did not delete.
  for (int step = 0; step < 150; ++step) {
    if (random.OneIn(2)) {
      const int at = random.Below(ann.size() + 1);
      const int action = random.Below(6);
      if (action == 0) {
        ann.Undo();
      } else if (action == 1) {
        ann.Redo();
      } else if (action == 2 || action == 3) {
        const std::vector<std::string> now = Split(ann.text());
        int count = std::min(ann.size() - at, random.Below(5));
        while (count > 0 && std::any_of(now.begin() + at,
                                        now.begin() + at + count, IsBobs)) {
          --count;
        }
        ann.Erase(at, count);
      } else {
        ann.Insert(at, ann_letters.Take(1 + random.Below(4)));
      }
    } else {
      const int at = random.Below(bob.size() + 1);
      const std::vector<std::string> now = Split(bob.text());
      if (at < bob.size() && IsBobs(now[at])) {
        bob.Erase(at, 1);
        kept.erase(now[at]);
      } else {
        const std::string typed = bob_letters.Take(1 + random.Below(3));
        bob.Insert(at, typed);
        for (const std::string& letter : Split(typed)) {
          kept.insert(letter);
        }
      }
    }
    if (random.OneIn(5)) {
      GetNews(ann, bob);
    }
    if (random.OneIn(5)) {
      GetNews(bob, ann);
    }
  }
  Sync(ann, bob);
  while (ann.Undo()) {
  }
  Sync(ann, bob);
  CheckText(bob, ann.text(), "both copies agree");

  std::string old;
  std::set<std::string> bobs;
  for (const std::string& letter : Split(ann.text())) {
    if (IsBobs(letter)) {
      bobs.insert(letter);
    } else {
      old += letter;
    }
  }
  Check(bobs == kept, "bob's letters are all there");
  Check(old == start.text(), "everything of ann's is undone");
}

std::string Apply(std::string text, const std::vector<internal::Shift>& shifts,
                  char letter) {
  for (const internal::Shift& shift : shifts) {
    if (shift.count > 0) {
      text.insert(shift.at, std::string(shift.count, letter));
    } else {
      text.erase(shift.at, -shift.count);
    }
  }
  return text;
}

std::vector<internal::Shift> SomeShifts(Random& random, int size) {
  std::vector<internal::Shift> shifts;
  for (int left = random.Below(6); left > 0; --left) {
    const int at = random.Below(size + 1);
    int count = 1 + random.Below(4);
    if (random.OneIn(2)) {
      count = -std::min(count, size - at);
    }
    if (count != 0) {
      shifts.push_back({at, count});
      size += count;
    }
  }
  return shifts;
}

// The order of two lists of edits must not matter once they are crossed.
void Crossing(int seed) {
  Random random(seed);
  const std::string text = std::string("abcdefghij").substr(random.Below(10));
  const int size = static_cast<int>(text.size());
  const std::vector<internal::Shift> a = SomeShifts(random, size);
  const std::vector<internal::Shift> b = SomeShifts(random, size);
  const internal::Crossed crossed = internal::Cross(a, b);
  Check(Apply(Apply(text, a, 'A'), crossed.b, 'B') ==
            Apply(Apply(text, b, 'B'), crossed.a, 'A'),
        "both orders give the same text");
}

void RunAll(int rounds) {
  RunTest("undo alone", Alone);
  RunTest("undo with others", WithOthers);
  RunTest("redo later", RedoLater);
  RunRounds("every step", rounds, EveryStep);
  RunRounds("undo while typing", rounds, WhileTyping);
  RunRounds("undo among others", rounds, AmongOthers);
  RunRounds("crossing", rounds * 100, Crossing);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 200);
  return ropewalk::testing::ExitCode();
}
