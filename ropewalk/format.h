// Licensed under the MIT License. See the LICENSE file.

// How formatted text looks to the users of the library.

#ifndef ROPEWALK_FORMAT_H_
#define ROPEWALK_FORMAT_H_

#include <functional>
#include <map>
#include <string>

namespace ropewalk {

// The formats of a letter: names like "bold", each with a value. It will stay a
// map from names to values.
using Formats = std::map<std::string, std::string, std::less<>>;

// Text in which every letter has the same formats.
struct FormattedText {
  std::string text;
  Formats formats;

  friend bool operator==(const FormattedText&, const FormattedText&) = default;
};

// What happens to a format when somebody types right after its last letter.
enum class Edge {
  kGrows,  // The new letters get it too. Good for bold.
  kStays,  // They don't. Good for links.
};

}  // namespace ropewalk

#endif  // ROPEWALK_FORMAT_H_
