# Ropewalk

Lets several people edit the same text at once, even offline, and always end up with the same result.
It is a small C++20 library with no dependencies.

```cpp
#include "ropewalk/document.h"

ropewalk::Document ann;
ropewalk::Document bob;

ann.Insert(0, "Helo");
bob.Merge(ann.ChangesSince(bob.seen()));

ann.Insert(3, "l");  // Both edit at the same time.
bob.Insert(4, "!");

bob.Merge(ann.ChangesSince(bob.seen()));
ann.Merge(bob.ChangesSince(ann.seen()));
// Both now have "Hello!".
```

`Pack` and `Unpack` turn changes into bytes to send. `Save` and `Open` do the same for a whole document.
How the bytes get from one person to the other is up to you. They can arrive in any order, and more than once.

## Add it to your project

With CMake 3.21 or newer:

```cmake
include(FetchContent)
FetchContent_Declare(ropewalk
  GIT_REPOSITORY https://github.com/EricDooo/ropewalker.git
  GIT_TAG v0.2.0)
FetchContent_MakeAvailable(ropewalk)

target_link_libraries(your_program PRIVATE ropewalk)
```

It needs a compiler that knows C++20, such as a recent GCC, Clang or Visual Studio 2022.

## Bold, links and other formats

```cpp
ann.Format(0, 5, "bold");
ann.Format(0, 6, "link", "https://example.com", ropewalk::Edge::kStays);

for (const auto& [text, formats] : ann.formatted()) {
  // First "Hello" with bold and link, then "!" with only the link.
}
```

- The names and values are up to you, and an empty value takes a format off.
- What somebody types right after a format gets it too, unless you say `kStays`.
- For a heading or a bullet, give the format to the line break at the end of that line, with `kStays`.
- If two people pick a different value for the same letters, everyone ends up with the same one.

## What else it does

- **Undo:** `Undo` and `Redo` only touch your own edits. What others typed in between stays.
- **Cursors:** `CursorAt` remembers a place in the text, and `Find` says where it is now, however much was typed
  around it. `PackCursor` turns it into bytes, so others can see where you are.
- **Forgetting:** the history grows forever, unless you call `Forget` with what every other copy has seen. It then
  drops the part that nobody needs any more.

## How it works

It uses the Eg-walker algorithm from [Collaborative Text Editing with Eg-walker](https://arxiv.org/abs/2409.14252)
by Joseph Gentle and Martin Kleppmann. Each edit is stored just as it was made: a position and some letters.
Extra work is only needed where edits overlap. The library then replays that stretch and works out which letters
each person meant. It remembers that work for the next merge, and forgets it once everyone has caught up.

Your program only needs the first three. The files in `internal/` can change at any time.

| File in `ropewalk/` | What it does |
|---|---|
| `document` | the public functions |
| `change` | what people send each other, and turning it into bytes and back |
| `format` | what formatted text looks like |
| `internal/tags` | keeping formats in the text, as hidden tags like `<b>` and `</b>` |
| `internal/merger` | taking in changes, and deciding which ones need the extra work |
| `internal/walker` | the algorithm: replaying edits that overlap |
| `internal/pieces` | the letters around an overlap, including deleted ones |
| `internal/history` | every edit, and who had seen what |
| `internal/undo` | undoing your own edits while others keep typing |
| `internal/text` | the text itself |
| `internal/utf8` | counting and checking letters |
| `internal/bytes` | writing and reading numbers and texts |
| `internal/squeeze` | making those bytes smaller |
| `internal/checksum` | noticing damaged bytes |

## Bad edits

Everything that gets sent or saved carries a checksum, so `Unpack` and `Open` notice if it was damaged on the way.

`Merge` then checks that every change is possible. If one is not, like deleting past the end of the text, it
returns `MergeResult::kRefused` and leaves the document exactly as it was. Everyone refuses the same edits, so
their copies still end up the same.

A change that builds on one that has not arrived yet is not a bad edit. `Merge` keeps it, returns
`MergeResult::kWaiting`, and puts it in by itself once the missing one is there.

`Merge` also refuses a change that has the same author and number as an earlier one, but says something else. That
means two copies are using the same name.

## Limits

- Until version 1.0, the format of saved files and sent changes can still change. Then a new version can't open old
  files, and everyone who edits together needs the same version.
- A document holds one text with formats. There are no lists, maps or pictures.
- Version 0.1.0 doesn't know formats, and shows their hidden tags as odd letters.
- The letters U+FDD0 to U+FDD4 can't be typed, because the tags are made of them. Unicode sets them aside for this.
- What you can undo, and changes that are still waiting, are not in the saved file.
- Every open copy needs its own name. `Document` and `Open` make one up, unless you give one yourself. Then make
  sure that no two copies ever use the same one. They would end up different, and `Merge` can't always notice.
- Nothing stops somebody from using another person's name, so check who sent a change before merging it.
- After `Forget`, a copy that you left out may not be able to catch up. It then has to open a saved file.
- `Open` does not check that a saved text and its history belong together. If you don't trust a file, merge its
  `ChangesSince()` into a new document instead.

## Build and test

```
python tests/get_test_data.py
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

The tests check 1,000 small documents with known answers, seven recorded ones (up to 947,337 edits), random
editing and formatting by groups who share often or rarely, and thousands of impossible or damaged edits. GitHub runs
them after every push on Linux, Windows and macOS, once more with memory checks, and puts new times on the
[benchmarks page](https://github.com/EricDooo/ropewalker/blob/benchmarks/README.md).

## Speed

The same edits, run through Ropewalk and four well-known libraries written in Rust:

| | Ropewalk | diamond-types | Loro | Yrs (Yjs) | Automerge |
|---|---|---|---|---|---|
| Typing a whole research paper, 259,778 edits | 20 ms | 5 ms | 53 ms | 4,227 ms | 1,765 ms |
| Opening that paper again | 4.4 ms | 1.3 ms | 0.2 ms | 3.3 ms | 109.4 ms |
| Size of the saved paper | 80 KB | 106 KB | 249 KB | 223 KB | 129 KB |
| Two people typing at once, per letter sent | 0.0025 ms | 0.0227 ms | 0.0168 ms | 0.0036 ms | 1.0303 ms |
| 8 people who share every 50 edits, per merge | 0.17 ms | 3.95 ms | 8.47 ms | 0.07 ms | 5.88 ms |
| Merging all of those 50,000 edits into an empty copy | 13 ms | 10 ms | 28 ms | 3 ms | 57 ms |

- Measured on one Windows PC with diamond-types (commit 89ae3a0), Loro 1.21.3, Yrs 0.28.2 and Automerge 0.13.0.
- Every key press is its own edit, the way an editor would do it.
- Loro, Yrs and Automerge do more than text, such as lists and maps.
- The files don't all hold the same. Yrs forgets deleted letters.

To run it yourself, you need Rust and the test data from above:

```
cd compare
cargo run --release
```

`speed`, which is built together with the tests, times Ropewalk alone. Run it from this folder. It also merges a
real Git history with many authors, 348,819 edits, which took 27 ms with g++ 16.2.

## License

[MIT](LICENSE)
