// Licensed under the MIT License. See the LICENSE file.

// A format is kept in the text itself, as a hidden tag at each end of it, like
// <b> and </b> in HTML. So formats merge, get undone and get saved the way
// letters do, and copies with the same text also have the same formats.
//
// Tags are made of letters that Unicode sets aside for use inside a program.
// The history counts them, but users of the library never see them. Here, a
// "place" counts them and a "position" does not.

#ifndef ROPEWALK_INTERNAL_TAGS_H_
#define ROPEWALK_INTERNAL_TAGS_H_

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/format.h"
#include "ropewalk/internal/undo.h"

namespace ropewalk::internal {

// Returns whether a text has any of the letters that tags are made of.
bool HasTagLetters(std::string_view text);

// How many edits its author knew of when they made a format, and their name.
// Where formats of the same name overlap, the highest one counts, so whoever
// saw another format and replaced it gets their way.
using FormatId = std::pair<int, std::string>;

struct NewFormat {
  FormatId id;
  int at;
  int count;
  std::string_view name;
  std::string_view value;  // Empty to take the format off.
  Edge edge;
};

// Letters between two tags.
struct Stretch {
  int place;
  int count;
  Formats formats;
};

// Knows where the tags in a text are.
class Tags {
 public:
  // Finds the tags in a text.
  void Read(std::string_view text);

  // Has to be told about every edit to the text, right after it. Once an edit
  // touches a tag, `is_outdated` says that the text has to be read again.
  void Note(int place, int erased, std::string_view inserted);
  bool is_outdated() const { return is_outdated_; }

  // Returns how many letters are hidden.
  int hidden() const { return hidden_; }

  // Between two visible letters there can be several places, because of tags.
  int PlaceAfterLetterBefore(int at) const;
  int PlaceBeforeLetter(int at) const;
  int PlaceToType(int at) const;
  int PositionOf(int place) const;

  // Return what to do to the text. Erasing also takes out formats that have no
  // letters left, and a new format those that it replaces.
  std::vector<OwnEdit> Erase(int at, int count) const;
  std::vector<OwnEdit> Add(const NewFormat& added) const;

  // Returns all visible letters. The text has `size` letters, with hidden ones.
  std::vector<Stretch> Stretches(int size) const;

 private:
  struct Tag {
    int place;
    int letters;
    int hidden_before;  // How many letters of other tags come before it.
    int format;         // -1 if it has none, because it is damaged.
    bool grows;

    int position() const { return place - hidden_before; }
    int end() const { return place + letters; }
  };
  struct Format {
    FormatId id;
    std::string name;
    std::string value;
    int first;      // Which tag it starts with.
    int last = -1;  // Which tag it ends with, or -1 if that is missing.
  };

  // Returns whether nothing of a format is outside these letters.
  bool IsWithin(const Format& format, int at, int count) const;
  bool HasAlready(const NewFormat& added) const;

  std::vector<Tag> tags_;
  std::vector<Format> formats_;
  int hidden_ = 0;
  bool is_outdated_ = false;
};

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_TAGS_H_
