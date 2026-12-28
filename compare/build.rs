// Builds Ropewalk itself, so the same program can measure it and the others.
fn main() {
    let sources = ["../ropewalk", "../ropewalk/internal"]
        .into_iter()
        .flat_map(|folder| std::fs::read_dir(folder).unwrap())
        .map(|file| file.unwrap().path());
    cc::Build::new()
        .cpp(true)
        .std("c++20")
        .flag_if_supported("/utf-8")
        .define("NDEBUG", None)
        .include("..")
        .files(sources.filter(|path| path.extension().is_some_and(|end| end == "cc")))
        .file("src/bridge.cc")
        .compile("ropewalk");
    println!("cargo:rerun-if-changed=../ropewalk");
    println!("cargo:rerun-if-changed=src/bridge.cc");
}
