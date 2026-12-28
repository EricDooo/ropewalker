#include "ropewalk/document.hpp"

#include "history.hpp"
#include "text.hpp"
#include "utf8.hpp"
#include "walker.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace ropewalk {

struct Document::Parts {
    std::uint32_t me = 0;
    History history;
    Text text;
    std::optional<Walker> walker;  // kept between merges, so the next one can carry on from it

    enum class Outcome { Added, AlreadyHere, TooEarly };
    Outcome add(const Change& change);
    void show_events_from(Event from);
    void show_directly(const Run& run, Range events);
    void ready_walker(Event from, Event known);
};

Document::Document(std::string author) : parts_(std::make_unique<Parts>()) {
    parts_->me = parts_->history.author_number(author);
}
Document::~Document() = default;
Document::Document(Document&&) noexcept = default;
Document& Document::operator=(Document&&) noexcept = default;

std::string Document::text() const { return parts_->text.str(); }
std::uint32_t Document::size() const { return parts_->text.size(); }

void Document::insert(std::uint32_t at, std::string_view text) {
    if (text.empty()) return;
    parts_->text.insert(at, text);
    parts_->history.add({parts_->me, parts_->history.heads(), Kind::Insert, at, count_letters(text), text});
}

void Document::erase(std::uint32_t at, std::uint32_t count) {
    if (count == 0) return;
    parts_->text.erase(at, count);
    parts_->history.add({parts_->me, parts_->history.heads(), Kind::Delete, at, count, {}});
}

Seen Document::seen() const {
    Seen seen;
    const History& history = parts_->history;
    for (std::uint32_t author = 0; author < history.author_count(); ++author)
        if (history.edits_by(author) > 0) seen[history.author_name(author)] = history.edits_by(author);
    return seen;
}

std::vector<Change> Document::changes_since(const Seen& seen) const {
    const History& history = parts_->history;
    std::vector<std::uint32_t> have(history.author_count(), 0), missing;
    for (std::uint32_t author = 0; author < have.size(); ++author) {
        if (const auto known = seen.find(history.author_name(author)); known != seen.end()) have[author] = known->second;
        const auto runs = history.runs_by(author, have[author]);
        missing.insert(missing.end(), runs.begin(), runs.end());
    }
    std::ranges::sort(missing);  // back in the order this copy learned about them

    const auto id_of = [&](Event event) {
        const Run& run = history.runs()[history.run_holding(event)];
        return EditId{history.author_name(run.author), run.seq + (event - run.start)};
    };
    std::vector<Change> changes;
    for (std::uint32_t number : missing) {
        const Run& run = history.runs()[number];
        const std::uint32_t skip = have[run.author] > run.seq ? have[run.author] - run.seq : 0;
        const Range events{run.start + skip, run.end()};
        Change change{id_of(events.from), {}, run.kind, run.position(events.from), events.to - events.from, {}};
        if (skip > 0) change.parents = {id_of(events.from - 1)};
        else for (Event parent : history.parents(run)) change.parents.push_back(id_of(parent));
        if (run.kind == Kind::Insert) change.text = history.letters(run, events);
        changes.push_back(std::move(change));
    }
    return changes;
}

bool Document::merge(std::span<const Change> changes) {
    const Event before = parts_->history.size();
    bool complete = true;
    for (const Change& change : changes) complete &= parts_->add(change) != Parts::Outcome::TooEarly;
    if (parts_->history.size() > before) parts_->show_events_from(before);
    return complete;
}

// The finished text comes first, so opening a document never has to replay its history.
std::string Document::save() const {
    const std::string text = this->text();
    return std::to_string(text.size()) + '\n' + text + pack(changes_since());
}

Document Document::open(std::string_view saved, std::string author) {
    const std::size_t line = saved.find('\n');
    if (line == std::string_view::npos || line == 0 || line > 10 ||
        !std::ranges::all_of(saved.substr(0, line), [](char c) { return c >= '0' && c <= '9'; }))
        throw std::runtime_error("not a saved document");
    const std::size_t length = std::stoull(std::string(saved.substr(0, line)));
    saved.remove_prefix(line + 1);
    if (length > saved.size()) throw std::runtime_error("the saved document is cut short");

    Document document(std::move(author));
    for (const Change& change : unpack(saved.substr(length)))
        if (document.parts_->add(change) != Parts::Outcome::Added) throw std::runtime_error("the saved history has gaps");
    document.parts_->text.insert(0, saved.substr(0, length));
    return document;
}

// Adds a change to the history, without touching the text yet.
Document::Parts::Outcome Document::Parts::add(const Change& change) {
    const std::uint32_t author = history.author_number(change.first.author);
    const std::uint32_t have = history.edits_by(author);
    const std::uint32_t skip = have > change.first.seq ? have - change.first.seq : 0;
    if (skip >= change.count) return Outcome::AlreadyHere;
    if (have < change.first.seq) return Outcome::TooEarly;

    std::vector<Event> parents;
    if (skip > 0) {
        parents = {history.event_of(author, have - 1)};
    } else {
        for (const EditId& parent : change.parents) {
            const std::uint32_t other = history.author_number(parent.author);
            if (parent.seq >= history.edits_by(other)) return Outcome::TooEarly;
            parents.push_back(history.event_of(other, parent.seq));
        }
    }
    const std::string_view letters = std::string_view(change.text).substr(byte_of_letter(change.text, skip));
    const Run shape{0, change.count, 0, 0, change.at, 0, 0, 0, change.kind, 0, 0};
    history.add({author, std::move(parents), change.kind, shape.position(skip), change.count - skip, letters});
    return Outcome::Added;
}

// Brings the text up to date with every event from `from` on.
void Document::Parts::show_events_from(Event from) {
    const auto& runs = history.runs();
    const std::size_t first = history.run_holding(from);

    // How many of the first events are known to every run from this one on.
    std::vector<Event> known(runs.size() - first + 1, history.size());
    for (std::size_t i = runs.size(); i-- > first;) known[i - first] = std::min(known[i - first + 1], runs[i].known);

    bool ready = false;
    for (std::size_t i = first; i < runs.size(); ++i) {
        const Run& run = runs[i];
        const Event known_later = known[i - first + 1];
        Range events{std::max(run.start, from), run.end()};

        // Up to here nobody was typing at the same time, so the events can go straight in.
        const Event settled = run.saw_everything() ? std::min(known_later, run.end()) : 0;
        if (settled > events.from) {
            show_directly(run, {events.from, settled});
            events.from = settled;
            ready = false;
        }
        if (events.from == events.to) continue;

        if (!ready) {
            const Event known_here = run.saw_everything() ? events.from : run.known;
            ready_walker(events.from, std::min(known_here, known_later));
            ready = true;
        }
        walker->walk_to(events.to, &text);
    }

    // Let go of a walker that nobody has needed for a while.
    if (walker && history.size() - walker->end() > walker->end() - walker->settled()) walker.reset();
}

// Gets the walker up to `from`. Carrying on with the one from last time is usually quickest. But if
// people have caught up with each other since, a new one has less to replay and less to remember.
void Document::Parts::ready_walker(Event from, Event known) {
    const Event settled = history.settled_before(from, known);
    const bool can_carry_on = walker && walker->settled() <= settled && settled < walker->end();
    if (!can_carry_on || from - settled < (walker->end() - walker->settled()) / 2) walker.emplace(history, settled);
    walker->walk_to(from, nullptr);
}

void Document::Parts::show_directly(const Run& run, Range events) {
    const std::uint32_t count = events.to - events.from, at = run.position(events.from);
    if (run.kind == Kind::Insert) text.insert(at, history.letters(run, events));
    else text.erase(run.kind == Kind::Backspace ? at - (count - 1) : at, count);
}

}  // namespace ropewalk
