"""Downloads recorded editing histories by Joseph Gentle and saves them in this library's format.

    python tests/get_test_data.py

Writes to tests/data. The recordings come from:
  https://github.com/josephg/eg-walker-reference  (BSD-2-Clause)
  https://github.com/josephg/editing-traces
"""
import collections
import gzip
import json
import pathlib
import time
import urllib.error
import urllib.request
import zlib

REFERENCE = "https://raw.githubusercontent.com/josephg/eg-walker-reference/HEAD/testdata/"
TRACES = "https://raw.githubusercontent.com/josephg/editing-traces/HEAD/sequential_traces/"
DATA = pathlib.Path(__file__).parent / "data"

INSERT, DELETE = 0, 1


def number(n):
    out = bytearray()
    while n >= 0x80:
        out.append(n & 0x7F | 0x80)
        n >>= 7
    out.append(n)
    return bytes(out)


def text(s):
    data = s.encode()
    return number(len(data)) + data


def difference(start, end):
    return number((end - start) * 2 if end >= start else (start - end) * 2 - 1)


def column(data):
    """The library squeezes these, but it also reads them as they are."""
    return number(len(data) * 2) + bytes(data)


def sealed(data):
    return data + zlib.crc32(data).to_bytes(4, "little")


class Saved:
    """Builds a saved document. See ropewalk/change.cc for the format."""

    def __init__(self):
        self.authors, self.next_seq = {}, []
        self.names, self.versions, self.kinds = bytearray(), bytearray(), bytearray()
        self.places, self.counts, self.letters = bytearray(), bytearray(), bytearray()
        self.last_author, self.next_at = None, 0

    def author(self, name):
        """Writes down who it is, and returns their number."""
        if name not in self.authors:
            self.authors[name] = len(self.authors)
            self.next_seq.append(0)
            self.names += text(name)
        self.versions += number(self.authors[name])
        return self.authors[name]

    def add(self, author, seq, parents, kind, at, count, letters):
        head = kind
        if author != self.last_author:
            head += 4
            self.author(author)
        me = self.authors[author]
        if seq != self.next_seq[me]:
            head += 8
            self.versions += difference(self.next_seq[me], seq)
        if parents != [(author, seq - 1)]:
            head += 16
            self.versions += number(len(parents))
            for name, parent in parents:
                other = self.author(name)
                self.versions += difference(self.next_seq[other], parent)
        self.kinds += number(head)
        self.places += difference(self.next_at, at)
        self.counts += number(len(letters.encode()) if kind == INSERT else count)
        if kind == INSERT:
            self.letters += letters.encode()
        self.last_author, self.next_seq[me] = author, seq + count
        self.next_at = at + count if kind == INSERT else at

    def edit(self, author, seq, parents, at, deleted, typed):
        """One [position, letters deleted, letters typed] step. Returns the next seq and parents."""
        for kind, count in (DELETE, deleted), (INSERT, len(typed)):
            if count:
                self.add(author, seq, parents, kind, at, count, typed)
                seq += count
                parents = [(author, seq - 1)]
        return seq, parents

    def bytes(self, final):
        columns = self.names, self.versions, self.kinds, self.places, self.counts, self.letters
        changes = sealed(b"\1" + b"".join(map(column, columns)))
        nothing_forgotten = number(0) + number(0)
        return sealed(nothing_forgotten + number(len(changes)) + changes + column(final.encode()))


def shared_history(history):
    """A history where people overlap. Parents are given as places in one long list of edits."""
    saved, spans = Saved(), []

    def edit_id(place):
        low, high = 0, len(spans) - 1
        while low < high:
            middle = (low + high + 1) // 2
            low, high = (middle, high) if spans[middle][0] <= place else (low, middle - 1)
        start, author, seq = spans[low]
        return author, seq + place - start

    # Some authors worked on two branches at once, so their edits are not listed in order. Those count
    # as a new author for every step, named so that ties at the same spot are still settled the same.
    edits, jumps = collections.Counter(), set()
    for step in history["txns"]:
        if step["seqStart"] != edits[step["agent"]]:
            jumps.add(step["agent"])
        edits[step["agent"]] = step["seqStart"] + step["span"][1] - step["span"][0]

    for step in history["txns"]:
        author, seq = step["agent"], step["seqStart"]
        if author in jumps:
            author, seq = f"{author} {seq:07}", 0
        parents = [edit_id(place) for place in step["parents"]]
        spans.append((step["span"][0], author, seq))
        for at, deleted, typed in step["ops"]:
            seq, parents = saved.edit(author, seq, parents, at, deleted, typed)
    return saved.bytes(history["endContent"])


def one_author(history):
    saved, seq, parents = Saved(), 0, []
    seq, parents = saved.edit("author", seq, parents, 0, 0, history["startContent"])
    for step in history["txns"]:
        for at, deleted, typed in step["patches"]:
            seq, parents = saved.edit("author", seq, parents, at, deleted, typed)
    return saved.bytes(history["endContent"])


def download(url):
    for wait in 2, 5, 15, 0:
        try:
            with urllib.request.urlopen(url, timeout=60) as reply:
                data = reply.read()
            break
        except urllib.error.HTTPError as error:
            if error.code < 500 or not wait:
                raise
            time.sleep(wait)  # GitHub is busy
    return json.loads(gzip.decompress(data) if url.endswith(".gz") else data)


def main():
    DATA.mkdir(exist_ok=True)
    for name in "ff-raw", "git-makefile-raw", "node_nodecc-raw":
        (DATA / f"{name.removesuffix('-raw')}.rope").write_bytes(shared_history(download(REFERENCE + name + ".json")))
    for name in "automerge-paper", "seph-blog1", "rustcode", "sveltecomponent":
        (DATA / f"{name}.rope").write_bytes(one_author(download(TRACES + name + ".json.gz")))
    cases = [shared_history(case) for case in download(REFERENCE + "conformance.json")]
    (DATA / "conformance.bin").write_bytes(b"".join(b"%d\n" % len(case) + case for case in cases))
    for file in sorted(DATA.iterdir()):
        print(f"{file.name}: {file.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
