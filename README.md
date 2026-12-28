# Ropewalk

Lets several people edit the same text at once, even offline, and always end up with the same result.
It is a small C++20 library with no dependencies.

```cpp
#include "ropewalk/document.h"

ropewalk::Document ann("ann");
ropewalk::Document bob("bob");

ann.Insert(0, "Helo");
bob.Merge(ann.ChangesSince(bob.seen()));

ann.Insert(3, "l");  // Both edit at the same time.
bob.Insert(4, "!");

bob.Merge(ann.ChangesSince(bob.seen()));
ann.Merge(bob.ChangesSince(ann.seen()));
// Both now have "Hello!".
```

`Pack` and `Unpack` turn changes into bytes to send. `Save` and `Open` do the same for a whole document.
How the bytes get from one person to the other is up to you.

## How it works

It uses the Eg-walker algorithm from [Collaborative Text Editing with Eg-walker](https://arxiv.org/abs/2409.14252)
by Joseph Gentle and Martin Kleppmann. Each edit is stored just as it was made: a position and some letters.
Extra work is only needed where edits overlap. The library then replays that stretch and works out which letters
each person meant. It remembers that work for the next merge, and forgets it once everyone has caught up.

| File in `ropewalk/` | What it does |
|---|---|
| `document` | the public functions, and deciding which edits need the extra work |
| `change` | what people send each other, and turning it into bytes and back |
| `walker` | the algorithm: replaying edits that overlap |
| `pieces` | the letters around an overlap, including deleted ones |
| `history` | every edit ever made, and who had seen what |
| `text` | the text itself |
| `utf8` | counting and checking letters |
| `checksum` | noticing damaged bytes |

The code follows the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html). It throws no
exceptions of its own: functions that can fail say so in what they return.

## Bad edits

Everything that gets sent or saved carries a checksum, so `Unpack` and `Open` notice if it was damaged on the way.

`Merge` then checks that every change is possible. If one is not, like deleting past the end of the text, it
returns `MergeResult::kRefused` and leaves the document exactly as it was. Everyone refuses the same edits, so
their copies still end up the same.

## Limits

- Plain text only. There is no undo, and no markers for cursors or comments.
- The full history is kept forever.
- Every copy needs its own name. Two copies with the same name will break each other. Nothing stops somebody from
  using another person's name, so check who sent a change before merging it.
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
editing by groups who share often or rarely, and thousands of impossible or damaged edits.

## Speed

The same edits, run through Ropewalk and four well-known libraries written in Rust:

| | Ropewalk | diamond-types | Loro | Yrs (Yjs) | Automerge |
|---|---|---|---|---|---|
| Typing a whole research paper, 259,778 edits | 18 ms | 6 ms | 58 ms | 4,605 ms | 1,978 ms |
| Opening that paper again | 5.2 ms | 1.9 ms | 0.3 ms | 3.9 ms | 128.7 ms |
| Size of the saved paper | 379 KB | 106 KB | 249 KB | 223 KB | 129 KB |
| Two people typing at once, per letter sent | 0.0021 ms | 0.0257 ms | 0.0200 ms | 0.0040 ms | 1.1794 ms |
| 8 people who share every 50 edits, per merge | 0.18 ms | 4.55 ms | 10.41 ms | 0.11 ms | 6.83 ms |
| Merging all of those 50,000 edits into an empty copy | 15 ms | 11 ms | 38 ms | 4 ms | 82 ms |

- Measured on one Windows PC with diamond-types (commit 89ae3a0), Loro 1.21.3, Yrs 0.28.2 and Automerge 0.13.0.
- Every key press is its own edit, the way an editor would do it.
- Loro, Yrs and Automerge do more than plain text, such as lists, maps and rich text.
- The files don't all hold the same. Yrs forgets deleted letters, and the others pack their files smaller.

To run it yourself, you need Rust and the test data from above:

```
cd compare
cargo run --release
```

`speed`, which is built together with the tests, times Ropewalk alone. Run it from this folder. It also merges a
real Git history with many authors, 348,819 edits, which took 42 ms with g++ 16.2.

## License

[MIT](LICENSE)
