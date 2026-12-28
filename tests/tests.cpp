// Run `python tests/get_test_data.py` first to include the recorded documents.
// An optional number says how many rounds of random editing to do.
#include "ropewalk/document.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <random>
#include <stdexcept>

using namespace ropewalk;

namespace {

int checks = 0;

void check(bool passed, const std::string& what) {
    ++checks;
    if (!passed) throw std::runtime_error(what);
}

void check_text(const Document& document, const std::string& expected, const std::string& what) {
    const std::string text = document.text();
    if (text == expected) return check(true, what);
    const auto [a, b] = std::ranges::mismatch(text, expected);
    check(false, what + ": wrong from byte " + std::to_string(a - text.begin()));
}

void sync(Document& a, Document& b) {
    check(b.merge(unpack(pack(a.changes_since(b.seen())))), "nothing left out");
    check(a.merge(unpack(pack(b.changes_since(a.seen())))), "nothing left out");
}

void two_people() {
    Document ann("ann"), bob("bob");
    ann.insert(0, "Helo");
    sync(ann, bob);
    ann.insert(3, "l");
    bob.insert(4, "!");
    sync(ann, bob);
    check_text(ann, "Hello!", "the paper's example");
    check_text(bob, "Hello!", "the paper's example");
}

void same_spot() {
    Document ann("ann"), bob("bob");
    ann.insert(0, "[]");
    sync(ann, bob);
    ann.insert(1, "one ");
    ann.insert(5, "two");
    bob.insert(1, "three ");
    bob.insert(7, "four");
    sync(ann, bob);
    check_text(ann, "[one twothree four]", "words typed at the same spot stay whole");
    check_text(bob, ann.text(), "both copies agree");
}

void overlapping_deletes() {
    Document ann("ann"), bob("bob");
    ann.insert(0, "abcdef");
    sync(ann, bob);
    ann.erase(1, 3);
    bob.erase(2, 3);
    bob.insert(2, "X");
    sync(ann, bob);
    check_text(ann, "aXf", "letters deleted twice are deleted once");
    check_text(bob, "aXf", "letters deleted twice are deleted once");
}

// Bob only sees the first part of a longer stretch of deleting, and types right next to it.
void half_seen_deletes(bool backspace) {
    for (std::uint32_t seen_part = 0; seen_part <= 4; ++seen_part) {
        Document ann("ann"), bob("bob"), kim("kim"), zoe("zoe");
        ann.insert(0, "abcdefgh");
        for (Document* other : {&bob, &kim, &zoe}) sync(ann, *other);
        kim.insert(4, "K");  // between "d" and "e", and nobody sees it until the end
        zoe.insert(0, "Z");
        for (std::uint32_t i = 0; i < 4; ++i) {
            if (i == seen_part) bob.merge(ann.changes_since(bob.seen()));
            ann.erase(backspace ? 5 - i : 2, 1);  // "cdef" goes, from one end or the other
        }
        if (seen_part == 4) bob.merge(ann.changes_since(bob.seen()));
        const std::string left = std::string("cdef").substr(backspace ? 0 : seen_part, 4 - seen_part);
        check_text(bob, "ab" + left + "gh", "bob sees part of the deleting");
        for (std::uint32_t i = 0; i < left.size(); ++i) bob.insert(3 + 2 * i, std::string(1, static_cast<char>('1' + i)));
        sync(ann, bob);
        const std::string typed = std::string("1234").substr(0, left.size());
        check_text(ann, "ab" + typed + "gh", "typing between deleted letters stays");
        check_text(bob, "ab" + typed + "gh", "both copies agree");

        // Zoe's own typing overlaps with all of it, and Kim's reaches her last.
        sync(ann, zoe);
        sync(kim, zoe);
        const std::size_t before_kim = std::ranges::count_if(left, [](char letter) { return letter <= 'd'; });
        check_text(zoe, "Zab" + typed.substr(0, before_kim) + "K" + typed.substr(before_kim) + "gh",
                   "everyone's typing is next to the letters they typed it at");
    }
}

void missing_changes() {
    Document ann("ann"), bob("bob");
    ann.insert(0, "first ");
    const auto first = ann.changes_since();
    const Seen seen = ann.seen();
    ann.insert(6, "second");
    const auto second = ann.changes_since(seen);
    check(!bob.merge(second), "a change that comes too early is left out");
    check_text(bob, "", "a change that comes too early changes nothing");
    check(bob.merge(first) && bob.merge(second) && bob.merge(second), "it works once the earlier one is there");
    check_text(bob, "first second", "merging twice changes nothing");
}

void bad_input() {
    const auto throws = [](const std::function<void()>& run) {
        try { run(); } catch (const std::exception&) { return true; }
        return false;
    };
    Document ann("ann");
    ann.insert(0, "a\u00e9\U0001F600b");
    check(ann.size() == 4, "positions count letters, not bytes");
    check(throws([&] { ann.insert(5, "x"); }) && throws([&] { ann.erase(3, 2); }), "edits past the end are refused");
    check_text(ann, "a\u00e9\U0001F600b", "a refused edit changes nothing");
    const std::string saved = ann.save(), changes = pack(ann.changes_since());
    for (std::size_t cut = 0; cut < saved.size(); ++cut) {
        try { Document::open(saved.substr(0, cut), "bob"); } catch (const std::runtime_error&) {}
        check(true, "a cut-short file never crashes");
    }
    check(throws([&] { unpack(changes.substr(0, changes.size() - 1)); }), "cut-short changes are refused");
}

// Several people type, delete, save and swap changes at random. All copies must end up the same.
void random_editing(unsigned seed) {
    std::mt19937 random(seed);
    const auto pick = [&](std::uint32_t below) { return static_cast<std::uint32_t>(random() % below); };
    const std::vector<std::string> words{"a", "bc", "\u00e9", "\U0001F600x", "hello ", "\n"};
    const std::string names[] = {"zoe", "bob", "ann", "kim"};
    std::vector<Document> people;
    for (const std::string& name : names) people.emplace_back(name);

    for (int step = 0; step < 300; ++step) {
        const std::uint32_t who = pick(4);
        Document& person = people[who];
        const std::uint32_t action = pick(10), size = person.size();
        if (action < 5 || size == 0) {
            const std::uint32_t at = pick(3) == 0 ? 0 : pick(size + 1);
            person.insert(at, words[pick(6)]);
        } else if (action < 7) {
            const std::uint32_t at = pick(size);
            person.erase(at, 1 + pick(std::min(size - at, 5u)));
        } else if (action < 8) {
            for (std::uint32_t at = pick(size), left = 1 + pick(4); left > 0; --left) {
                person.erase(at, 1);
                if (at-- == 0) break;
            }
        } else if (action < 9) {
            Document& other = people[pick(4)];
            check(other.merge(person.changes_since(other.seen())), "nothing left out");
        } else {
            const std::string text = person.text();
            person = Document::open(person.save(), names[who]);
            check_text(person, text, "a saved document opens the same");
        }
    }
    for (int round = 0; round < 2; ++round)
        for (Document& a : people)
            for (Document& b : people) b.merge(a.changes_since(b.seen()));
    for (Document& person : people) check_text(person, people[0].text(), "everyone ends up the same, seed " + std::to_string(seed));

    Document fresh("new");
    for (const Change& change : people[1].changes_since()) check(fresh.merge({&change, 1}), "nothing left out");
    check_text(fresh, people[0].text(), "one change at a time gives the same text, seed " + std::to_string(seed));
}

// People who type a lot and rarely share. One only watches, and one stays away until the end.
void rare_syncing(unsigned seed) {
    std::mt19937 random(seed);
    const auto pick = [&](std::uint32_t below) { return static_cast<std::uint32_t>(random() % below); };
    std::vector<Document> people;
    for (const char* name : {"watcher", "away", "zoe", "bob", "ann", "kim", "lee"}) people.emplace_back(name);
    people[2].insert(0, "the text everyone starts with");
    for (Document& person : people) person.merge(people[2].changes_since(person.seen()));

    const auto get_news = [&](Document& person, const Document& from) {
        check(person.merge(from.changes_since(person.seen())), "nothing left out");
    };
    for (int step = 0; step < 400; ++step) {
        const std::uint32_t who = 1 + pick(6);
        Document& person = people[who];
        std::uint32_t at = pick(person.size() + 1);
        if (pick(4) == 0) {
            for (std::uint32_t left = std::min(at, 1 + pick(6)); left > 0; --left) person.erase(--at, 1);
        } else {
            person.insert(at, std::string(1 + pick(6), static_cast<char>('a' + who)));
        }
        if (who > 1 && pick(8) == 0) get_news(person, people[2 + pick(5)]);
        if (pick(8) == 0) get_news(people[0], people[2 + pick(5)]);
        if (pick(40) == 0) {  // a moment when almost everyone has everything
            for (int round = 0; round < 2; ++round)
                for (int i = 2; i < 7; ++i) get_news(people[i], people[2 + (i - 1) % 5]);
        }
    }
    for (int round = 0; round < 2; ++round)
        for (Document& a : people)
            for (const Document& b : people) get_news(a, b);

    Document fresh("new");
    get_news(fresh, people[0]);
    for (const Document& person : people)
        check_text(person, fresh.text(), "everyone ends up the same, seed " + std::to_string(seed));
}

std::string read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The saved text was made by another program, so replaying the history must arrive at the same one.
void recorded(const std::string& saved, const std::string& name, bool also_in_parts) {
    const Document document = Document::open(saved, "reader");
    const std::vector<Change> changes = document.changes_since();
    Document all("reader");
    check(all.merge(changes), name + ": nothing left out");
    check_text(all, document.text(), name + " in one go");
    if (!also_in_parts) return;
    for (std::size_t size : {1, 7}) {
        Document parts("reader");
        for (std::size_t from = 0; from < changes.size(); from += size)
            parts.merge(std::span(changes).subspan(from, std::min(size, changes.size() - from)));
        check_text(parts, document.text(), name + " " + std::to_string(size) + " at a time");
    }
}

void conformance(const std::filesystem::path& path) {
    const std::string cases = read(path);
    int number = 0;
    for (std::size_t at = 0; at < cases.size(); ++number) {
        const std::size_t line = cases.find('\n', at), length = std::stoull(cases.substr(at, line - at));
        recorded(cases.substr(line + 1, length), "case " + std::to_string(number), true);
        at = line + 1 + length;
    }
    check(number == 1000, "all the cases ran");
}

}  // namespace

int main(int argc, char** argv) {
    int failed = 0;
    const auto run = [&](const std::string& name, const std::function<void()>& test) {
        const int before = checks;
        try {
            test();
            std::cout << "ok      " << name << " (" << checks - before << " checks)\n";
        } catch (const std::exception& error) {
            ++failed;
            std::cout << "FAILED  " << name << ": " << error.what() << '\n';
        }
    };
    run("two people", two_people);
    run("typing at the same spot", same_spot);
    run("overlapping deletes", overlapping_deletes);
    run("half-seen deleting", [] { half_seen_deletes(false); });
    run("half-seen backspacing", [] { half_seen_deletes(true); });
    run("missing changes", missing_changes);
    run("bad input", bad_input);
    const unsigned rounds = argc > 1 ? std::stoul(argv[1]) : 200;
    run("random editing", [&] { for (unsigned seed = 0; seed < rounds; ++seed) random_editing(seed); });
    run("rare syncing", [&] { for (unsigned seed = 0; seed < rounds; ++seed) rare_syncing(seed); });

    const std::filesystem::path data = "tests/data";
    if (!std::filesystem::exists(data / "conformance.bin")) {
        std::cout << "skipped the recorded documents: run python tests/get_test_data.py first\n";
        return failed > 0;
    }
    run("1,000 known answers", [&] { conformance(data / "conformance.bin"); });
    for (const auto& file : std::filesystem::directory_iterator(data)) {
        if (file.path().extension() != ".rope") continue;
        const std::string name = file.path().stem().string();
        run(name, [&] { recorded(read(file.path()), name, false); });
    }
    return failed > 0;
}
