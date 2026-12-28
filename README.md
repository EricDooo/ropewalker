# Benchmarks

GitHub measures these after every push to `main`. Its computers are shared, and not always the same kind,
so times go up and down a little from run to run. Compare the columns of one table rather than two runs.

## Latest: [837f73a](https://github.com/EricDooo/ropewalker/commit/837f73aa931f63239e6618a669372b144aaf8d78), 2026-12-28

| | Ropewalk | diamond-types | Loro | Yrs (Yjs) | Automerge |
|---|---|---|---|---|---|
| Typing a whole research paper, 259,778 edits | 17 ms | 6 ms | 65 ms | 5506 ms | 2111 ms |
| Opening that paper again | 3.8 ms | 1.7 ms | 0.3 ms | 3.9 ms | 139.5 ms |
| Size of the saved paper | 80 KB | 106 KB | 249 KB | 223 KB | 129 KB |
| Two people typing at once, per letter sent | 0.0018 ms | 0.0318 ms | 0.0171 ms | 0.0044 ms | 1.3573 ms |
| 8 people who share every 50 edits, per merge | 0.20 ms | 5.36 ms | 10.06 ms | 0.10 ms | 7.77 ms |
| Merging all of those 50,000 edits into an empty copy | 14 ms | 13 ms | 35 ms | 3 ms | 62 ms |

Measured on AMD EPYC 9V74 80-Core Processor. The [README](https://github.com/EricDooo/ropewalker#speed) says what the tests do.

Ropewalk alone:

```
typing a paper, 259778 edits: 17.3 ms
opening that paper: 3.6 ms, 80 KB saved
merging all of ff, 26078 edits: 3.1 ms
merging all of git-makefile, 348819 edits: 33.6 ms
merging all of node_nodecc, 947337 edits: 34.0 ms
2 people sharing every 5 edits: 0.004 ms per merge, slowest 0.2 ms
4 people sharing every 50 edits: 0.092 ms per merge, slowest 2.3 ms
8 people sharing every 50 edits: 0.190 ms per merge, slowest 4.8 ms
16 people sharing every 200 edits: 0.738 ms per merge, slowest 5.5 ms
```

## Ropewalk in every run

| Day | Commit | Typing a whole research paper, 259,778 edits | Opening that paper again | Size of the saved paper | Two people typing at once, per letter sent | 8 people who share every 50 edits, per merge | Merging all of those 50,000 edits into an empty copy | Processor |
|---|---|---|---|---|---|---|---|---|
| 2026-12-28 | [837f73a](https://github.com/EricDooo/ropewalker/commit/837f73aa931f63239e6618a669372b144aaf8d78) | 17 ms | 3.8 ms | 80 KB | 0.0018 ms | 0.20 ms | 14 ms | AMD EPYC 9V74 80-Core Processor |
| 2026-12-28 | [c05477d](https://github.com/EricDooo/ropewalker/commit/c05477d96ff8d81a5339f9d06ace3ff77aa5eb0a) | 12 ms | 3.0 ms | 80 KB | 0.0015 ms | 0.19 ms | 13 ms | AMD EPYC 9V45 96-Core Processor |
