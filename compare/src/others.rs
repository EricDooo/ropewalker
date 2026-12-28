// The other libraries, each used the way its own documentation shows.
use crate::Library;
use automerge::{transaction::Transactable, AutoCommit, ObjId, ObjType, ReadDoc, ROOT};
use diamond_types::list::{encoding::EncodeOptions, ListCRDT};
use loro::{ExportMode, LoroDoc, LoroText};
use std::sync::OnceLock;
use yrs::{
    updates::decoder::Decode, Doc, GetString, ReadTxn, StateVector, Text, TextRef, Transact, Update,
};

pub struct DiamondTypes(ListCRDT, String);

impl Library for DiamondTypes {
    const NAME: &'static str = "diamond-types";
    fn new(number: u32) -> Self {
        Self(ListCRDT::new(), number.to_string())
    }
    fn insert(&mut self, at: usize, text: &str) {
        let me = self.0.get_or_create_agent_id(&self.1);
        self.0.insert(me, at, text);
    }
    fn erase(&mut self, at: usize, count: usize) {
        let me = self.0.get_or_create_agent_id(&self.1);
        self.0.delete_without_content(me, at..at + count);
    }
    fn text(&self) -> String {
        self.0.branch.content().to_string()
    }
    fn news_for(&mut self, other: &mut Self) -> Vec<u8> {
        let theirs = other.0.oplog.cg.agent_assignment.summarize_versions();
        let (shared, _) = self.0.oplog.cg.intersect_with_summary(&theirs, &[]);
        self.0
            .oplog
            .encode_from(&EncodeOptions::patch(), shared.as_ref())
    }
    fn merge(&mut self, news: &[u8]) {
        self.0.merge_data_and_ff(news).unwrap();
    }
    fn save(&mut self) -> Vec<u8> {
        self.0.oplog.encode(&EncodeOptions::full())
    }
    fn open(saved: &[u8]) -> Self {
        Self(ListCRDT::load_from(saved).unwrap(), "reader".into())
    }
}

pub struct Loro(LoroDoc, LoroText);

impl Loro {
    fn with(doc: LoroDoc) -> Self {
        let text = doc.get_text("text");
        Self(doc, text)
    }
}

impl Library for Loro {
    const NAME: &'static str = "Loro";
    fn new(number: u32) -> Self {
        let doc = LoroDoc::new();
        doc.set_peer_id(number as u64).unwrap();
        Self::with(doc)
    }
    fn insert(&mut self, at: usize, text: &str) {
        self.1.insert(at, text).unwrap();
    }
    fn erase(&mut self, at: usize, count: usize) {
        self.1.delete(at, count).unwrap();
    }
    fn text(&self) -> String {
        self.1.to_string()
    }
    fn news_for(&mut self, other: &mut Self) -> Vec<u8> {
        self.0
            .export(ExportMode::updates(&other.0.oplog_vv()))
            .unwrap()
    }
    fn merge(&mut self, news: &[u8]) {
        self.0.import(news).unwrap();
    }
    fn save(&mut self) -> Vec<u8> {
        self.0.export(ExportMode::Snapshot).unwrap()
    }
    fn open(saved: &[u8]) -> Self {
        Self::with(LoroDoc::from_snapshot(saved).unwrap())
    }
}

pub struct Yrs(Doc, TextRef);

impl Yrs {
    fn with(doc: Doc) -> Self {
        let text = doc.get_or_insert_text("text");
        Self(doc, text)
    }
}

impl Library for Yrs {
    const NAME: &'static str = "Yrs (Yjs)";
    fn new(number: u32) -> Self {
        Self::with(Doc::with_client_id(number as u64))
    }
    fn insert(&mut self, at: usize, text: &str) {
        self.1.insert(&mut self.0.transact_mut(), at as u32, text);
    }
    fn erase(&mut self, at: usize, count: usize) {
        self.1
            .remove_range(&mut self.0.transact_mut(), at as u32, count as u32);
    }
    fn text(&self) -> String {
        self.1.get_string(&self.0.transact())
    }
    fn news_for(&mut self, other: &mut Self) -> Vec<u8> {
        let theirs = other.0.transact().state_vector();
        self.0.transact().encode_diff_v1(&theirs)
    }
    fn merge(&mut self, news: &[u8]) {
        self.0
            .transact_mut()
            .apply_update(Update::decode_v1(news).unwrap())
            .unwrap();
    }
    fn save(&mut self) -> Vec<u8> {
        self.0.transact().encode_diff_v1(&StateVector::default())
    }
    fn open(saved: &[u8]) -> Self {
        let mut document = Self::with(Doc::new());
        document.merge(saved);
        document
    }
}

pub struct Automerge(AutoCommit, ObjId);

impl Library for Automerge {
    const NAME: &'static str = "Automerge";
    // Everyone has to start from the same document, or they would each have a text of their own.
    // Automerge gives every copy a random name by itself.
    fn new(_: u32) -> Self {
        static START: OnceLock<Vec<u8>> = OnceLock::new();
        let start = START.get_or_init(|| {
            let mut document = AutoCommit::new();
            document.put_object(ROOT, "text", ObjType::Text).unwrap();
            document.save()
        });
        Self::open(start)
    }
    fn insert(&mut self, at: usize, text: &str) {
        self.0.splice_text(&self.1, at, 0, text).unwrap();
    }
    fn erase(&mut self, at: usize, count: usize) {
        self.0.splice_text(&self.1, at, count as isize, "").unwrap();
    }
    fn text(&self) -> String {
        self.0.text(&self.1).unwrap()
    }
    fn news_for(&mut self, other: &mut Self) -> Vec<u8> {
        let news = other.0.get_changes_added(&mut self.0);
        news.iter()
            .flat_map(|change| change.raw_bytes().to_vec())
            .collect()
    }
    fn merge(&mut self, news: &[u8]) {
        self.0.load_incremental(news).unwrap();
    }
    fn save(&mut self) -> Vec<u8> {
        self.0.save()
    }
    fn open(saved: &[u8]) -> Self {
        let document = AutoCommit::load(saved).unwrap();
        let text = document.get(ROOT, "text").unwrap().unwrap().1;
        Self(document, text)
    }
}
