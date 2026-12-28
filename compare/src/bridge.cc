// Licensed under the MIT License. See the LICENSE file.

// Lets the Rust program use Ropewalk. Bytes go back as a std::string that Rust
// has to free. The names follow Rust's rules, since Rust is what calls them.

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ropewalk/change.h"
#include "ropewalk/document.h"

using ropewalk::Change;
using ropewalk::Document;
using ropewalk::Kind;
using ropewalk::MergeResult;

extern "C" {

Document* rope_new(int number) { return new Document(std::to_string(number)); }

// Returns null if it can't be opened.
Document* rope_open(const char* saved, size_t size) {
  std::optional<Document> document = Document::Open({saved, size}, "reader");
  return document ? new Document(std::move(*document)) : nullptr;
}

void rope_free(Document* document) { delete document; }

bool rope_insert(Document* document, int at, const char* text, size_t size) {
  return document->Insert(at, {text, size});
}

bool rope_erase(Document* document, int at, int count) {
  return document->Erase(at, count);
}

std::string* rope_text(const Document* document) {
  return new std::string(document->text());
}

std::string* rope_save(const Document* document) {
  return new std::string(document->Save());
}

std::string* rope_news(const Document* from, const Document* to) {
  return new std::string(ropewalk::Pack(from->ChangesSince(to->seen())));
}

bool rope_merge(Document* document, const char* news, size_t size) {
  const std::optional<std::vector<Change>> changes =
      ropewalk::Unpack({news, size});
  return changes && document->Merge(*changes) == MergeResult::kMerged;
}

const char* bytes_data(const std::string* bytes) { return bytes->data(); }
size_t bytes_size(const std::string* bytes) { return bytes->size(); }
void bytes_free(std::string* bytes) { delete bytes; }

// Goes through a recorded document one key press at a time: where, how many
// letters go, and which one comes.
void rope_key_presses(const Document* recorded,
                      void (*press)(void* list, int at, int erased,
                                    char letter),
                      void* list) {
  for (const Change& change : recorded->ChangesSince()) {
    for (int i = 0; i < change.count; ++i) {
      if (change.kind == Kind::kInsert) {
        press(list, change.at + i, 0, change.text[i]);
      } else {
        press(list, change.kind == Kind::kBackspace ? change.at - i : change.at,
              1, '\0');
      }
    }
  }
}

}  // extern "C"
