// Every edit ever made, in the order this copy learned about them. Nothing here is ever rewritten.
//
// Each letter typed or deleted is one event. An event's number is its place in this list, so the
// events it had seen always have smaller numbers. Neighbouring events that continue each other
// share one Run, which keeps ordinary typing tiny.
#pragma once

#include "ropewalk/document.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ropewalk {

using Event = std::uint32_t;

struct Range {
    Event from, to;  // `to` is not included
};

struct Run {
    Event start;
    std::uint32_t count;
    std::uint32_t author;      // place in History::authors
    std::uint32_t seq;
    std::uint32_t at;
    std::uint32_t text;        // where its letters start in the inserted text, in bytes
    std::uint32_t parent;      // the only parent, or where the parents start in the shared list
    std::uint16_t parents;
    Kind kind;
    Event known;               // its author had seen at least this many of the first events
    Event line;                // from this event up to here, each one was made right after the one before

    Event end() const { return start + count; }
    bool saw_everything() const { return known == start; }
    std::uint32_t position(Event event) const;  // where this event took place
};

struct NewRun {
    std::uint32_t author;
    std::vector<Event> parents;
    Kind kind;
    std::uint32_t at;
    std::uint32_t count;
    std::string_view text;
};

class History {
public:
    std::uint32_t author_number(std::string_view name);
    const std::string& author_name(std::uint32_t author) const { return authors_[author].name; }
    std::size_t author_count() const { return authors_.size(); }
    std::uint32_t edits_by(std::uint32_t author) const { return authors_[author].edits; }
    Event event_of(std::uint32_t author, std::uint32_t seq) const;
    std::span<const std::uint32_t> runs_by(std::uint32_t author, std::uint32_t from_seq) const;
    bool comes_first(Event a, Event b) const;  // the fixed rule for letters typed at the same spot

    void add(const NewRun& run);

    Event size() const { return runs_.empty() ? 0 : runs_.back().end(); }
    const std::vector<Event>& heads() const { return heads_; }  // events nobody has built on yet
    const std::vector<Run>& runs() const { return runs_; }
    std::size_t run_holding(Event event) const;
    std::span<const Event> parents(const Run& run) const;
    std::string_view letters(const Run& run, Range events) const;

    // How many of the first events were seen by the author of everything that came after them,
    // looking back from `start`. `known` is how many the events from `start` on had all seen.
    Event settled_before(Event start, Event known) const;

    // Which events are known to only one of two versions. Both know everything before `settled`.
    void compare(std::span<const Event> a, std::span<const Event> b, Event settled,
                 std::vector<Range>& only_a, std::vector<Range>& only_b) const;

private:
    struct Author {
        std::string name;
        std::uint32_t edits = 0;
        std::vector<std::uint32_t> runs;
    };

    bool extend_last(const NewRun& added);
    Event known_to(std::vector<Event> version) const;

    std::vector<Run> runs_;
    std::vector<Author> authors_;
    std::vector<Event> heads_;
    std::vector<Event> shared_parents_;
    std::string inserted_;
};

}  // namespace ropewalk
