// Runs the same editing through Ropewalk and other libraries, and prints a table of how long each took.
//   python tests/get_test_data.py
//   cd compare
//   cargo run --release
mod others;
mod ropewalk;

use std::time::Instant;

pub trait Library: Sized {
    const NAME: &'static str;
    fn new(number: u32) -> Self;
    fn insert(&mut self, at: usize, text: &str);
    fn erase(&mut self, at: usize, count: usize);
    fn text(&self) -> String;
    fn news_for(&mut self, other: &mut Self) -> Vec<u8>; // what the other copy doesn't have yet
    fn merge(&mut self, news: &[u8]);
    fn save(&mut self) -> Vec<u8>;
    fn open(saved: &[u8]) -> Self;
}

pub struct KeyPress {
    at: usize,
    letter: Option<char>, // or None for deleting one
}

const TESTS: [&str; 6] = [
    "Typing a whole research paper, 259,778 edits",
    "Opening that paper again",
    "Size of the saved paper",
    "Two people typing at once, per letter sent",
    "8 people who share every 50 edits, per merge",
    "Merging all of those 50,000 edits into an empty copy",
];

fn milliseconds(run: impl FnOnce()) -> f64 {
    let start = Instant::now();
    run();
    start.elapsed().as_secs_f64() * 1000.0
}

// The middle of a few tries, so one hiccup doesn't count.
fn usual(tries: usize, mut run: impl FnMut() -> f64) -> f64 {
    let mut times: Vec<f64> = (0..tries).map(|_| run()).collect();
    times.sort_by(f64::total_cmp);
    times[tries / 2]
}

fn write_paper<L: Library>(keys: &[KeyPress]) -> L {
    let mut paper = L::new(1);
    for key in keys {
        match key.letter {
            Some(letter) => paper.insert(key.at, letter.encode_utf8(&mut [0; 4])),
            None => paper.erase(key.at, 1),
        }
    }
    paper
}

fn two_typing<L: Library>(letters: usize) -> f64 {
    let (mut ann, mut bob) = (L::new(1), L::new(2));
    ann.insert(0, "[]");
    let start = ann.news_for(&mut bob);
    bob.merge(&start);
    let time = milliseconds(|| {
        for i in 0..letters / 2 {
            ann.insert(1 + i, "a");
            bob.insert(1 + 2 * i, "b");
            let (from_ann, from_bob) = (ann.news_for(&mut bob), bob.news_for(&mut ann));
            bob.merge(&from_ann);
            ann.merge(&from_bob);
        }
    });
    assert!(ann.text() == bob.text() && ann.text().len() == letters + 2);
    time / letters as f64
}

struct Random(u64);

impl Random {
    fn below(&mut self, limit: usize) -> usize {
        self.0 = self
            .0
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        (self.0 >> 33) as usize % limit
    }
}

struct Person<L> {
    document: L,
    letters: usize,
    at: usize,
    left: usize, // of this burst of typing or deleting
    typing: bool,
}

// People typing in short bursts. Now and then, one of them gets what another one has.
// Returns the time per merge, and a copy that has everything.
fn rarely_sharing<L: Library>(people: u32, edits: usize, share_every: usize) -> (f64, L) {
    let mut random = Random(5);
    let new = |number| Person {
        document: L::new(number),
        letters: 0,
        at: 0,
        left: 0,
        typing: true,
    };
    let mut group: Vec<Person<L>> = (1..=people).map(new).collect();
    let (mut merging, mut merges) = (0.0, 0);
    for _ in 0..edits {
        let who = random.below(group.len());
        if random.below(share_every) == 0 {
            let from = (who + 1 + random.below(group.len() - 1)) % group.len();
            let [person, other] = group.get_disjoint_mut([who, from]).unwrap();
            let news = other.document.news_for(&mut person.document);
            merging += milliseconds(|| person.document.merge(&news));
            merges += 1;
            person.letters = person.document.text().len();
            person.left = 0;
        }
        let person = &mut group[who];
        if person.left == 0 {
            person.at = random.below(person.letters + 1);
            person.left = 1 + random.below(20);
            person.typing = random.below(5) != 0 || person.at < person.left;
        }
        person.left -= 1;
        if person.typing {
            person.document.insert(person.at, "x");
            person.at += 1;
            person.letters += 1;
        } else {
            person.at -= 1;
            person.document.erase(person.at, 1);
            person.letters -= 1;
        }
    }

    let mut everything = L::new(people + 1);
    for person in &mut group {
        let news = person.document.news_for(&mut everything);
        everything.merge(&news);
    }
    for person in &mut group {
        let news = everything.news_for(&mut person.document);
        person.document.merge(&news);
        assert!(
            person.document.text() == everything.text(),
            "{} copies differ",
            L::NAME
        );
    }
    (merging / merges as f64, everything)
}

fn measure<L: Library>(keys: &[KeyPress], expected: &str) -> [String; TESTS.len()] {
    let typing = usual(3, || milliseconds(|| drop(write_paper::<L>(keys))));
    let mut paper: L = write_paper(keys);
    assert!(paper.text() == expected, "{} has the wrong text", L::NAME);
    let saved = paper.save();
    let opening = usual(5, || {
        milliseconds(|| assert!(L::open(&saved).text() == expected))
    });

    let live = two_typing::<L>(10_000);
    let (merging, mut everything) = rarely_sharing::<L>(8, 50_000, 50);
    let history = everything.news_for(&mut L::new(100));
    let at_once = usual(5, || {
        let mut empty = L::new(101);
        let time = milliseconds(|| empty.merge(&history));
        assert!(empty.text() == everything.text());
        time
    });
    [
        format!("{typing:.0} ms"),
        format!("{opening:.1} ms"),
        format!("{:.0} KB", saved.len() as f64 / 1000.0),
        format!("{live:.4} ms"),
        format!("{merging:.2} ms"),
        format!("{at_once:.0} ms"),
    ]
}

fn main() {
    let path = concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../tests/data/automerge-paper.rope"
    );
    let saved = std::fs::read(path).expect("run python tests/get_test_data.py first");
    let paper = ropewalk::Ropewalk::open(&saved);
    let (keys, text) = (ropewalk::key_presses(&paper), paper.text());

    // An idle computer needs a moment to get up to speed. That should not count against whoever goes first.
    let start = Instant::now();
    while start.elapsed().as_secs() < 3 {
        drop(write_paper::<ropewalk::Ropewalk>(&keys));
    }

    macro_rules! table {
        ($($library:ty),*) => {{
            let columns = [$((<$library>::NAME, measure::<$library>(&keys, &text))),*];
            println!("| | {} |", columns.each_ref().map(|(name, _)| *name).join(" | "));
            println!("|---|{}", "---|".repeat(columns.len()));
            for (row, test) in TESTS.iter().enumerate() {
                println!("| {test} | {} |", columns.each_ref().map(|(_, times)| times[row].as_str()).join(" | "));
            }
        }};
    }
    table!(
        ropewalk::Ropewalk,
        others::DiamondTypes,
        others::Loro,
        others::Yrs,
        others::Automerge
    );
}
