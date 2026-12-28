# Ropewalk

Lets several people edit the same text at once, even offline, and always end up with the same result.
It is a small C++20 library with no dependencies.

```cpp
#include <ropewalk/document.hpp>

ropewalk::Document ann("ann"), bob("bob");

ann.insert(0, "Helo");
bob.merge(ann.changes_since(bob.seen()));

ann.insert(3, "l");  // both edit at the same time
bob.insert(4, "!");

bob.merge(ann.changes_since(bob.seen()));
ann.merge(bob.changes_since(ann.seen()));
// both now have "Hello!"
```

`pack` and `unpack` turn changes into bytes to send. `save` and `open` do the same for a whole document.
How the bytes get from one person to the other is up to you.

## How it works

It uses the Eg-walker algorithm from [Collaborative Text Editing with Eg-walker](https://arxiv.org/abs/2409.14252)
by Joseph Gentle and Martin Kleppmann. Each edit is stored just as it was made: a position and some letters.
Extra work is only needed where edits overlap. The library then replays that stretch and works out which letters
each person meant. It remembers that work for the next merge, and forgets it once everyone has caught up.

| File | What it does |
|---|---|
| `src/document.cpp` | the public functions, and deciding which edits need the extra work |
| `src/walker.cpp` | the algorithm: replaying edits that overlap |
| `src/pieces.cpp` | the letters around an overlap, including deleted ones |
| `src/history.cpp` | every edit ever made, and who had seen what |
| `src/text.cpp` | the text itself |
| `src/pack.cpp` | turning changes into bytes and back |

## Limits

- Plain text only. There is no undo, and no markers for cursors or comments.
- The full history is kept forever.
- It trusts the people it merges with. Changes that make no sense throw an error, and after that the
  document can't be used any more, so go back to a saved copy.
- Every copy needs its own name. Two copies with the same name will break each other.

## Build and test

```
python tests/get_test_data.py
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

The tests check 1,000 small documents with known answers, seven recorded ones (up to 947,337 edits), and random
editing by groups who share often or rarely.

## Speed

| | Time |
|---|---|
| Typing a whole research paper, 259,778 edits | 18 ms |
| Opening that paper again | 3 ms |
| Merging a real Git history with many authors, 348,819 edits | 42 ms |
| One merge between 2 people who share every few edits | 0.003 ms |
| One merge between 8 people who share every 50 edits | 0.13 ms |
| One merge between 16 people who share every 200 edits | 0.5 ms |

Measured on one Windows PC with g++ 16.2 and `-O3`. To try it on yours, build as above and run `ropewalk-speed`
from this folder.

## License

[MIT](LICENSE)
