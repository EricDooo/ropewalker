// Licensed under the MIT License. See the LICENSE file.

// Edits that are impossible, senseless or damaged. They must be refused without
// leaving a trace. An optional number says how many random rounds to do.

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/checksum.h"
#include "ropewalk/document.h"
#include "tests/testing.h"

namespace ropewalk::testing {
namespace {

constexpr int kHuge = std::numeric_limits<int>::max();

void OwnMistakes() {
  Document ann("ann");
  Check(ann.Insert(0, "a\u00e9\U0001F600b"), "ordinary typing works");
  Check(ann.size() == 4, "positions count letters, not bytes");
  const std::string saved = ann.Save();
  for (int at : {-1, 5, kHuge, -kHuge}) {
    Check(!ann.Insert(at, "x"), "typing outside the text is refused");
    Check(!ann.Erase(at, 1), "deleting outside the text is refused");
  }
  for (int count : {5, kHuge, -1, -kHuge}) {
    Check(!ann.Erase(0, count), "deleting too much is refused");
  }
  for (const char* broken : {"\x80", "\xC3", "\xC0\x80", "\xED\xA0\x80",
                             "\xF4\x90\x80\x80", "\xFF"}) {
    Check(!ann.Insert(0, broken), "text that is not UTF-8 is refused");
  }
  Check(ann.Save() == saved, "a refused edit changes nothing");
}

void CutShort() {
  Document ann("ann");
  ann.Insert(0, "one");
  ann.Erase(1, 1);
  const std::string saved = ann.Save();
  const std::string sent = Pack(ann.ChangesSince());
  for (int cut = 0; cut < std::ssize(saved); ++cut) {
    Check(!Document::Open(saved.substr(0, cut), "bob"),
          "a cut-short file is refused");
  }
  for (int cut = 0; cut < std::ssize(sent); ++cut) {
    Check(!Unpack(sent.substr(0, cut)), "cut-short changes are refused");
  }
  for (const char* not_saved : {"", "\n", "x\n", "-1\nabc", "1", "9\nabc"}) {
    Check(!Document::Open(not_saved, "bob"), "other files are refused");
  }
}

// Changes that make no sense, whatever the text is. They come together with
// good news, which is then refused too.
void SenselessChanges() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "abc");
  ann.Erase(1, 1);
  Sync(ann, bob);
  ann.Erase(0, 1);
  const std::vector<Change> news = ann.ChangesSince(bob.seen());
  const std::string before = bob.Save();

  const auto check = [&](const char* what,
                         const std::function<void(Change&)>& spoil) {
    Change change = {.first = {"kim", 0},
                     .parents = {{"ann", 3}},
                     .kind = Kind::kInsert,
                     .at = 0,
                     .count = 1,
                     .text = "x"};
    spoil(change);
    std::vector<Change> changes = news;
    changes.push_back(change);
    Check(bob.Merge(changes) == MergeResult::kRefused, what);
    Check(bob.Save() == before, "a refused change leaves no trace");
  };
  check("no letters", [](Change& c) { c.count = 0; });
  check("fewer letters than it says", [](Change& c) { c.count = 2; });
  check("half a letter", [](Change& c) { c.text = "\xC3"; });
  check("letters in a deletion", [](Change& c) { c.kind = Kind::kDelete; });
  check("an unknown kind", [](Change& c) { c.kind = static_cast<Kind>(3); });
  check("a huge position", [](Change& c) { c.at = kHuge; });
  check("a negative position", [](Change& c) { c.at = -1; });
  check("a huge number", [](Change& c) { c.first.seq = kHuge; });
  check("a negative number", [](Change& c) { c.first.seq = -1; });
  check("a negative parent", [](Change& c) { c.parents[0].seq = -1; });
  check("far too many parents",
        [](Change& c) { c.parents.assign(70000, c.parents[0]); });
  for (Kind kind : {Kind::kDelete, Kind::kBackspace}) {
    for (int count : {kHuge, kHuge - 2, -1}) {
      check("deleting a senseless amount", [kind, count](Change& c) {
        c.kind = kind;
        c.at = 1;
        c.count = count;
        c.text.clear();
      });
    }
  }
  Check(bob.Merge(news) == MergeResult::kMerged, "the good news still goes in");
  CheckText(bob, ann.text(), "both copies agree");
}

// Returns how long the text was for somebody who had seen these edits and
// everything before them.
int SizeAfter(const std::vector<EditId>& edits, const Document& document) {
  std::vector<Change> changes = document.ChangesSince();
  std::vector<int> needed(changes.size(), 0);
  const auto need = [&](const EditId& edit) {
    for (int i = 0; i < std::ssize(changes); ++i) {
      const EditId& first = changes[i].first;
      if (first.author == edit.author && edit.seq >= first.seq &&
          edit.seq < first.seq + changes[i].count) {
        needed[i] = std::max(needed[i], edit.seq - first.seq + 1);
      }
    }
  };
  for (const EditId& edit : edits) {
    need(edit);
  }
  std::vector<Change> before;
  for (int i = static_cast<int>(changes.size()) - 1; i >= 0; --i) {
    if (needed[i] == 0) {
      continue;
    }
    for (const EditId& parent : changes[i].parents) {
      need(parent);
    }
    changes[i].count = needed[i];
    if (changes[i].kind == Kind::kInsert) {
      changes[i].text.resize(needed[i]);
    }
    before.push_back(changes[i]);
  }
  std::ranges::reverse(before);
  Document then("then");
  Check(then.Merge(before) == MergeResult::kMerged, "nothing is left out");
  return then.size();
}

bool HasSeen(const Document& document, const std::vector<EditId>& edits) {
  const Seen seen = document.seen();
  return std::ranges::all_of(edits, [&seen](const EditId& edit) {
    const auto known = seen.find(edit.author);
    return known != seen.end() && edit.seq < known->second;
  });
}

// Merges changes and checks that it ends the way it should.
void CheckMerge(Document& document, const std::vector<Change>& changes,
                MergeResult expected) {
  const std::string before = document.Save();
  const MergeResult result = document.Merge(changes);
  Check(result == expected, "only impossible edits are refused");
  if (result == MergeResult::kRefused) {
    Check(document.Save() == before, "a refused edit leaves no trace");
  }
}

// Returns an edit by a stranger, who had seen some of what `person` has. It may
// be possible or not.
Change StrangeEdit(Random& random, const Document& person, int number) {
  Change edit = {.first = {"stranger " + std::to_string(number), 0},
                 .parents = {},
                 .kind = static_cast<Kind>(random.Below(3)),
                 .at = random.Below(person.size() + 4),
                 .count = 1 + random.Below(5),
                 .text = {}};
  if (edit.kind == Kind::kInsert) {
    edit.text = std::string(edit.count, '!');
  }
  for (const auto& [author, edits] : person.seen()) {
    if (random.OneIn(2)) {
      edit.parents.push_back({author, random.Below(edits)});
    }
  }
  return edit;
}

bool IsPossible(const Change& edit, int size) {
  switch (edit.kind) {
    case Kind::kInsert:
      return edit.at <= size;
    case Kind::kDelete:
      return edit.at + edit.count <= size;
    case Kind::kBackspace:
      return edit.at < size && edit.count <= edit.at + 1;
  }
  return false;
}

// Strangers send edits while others are typing. Everyone must agree on which of
// them are possible, no matter what else they have seen.
void ImpossibleEdits(int seed) {
  Random random(seed);
  std::vector<Document> people;
  for (const char* name : {"zoe", "bob", "ann"}) {
    people.emplace_back(name);
  }
  std::vector<Change> impossible;

  for (int step = 0; step < 150; ++step) {
    Document& person = people[random.Below(3)];
    const int at = random.Below(person.size() + 1);
    if (random.OneIn(3)) {
      person.Erase(at, std::min(person.size() - at, random.Below(4)));
    } else {
      person.Insert(at, std::string("abcdef").substr(random.Below(6)));
    }
    if (random.OneIn(3)) {
      GetNews(people[random.Below(3)], person);
    }
    if (!random.OneIn(4)) {
      continue;
    }

    const Change edit = StrangeEdit(random, person, step);
    const bool possible = IsPossible(edit, SizeAfter(edit.parents, person));
    if (!possible) {
      impossible.push_back(edit);
    }
    const MergeResult expected =
        possible ? MergeResult::kMerged : MergeResult::kRefused;
    for (Document& other : people) {
      if (random.OneIn(2)) {
        CheckMerge(
            other, {edit},
            HasSeen(other, edit.parents) ? expected : MergeResult::kIncomplete);
      } else {
        std::vector<Change> news = person.ChangesSince(other.seen());
        news.push_back(edit);
        CheckMerge(other, news, expected);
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
  for (Document& person : people) {
    CheckText(person, people[0].text(), "everyone ends up the same");
    for (const Change& edit : impossible) {
      CheckMerge(person, {edit}, MergeResult::kRefused);
    }
  }
}

std::string Damage(Random& random, std::string bytes) {
  for (int left = 1 + random.Below(3); left > 0; --left) {
    const int at = random.Below(static_cast<int>(bytes.size()));
    bytes[at] = static_cast<char>(random.Below(256));
  }
  return bytes;
}

// The same, but with a checksum that is right again, so the damage gets
// further.
std::string DamageInside(Random& random, const std::string& sealed) {
  const std::string_view bytes = internal::Unseal(sealed).value();
  return internal::Seal(Damage(random, std::string(bytes)));
}

// Bytes that went wrong on the way are refused. Even without the checksum, they
// must never crash anything.
void DamagedBytes(int seed) {
  Random random(seed);
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "one two \u00e9\U0001F600 three");
  Sync(ann, bob);
  for (int i = 0; i < 5; ++i) {
    ann.Erase(random.Below(8), 1 + random.Below(5));
    ann.Insert(random.Below(8), "four \u00e9");
    bob.Insert(random.Below(8), "five");
    bob.Erase(random.Below(8), 2);
  }
  const std::vector<Change> news = ann.ChangesSince(bob.seen());
  const std::string sent = Pack(news);
  const std::string history = Pack(bob.ChangesSince());
  const std::string saved = bob.Save();
  const std::string front = saved.substr(0, saved.size() - history.size());
  for (int i = 0; i < 100; ++i) {
    const std::string bad_sent = Damage(random, sent);
    const std::string bad_saved = Damage(random, saved);
    Check(bad_sent == sent || !Unpack(bad_sent), "damaged changes are refused");
    Check(bad_saved == saved || !Document::Open(bad_saved, "bob"),
          "damaged files are refused");

    std::optional<Document> copy = Document::Open(saved, "bob");
    Check(copy.has_value(), "the undamaged file opens");
    const std::optional<std::vector<Change>> changes =
        Unpack(DamageInside(random, sent));
    if (copy && changes && copy->Merge(*changes) == MergeResult::kRefused) {
      Check(copy->Save() == saved, "refused changes leave no trace");
    }
    std::optional<Document> opened =
        Document::Open(front + DamageInside(random, history), "bob");
    if (opened) {
      opened->Insert(0, "x");
      opened->Merge(news);
    }
  }
}

void RunAll(int rounds) {
  RunTest("own mistakes", OwnMistakes);
  RunTest("cut short", CutShort);
  RunTest("senseless changes", SenselessChanges);
  RunRounds("impossible edits", rounds, ImpossibleEdits);
  RunRounds("damaged bytes", rounds, DamagedBytes);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 200);
  return ropewalk::testing::ExitCode();
}
