// How fast Ropewalk is on this computer. Run `python tests/get_test_data.py` first.
#include "ropewalk/document.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <stdexcept>

using namespace ropewalk;

namespace {

double milliseconds(const std::function<void()>& run) {
    const auto start = std::chrono::steady_clock::now();
    run();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void check(bool right) {
    if (!right) throw std::runtime_error("wrong text");
}

std::string recorded(const std::string& name) {
    std::ifstream file("tests/data/" + name + ".rope", std::ios::binary);
    if (!file) throw std::runtime_error("run python tests/get_test_data.py first");
    return {std::istreambuf_iterator<char>(file), {}};
}

// A real research paper, typed again one letter at a time.
void typing() {
    const Document paper = Document::open(recorded("automerge-paper"), "reader");
    Document typed("author");
    int edits = 0;
    const double time = milliseconds([&] {
        for (const Change& change : paper.changes_since()) {
            for (std::uint32_t i = 0; i < change.count; ++i, ++edits) {
                if (change.kind == Kind::Insert) typed.insert(change.at + i, std::string_view(change.text).substr(i, 1));
                else typed.erase(change.kind == Kind::Backspace ? change.at - i : change.at, 1);
            }
        }
    });
    check(typed.text() == paper.text());
    std::printf("typing a paper, %d edits: %.1f ms\n", edits, time);
}

void opening() {
    const std::string saved = Document::open(recorded("automerge-paper"), "reader").save();
    std::string text;
    const double time = milliseconds([&] { text = Document::open(saved, "reader").text(); });
    std::printf("opening that paper: %.1f ms, %.0f KB saved\n", time, static_cast<double>(saved.size()) / 1000);
}

// Real histories with many people in them, merged into an empty document.
void histories() {
    for (const char* name : {"ff", "git-makefile", "node_nodecc"}) {
        const Document original = Document::open(recorded(name), "reader");
        const auto changes = original.changes_since();
        std::vector<double> times;
        for (int i = 0; i < 5; ++i) {
            Document copy("reader");
            times.push_back(milliseconds([&] { copy.merge(changes); }));
            check(copy.text() == original.text());
        }
        std::ranges::sort(times);
        std::uint32_t edits = 0;
        for (const auto& [author, count] : original.seen()) edits += count;
        std::printf("merging all of %s, %u edits: %.1f ms\n", name, edits, times[2]);
    }
}

// People typing in short bursts. Now and then, one of them gets what another one has.
void together(int people, double share, int edits) {
    struct Person {
        Document document;
        std::uint32_t at = 0;
        std::uint32_t left = 0;
        bool typing = true;
    };
    std::mt19937 random(5);
    std::vector<Person> group;
    for (int i = 0; i < people; ++i) group.push_back({Document("person " + std::to_string(i))});

    std::vector<double> merges;
    for (int i = 0; i < edits; ++i) {
        Person& person = group[random() % group.size()];
        const Person& other = group[random() % group.size()];
        if (&person != &other && random() % 100000 < share * 100000) {
            const auto news = other.document.changes_since(person.document.seen());
            merges.push_back(milliseconds([&] { person.document.merge(news); }));
            person.left = 0;
        }
        if (person.left == 0) {
            person.at = static_cast<std::uint32_t>(random() % (person.document.size() + 1));
            person.left = 1 + static_cast<std::uint32_t>(random() % 20);
            person.typing = random() % 5 != 0 || person.at < person.left;
        }
        --person.left;
        if (person.typing) person.document.insert(person.at++, "x");
        else person.document.erase(--person.at, 1);
    }
    for (int round = 0; round < 2; ++round)
        for (Person& person : group) person.document.merge(group[0].document.changes_since(person.document.seen())),
            group[0].document.merge(person.document.changes_since(group[0].document.seen()));
    for (const Person& person : group) check(person.document.text() == group[0].document.text());

    double total = 0;
    for (double time : merges) total += time;
    std::ranges::sort(merges);
    std::printf("%2d people sharing every %3.0f edits: %.3f ms per merge, slowest %.1f ms (%zu merges)\n", people, 1 / share,
                total / static_cast<double>(merges.size()), merges.back(), merges.size());
}

}  // namespace

int main() {
    try {
        typing();
        opening();
        histories();
        together(2, 0.2, 50000);
        together(4, 0.02, 50000);
        together(8, 0.02, 50000);
        together(16, 0.005, 50000);
    } catch (const std::exception& error) {
        std::printf("failed: %s\n", error.what());
        return 1;
    }
}
