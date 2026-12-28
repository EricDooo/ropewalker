// The visible text, kept in blocks of a few thousand bytes so an edit only moves the letters near it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ropewalk {

class Text {
public:
    void insert(std::uint32_t at, std::string_view added);
    void erase(std::uint32_t at, std::uint32_t count);
    std::string str() const;
    std::uint32_t size() const { return size_; }

private:
    struct Block {
        std::string bytes;
        std::uint32_t letters = 0;
        std::size_t byte_of(std::uint32_t letter) const;
    };

    std::size_t find(std::uint32_t& at) const;
    void split_if_big(std::size_t block);
    void join_if_small(std::size_t block);

    std::vector<Block> blocks_{Block{}};
    std::uint32_t size_ = 0;
};

}  // namespace ropewalk
