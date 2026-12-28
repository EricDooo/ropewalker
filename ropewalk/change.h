// Licensed under the MIT License. See the LICENSE file.

// What one copy of a document sends to another, and how to turn it into bytes.
// Positions and counts are in letters (Unicode characters), and text is UTF-8.
// Here they include the hidden letters that formats are made of.

#ifndef ROPEWALK_CHANGE_H_
#define ROPEWALK_CHANGE_H_

#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ropewalk {

enum class Kind : uint8_t {
  kInsert,     // Letter i goes in at `at + i`.
  kDelete,     // Every letter is taken out at `at`, like the Delete key.
  kBackspace,  // Letter i is taken out at `at - i`, like the Backspace key.
};

// One author's edit number `seq`. Every author counts their own edits from 0,
// one per letter. Two of these are equal when they mean the same edit.
struct EditId {
  std::string author;
  int seq = 0;

  friend auto operator<=>(const EditId&, const EditId&) = default;
};

// A stretch of typing or deleting by one author, exactly as it happened.
struct Change {
  EditId first;
  std::vector<EditId> parents;  // The latest edits the author had seen.
  Kind kind = Kind::kInsert;
  int at = 0;
  int count = 0;
  std::string text;  // Only for kInsert.

  friend bool operator==(const Change&, const Change&) = default;
};

// A place in the text, as it was for somebody who had just seen these edits.
// Everyone who has them too can find the place in their own text.
struct Cursor {
  std::vector<EditId> parents;  // The latest edits its owner had seen.
  int at = 0;

  friend bool operator==(const Cursor&, const Cursor&) = default;
};

// How many edits of each author a copy has. It will stay a map from names to
// numbers, so it can be sent in any way that suits you.
using Seen = std::map<std::string, int, std::less<>>;

// Turns changes into bytes, for sending.
std::string Pack(std::span<const Change> changes);

// Turns bytes back into changes. Returns nothing if the bytes are damaged.
std::optional<std::vector<Change>> Unpack(std::string_view bytes);

// The same for cursors.
std::string PackCursor(const Cursor& cursor);
std::optional<Cursor> UnpackCursor(std::string_view bytes);

}  // namespace ropewalk

#endif  // ROPEWALK_CHANGE_H_
