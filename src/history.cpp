#include "history.hpp"

#include "utf8.hpp"

#include <algorithm>
#include <queue>

namespace ropewalk {

std::uint32_t Run::position(Event event) const {
    const std::uint32_t steps = event - start;
    if (kind == Kind::Insert) return at + steps;
    if (kind == Kind::Backspace) return at - steps;
    return at;
}

std::uint32_t History::author_number(std::string_view name) {
    for (std::uint32_t i = 0; i < authors_.size(); ++i)
        if (authors_[i].name == name) return i;
    authors_.push_back({std::string(name), 0, {}});
    return static_cast<std::uint32_t>(authors_.size() - 1);
}

Event History::event_of(std::uint32_t author, std::uint32_t seq) const {
    const Run& run = runs_[runs_by(author, seq).front()];
    return run.start + (seq - run.seq);
}

// The author's runs from the one holding edit `from_seq` on.
std::span<const std::uint32_t> History::runs_by(std::uint32_t author, std::uint32_t from_seq) const {
    const auto& own = authors_[author].runs;
    if (from_seq >= edits_by(author)) return {};
    const auto after = std::ranges::upper_bound(own, from_seq, {}, [&](std::uint32_t run) { return runs_[run].seq; });
    return {after - 1, own.end()};
}

bool History::comes_first(Event a, Event b) const {
    const Run& first = runs_[run_holding(a)];
    const Run& second = runs_[run_holding(b)];
    if (first.author != second.author) return author_name(first.author) < author_name(second.author);
    return first.seq + (a - first.start) < second.seq + (b - second.start);
}

void History::add(const NewRun& added) {
    const Event start = size(), end = start + added.count;
    if (!extend_last(added)) {
        const bool saw_everything = std::ranges::is_permutation(added.parents, heads_);
        const bool carries_on = added.parents.size() == 1 && added.parents.front() + 1 == start;
        Run run{start, added.count, added.author, authors_[added.author].edits, added.at,
                static_cast<std::uint32_t>(inserted_.size()), 0, static_cast<std::uint16_t>(added.parents.size()),
                added.kind, saw_everything ? start : known_to(added.parents),
                carries_on ? runs_.back().line : start};
        if (added.parents.size() == 1) {
            run.parent = added.parents.front();
        } else {
            run.parent = static_cast<std::uint32_t>(shared_parents_.size());
            shared_parents_.insert(shared_parents_.end(), added.parents.begin(), added.parents.end());
        }
        authors_[added.author].runs.push_back(static_cast<std::uint32_t>(runs_.size()));
        runs_.push_back(run);
    }

    inserted_ += added.text;
    authors_[added.author].edits += added.count;
    std::erase_if(heads_, [&](Event head) { return std::ranges::find(added.parents, head) != added.parents.end(); });
    heads_.push_back(end - 1);
}

// Grows the last run when the new one simply carries on from it.
bool History::extend_last(const NewRun& added) {
    if (runs_.empty()) return false;
    Run& last = runs_.back();
    if (last.author != added.author) return false;
    if (added.parents.size() != 1 || added.parents.front() != last.end() - 1) return false;

    const bool single_delete = last.count == 1 && last.kind != Kind::Insert;
    const bool deletes_backwards = added.kind == Kind::Backspace || (added.kind == Kind::Delete && added.count == 1);
    if (added.kind == Kind::Insert && last.kind == Kind::Insert && added.at == last.at + last.count) {
        // Typing on.
    } else if (added.kind == Kind::Delete && (last.kind == Kind::Delete || single_delete) && added.at == last.at) {
        last.kind = Kind::Delete;
    } else if (deletes_backwards && (last.kind == Kind::Backspace || single_delete) && added.at + last.count == last.at) {
        last.kind = Kind::Backspace;
    } else {
        return false;
    }
    last.count += added.count;
    return true;
}

std::size_t History::run_holding(Event event) const {
    const auto after = std::ranges::upper_bound(runs_, event, {}, &Run::start);
    return static_cast<std::size_t>(after - runs_.begin()) - 1;
}

std::span<const Event> History::parents(const Run& run) const {
    if (run.parents == 1) return {&run.parent, 1};
    return std::span(shared_parents_).subspan(run.parent, run.parents);
}

// How many of the first events someone had seen if these were the last ones they knew. It can say
// too few, which only makes merging look back further than it has to.
Event History::known_to(std::vector<Event> version) const {
    std::ranges::sort(version);
    Event known = 0;
    for (Event event : version) known = std::max(known, runs_[run_holding(event)].known);
    for (Event event : version)
        if (runs_[run_holding(event)].line <= known) known = std::max(known, event + 1);
    return known;
}

std::string_view History::letters(const Run& run, Range events) const {
    const std::string_view all = std::string_view(inserted_).substr(run.text);
    const std::size_t from = byte_of_letter(all, events.from - run.start);
    return all.substr(from, byte_of_letter(all.substr(from), events.to - events.from));
}

Event History::settled_before(Event start, Event known) const {
    Event settled = std::min(start, known);
    while (start > settled) {
        start = runs_[run_holding(start - 1)].line;
        const Run& first = runs_[run_holding(start)];
        if (!first.saw_everything()) settled = std::min(settled, first.known);
    }
    return settled;
}

void History::compare(std::span<const Event> a, std::span<const Event> b, Event settled,
                      std::vector<Range>& only_a, std::vector<Range>& only_b) const {
    enum : unsigned { A = 1, B = 2, BOTH = 3 };
    struct Visit {
        Event event;
        unsigned known_to;
        bool operator<(const Visit& other) const { return event < other.event; }
    };
    std::priority_queue<Visit> visits;
    std::size_t undecided = 0;  // visits known to one side only
    const auto visit = [&](Event event, unsigned known_to) {
        if (event < settled) return;
        visits.push({event, known_to});
        undecided += known_to != BOTH;
    };
    const auto note = [&](Event from, Event to, unsigned known_to) {
        if (from == to || known_to == BOTH) return;
        (known_to == A ? only_a : only_b).push_back({from, to});
    };
    for (Event event : a) visit(event, A);
    for (Event event : b) visit(event, B);

    // Walks back from the newest events. Once only shared events are left, so is everything older.
    while (undecided > 0) {
        auto [event, known_to] = visits.top();
        visits.pop();
        undecided -= known_to != BOTH;
        const Event line = runs_[run_holding(event)].line;
        Event end = event + 1;
        while (!visits.empty() && visits.top().event >= line) {
            const Visit other = visits.top();
            visits.pop();
            undecided -= other.known_to != BOTH;
            if ((known_to | other.known_to) == known_to) continue;
            note(other.event + 1, end, known_to);
            end = other.event + 1;
            known_to |= other.known_to;
        }
        note(std::max(line, settled), end, known_to);
        for (Event parent : parents(runs_[run_holding(line)])) visit(parent, known_to);
    }
}

}  // namespace ropewalk
