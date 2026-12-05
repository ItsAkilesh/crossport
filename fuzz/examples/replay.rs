// File: fuzz/examples/replay.rs
// Purpose: Runs one fuzz target on one saved input and reports how long it took, to reproduce a CI finding without a fuzzer
// Author: Akilesh
// Date: 2026-12-04
//
// Usage: cargo run --release --example replay -- translate_exe path/to/crash-file

use std::time::Instant;

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let [target, path] = args.as_slice() else {
        eprintln!("usage: replay <target> <input file>");
        std::process::exit(2);
    };
    let data = std::fs::read(path).expect("the input file can be read");
    let run: fn(&[u8]) = match target.as_str() {
        "translate_exe" => crossport_fuzz::translate_exe,
        "translate_lib" => crossport_fuzz::translate_lib,
        "analyze_elf" => crossport_fuzz::analyze_elf,
        _ => {
            eprintln!("unknown target {target}");
            std::process::exit(2);
        }
    };
    let start = Instant::now();
    run(&data);
    println!("{target} took {:?} on {} bytes", start.elapsed(), data.len());
}
