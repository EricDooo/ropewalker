#include "text.hpp"

#include "utf8.hpp"

#include <algorithm>
#include <stdexcept>

namespace ropewalk {

constexpr std::size_t BIGGEST_BLOCK = 4096;

std::size_t Text::Block::byte_of(std::uint32_t letter) const {
    const bool one_byte_each = letters == bytes.size();
    return one_byte_each ? letter : byte_of_letter(bytes, letter);
}

// The block holding position `at`, which becomes the position inside that block.
std::size_t Text::find(std::uint32_t& at) const {
    std::size_t block = 0;
    while (at > blocks_[block].letters) at -= blocks_[block++].letters;
    return block;
}

void Text::insert(std::uint32_t at, std::string_view added) {
    if (at > size_) throw std::out_of_range("insert is past the end of the text");
    const std::size_t block = find(at);
    const std::uint32_t letters = count_letters(added);
    blocks_[block].bytes.insert(blocks_[block].byte_of(at), added);
    blocks_[block].letters += letters;
    size_ += letters;
    split_if_big(block);
}

void Text::erase(std::uint32_t at, std::uint32_t count) {
    if (at > size_ || count > size_ - at) throw std::out_of_range("erase is past the end of the text");
    size_ -= count;
    std::size_t block = find(at);
    while (count > 0) {
        Block& here = blocks_[block];
        const std::uint32_t taken = std::min(count, here.letters - at);
        const std::size_t from = here.byte_of(at), to = here.byte_of(at + taken);
        here.bytes.erase(from, to - from);
        here.letters -= taken;
        count -= taken;
        if (count > 0) ++block, at = 0;
    }
    join_if_small(block);
}

void Text::split_if_big(std::size_t block) {
    if (blocks_[block].bytes.size() <= BIGGEST_BLOCK) return;
    const std::string bytes = std::move(blocks_[block].bytes);
    std::vector<Block> pieces;
    for (std::size_t from = 0; from < bytes.size();) {
        std::size_t to = std::min(from + BIGGEST_BLOCK / 2, bytes.size());
        while (to < bytes.size() && !starts_letter(bytes[to])) ++to;
        std::string piece = bytes.substr(from, to - from);
        const std::uint32_t letters = count_letters(piece);
        pieces.push_back({std::move(piece), letters});
        from = to;
    }
    blocks_[block] = std::move(pieces.front());
    blocks_.insert(blocks_.begin() + block + 1, std::make_move_iterator(pieces.begin() + 1),
                   std::make_move_iterator(pieces.end()));
}

// Joins a block with the ones before it while they are nearly empty, so deleting leaves no crumbs.
void Text::join_if_small(std::size_t block) {
    while (block > 0 && blocks_[block - 1].bytes.size() + blocks_[block].bytes.size() < BIGGEST_BLOCK / 2) {
        blocks_[block - 1].bytes += blocks_[block].bytes;
        blocks_[block - 1].letters += blocks_[block].letters;
        blocks_.erase(blocks_.begin() + block--);
    }
}

std::string Text::str() const {
    std::string all;
    for (const Block& block : blocks_) all += block.bytes;
    return all;
}

}  // namespace ropewalk
