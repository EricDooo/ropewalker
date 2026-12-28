// The letters around an overlap, in document order, including ones that are deleted or that the
// author being replayed had not seen yet. Neighbouring letters that behave the same share a Piece.
#pragma once

#include "history.hpp"

#include <cstdint>
#include <map>
#include <vector>

namespace ropewalk {

constexpr Event NOWHERE = 0xFFFFFFFF;

struct Piece {
    Event id;             // the event that typed its first letter; the rest follow on
    std::uint32_t count;
    Event left;           // the letter it was typed after, or NOWHERE at the start
    Event right;          // the letter it was typed in front of, or NOWHERE if that does not matter
    std::uint32_t state;  // for the author being replayed: 0 not typed yet, 1 visible, 2+ deleted
    bool deleted;         // in the merged text

    std::uint32_t seen() const { return state == 1 ? count : 0; }
    std::uint32_t shown() const { return deleted ? 0 : count; }
    Event last() const { return id + count - 1; }
};

class Pieces {
public:
    // A place in the list. Adding pieces can move others, so look places up again afterwards.
    struct Spot {
        std::uint32_t block, piece;
    };
    struct Found {
        Spot spot;
        std::uint32_t shown;  // letters of the merged text before it
    };

    // Starts with the letters from before the overlap. `first_new` is the first event after them.
    Pieces(Piece old_letters, Event first_new);

    const Piece& operator[](Spot spot) const { return blocks_[spot.block].pieces[spot.piece]; }
    bool settle(Spot& spot) const;           // steps into the next block if needed; false at the end
    std::uint64_t order(Event letter) const;  // compares where letters are

    Found after_seen(std::uint32_t letters);  // just after that many letters the author saw
    Found at_seen(std::uint32_t letter);      // the piece that starts with that letter
    void insert(Spot spot, const Piece& piece);
    void mark_deleted(Spot spot);
    void shift(Event first, std::uint32_t count, int by);  // changes the state of these letters
    void split(Spot spot, std::uint32_t keep);

private:
    struct Block {
        std::vector<Piece> pieces;
        std::uint32_t seen = 0, shown = 0;
        std::uint32_t name = 0;
    };

    Spot find(Event letter) const;
    void set_home(const Piece& piece, std::uint32_t block_name);
    void halve(std::uint32_t block);

    std::vector<Block> blocks_;
    std::vector<std::uint32_t> place_;      // where the block with this name is now

    // The name of the block each letter is in. New letters are looked up most, so each has its own
    // entry. The old ones only have one for the first letter of each piece.
    Event first_new_, first_old_;
    std::vector<std::uint32_t> new_home_;
    std::map<Event, std::uint32_t> old_home_;
};

}  // namespace ropewalk
