// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_INTERNAL_TEXT_H_
#define ROPEWALK_INTERNAL_TEXT_H_

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ropewalk::internal {

// Something to do to the text: take letters out at `at`, or put some in.
struct TextEdit {
  int at;
  int erased;
  std::string_view inserted;
};

// The visible text. It is kept in blocks of a few thousand bytes, so an edit
// only moves the letters near it.
class Text {
 public:
  // Both return false, and change nothing, if they would go past the end.
  bool Insert(int at, std::string_view added);
  bool Erase(int at, int count);

  // Returns these letters, or nothing if they go past the end.
  std::string Part(int at, int count) const;
  std::string ToString() const;
  int size() const { return size_; }

 private:
  struct Block {
    std::string bytes;
    int letters = 0;
  };

  // Returns the block holding position `at`, and turns `at` into the position
  // inside that block.
  int FindBlock(int& at) const;

  // Returns `count` letters of a block, from position `at` on.
  static std::string_view PartOf(const Block& block, int at, int count);
  void SplitIfBig(int block);
  void JoinIfSmall(int block);

  std::vector<Block> blocks_{Block{}};
  int size_ = 0;
};

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_TEXT_H_
