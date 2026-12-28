#include "pieces.hpp"

#include <stdexcept>

namespace ropewalk {

constexpr std::size_t BIGGEST_BLOCK = 64;

Pieces::Pieces(Piece first) : blocks_{{{first}, first.seen(), first.shown(), 0}}, place_{0}, home_{{first.id, 0}} {}

bool Pieces::settle(Spot& spot) const {
    while (spot.piece >= blocks_[spot.block].pieces.size()) {
        if (spot.block + 1 == blocks_.size()) return false;
        spot = {spot.block + 1, 0};
    }
    return true;
}

Pieces::Spot Pieces::find(Event letter) const {
    const std::uint32_t block = place_[std::prev(home_.upper_bound(letter))->second];
    const auto& pieces = blocks_[block].pieces;
    std::uint32_t i = 0;
    while (letter - pieces[i].id >= pieces[i].count) ++i;
    return {block, i};
}

std::uint64_t Pieces::order(Event letter) const {
    const Spot spot = find(letter);
    return (std::uint64_t{spot.block} << 32 | spot.piece) + 1;
}

Pieces::Found Pieces::after_seen(std::uint32_t letters) {
    if (letters == 0) return {{0, 0}, 0};
    std::uint32_t shown = 0;
    for (std::uint32_t b = 0; b < blocks_.size(); ++b) {
        if (blocks_[b].seen < letters) {
            letters -= blocks_[b].seen;
            shown += blocks_[b].shown;
            continue;
        }
        for (std::uint32_t i = 0;; ++i) {
            const std::uint32_t seen = blocks_[b].pieces[i].seen();
            if (seen >= letters) {
                if (seen > letters) split({b, i}, letters);
                return {{b, i + 1}, shown + blocks_[b].pieces[i].shown()};
            }
            letters -= seen;
            shown += blocks_[b].pieces[i].shown();
        }
    }
    throw std::runtime_error("a change points past the end of the text");
}

Pieces::Found Pieces::at_seen(std::uint32_t letter) {
    Found found = after_seen(letter);
    while (settle(found.spot) && (*this)[found.spot].seen() == 0) {
        found.shown += (*this)[found.spot].shown();
        ++found.spot.piece;
    }
    if (!settle(found.spot)) throw std::runtime_error("a change deletes past the end of the text");
    return found;
}

void Pieces::insert(Spot spot, const Piece& piece) {
    Block& block = blocks_[spot.block];
    block.pieces.insert(block.pieces.begin() + spot.piece, piece);
    block.seen += piece.seen();
    block.shown += piece.shown();
    home_.emplace(piece.id, block.name);
    if (block.pieces.size() > BIGGEST_BLOCK) halve(spot.block);
}

// Cuts a piece in two, keeping `keep` letters in the first part. The parts stay in the same block.
void Pieces::split(Spot spot, std::uint32_t keep) {
    Block& block = blocks_[spot.block];
    Piece& first = block.pieces[spot.piece];
    Piece rest = first;
    first.count = keep;
    rest.id += keep;
    rest.count -= keep;
    rest.left = rest.id - 1;
    rest.right = NOWHERE;
    home_.emplace(rest.id, block.name);
    block.pieces.insert(block.pieces.begin() + spot.piece + 1, rest);
}

void Pieces::halve(std::uint32_t at) {
    Block second;
    second.name = static_cast<std::uint32_t>(place_.size());
    Block& first = blocks_[at];
    const auto middle = first.pieces.begin() + first.pieces.size() / 2;
    second.pieces.assign(middle, first.pieces.end());
    first.pieces.erase(middle, first.pieces.end());
    for (const Piece& piece : second.pieces) {
        second.seen += piece.seen();
        second.shown += piece.shown();
        home_[piece.id] = second.name;
    }
    first.seen -= second.seen;
    first.shown -= second.shown;
    blocks_.insert(blocks_.begin() + at + 1, std::move(second));
    place_.push_back(0);
    for (std::uint32_t i = at; i < blocks_.size(); ++i) place_[blocks_[i].name] = i;
}

void Pieces::mark_deleted(Spot spot) {
    Block& block = blocks_[spot.block];
    Piece& piece = block.pieces[spot.piece];
    block.seen -= piece.seen();
    block.shown -= piece.shown();
    ++piece.state;
    piece.deleted = true;
}

void Pieces::shift(Event first, std::uint32_t count, int by) {
    while (count > 0) {
        Spot spot = find(first);
        if (const std::uint32_t before = first - (*this)[spot].id; before > 0) {
            split(spot, before);
            ++spot.piece;
        }
        if ((*this)[spot].count > count) split(spot, count);
        Block& block = blocks_[spot.block];
        Piece& piece = block.pieces[spot.piece];
        block.seen -= piece.seen();
        piece.state += by;
        block.seen += piece.seen();
        first += piece.count;
        count -= piece.count;
    }
}

}  // namespace ropewalk
