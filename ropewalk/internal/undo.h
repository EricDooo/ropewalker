// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_INTERNAL_UNDO_H_
#define ROPEWALK_INTERNAL_UNDO_H_

#include <span>
#include <string>
#include <vector>

namespace ropewalk::internal {

// Letters that came in at a place, or that went away if `count` is negative.
struct Shift {
  int at;
  int count;
};

// Two things that were done to the same text, one after the other or at once.
struct Crossed {
  std::vector<Shift> a;
  std::vector<Shift> b;
};

// Both start from the same text. Returns what each of them becomes if the other
// one was done first. Either way around, the text ends up the same.
Crossed Cross(std::span<const Shift> a, std::span<const Shift> b);

// Something this copy does to its text: take letters out, or put some in.
struct OwnEdit {
  int at;
  int erased;
  std::string inserted;
};

// How to undo one author's edits, while others keep changing the text. It only
// needs to know where others added or removed letters.
class UndoStack {
 public:
  // One after the other.
  using Step = std::vector<OwnEdit>;

  // Adds the way to undo an edit that was just made. If the edit carried on
  // from the last one, both get undone together.
  void Add(OwnEdit reversal);

  // The next edit starts a new step, even if it carries on from the last one.
  void EndStep() { is_open_ = false; }

  void AddStep(Step step);

  // Has to be told about everything that others do to the text.
  void NoteOthers(Shift shift);

  // Takes off the last step, moved to where it belongs in the current text.
  // Returns nothing to do if there are no steps.
  Step Take();

  void Clear() { steps_.clear(); }

 private:
  struct Entry {
    Step step;
    std::vector<Shift> others;  // What others did after it.
  };

  std::vector<Entry> steps_;
  bool is_open_ = false;
};

}  // namespace ropewalk::internal

#endif  // ROPEWALK_INTERNAL_UNDO_H_
