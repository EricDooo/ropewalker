# Benchmarks

GitHub measures these after every push to `main`. Its computers are shared, and not always the same kind,
so times go up and down a little from run to run. Compare the columns of one table rather than two runs.

## Latest: [c05477d](https://github.com/EricDooo/ropewalker/commit/c05477d96ff8d81a5339f9d06ace3ff77aa5eb0a), 2026-12-28

| | Ropewalk | diamond-types | Loro | Yrs (Yjs) | Automerge |
|---|---|---|---|---|---|
| Typing a whole research paper, 259,778 edits | 12 ms | 4 ms | 59 ms | 4288 ms | 1683 ms |
| Opening that paper again | 3.0 ms | 1.5 ms | 0.2 ms | 3.3 ms | 109.7 ms |
| Size of the saved paper | 80 KB | 106 KB | 249 KB | 223 KB | 129 KB |
| Two people typing at once, per letter sent | 0.0015 ms | 0.0245 ms | 0.0142 ms | 0.0041 ms | 0.9826 ms |
| 8 people who share every 50 edits, per merge | 0.19 ms | 4.74 ms | 8.41 ms | 0.08 ms | 5.89 ms |
| Merging all of those 50,000 edits into an empty copy | 13 ms | 12 ms | 29 ms | 3 ms | 56 ms |

Measured on AMD EPYC 9V45 96-Core Processor. The [README](https://github.com/EricDooo/ropewalker#speed) says what the tests do.

Ropewalk alone:

```
typing a paper, 259778 edits: 23.5 ms
opening that paper: 5.8 ms, 79 KB saved
merging all of ff, 26078 edits: 3.9 ms
merging all of git-makefile, 348819 edits: 30.2 ms
merging all of node_nodecc, 947337 edits: 29.1 ms
2 people sharing every 5 edits: 0.003 ms per merge, slowest 0.0 ms
4 people sharing every 50 edits: 0.098 ms per merge, slowest 2.2 ms
8 people sharing every 50 edits: 0.188 ms per merge, slowest 4.9 ms
16 people sharing every 200 edits: 0.726 ms per merge, slowest 5.2 ms
```

## Ropewalk in every run

| Day | Commit | Typing a whole research paper, 259,778 edits | Opening that paper again | Size of the saved paper | Two people typing at once, per letter sent | 8 people who share every 50 edits, per merge | Merging all of those 50,000 edits into an empty copy | Processor |
|---|---|---|---|---|---|---|---|---|
| 2026-12-28 | [c05477d](https://github.com/EricDooo/ropewalker/commit/c05477d96ff8d81a5339f9d06ace3ff77aa5eb0a) | 12 ms | 3.0 ms | 80 KB | 0.0015 ms | 0.19 ms | 13 ms | AMD EPYC 9V45 96-Core Processor |
