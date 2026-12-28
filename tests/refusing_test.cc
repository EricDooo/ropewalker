// Licensed under the MIT License. See the LICENSE file.

// Edits that are impossible, senseless or damaged. They must be refused without
// leaving a trace. An optional number says how many random rounds to do.

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/bytes.h"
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
            HasSeen(other, edit.parents) ? expected : MergeResult::kWaiting);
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
  if (random.OneIn(2)) {
    bob.Forget({ann.seen()});
  }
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

  // The file without its checksum: something, the history, and something else.
  const std::string_view inside = internal::Unseal(saved).value();
  std::string middle;
  internal::PutText(history, middle);
  const size_t place = inside.find(middle);
  Check(place != std::string_view::npos, "the history is in the file");
  const std::string front(inside.substr(0, place));
  const std::string rest(inside.substr(place + middle.size()));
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
    std::string bad_history;
    internal::PutText(DamageInside(random, history), bad_history);
    for (const std::string& bad_inside :
         {DamageInside(random, saved),
          internal::Seal(front + bad_history + rest)}) {
      std::optional<Document> opened = Document::Open(bad_inside, "bob");
      if (opened) {
        opened->Insert(0, "x");
        opened->Merge(news);
      }
    }
  }
}

// Two copies with the same name, which is not allowed, make different edits
// under the same numbers.
void ReusedNumbers() {
  Document real("ann");
  Document fake("ann");
  Document bob("bob");
  real.Insert(0, "abcd");
  fake.Insert(0, "abxd");
  GetNews(bob, real);
  const std::string before = bob.Save();
  Check(bob.Merge(fake.ChangesSince()) == MergeResult::kRefused,
        "other letters under the same numbers are refused");
  Check(bob.Save() == before, "a refused change leaves no trace");
  Check(bob.Merge(real.ChangesSince()) == MergeResult::kMerged,
        "the same letters again are fine");

  const Change original = {.first = {"kim", 0},
                           .parents = {{"ann", 3}},
                           .kind = Kind::kDelete,
                           .at = 1,
                           .count = 2,
                           .text = {}};
  Check(bob.Merge({&original, 1}) == MergeResult::kMerged,
        "a deletion goes in");
  const auto check = [&](MergeResult expected, const char* what,
                         const std::function<void(Change&)>& alter) {
    Change change = original;
    alter(change);
    Check(bob.Merge({&change, 1}) == expected, what);
    change.count += 1;  // Now it has something new as well.
    if (expected == MergeResult::kRefused) {
      Check(bob.Merge({&change, 1}) == expected, what);
    }
  };
  check(MergeResult::kMerged, "the same", [](Change&) {});
  check(MergeResult::kMerged, "part of it", [](Change& c) { c.count = 1; });
  check(MergeResult::kRefused, "another place", [](Change& c) { c.at = 0; });
  check(MergeResult::kRefused, "another direction",
        [](Change& c) { c.kind = Kind::kBackspace; });
  check(MergeResult::kRefused, "another moment",
        [](Change& c) { c.parents = {{"ann", 2}}; });
  check(MergeResult::kRefused, "typing instead", [](Change& c) {
    c.kind = Kind::kInsert;
    c.text = "ab";
  });
  CheckText(bob, "ad", "nothing else happened");
}

// A single deleted letter turns into part of a longer deletion, and then all of
// it is sent again.
void RepeatedDeletion() {
  for (const int next : {1, 2}) {  // Backwards or forwards.
    Document ann("ann");
    Document bob("bob");
    ann.Insert(0, "abcde");
    ann.Erase(2, 1);
    const std::vector<Change> early = ann.ChangesSince();
    GetNews(bob, ann);
    ann.Erase(next, 1);
    Check(bob.Merge(ann.ChangesSince()) == MergeResult::kMerged,
          "getting the longer deletion is fine");
    CheckText(bob, ann.text(), "only the new part is added");
    Check(ann.Merge(early) == MergeResult::kMerged,
          "getting the shorter one again is fine too");
  }
}

// Changes arrive cut into pieces, in any order and more than once.
void AnyOrder(int seed) {
  Random random(seed);
  std::vector<Document> people;
  for (const char* name : {"zoe", "bob", "ann"}) {
    people.emplace_back(name);
  }
  for (int step = 0; step < 80; ++step) {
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
  }
  SyncAll(people);

  std::vector<Change> pieces;
  for (const Change& change : people[0].ChangesSince()) {
    for (int from = 0; from < change.count;) {
      const int count = 1 + random.Below(change.count - from);
      const EditId first = {change.first.author, change.first.seq + from};
      Change piece = change;
      piece.first = first;
      piece.count = count;
      piece.at = change.kind == Kind::kInsert      ? change.at + from
                 : change.kind == Kind::kBackspace ? change.at - from
                                                   : change.at;
      if (from > 0) {
        piece.parents = {{first.author, first.seq - 1}};
      }
      if (change.kind == Kind::kInsert) {
        piece.text = change.text.substr(from, count);
      }
      from += count;
      pieces.push_back(piece);
      if (random.OneIn(5)) {
        pieces.push_back(piece);
      }
    }
  }
  for (int i = static_cast<int>(pieces.size()) - 1; i > 0; --i) {
    std::swap(pieces[i], pieces[random.Below(i + 1)]);
  }

  Document late("late");
  MergeResult last = MergeResult::kMerged;
  for (int from = 0; from < std::ssize(pieces);) {
    const int left = static_cast<int>(pieces.size()) - from;
    const int count = std::min(left, 1 + random.Below(4));
    last = late.Merge(std::span(pieces).subspan(from, count));
    Check(last != MergeResult::kRefused, "good changes are never refused");
    from += count;
  }
  Check(last == MergeResult::kMerged, "nothing is waiting at the end");
  CheckText(late, people[0].text(), "the order does not matter");
  Check(late.seen() == people[0].seen(), "everything is in");
}

// The same change arrives twice before its turn, once with more in it.
void LongerWaiting() {
  Document ann("ann");
  ann.Insert(0, "[]");
  const std::vector<Change> start = ann.ChangesSince();
  const Seen seen = ann.seen();
  ann.Insert(1, "a");
  const std::vector<Change> shorter = ann.ChangesSince(seen);
  ann.Insert(2, "bc");
  const std::vector<Change> longer = ann.ChangesSince(seen);
  for (const bool shorter_first : {true, false}) {
    Document bob("bob");
    bob.Merge(shorter_first ? shorter : longer);
    bob.Merge(shorter_first ? longer : shorter);
    Check(bob.Merge(start) == MergeResult::kMerged, "nothing is missing now");
    CheckText(bob, "[abc]", "all of it was kept");
  }
}

// A change that waits, and then turns out to be impossible, must not get in the
// way of good ones.
void ImpossibleWaiting() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "abc");
  const Change impossible = {.first = {"kim", 0},
                             .parents = {{"ann", 2}},
                             .kind = Kind::kDelete,
                             .at = 1,
                             .count = 5,
                             .text = {}};
  Check(bob.Merge({&impossible, 1}) == MergeResult::kWaiting,
        "nobody can know yet that it is impossible");
  Check(bob.Merge(ann.ChangesSince()) == MergeResult::kMerged,
        "the good news goes in");
  CheckText(bob, "abc", "the impossible change does nothing");
  Check(bob.Merge({&impossible, 1}) == MergeResult::kRefused,
        "now it can be refused");
  Check(!bob.seen().contains("kim"), "it leaves no trace");
}

void RunAll(int rounds) {
  RunTest("own mistakes", OwnMistakes);
  RunTest("cut short", CutShort);
  RunTest("senseless changes", SenselessChanges);
  RunTest("reused numbers", ReusedNumbers);
  RunTest("repeated deletion", RepeatedDeletion);
  RunTest("longer waiting", LongerWaiting);
  RunTest("impossible waiting", ImpossibleWaiting);
  RunRounds("any order", rounds, AnyOrder);
  RunRounds("impossible edits", rounds, ImpossibleEdits);
  RunRounds("damaged bytes", rounds, DamagedBytes);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 200);
  return ropewalk::testing::ExitCode();
}
