#include "walker.hpp"

#include <algorithm>

namespace ropewalk {

// Letters from before the overlap get numbers from here on, so they never clash with real events.
constexpr Event OLD_LETTERS = 0x80000000;

// The old text can't have more letters than there were events, so that is a safe size for it.
Walker::Walker(const History& history, Event settled)
    : history_(history), settled_(settled), end_(settled), pieces_({OLD_LETTERS, settled + 1, NOWHERE, NOWHERE, 1, false}, settled) {}

void Walker::walk_to(Event to, Text* text) {
    if (end_ >= to) return;
    for (std::size_t i = history_.run_holding(end_); end_ < to; ++i) {
        const Run& run = history_.runs()[i];
        const Range part{end_, std::min(run.end(), to)};
        const Event previous = part.from - 1;
        go_to(part.from == run.start ? history_.parents(run) : std::span(&previous, 1));
        run.kind == Kind::Insert ? insert(run, part, text) : erase(run, part, text);
        version_ = {part.to - 1};
        end_ = part.to;
    }
}

void Walker::go_to(std::span<const Event> version) {
    if (std::ranges::equal(version, version_)) return;
    take_back_.clear();
    put_back_.clear();
    history_.compare(version_, version, settled_, take_back_, put_back_);
    for (Range events : take_back_) shift(events, -1);
    for (Range events : put_back_) shift(events, +1);
}

// Taking back a typed letter hides it, and taking back a deletion shows the letter again.
void Walker::shift(Range events, int by) {
    for (std::size_t i = history_.run_holding(events.from); events.from < events.to; ++i) {
        const Run& run = history_.runs()[i];
        const Range part{events.from, std::min(run.end(), events.to)};
        events.from = part.to;
        if (run.kind == Kind::Insert) {
            pieces_.shift(part.from, part.to - part.from, by);
            continue;
        }
        auto deletion = std::ranges::upper_bound(deletions_, part.from, {}, [](const Deletion& d) { return d.events.from; }) - 1;
        for (Event event = part.from; event < part.to; ++deletion) {
            const Event end = std::min(part.to, deletion->events.to);
            const std::uint32_t skipped = deletion->backwards ? deletion->events.to - end : event - deletion->events.from;
            pieces_.shift(deletion->first + skipped, end - event, by);
            event = end;
        }
    }
}

void Walker::insert(const Run& run, Range events, Text* text) {
    const std::uint32_t at = run.position(events.from);
    const Pieces::Found start = pieces_.after_seen(at);

    Piece piece{events.from, events.to - events.from, NOWHERE, NOWHERE, 1, false};
    if (at > 0) piece.left = pieces_[{start.spot.block, start.spot.piece - 1}].last();
    Pieces::Spot next = start.spot;
    while (pieces_.settle(next) && pieces_[next].state == 0) ++next.piece;
    if (pieces_.settle(next) && pieces_[next].left == piece.left) piece.right = pieces_[next].id;

    const Pieces::Found place = place_among_unseen(piece, start);
    pieces_.insert(place.spot, piece);
    if (text) text->insert(place.shown, history_.letters(run, events));
}

// Others may have typed at the same spot without this author knowing. This rule (called FugueMax)
// puts everyone's letters in the same order on every copy, without mixing two people's words.
Pieces::Found Walker::place_among_unseen(const Piece& piece, Pieces::Found start) const {
    const auto left_of = [&](const Piece& p) { return p.left == NOWHERE ? 0 : pieces_.order(p.left); };
    const auto right_of = [&](const Piece& p) { return p.right == NOWHERE ? ~std::uint64_t{0} : pieces_.order(p.right); };

    Pieces::Found place = start, scan = start;
    bool undecided = false;
    for (; pieces_.settle(scan.spot) && pieces_[scan.spot].state == 0; ) {
        const Piece& other = pieces_[scan.spot];
        const std::uint64_t left = left_of(piece), other_left = left_of(other);
        if (other_left < left) break;
        if (other_left == left) {
            const std::uint64_t right = right_of(piece), other_right = right_of(other);
            if (other_right == right && history_.comes_first(piece.id, other.id)) break;
            undecided = other_right < right;
        }
        scan.shown += other.shown();
        ++scan.spot.piece;
        if (!undecided) place = scan;
    }
    return place;
}

void Walker::erase(const Run& run, Range events, Text* text) {
    const bool backwards = run.kind == Kind::Backspace;
    while (events.from < events.to) {
        const std::uint32_t wanted = events.to - events.from;
        const std::uint32_t at = run.position(events.from);
        Pieces::Found found;
        if (backwards) {
            found = pieces_.after_seen(at + 1);
            --found.spot.piece;  // the piece that ends with the letter at `at`
            const std::uint32_t count = pieces_[found.spot].count;
            if (count > wanted) {
                pieces_.split(found.spot, count - wanted);
                ++found.spot.piece;
            }
            found.shown -= pieces_[found.spot].shown();
        } else {
            found = pieces_.at_seen(at);
            if (pieces_[found.spot].count > wanted) pieces_.split(found.spot, wanted);
        }

        const Piece piece = pieces_[found.spot];
        const Range part{events.from, events.from + piece.count};
        if (text && !piece.deleted) text->erase(found.shown, piece.count);
        pieces_.mark_deleted(found.spot);
        deletions_.push_back({part, piece.id, backwards});
        events.from = part.to;
    }
}

}  // namespace ropewalk
