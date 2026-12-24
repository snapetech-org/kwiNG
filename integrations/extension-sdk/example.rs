// SPDX-License-Identifier: MIT
use std::io::{self, Read};
fn main() {
    let mut request = String::new();
    io::stdin().take(32768).read_to_string(&mut request).expect("UTF-8 request");
    if request.is_empty() { std::process::exit(1); }
    println!(r#"{{"version":1,"message":"Review the worktree before making changes.","draft":"git status --short"}}"#);
}
