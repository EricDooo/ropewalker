// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/internal/undo.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "ropewalk/internal/utf8.h"

namespace ropewalk::internal {
namespace {

// Returns what `shift` becomes if `other` was done first. If both put letters
// in at the same place, `goes_first` decides whose come first.
std::vector<Shift> MoveOver(Shift shift, Shift other, bool goes_first) {
  const int other_end = other.at + std::abs(other.count);
  if (shift.count > 0) {
    if (shift.at < other.at || (shift.at == other.at && goes_first)) {
      return {shift};
    }
    if (other.count > 0) {
      return {{shift.at + other.count, shift.count}};
    }
    return {{std::max(shift.at, other_end) + other.count, shift.count}};
  }

  const int end = shift.at - shift.count;
  if (end <= other.at) {
    return {shift};
  }
  if (other.count > 0) {
    if (shift.at >= other.at) {
      return {{shift.at + other.count, shift.count}};
    }
    // The other letters are in the middle, and have to stay.
    const int before = other.at - shift.at;
    return {{shift.at, -before},
            {shift.at + other.count, shift.count + before}};
  }
  const int gone =
      std::max(std::min(end, other_end) - std::max(shift.at, other.at), 0);
  if (gone == end - shift.at) {
    return {};
  }
  const int at = shift.at < other.at
                     ? shift.at
                     : std::max(shift.at, other_end) + other.count;
  return {{at, shift.count + gone}};
}

void Append(std::vector<Shift>& to, const std::vector<Shift>& added) {
  to.insert(to.end(), added.begin(), added.end());
}

}  // namespace

// Splits the longer one in two, until both are single shifts.
Crossed Cross(std::span<const Shift> a, std::span<const Shift> b) {
  if (a.empty() || b.empty()) {
    return {{a.begin(), a.end()}, {b.begin(), b.end()}};
  }
  if (a.size() == 1 && b.size() == 1) {
    return {MoveOver(a[0], b[0], true), MoveOver(b[0], a[0], false)};
  }
  if (a.size() >= b.size()) {
    const size_t half = a.size() / 2;
    Crossed first = Cross(a.first(half), b);
    Crossed second = Cross(a.subspan(half), first.b);
    Append(first.a, second.a);
    return {std::move(first.a), std::move(second.b)};
  }
  const size_t half = b.size() / 2;
  Crossed first = Cross(a, b.first(half));
  Crossed second = Cross(first.a, b.subspan(half));
  Append(first.b, second.b);
  return {std::move(second.a), std::move(first.b)};
}

void UndoStack::Add(OwnEdit reversal) {
  if (is_open_ && !steps_.empty() && steps_.back().others.empty() &&
      steps_.back().step.size() == 1) {
    OwnEdit& last = steps_.back().step.front();
    if (last.erased > 0 && reversal.at == last.at + last.erased &&
        reversal.erased > 0) {
      last.erased += reversal.erased;
      return;
    }
    if (last.erased == 0 && reversal.erased == 0) {
      if (reversal.at == last.at) {
        last.inserted += reversal.inserted;
        return;
      }
      if (reversal.at + CountLetters(reversal.inserted) == last.at) {
        last.at = reversal.at;
        last.inserted.insert(0, reversal.inserted);
        return;
      }
    }
  }
  AddStep({std::move(reversal)});
  is_open_ = true;
}

void UndoStack::AddStep(Step step) {
  steps_.push_back({.step = std::move(step), .others = {}});
  is_open_ = false;
}

void UndoStack::NoteOthers(Shift shift) {
  if (steps_.empty()) {
    return;
  }
  std::vector<Shift>& others = steps_.back().others;
  // Somebody who types on only needs one entry.
  if (!others.empty() && shift.count > 0 && others.back().count > 0 &&
      shift.at == others.back().at + others.back().count) {
    others.back().count += shift.count;
    return;
  }
  others.push_back(shift);
}

UndoStack::Step UndoStack::Take() {
  is_open_ = false;
  while (!steps_.empty()) {
    const Entry entry = std::move(steps_.back());
    steps_.pop_back();
    std::vector<Shift> shifts;
    std::vector<const std::string*> texts;
    for (const OwnEdit& reversal : entry.step) {
      if (reversal.erased > 0) {
        shifts.push_back({reversal.at, -reversal.erased});
      } else {
        const auto letters = CountLetters(reversal.inserted);
        shifts.push_back({reversal.at, static_cast<int>(letters)});
        texts.push_back(&reversal.inserted);
      }
    }
    const Crossed crossed = Cross(shifts, entry.others);
    for (const Shift& shift : crossed.b) {
      NoteOthers(shift);
    }

    Step step;
    auto text = texts.begin();  // Texts are never split, dropped or reordered.
    for (const Shift& shift : crossed.a) {
      if (shift.count < 0) {
        step.push_back({shift.at, -shift.count, {}});
      } else {
        step.push_back({shift.at, 0, **text});
        ++text;
      }
    }
    if (!step.empty()) {
      return step;
    }
  }
  return {};
}

}  // namespace ropewalk::internal
