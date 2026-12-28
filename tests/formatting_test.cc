// Licensed under the MIT License. See the LICENSE file.

// Formats like bold and links, alone and with others. An optional number says
// how many random rounds to do.

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/document.h"
#include "ropewalk/format.h"
#include "tests/testing.h"

namespace ropewalk::testing {
namespace {

// Returns a text the way it would look in HTML, with only the first letter of
// each value: "a[bold=t]b[]c".
std::string Show(const Document& document) {
  std::string shown;
  for (const auto& [text, formats] : document.formatted()) {
    std::string all;
    for (const auto& [name, value] : formats) {
      all += (all.empty() ? "" : " ") + name + "=" + value.substr(0, 1);
    }
    shown += (formats.empty() && shown.empty()) ? "" : "[" + all + "]";
    shown += text;
  }
  return shown;
}

void CheckShown(const Document& document, std::string_view expected,
                std::string_view what) {
  const std::string shown = Show(document);
  Check(shown == expected, std::string(what) + ", not " + shown);
}

int EditsKnown(const Document& document) {
  int edits = 0;
  for (const auto& [author, count] : document.seen()) {
    edits += count;
  }
  return edits;
}

// Returns the formats of every letter.
std::vector<std::pair<std::string, Formats>> LetterFormats(
    const Document& document) {
  std::vector<std::pair<std::string, Formats>> all;
  for (const FormattedText& part : document.formatted()) {
    for (std::string& letter : Split(part.text)) {
      all.emplace_back(std::move(letter), part.formats);
    }
  }
  return all;
}

void Alone() {
  Document ann("ann");
  ann.Insert(0, "one two three");
  CheckShown(ann, "one two three", "plain text has no formats");
  Check(ann.Format(4, 3, "bold"), "it can be formatted");
  CheckShown(ann, "one [bold=t]two[] three", "a format covers its letters");
  CheckText(ann, "one two three", "the text is the same");
  Check(ann.size() == 13, "so is its size");
  ann.Format(6, 7, "link", "x.com", Edge::kStays);
  CheckShown(ann, "one [bold=t]tw[bold=t link=x]o[link=x] three",
             "formats can overlap");
  ann.Insert(5, "-");
  ann.Insert(4, "a");
  ann.Insert(9, "b");
  ann.Insert(16, "c");
  CheckShown(ann, "one a[bold=t]t-w[bold=t link=x]ob[link=x] three[]c",
             "new letters get the formats of the one before them");
}

void Edges() {
  for (const bool link_first : {false, true}) {
    Document ann("ann");
    ann.Insert(0, "one");
    for (const bool is_link : {link_first, !link_first}) {
      if (is_link) {
        ann.Format(0, 3, "link", "x.com", Edge::kStays);
      } else {
        ann.Format(0, 3, "bold");
      }
    }
    ann.Insert(3, "!");
    ann.Insert(4, "?");
    ann.Insert(0, "<");
    CheckShown(ann, "<[bold=t link=x]one[bold=t]!?",
               "bold grows at its end, and the link does not");
  }
  Document ann("ann");
  ann.Insert(0, "ab");
  ann.Format(0, 1, "link", "x.com", Edge::kStays);
  ann.Format(1, 1, "bold");
  ann.Insert(1, "-");
  CheckShown(ann, "[link=x]a[]-[bold=t]b", "there is room between two formats");
}

void Replacing() {
  Document ann("ann");
  ann.Insert(0, "abcdef");
  ann.Format(0, 6, "color", "red");
  ann.Format(2, 2, "color", "blue");
  CheckShown(ann, "[color=r]ab[color=b]cd[color=r]ef", "a new value wins");
  ann.Format(1, 2, "color", "");
  CheckShown(ann, "[color=r]a[]bc[color=b]d[color=r]ef", "part of it can go");
  const int before = EditsKnown(ann);
  Check(ann.Format(1, 2, "color", "") && ann.Format(4, 2, "color", "red") &&
            ann.Format(0, 6, "bold", "") && ann.Format(3, 0, "bold"),
        "it is fine if that is how it was");
  Check(EditsKnown(ann) == before, "and then nothing has to be sent");
  ann.Format(0, 6, "color", "");
  CheckShown(ann, "abcdef", "all of it can go");

  // Right after the last letter, a cursor's place counts every hidden letter.
  Check(ann.CursorAt(6).at == 6, "that leaves no tags behind");
  ann.Format(1, 4, "bold");
  ann.Format(2, 2, "color", "red");
  ann.Erase(1, 2);
  ann.Erase(1, 2);
  CheckShown(ann, "af", "the formatted letters are gone");
  Check(ann.CursorAt(2).at == 2, "and so are their tags");
}

void Refused() {
  Document ann("ann");
  ann.Insert(0, "abc");
  const Seen seen = ann.seen();
  for (const auto& [at, count] :
       {std::pair(-1, 2), {0, 4}, {4, 0}, {2, -1}, {1, 2147483647}}) {
    Check(!ann.Format(at, count, "bold"), "it has to be inside the text");
  }
  for (const std::string_view bad :
       {"\xEF\xB7\x90", "a\xEF\xB7\x94z", "\xFF"}) {
    Check(!ann.Format(0, 1, bad), "names have to be proper text");
    Check(!ann.Format(0, 1, "bold", bad), "values too");
    Check(!ann.Insert(0, bad), "and what somebody types");
  }
  Check(!ann.Format(0, 1, ""), "a format needs a name");
  Check(ann.seen() == seen, "nothing was changed");
  Check(ann.Insert(1, "\xEF\xB7\x8F\xEF\xB7\x95"), "others like them are fine");
  Check(ann.size() == 5, "and are not hidden");

  Document nameless("\xFF");
  Check(nameless.Insert(0, "a") && !nameless.Format(0, 1, "bold"),
        "the author's name goes into the text");
}

void Together() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "one two three");
  Sync(ann, bob);
  ann.Format(0, 7, "bold");
  bob.Format(4, 9, "bold");
  bob.Insert(5, "X");
  Sync(ann, bob);
  CheckShown(ann, "[bold=t]one tXwo three", "both formats count");
  CheckShown(bob, Show(ann), "for everyone");

  ann.Format(0, 3, "color", "red");
  bob.Format(0, 3, "color", "blue");
  Sync(ann, bob);
  Check(Show(ann) == Show(bob), "everyone keeps the same color");
  ann.Format(0, 3, "color", "green");
  Sync(ann, bob);
  CheckShown(bob, "[bold=t color=g]one[bold=t] tXwo three",
             "somebody who saw both can change it");

  bob.Format(0, 14, "bold", "");
  ann.Insert(7, "Y");
  Sync(ann, bob);
  CheckShown(ann, "[color=g]one[] tXwYo three",
             "the format is gone around a new letter too");

  ann.Format(0, 1, "bold");
  Sync(ann, bob);
  ann.Erase(1, 2);
  bob.Format(1, 2, "link", "x.com", Edge::kStays);
  Sync(ann, bob);
  ann.Insert(1, "Z");
  CheckShown(ann, "[bold=t color=g]oZ[] tXwYo three",
             "a link that lost its letters is not in the way");
}

void Undoing() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "one two three");
  ann.Format(4, 3, "bold");
  ann.Format(0, 13, "bold", "very");
  Sync(ann, bob);
  bob.Insert(5, "BOB");
  Sync(ann, bob);
  CheckShown(ann, "[bold=v]one tBOBwo three", "what bob typed is bold");
  Check(ann.Undo(), "the last format can be undone");
  CheckShown(ann, "one [bold=t]tBOBwo[] three", "the one before is back");
  Check(ann.Undo(), "that one too");
  CheckShown(ann, "one tBOBwo three", "no formats are left");
  Check(ann.Redo() && ann.Redo() && !ann.Redo(), "both can be redone");
  CheckShown(ann, "[bold=v]one tBOBwo three", "they are back");
  Sync(ann, bob);
  Check(Show(bob) == Show(ann), "bob sees the same");

  Check(ann.Undo() && ann.Erase(3, 8), "the bold word goes away");
  CheckShown(ann, "onethree", "and its format");
  Check(ann.Undo(), "in one step");
  CheckShown(ann, "one [bold=t]tBOBwo[] three", "it comes back in bold");
  Check(ann.Format(4, 6, "bold") && ann.Redo() && ann.Undo(),
        "a format that changes nothing doesn't get in the way");
  ann.Format(0, 3, "bold");
  Check(!ann.Redo(), "a new format ends what can be redone");
}

void Places() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "one two three");
  Sync(ann, bob);
  std::vector<Cursor> cursors;
  for (int at = 0; at <= 13; ++at) {
    cursors.push_back(bob.CursorAt(at));
  }
  ann.Format(4, 3, "bold");
  ann.Format(6, 7, "link", "x.com", Edge::kStays);
  Sync(ann, bob);
  for (int at = 0; at <= 13; ++at) {
    Check(ann.Find(cursors[at]) == at, "a cursor from before the formats");
    Check(bob.Find(ann.CursorAt(at)) == at, "a cursor from after them");
  }
  Cursor cursor = ann.CursorAt(13);
  int last = 13;
  for (; cursor.at >= 0; --cursor.at) {
    const int at = ann.Find(cursor).value_or(-1);
    Check(at == last || at == last - 1, "a cursor between hidden letters");
    last = at;
  }
  Check(last == 0, "ends up next to them");
  ann.Insert(4, "new ");
  Check(ann.Find(cursors[7]) == 11, "cursors still move");
}

void Keeping() {
  Document ann("ann");
  ann.Insert(0, "one two");
  ann.Format(0, 7, "color", "red");
  ann.Forget({});
  const std::string shown = Show(ann);
  std::optional<Document> bob = Document::Open(ann.Save(), "bob");
  Check(bob.has_value(), "it can be opened");
  CheckShown(*bob, shown, "with its formats");
  bob->Format(4, 3, "color", "blue");
  Sync(ann, *bob);
  CheckShown(ann, "[color=r]one [color=b]two",
             "newer formats win over forgotten ones");
}

// One person, compared with a list of letters that each have formats.
void AloneAtRandom(int seed) {
  Random random(seed);
  Letters letters(0x4E00);
  Document ann("ann");
  std::vector<std::pair<std::string, Formats>> expected;
  std::vector<std::vector<std::pair<std::string, Formats>>> earlier;
  for (int step = 0; step < 60; ++step) {
    ann.EndUndoStep();
    const Seen seen = ann.seen();
    const auto before = expected;
    const int size = static_cast<int>(expected.size());
    const int at = random.Below(size + 1);
    const int count = random.Below(std::min(size - at, 9) + 1);
    const int kind = random.Below(10);
    if (kind < 3 || size == 0) {
      const std::string text = letters.Take(1 + random.Below(4));
      ann.Insert(at, text);
      const Formats formats = at == 0 ? Formats() : expected[at - 1].second;
      int next = at;
      for (const std::string& letter : Split(text)) {
        expected.insert(expected.begin() + next++, {letter, formats});
      }
    } else if (kind < 5) {
      ann.Erase(at, count);
      expected.erase(expected.begin() + at, expected.begin() + at + count);
    } else if (kind < 9) {
      const std::string name = random.OneIn(3) ? "bold" : "color";
      const std::string value(random.Below(3), 'x');
      ann.Format(at, count, name, value);
      for (int i = at; i < at + count; ++i) {
        if (value.empty()) {
          expected[i].second.erase(name);
        } else {
          expected[i].second[name] = value;
        }
      }
    } else if (ann.Undo()) {
      expected = earlier.back();
      earlier.pop_back();
      Check(LetterFormats(ann) == expected, "undoing brings everything back");
      continue;
    }
    if (ann.seen() != seen) {
      earlier.push_back(before);
    }
    Check(LetterFormats(ann) == expected, "every letter has its formats");
    Check(ann.size() == static_cast<int>(expected.size()), "the size is right");
  }
}

// Several people at once. Everyone has to agree, and each of the letters from
// the start has to have the last format that anybody gave it.
void TogetherAtRandom(int seed) {
  Random random(seed);
  Letters letters(0x4E00);
  std::vector<Document> people;
  for (const char* name : {"ann", "bob", "cat"}) {
    people.emplace_back(name);
  }
  people[0].Insert(0, letters.Take(12));
  const std::vector<std::string> start = Split(people[0].text());
  SyncAll(people);
  const bool can_undo = random.OneIn(2);
  std::map<std::string, std::map<std::pair<int, std::string>, std::string>>
      given;
  for (int step = 0; step < 40; ++step) {
    Document& person = people[random.Below(3)];
    const int size = person.size();
    const int at = random.Below(size + 1);
    const int count = random.Below(std::min(size - at, 6) + 1);
    const int kind = random.Below(can_undo ? 11 : 9);
    if (kind < 2) {
      person.Insert(at, letters.Take(1 + random.Below(3)));
    } else if (kind < 3) {
      person.Erase(at, count);
    } else if (kind < 7) {
      const std::pair<int, std::string> id = {EditsKnown(person),
                                              person.author()};
      const std::string value(1 + random.Below(3), 'x');
      const Edge edge = random.OneIn(2) ? Edge::kGrows : Edge::kStays;
      person.Format(at, count, "color", value, edge);
      if (EditsKnown(person) > id.first) {
        const std::vector<std::string> now = Split(person.text());
        for (int i = at; i < at + count; ++i) {
          given[now[i]][id] = value;
        }
      }
    } else if (kind < 9) {
      GetNews(person, people[random.Below(3)]);
    } else if (kind < 10) {
      person.Undo();
    } else {
      person.Redo();
    }
    const std::string text = person.text();
    Check(std::ranges::all_of(text, [](char byte) { return byte < 0; }),
          "no part of a tag shows up in the text");
  }
  SyncAll(people);

  const auto expected = LetterFormats(people[0]);
  for (const Document& person : people) {
    Check(LetterFormats(person) == expected, "everyone has the same formats");
  }
  Document late("late");
  GetNews(late, people[1]);
  Check(LetterFormats(late) == expected, "somebody who comes later too");
  const std::optional<Document> opened = Document::Open(people[2].Save());
  Check(opened && LetterFormats(*opened) == expected, "and in the saved file");
  for (const auto& [letter, formats] : expected) {
    if (can_undo || std::ranges::find(start, letter) == start.end()) {
      continue;
    }
    const auto color = formats.find("color");
    const auto last = given.find(letter);
    Check(last == given.end()
              ? color == formats.end()
              : color != formats.end() &&
                    color->second == last->second.rbegin()->second,
          "the last format counts");
  }
}

// Both take out the same old format, and then both put it back.
void UndoneTwice() {
  Document ann("ann");
  Document bob("bob");
  ann.Insert(0, "abc");
  ann.Format(0, 2, "color", "red");
  Sync(ann, bob);
  ann.Format(0, 3, "color", "blue");
  bob.Format(0, 3, "color", "green");
  Sync(ann, bob);
  ann.Undo();
  bob.Undo();
  Sync(ann, bob);
  CheckShown(ann, "[color=r]ab[]c", "the old format is back");
  ann.Format(0, 2, "color", "");
  CheckShown(ann, "abc", "and can go again");
  Check(ann.CursorAt(3).at == 3, "with all of its tags");
}

// Returns what a document shows if another program typed `text` into it.
std::string ShowTyped(const std::string& text) {
  Document ann("ann");
  const Change change = {.first = {"mallory", 0},
                         .parents = {},
                         .kind = Kind::kInsert,
                         .at = 0,
                         .count = static_cast<int>(Split(text).size()),
                         .text = text};
  Check(ann.Merge({&change, 1}) == MergeResult::kMerged, "it is possible");
  return Show(ann);
}

void HalfTags() {
  const std::string open = "\xEF\xB7\x90";
  const std::string close = "\xEF\xB7\x91";
  const std::string next = "\xEF\xB7\x93";
  const std::string end = "\xEF\xB7\x94";
  const std::string bold =
      open + "1" + next + "x" + next + "b" + next + "y" + end;
  const std::string no_bold = close + "1" + next + "x" + end;
  Check(ShowTyped(bold + "a" + no_bold + "c") == "[b=y]a[]c",
        "whole tags work");
  Check(ShowTyped(bold + "ac") == "ac", "a format has to end");
  Check(ShowTyped("a" + no_bold + "c") == "ac", "and to start");
  Check(ShowTyped(no_bold + "a" + bold + "c") == "ac", "in that order");
  Check(ShowTyped(open + "1" + next + "a" + bold + "c" + no_bold) == "1a[b=y]c",
        "a tag that never ends only hides its own letters");
  Check(ShowTyped(end + "a" + next + "c" + open) == "ac", "also on their own");
  Check(ShowTyped(open + "-" + next + "x" + end + "a") == "a",
        "a tag that says nothing is hidden");
}

// Somebody else's program sends tags that make no sense. Every copy has to read
// them the same way, also when it keeps track of them edit by edit.
void BrokenTags(int seed) {
  const std::string open = "\xEF\xB7\x90";
  const std::string close = "\xEF\xB7\x91";
  const std::string grow = "\xEF\xB7\x92";
  const std::string next = "\xEF\xB7\x93";
  const std::string end = "\xEF\xB7\x94";
  const std::vector<std::string> parts = {open,
                                          close,
                                          grow,
                                          next,
                                          end,
                                          "1",
                                          "99999999999",
                                          "x",
                                          "-",
                                          "",
                                          open + "1" + next + "x" + next,
                                          "bold" + next + "2" + end,
                                          close + "1" + next + "x" + end};
  Random random(seed);
  Document ann("ann");
  ann.Insert(0, "abcdefgh");
  int edits = 0;
  for (int step = 0; step < 40; ++step) {
    const int size = ann.size();
    const int at = random.Below(size + 1);
    const int count = random.Below(std::min(size - at, 4) + 1);
    const int kind = random.Below(5);
    if (kind < 2) {
      Change change = {.first = {"mallory", edits}, .parents = {}, .text = {}};
      for (const auto& [author, seen] : ann.seen()) {
        change.parents.push_back({author, seen - 1});
      }
      change.at = random.Below(ann.CursorAt(size).at + 1);
      for (int part = random.Below(4); part >= 0; --part) {
        change.text += parts[random.Below(static_cast<int>(parts.size()))];
      }
      change.count = static_cast<int>(std::ranges::count_if(
          change.text, [](char byte) { return (byte & 0xC0) != 0x80; }));
      if (change.count > 0) {
        Check(ann.Merge({&change, 1}) == MergeResult::kMerged,
              "it is possible");
        edits += change.count;
      }
    } else if (kind == 2) {
      ann.Insert(at, "z");
    } else if (kind == 3) {
      ann.Erase(at, count);
    } else {
      ann.Format(at, count, "bold", random.OneIn(3) ? "" : "3");
    }
    const std::optional<Document> opened = Document::Open(ann.Save());
    Check(opened && LetterFormats(*opened) == LetterFormats(ann) &&
              opened->size() == ann.size() && opened->text() == ann.text(),
          "a copy that reads all of it sees the same");
    const auto shown = Split(ann.text());
    Check(static_cast<int>(shown.size()) == ann.size(), "the size is right");
  }
}

void RunAll(int rounds) {
  RunTest("formats alone", Alone);
  RunTest("typing at the edges", Edges);
  RunTest("replacing formats", Replacing);
  RunTest("formats that are not possible", Refused);
  RunTest("formats by two people", Together);
  RunTest("undoing formats", Undoing);
  RunTest("cursors around formats", Places);
  RunTest("saving and forgetting", Keeping);
  RunTest("undoing the same thing twice", UndoneTwice);
  RunTest("half tags", HalfTags);
  RunRounds("random formats alone", rounds, AloneAtRandom);
  RunRounds("random formats together", rounds, TogetherAtRandom);
  RunRounds("broken tags", rounds, BrokenTags);
}

}  // namespace
}  // namespace ropewalk::testing

int main(int argc, char** argv) {
  ropewalk::testing::RunAll(argc > 1 ? std::atoi(argv[1]) : 1000);
  return ropewalk::testing::ExitCode();
}
