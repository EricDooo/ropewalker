// A text that several people can edit at the same time, live or offline.
//
//   ropewalk::Document ann("ann"), bob("bob");
//   ann.insert(0, "Helo");
//   bob.merge(ann.changes_since(bob.seen()));
//
//   ann.insert(3, "l");                          // both edit without seeing the other
//   bob.insert(4, "!");
//   ann.merge(bob.changes_since(ann.seen()));
//   bob.merge(ann.changes_since(bob.seen()));    // both now have "Hello!"
//
// Positions and counts are in letters (Unicode characters), and text is UTF-8.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ropewalk {

enum class Kind : std::uint8_t {
    Insert,     // letter i goes in at `at + i`
    Delete,     // every letter is taken out at `at`, like the Delete key
    Backspace,  // letter i is taken out at `at - i`, like the Backspace key
};

// One author's edit number `seq`. Every author counts their own edits from 0, one per letter.
struct EditId {
    std::string author;
    std::uint32_t seq = 0;
    bool operator==(const EditId&) const = default;
};

// A stretch of typing or deleting by one author, exactly as it happened.
struct Change {
    EditId first;
    std::vector<EditId> parents;  // the latest edits the author had seen
    Kind kind = Kind::Insert;
    std::uint32_t at = 0;
    std::uint32_t count = 0;
    std::string text;             // only for Insert
};

// How many edits of each author a copy has.
using Seen = std::map<std::string, std::uint32_t, std::less<>>;

class Document {
public:
    // Two copies must never use the same author name.
    explicit Document(std::string author);
    ~Document();
    Document(Document&&) noexcept;
    Document& operator=(Document&&) noexcept;

    void insert(std::uint32_t at, std::string_view text);
    void erase(std::uint32_t at, std::uint32_t count);
    std::string text() const;
    std::uint32_t size() const;

    // Sharing: send `changes_since(their seen())` and they `merge` it, in any way that carries bytes.
    Seen seen() const;
    std::vector<Change> changes_since(const Seen& seen = {}) const;
    // False if some changes were left out because earlier ones have not arrived yet.
    bool merge(std::span<const Change> changes);

    // Saving: the text plus its whole history.
    std::string save() const;
    static Document open(std::string_view saved, std::string author);

private:
    struct Parts;
    std::unique_ptr<Parts> parts_;
};

// Changes as bytes, for sending. `unpack` throws std::runtime_error if the bytes are damaged.
std::string pack(std::span<const Change> changes);
std::vector<Change> unpack(std::string_view bytes);

}  // namespace ropewalk
