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

namespace ropewalk {

enum class MergeResult {
  kMerged,      // Everything is in, or already was.
  kIncomplete,  // Some changes were left out, because they build on earlier
                // ones that have not arrived yet.
  kRefused,  // Some change was impossible, like deleting past the end. None of
             // them went in, and the document is as it was.
};

// A text that several people can edit at the same time, live or offline.
//
//   ropewalk::Document ann("ann");
//   ropewalk::Document bob("bob");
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
                                      std::string_view author);

  // Two copies must never use the same author name.
  explicit Document(std::string_view author);
  Document(const Document&) = delete;
  Document& operator=(const Document&) = delete;
  Document(Document&&) noexcept;
  Document& operator=(Document&&) noexcept;
  ~Document();

  // Both return false, and change nothing, if that is not possible: outside the
  // text, not UTF-8, or more than two billion edits in all.
  bool Insert(int at, std::string_view text);
  bool Erase(int at, int count);

  std::string text() const;
  int size() const;

  // To share, send `ChangesSince` the other copy's `seen`, in any way that
  // carries bytes, and let it `Merge` them.
  Seen seen() const;
  std::vector<Change> ChangesSince(const Seen& seen = {}) const;
  MergeResult Merge(std::span<const Change> changes);

  // Returns the text plus its whole history.
  std::string Save() const;

 private:
  class Impl;

  std::unique_ptr<Impl> impl_;
};

}  // namespace ropewalk

#endif  // ROPEWALK_DOCUMENT_H_
