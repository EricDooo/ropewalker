// Ropewalk, through bridge.cc.
use crate::{KeyPress, Library};
use std::ffi::{c_char, c_void};

enum Document {}
enum Bytes {}

extern "C" {
    fn rope_new(number: i32) -> *mut Document;
    fn rope_open(saved: *const u8, size: usize) -> *mut Document;
    fn rope_free(document: *mut Document);
    fn rope_insert(document: *mut Document, at: i32, text: *const u8, size: usize) -> bool;
    fn rope_erase(document: *mut Document, at: i32, count: i32) -> bool;
    fn rope_text(document: *const Document) -> *mut Bytes;
    fn rope_save(document: *const Document) -> *mut Bytes;
    fn rope_news(from: *const Document, to: *const Document) -> *mut Bytes;
    fn rope_merge(document: *mut Document, news: *const u8, size: usize) -> bool;
    fn rope_key_presses(
        recorded: *const Document,
        press: extern "C" fn(*mut c_void, i32, i32, c_char),
        list: *mut c_void,
    );
    fn bytes_data(bytes: *const Bytes) -> *const u8;
    fn bytes_size(bytes: *const Bytes) -> usize;
    fn bytes_free(bytes: *mut Bytes);
}

fn take(bytes: *mut Bytes) -> Vec<u8> {
    unsafe {
        let copy = std::slice::from_raw_parts(bytes_data(bytes), bytes_size(bytes)).to_vec();
        bytes_free(bytes);
        copy
    }
}

pub struct Ropewalk(*mut Document);

impl Drop for Ropewalk {
    fn drop(&mut self) {
        unsafe { rope_free(self.0) }
    }
}

impl Library for Ropewalk {
    const NAME: &'static str = "Ropewalk";
    fn new(number: u32) -> Self {
        Self(unsafe { rope_new(number as i32) })
    }
    fn insert(&mut self, at: usize, text: &str) {
        assert!(unsafe { rope_insert(self.0, at as i32, text.as_ptr(), text.len()) })
    }
    fn erase(&mut self, at: usize, count: usize) {
        assert!(unsafe { rope_erase(self.0, at as i32, count as i32) })
    }
    fn text(&self) -> String {
        String::from_utf8(take(unsafe { rope_text(self.0) })).unwrap()
    }
    fn news_for(&mut self, other: &mut Self) -> Vec<u8> {
        take(unsafe { rope_news(self.0, other.0) })
    }
    fn merge(&mut self, news: &[u8]) {
        assert!(unsafe { rope_merge(self.0, news.as_ptr(), news.len()) })
    }
    fn save(&mut self) -> Vec<u8> {
        take(unsafe { rope_save(self.0) })
    }
    fn open(saved: &[u8]) -> Self {
        let document = unsafe { rope_open(saved.as_ptr(), saved.len()) };
        assert!(!document.is_null());
        Self(document)
    }
}

pub fn key_presses(recorded: &Ropewalk) -> Vec<KeyPress> {
    extern "C" fn press(list: *mut c_void, at: i32, erased: i32, letter: c_char) {
        let list = unsafe { &mut *(list as *mut Vec<KeyPress>) };
        list.push(KeyPress {
            at: at as usize,
            letter: (erased == 0).then_some(letter as u8 as char),
        });
    }
    let mut list: Vec<KeyPress> = Vec::new();
    unsafe { rope_key_presses(recorded.0, press, &mut list as *mut _ as *mut c_void) };
    list
}
