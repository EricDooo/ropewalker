# Benchmarks

GitHub measures these after every push to `main`. Its computers are shared, and not always the same kind,
so times go up and down a little from run to run. Compare the columns of one table rather than two runs.

## Latest: [32c9242](https://github.com/EricDooo/ropewalker/commit/32c9242206b6722fd4918508c0d80f1df6eccb9e), 2026-12-28

| | Ropewalk | diamond-types | Loro | Yrs (Yjs) | Automerge |
|---|---|---|---|---|---|
| Typing a whole research paper, 259,778 edits | 18 ms | 6 ms | 64 ms | 5503 ms | 2107 ms |
| Opening that paper again | 3.6 ms | 1.7 ms | 0.3 ms | 4.0 ms | 138.8 ms |
| Size of the saved paper | 80 KB | 106 KB | 249 KB | 223 KB | 129 KB |
| Two people typing at once, per letter sent | 0.0018 ms | 0.0317 ms | 0.0172 ms | 0.0044 ms | 1.2965 ms |
| 8 people who share every 50 edits, per merge | 0.20 ms | 5.33 ms | 9.78 ms | 0.09 ms | 7.59 ms |
| Merging all of those 50,000 edits into an empty copy | 14 ms | 13 ms | 34 ms | 4 ms | 61 ms |

Measured on AMD EPYC 9V74 80-Core Processor. The [README](https://github.com/EricDooo/ropewalker#speed) says what the tests do.

Ropewalk alone:

```
typing a paper, 259778 edits: 18.2 ms
opening that paper: 3.6 ms, 80 KB saved
making parts of it bold 1000 times: 404.0 ms, 89 KB saved
reading its 473 parts: 0.89 ms
merging all of ff, 26078 edits: 3.2 ms
merging all of git-makefile, 348819 edits: 33.4 ms
merging all of node_nodecc, 947337 edits: 34.3 ms
2 people sharing every 5 edits: 0.004 ms per merge, slowest 0.0 ms
4 people sharing every 50 edits: 0.092 ms per merge, slowest 2.3 ms
8 people sharing every 50 edits: 0.191 ms per merge, slowest 4.8 ms
16 people sharing every 200 edits: 0.735 ms per merge, slowest 5.5 ms
```

## Ropewalk in every run

| Day | Commit | Typing a whole research paper, 259,778 edits | Opening that paper again | Size of the saved paper | Two people typing at once, per letter sent | 8 people who share every 50 edits, per merge | Merging all of those 50,000 edits into an empty copy | Processor |
|---|---|---|---|---|---|---|---|---|
| 2026-12-28 | [32c9242](https://github.com/EricDooo/ropewalker/commit/32c9242206b6722fd4918508c0d80f1df6eccb9e) | 18 ms | 3.6 ms | 80 KB | 0.0018 ms | 0.20 ms | 14 ms | AMD EPYC 9V74 80-Core Processor |
| 2026-12-28 | [ddfd29d](https://github.com/EricDooo/ropewalker/commit/ddfd29d2e8374c5e21a77666dd44ec8e0ec5a761) | 15 ms | 3.6 ms | 80 KB | 0.0016 ms | 0.23 ms | 16 ms | Intel(R) Xeon(R) 6975P-C |
| 2026-12-28 | [5f9a7d9](https://github.com/EricDooo/ropewalker/commit/5f9a7d9265034ad86ba3aba4577a897408677dbf) | 14 ms | 3.6 ms | 80 KB | 0.0016 ms | 0.23 ms | 16 ms | Intel(R) Xeon(R) 6975P-C |
| 2026-12-28 | [837f73a](https://github.com/EricDooo/ropewalker/commit/837f73aa931f63239e6618a669372b144aaf8d78) | 17 ms | 3.8 ms | 80 KB | 0.0018 ms | 0.20 ms | 14 ms | AMD EPYC 9V74 80-Core Processor |
| 2026-12-28 | [c05477d](https://github.com/EricDooo/ropewalker/commit/c05477d96ff8d81a5339f9d06ace3ff77aa5eb0a) | 12 ms | 3.0 ms | 80 KB | 0.0015 ms | 0.19 ms | 13 ms | AMD EPYC 9V45 96-Core Processor |
