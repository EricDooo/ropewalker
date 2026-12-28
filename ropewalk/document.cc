// Licensed under the MIT License. See the LICENSE file.

#include "ropewalk/document.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/format.h"
#include "ropewalk/internal/bytes.h"
#include "ropewalk/internal/checksum.h"
#include "ropewalk/internal/history.h"
#include "ropewalk/internal/merger.h"
#include "ropewalk/internal/squeeze.h"
#include "ropewalk/internal/tags.h"
#include "ropewalk/internal/text.h"
#include "ropewalk/internal/undo.h"
#include "ropewalk/internal/utf8.h"

namespace ropewalk {

using internal::Forgotten;
using internal::Merger;
using internal::OwnEdit;
using internal::Reader;
using internal::Stretch;
using internal::Tags;
using internal::Text;
using internal::TextEdit;
using internal::UndoStack;

namespace {

// Returns a name with so many possibilities that nobody else will get the same.
std::string MakeUpName() {
  constexpr std::string_view kLetters = "abcdefghijkmnpqrstuvwxyz23456789";
  std::random_device device;
  std::uniform_int_distribution<int> pick(
      0, static_cast<int>(kLetters.size()) - 1);
  std::string name;
  for (int i = 0; i < 12; ++i) {
    name.push_back(kLetters[pick(device)]);
  }
  return name;
}

// Returns whether people can put this into a document.
bool IsAllowed(std::string_view text) {
  return internal::IsUtf8(text) && !internal::HasTagLetters(text);
}

void PutForgotten(const Forgotten& forgotten, std::string& out) {
  internal::PutNumber(static_cast<uint32_t>(forgotten.edits.size()), out);
  for (const auto& [name, edits] : forgotten.edits) {
    internal::PutText(name, out);
    internal::PutNumber(static_cast<uint32_t>(edits), out);
  }
  internal::PutNumber(static_cast<uint32_t>(forgotten.latest.size()), out);
  for (const EditId& edit : forgotten.latest) {
    internal::PutText(edit.author, out);
    internal::PutNumber(static_cast<uint32_t>(edit.seq), out);
  }
}

// Fails if it makes no sense.
Forgotten ReadForgotten(Reader& in) {
  Forgotten forgotten;
  int64_t total = 0;
  for (int left = in.Number(); left > 0 && in.ok(); --left) {
    const std::string name(in.Text());
    const int edits = in.Number();
    total += edits;
    if (edits == 0 || total > internal::kMostEvents ||
        !forgotten.edits.emplace(name, edits).second) {
      in.Fail();
    }
  }
  for (int left = in.Number(); left > 0 && in.ok(); --left) {
    const std::string name(in.Text());
    const EditId edit = {name, in.Number()};
    const auto place = forgotten.edits.find(name);
    if (place == forgotten.edits.end() || edit.seq >= place->second) {
      in.Fail();
    }
    forgotten.latest.push_back(edit);
  }
  if (forgotten.latest.empty() != forgotten.edits.empty()) {
    in.Fail();
  }
  return forgotten;
}

}  // namespace

class Document::Impl {
 public:
  explicit Impl(std::string_view author)
      : merger_(author.empty() ? MakeUpName() : std::string(author)) {}

  bool Insert(int at, std::string_view text);
  bool Erase(int at, int count);
  bool Format(int at, int count, std::string_view name, std::string_view value,
              Edge edge);

  // Takes a step back on one stack, and adds the way back to the other.
  bool TakeBack(UndoStack& from, UndoStack& to);

  MergeResult Merge(std::span<const Change> changes);

  // Fills an empty document. Returns false if something is wrong.
  bool Load(Reader& in);
  void Save(std::string& out) const;

  Merger& merger() { return merger_; }
  const Merger& merger() const { return merger_; }
  const Tags& tags() const { return tags_; }
  int size() const { return text_.size() - tags_.hidden(); }
  std::string PlainText() const;
  std::vector<FormattedText> Formatted() const;
  UndoStack& undo() { return undo_; }
  UndoStack& redo() { return redo_; }

 private:
  // Change the text and the history. `place` counts hidden letters too. Return
  // false if that is not possible.
  bool PutIn(int place, std::string_view text);
  bool TakeOut(int place, int count);

  // Does as much of a step as there is room for, and returns how to undo it.
  UndoStack::Step Do(const UndoStack::Step& step);

  // Does a new step, and remembers how to undo it. Returns false if there is no
  // room for all of it.
  bool DoNew(const UndoStack::Step& step);

  // Has to be called at the end of everything that can change tags.
  void UpdateTags();

  // Merges the changes that are not early, and adds the others to `early`.
  // Returns false if any of them is impossible. Then nothing has changed.
  bool MergeNow(std::span<const Change> changes, std::vector<Change>& early);

  // Merges every waiting change that is not early any more.
  void MergeWaiting();

  Merger merger_;
  Text text_;  // With the hidden letters.
  Tags tags_;
  UndoStack undo_;
  UndoStack redo_;
  std::map<EditId, Change> waiting_;  // By their first edit.
};

bool Document::Impl::PutIn(int place, std::string_view text) {
  const int64_t letters = internal::CountLetters(text);
  if (!merger_.history().HasRoom(letters, text.size()) ||
      !text_.Insert(place, text)) {
    return false;
  }
  if (letters > 0) {
    tags_.Note(place, 0, text);
    merger_.AddOwn(Kind::kInsert, place, static_cast<int>(letters), text);
  }
  return true;
}

bool Document::Impl::TakeOut(int place, int count) {
  if (!merger_.history().HasRoom(count, 0) || !text_.Erase(place, count)) {
    return false;
  }
  if (count > 0) {
    tags_.Note(place, count, {});
    merger_.AddOwn(Kind::kDelete, place, count, {});
  }
  return true;
}

UndoStack::Step Document::Impl::Do(const UndoStack::Step& step) {
  UndoStack::Step way_back;
  for (const auto& [at, erased, inserted] : step) {
    const int before = text_.size();
    std::string removed = text_.Part(at, erased);
    if (!(erased > 0 ? TakeOut(at, erased) : PutIn(at, inserted))) {
      break;
    }
    way_back.push_back({.at = at,
                        .erased = std::max(text_.size() - before, 0),
                        .inserted = std::move(removed)});
  }
  std::ranges::reverse(way_back);
  UpdateTags();
  return way_back;
}

bool Document::Impl::DoNew(const UndoStack::Step& step) {
  int64_t letters = 0;
  size_t bytes = 0;
  for (const OwnEdit& edit : step) {
    letters += edit.erased + internal::CountLetters(edit.inserted);
    bytes += edit.inserted.size();
  }
  if (!merger_.history().HasRoom(letters, bytes)) {
    return false;
  }
  if (step.empty()) {
    return true;
  }
  UndoStack::Step way_back = Do(step);
  if (way_back.size() == 1) {
    undo_.Add(std::move(way_back.front()));
  } else {
    undo_.AddStep(std::move(way_back));
  }
  redo_.Clear();
  return true;
}

void Document::Impl::UpdateTags() {
  if (tags_.is_outdated()) {
    tags_.Read(text_.ToString());
  }
}

bool Document::Impl::Insert(int at, std::string_view text) {
  if (at < 0 || at > size() || !IsAllowed(text)) {
    return false;
  }
  const int place = tags_.PlaceToType(at);
  const int before = text_.size();
  if (!PutIn(place, text)) {
    return false;
  }
  if (!text.empty()) {
    undo_.Add({.at = place, .erased = text_.size() - before, .inserted = {}});
    redo_.Clear();
  }
  return true;
}

bool Document::Impl::Erase(int at, int count) {
  if (at < 0 || count < 0 || at > size() - count) {
    return false;
  }
  if (tags_.hidden() > 0) {
    return count == 0 || DoNew(tags_.Erase(at, count));
  }
  // Without tags, there is only one thing to do.
  std::string erased = text_.Part(at, count);
  if (!TakeOut(at, count)) {
    return false;
  }
  if (count > 0) {
    undo_.Add({.at = at, .erased = 0, .inserted = std::move(erased)});
    redo_.Clear();
  }
  return true;
}

bool Document::Impl::Format(int at, int count, std::string_view name,
                            std::string_view value, Edge edge) {
  const std::string author(merger_.author());
  if (at < 0 || count < 0 || at > size() - count || name.empty() ||
      !IsAllowed(name) || !IsAllowed(value) || !IsAllowed(author)) {
    return false;
  }
  return count == 0 ||
         DoNew(tags_.Add({.id = {merger_.history().size(), author},
                          .at = at,
                          .count = count,
                          .name = name,
                          .value = value,
                          .edge = edge}));
}

std::string Document::Impl::PlainText() const {
  if (tags_.hidden() == 0) {
    return text_.ToString();
  }
  std::string text;
  for (const Stretch& stretch : tags_.Stretches(text_.size())) {
    text += text_.Part(stretch.place, stretch.count);
  }
  return text;
}

std::vector<FormattedText> Document::Impl::Formatted() const {
  std::vector<FormattedText> parts;
  for (Stretch& stretch : tags_.Stretches(text_.size())) {
    if (parts.empty() || parts.back().formats != stretch.formats) {
      parts.push_back({.text = {}, .formats = std::move(stretch.formats)});
    }
    parts.back().text += text_.Part(stretch.place, stretch.count);
  }
  return parts;
}

bool Document::Impl::TakeBack(UndoStack& from, UndoStack& to) {
  UndoStack::Step way_back = Do(from.Take());
  if (way_back.empty()) {
    return false;
  }
  to.AddStep(std::move(way_back));
  return true;
}

MergeResult Document::Impl::Merge(std::span<const Change> changes) {
  std::vector<Change> early;
  if (!MergeNow(changes, early)) {
    return MergeResult::kRefused;
  }
  std::vector<EditId> firsts;
  for (const Change& change : early) {
    firsts.push_back(change.first);
    Change& waiting = waiting_.try_emplace(change.first, change).first->second;
    if (waiting.count < change.count) {
      waiting = change;
    }
  }
  MergeWaiting();
  const bool is_waiting = std::ranges::any_of(
      firsts, [this](const EditId& first) { return waiting_.contains(first); });
  return is_waiting ? MergeResult::kWaiting : MergeResult::kMerged;
}

bool Document::Impl::MergeNow(std::span<const Change> changes,
                              std::vector<Change>& early) {
  std::vector<TextEdit> edits;
  if (!merger_.Merge(changes, text_.size(), edits, early)) {
    return false;
  }
  for (const TextEdit& edit : edits) {
    const int before = text_.size();
    if (edit.erased > 0) {
      text_.Erase(edit.at, edit.erased);
    } else {
      text_.Insert(edit.at, edit.inserted);
    }
    tags_.Note(edit.at, edit.erased, edit.inserted);
    undo_.NoteOthers({edit.at, text_.size() - before});
    redo_.NoteOthers({edit.at, text_.size() - before});
  }
  UpdateTags();
  return true;
}

void Document::Impl::MergeWaiting() {
  bool has_news = true;
  while (has_news) {
    has_news = false;
    for (auto place = waiting_.begin(); place != waiting_.end();) {
      if (merger_.IsEarly(place->second)) {
        ++place;
        continue;
      }
      // If it turns out to be impossible, only this one is refused.
      std::vector<Change> early;
      has_news |= MergeNow({&place->second, 1}, early);
      place = waiting_.erase(place);
    }
  }
}

bool Document::Impl::Load(Reader& in) {
  const Forgotten forgotten = ReadForgotten(in);
  const std::optional<std::vector<Change>> changes = Unpack(in.Text());
  if (!in.ok() || !changes || !merger_.Load(forgotten, *changes)) {
    return false;
  }
  const std::string text =
      internal::ReadSqueezed(merger_.history().letters(), in);
  if (!in.ok() || !in.done() || !internal::IsUtf8(text) ||
      !text_.Insert(0, text)) {
    return false;
  }
  tags_.Read(text);
  return true;
}

// The finished text is in there too, so opening a document never has to replay
// its history. Nearly all of it is also in the changes, so it squeezes well.
void Document::Impl::Save(std::string& out) const {
  PutForgotten(merger_.history().forgotten(), out);
  internal::PutText(Pack(merger_.ChangesSince()), out);
  internal::PutSqueezed(text_.ToString(), merger_.history().letters(), out);
}

std::optional<Document> Document::Open(std::string_view saved,
                                       std::string_view author) {
  const std::optional<std::string_view> unsealed = internal::Unseal(saved);
  if (!unsealed) {
    return std::nullopt;
  }
  Reader in(*unsealed);
  Document document(author);
  if (!document.impl_->Load(in)) {
    return std::nullopt;
  }
  return document;
}

Document::Document(std::string_view author)
    : impl_(std::make_unique<Impl>(author)) {}
Document::Document(Document&&) noexcept = default;
Document& Document::operator=(Document&&) noexcept = default;
Document::~Document() = default;

bool Document::Insert(int at, std::string_view text) {
  return impl_->Insert(at, text);
}

bool Document::Erase(int at, int count) { return impl_->Erase(at, count); }

bool Document::Undo() { return impl_->TakeBack(impl_->undo(), impl_->redo()); }

bool Document::Redo() { return impl_->TakeBack(impl_->redo(), impl_->undo()); }

void Document::EndUndoStep() { impl_->undo().EndStep(); }

bool Document::Format(int at, int count, std::string_view name,
                      std::string_view value, Edge edge) {
  return impl_->Format(at, count, name, value, edge);
}

std::string Document::text() const { return impl_->PlainText(); }

std::vector<FormattedText> Document::formatted() const {
  return impl_->Formatted();
}

int Document::size() const { return impl_->size(); }

std::string Document::author() const {
  return std::string(impl_->merger().author());
}

Seen Document::seen() const { return impl_->merger().seen(); }

std::vector<Change> Document::ChangesSince(const Seen& seen) const {
  return impl_->merger().ChangesSince(seen);
}

MergeResult Document::Merge(std::span<const Change> changes) {
  return impl_->Merge(changes);
}

Cursor Document::CursorAt(int at) const {
  const internal::History& history = impl_->merger().history();
  return {.parents = history.IdsOf(history.heads()),
          .at = impl_->tags().PlaceAfterLetterBefore(at)};
}

std::optional<int> Document::Find(const Cursor& cursor) {
  const Tags& tags = impl_->tags();
  const std::optional<int> place =
      impl_->merger().Find(cursor, size() + tags.hidden());
  return place ? std::optional(tags.PositionOf(*place)) : std::nullopt;
}

void Document::Forget(const std::vector<Seen>& others) {
  impl_->merger().Forget(others);
}

bool Document::Remembers(const Seen& seen) const {
  const Seen forgotten = impl_->merger().history().forgotten().edits;
  return std::ranges::all_of(forgotten, [&seen](const auto& author) {
    const auto place = seen.find(author.first);
    return place != seen.end() && place->second >= author.second;
  });
}

std::string Document::Save() const {
  std::string out;
  impl_->Save(out);
  return internal::Seal(std::move(out));
}

}  // namespace ropewalk
