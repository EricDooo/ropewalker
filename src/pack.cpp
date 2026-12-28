// Turning changes and whole documents into bytes and back.
#include "ropewalk/document.hpp"

#include "utf8.hpp"

#include <algorithm>
#include <stdexcept>

namespace ropewalk {
namespace {

// Small numbers take one byte, bigger ones up to five.
void put(std::string& out, std::uint32_t number) {
    for (; number >= 0x80; number >>= 7) out.push_back(static_cast<char>(number | 0x80));
    out.push_back(static_cast<char>(number));
}

void put(std::string& out, std::string_view text) {
    put(out, static_cast<std::uint32_t>(text.size()));
    out += text;
}

class Reader {
public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {}

    std::uint32_t number() {
        std::uint64_t number = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const auto byte = static_cast<unsigned char>(take(1).front());
            number |= std::uint64_t{byte & 0x7Fu} << shift;
            if (byte < 0x80 && number <= 0xFFFFFFFF) return static_cast<std::uint32_t>(number);
        }
        throw std::runtime_error("damaged changes");
    }
    std::string_view text() { return take(number()); }
    bool done() const { return bytes_.empty(); }
    std::string_view rest() const { return bytes_; }

private:
    std::string_view take(std::size_t count) {
        if (count > bytes_.size()) throw std::runtime_error("damaged changes");
        const std::string_view taken = bytes_.substr(0, count);
        bytes_.remove_prefix(count);
        return taken;
    }

    std::string_view bytes_;
};

// Each change starts with its kind and its number of parents. This stands for the most common
// case, where the only parent is the author's own previous edit.
constexpr std::uint32_t OWN_PREVIOUS = 0;

}  // namespace

std::string pack(std::span<const Change> changes) {
    std::vector<std::string_view> authors;
    const auto author_number = [&](std::string_view name) {
        const auto number = std::ranges::find(authors, name) - authors.begin();
        if (number == std::ssize(authors)) authors.push_back(name);
        return static_cast<std::uint32_t>(number);
    };

    std::string body;
    for (const Change& change : changes) {
        const EditId& first = change.first;
        const bool own_previous = change.parents.size() == 1 && change.parents[0].author == first.author &&
                                  change.parents[0].seq + 1 == first.seq;
        const auto parents = own_previous ? OWN_PREVIOUS : static_cast<std::uint32_t>(change.parents.size() + 1);
        put(body, parents * 3 + static_cast<std::uint32_t>(change.kind));
        put(body, author_number(first.author));
        put(body, first.seq);
        if (!own_previous) {
            for (const EditId& parent : change.parents) {
                put(body, author_number(parent.author));
                put(body, parent.seq);
            }
        }
        put(body, change.at);
        if (change.kind == Kind::Insert) put(body, change.text);
        else put(body, change.count);
    }

    std::string out;
    put(out, static_cast<std::uint32_t>(authors.size()));
    for (std::string_view author : authors) put(out, author);
    return out + body;
}

std::vector<Change> unpack(std::string_view bytes) {
    Reader in(bytes);
    std::vector<std::string> authors;
    for (std::uint32_t left = in.number(); left > 0; --left) authors.emplace_back(in.text());
    const auto author = [&]() -> const std::string& {
        const std::uint32_t number = in.number();
        if (number >= authors.size()) throw std::runtime_error("damaged changes");
        return authors[number];
    };

    std::vector<Change> changes;
    while (!in.done()) {
        Change change;
        const std::uint32_t head = in.number();
        change.kind = static_cast<Kind>(head % 3);
        change.first.author = author();
        change.first.seq = in.number();
        if (head / 3 == OWN_PREVIOUS) {
            if (change.first.seq == 0) throw std::runtime_error("damaged changes");
            change.parents.push_back({change.first.author, change.first.seq - 1});
        }
        for (std::uint32_t left = head / 3; left > 1; --left) {
            const std::string& name = author();
            change.parents.push_back({name, in.number()});
        }
        change.at = in.number();
        if (change.kind == Kind::Insert) {
            change.text = in.text();
            change.count = count_letters(change.text);
        } else {
            change.count = in.number();
        }
        changes.push_back(std::move(change));
    }
    return changes;
}

}  // namespace ropewalk
