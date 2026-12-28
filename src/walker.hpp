// Works out where overlapping edits belong.
//
// An edit's position only makes sense in the text its author was looking at. So before replaying an
// edit, the walker takes back whatever its author had not seen and puts back whatever they had. It
// can then find the exact letters they meant, and where those are in the merged text.
//
// Everything before `settled` is one block of letters it never looks into, because everyone had
// already agreed on it. A walker can be kept to carry on from when more edits arrive.
#pragma once

#include "history.hpp"
#include "pieces.hpp"
#include "text.hpp"

#include <vector>

namespace ropewalk {

class Walker {
public:
    Walker(const History& history, Event settled);

    // Replays every event up to `to` that it has not replayed yet. Changes `text` too, unless it is null.
    void walk_to(Event to, Text* text);

    Event settled() const { return settled_; }
    Event end() const { return end_; }  // it has replayed everything before this

private:
    struct Deletion {
        Range events;
        Event first;      // the letters they deleted
        bool backwards;
    };

    void go_to(std::span<const Event> version);
    void shift(Range events, int by);
    void insert(const Run& run, Range events, Text* text);
    void erase(const Run& run, Range events, Text* text);
    Pieces::Found place_among_unseen(const Piece& piece, Pieces::Found start) const;

    const History& history_;
    Event settled_, end_;
    std::vector<Event> version_;       // the last events seen by the author being replayed
    Pieces pieces_;
    std::vector<Deletion> deletions_;  // in the order they happened
    std::vector<Range> take_back_, put_back_;
};

}  // namespace ropewalk
