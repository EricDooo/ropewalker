"""Writes the benchmarks page: the latest results, and one line for every run so far.

    python compare/write_page.py table.txt speed.txt page/README.md

The first file is what `cargo run --release` prints in this folder, the second is what `speed` prints.
"""
import datetime
import os
import pathlib
import platform
import subprocess
import sys

REPOSITORY = "https://github.com/" + os.environ.get("GITHUB_REPOSITORY", "EricDooo/ropewalker")

PAGE = """# Benchmarks

GitHub measures these after every push to `main`. Its computers are shared, and not always the same kind,
so times go up and down a little from run to run. Compare the columns of one table rather than two runs.

## Latest: {commit}, {day}

{table}

Measured on {processor}. The [README]({repository}#speed) says what the tests do.

Ropewalk alone:

```
{speed}
```

## Ropewalk in every run

{runs}
"""


def cells(line):
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def row(values):
    return f"| {' | '.join(values)} |"


def processor():
    info = pathlib.Path("/proc/cpuinfo")
    names = [line for line in info.read_text().splitlines() if line.startswith("model name")] if info.exists() else []
    return names[0].split(":", 1)[1].strip() if names else platform.processor()


def main():
    table, speed, page = map(pathlib.Path, sys.argv[1:])
    table = table.read_text(encoding="utf-8").strip()
    results = [cells(line)[:2] for line in table.splitlines()[2:]]  # Each test, and Ropewalk's time.
    commit = subprocess.run(["git", "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
    commit = f"[{commit[:7]}]({REPOSITORY}/commit/{commit})"
    day = datetime.date.today().isoformat()

    header = [row(["Day", "Commit", *(test for test, _ in results), "Processor"]), "|---" * (len(results) + 3) + "|"]
    runs = [row([day, commit, *(time for _, time in results), processor()])]
    before = page.read_text(encoding="utf-8").splitlines() if page.exists() else []
    if header[0] in before:  # Otherwise the tests have changed, and their times can't share a table.
        runs += [line for line in before[before.index(header[0]) + 2:] if line.startswith("|")]

    page.write_text(
        PAGE.format(
            commit=commit, day=day, table=table, processor=processor(), repository=REPOSITORY,
            speed=speed.read_text(encoding="utf-8").strip(), runs="\n".join(header + runs)),
        encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
