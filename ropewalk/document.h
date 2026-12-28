// Licensed under the MIT License. See the LICENSE file.

#ifndef ROPEWALK_DOCUMENT_H_
#define ROPEWALK_DOCUMENT_H_

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/format.h"

namespace ropewalk {

enum class MergeResult {
  kMerged,   // Everything is in, or already was.
  kWaiting,  // Some changes build on earlier ones that have not arrived yet.
             // They are kept, and go in by themselves once those do.
  kRefused,  // Some change was impossible. None of them went in, and the
             // document is as it was.
};

// A text that several people can edit at the same time, live or offline.
//
//   ropewalk::Document ann;
//   ropewalk::Document bob;
//   ann.Insert(0, "Helo");
//   bob.Merge(ann.ChangesSince(bob.seen()));
//
//   ann.Insert(3, "l");  // Both edit without seeing the other.
//   bob.Insert(4, "!");
//   ann.Merge(bob.ChangesSince(ann.seen()));
//   bob.Merge(ann.ChangesSince(bob.seen()));  // Both now have "Hello!".
//
// Positions and counts are in letters (Unicode characters), and text is UTF-8.
// Several threads can read a document at once, but not while one changes it.
class Document {
 public:
  // Opens what `Save` returned. Returns nothing if it is damaged. This does not
  // check that the text and the history in it belong together, so if you don't
  // trust a file, merge its `ChangesSince()` into a new Document instead.
  static std::optional<Document> Open(std::string_view saved,
                                      std::string_view author = {});

  // Two copies must never use the same author name. Leave it out to get one
  // that nobody else has.
  explicit Document(std::string_view author = {});
  Document(const Document&) = delete;
  Document& operator=(const Document&) = delete;
  Document(Document&&) noexcept;
  Document& operator=(Document&&) noexcept;
  ~Document();

  // These return false, and change nothing, if that is not possible: outside
  // the text, not UTF-8, or more than two billion edits in all. The letters
  // U+FDD0 to U+FDD4 are not allowed either, because formats are made of them.
  bool Insert(int at, std::string_view text);
  bool Erase(int at, int count);

  // Gives letters a format, like "bold", or "link" with an address as its
  // value. The names are up to you. An empty value takes the format off. If
  // people do this at once, everyone ends up with the same choice.
  bool Format(int at, int count, std::string_view name,
              std::string_view value = "true", Edge edge = Edge::kGrows);

  // Undo your own edits, or do them again. What others did stays. Both return
  // false if there is nothing left to undo or redo. Typing or deleting letter
  // after letter counts as one step, until `EndUndoStep` starts a new one. This
  // works for everything since the document was made or opened.
  bool Undo();
  bool Redo();
  void EndUndoStep();

  std::string text() const;
  std::vector<FormattedText> formatted() const;  // Split where formats change.
  int size() const;
  std::string author() const;

  // To share, send `ChangesSince` the other copy's `seen`, in any way that
  // carries bytes, and let it `Merge` them.
  Seen seen() const;
  std::vector<Change> ChangesSince(const Seen& seen = {}) const;
  MergeResult Merge(std::span<const Change> changes);

  // Remembers a place in the text, for this copy or for others. `Find` returns
  // where it is now: still right after the same letter. It returns nothing if
  // the place is from edits that this copy does not have.
  Cursor CursorAt(int at) const;
  std::optional<int> Find(const Cursor& cursor);

  // Forgets the history that nobody needs any more, which saves memory and
  // makes saved files smaller. Takes the `seen` of every other copy, and does
  // nothing if one of them has edits that are not here yet. Copies that were
  // left out may not be able to merge with this one any more, and then have to
  // open what it saved. `Remembers` returns whether somebody can still catch up
  // with `ChangesSince`.
  void Forget(const std::vector<Seen>& others);
  bool Remembers(const Seen& seen) const;

  // Returns the text plus the history.
  std::string Save() const;

 private:
  class Impl;

  std::unique_ptr<Impl> impl_;
};

}  // namespace ropewalk

#endif  // ROPEWALK_DOCUMENT_H_
