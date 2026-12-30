//! Keep Ghostty's bundled Wuffs symbols separate from Slint's Android Skia.
//!
//! The Android activity backend links Skia's Wuffs v0.3 while Ghostty's
//! Kitty graphics feature links Wuffs v0.4. Both export `wuffs_*` names, and
//! lld rejects the duplicate definitions when it links the app shared object.
//! Rename the Ghostty archive's Wuffs symbols and their references before
//! Cargo links it. Other targets keep the upstream archive unchanged.

use std::collections::BTreeSet;
use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

const PREFIX: &str = "kwing_ghostty_";

pub fn namespace_archive(archive: &Path, out_dir: &Path) {
    let nm = tool("LLVM_NM", "llvm-nm");
    let objcopy = tool("LLVM_OBJCOPY", "llvm-objcopy");
    let listing = Command::new(&nm)
        .arg("--defined-only")
        .arg("--format=posix")
        .arg(archive)
        .output()
        .unwrap_or_else(|error| panic!("could not run {}: {error}", nm.display()));
    if !listing.status.success() {
        panic!(
            "{} could not inspect {}: {}",
            nm.display(),
            archive.display(),
            String::from_utf8_lossy(&listing.stderr)
        );
    }

    let listing_text = String::from_utf8_lossy(&listing.stdout);
    let symbols = listing_text
        .lines()
        .filter_map(|line| line.split_whitespace().next())
        .filter(|name| name.starts_with("wuffs_"))
        .map(str::to_owned)
        .collect::<BTreeSet<_>>();
    assert!(
        !symbols.is_empty(),
        "{} contains no Wuffs symbols to namespace",
        archive.display()
    );

    let map = out_dir.join("ghostty-wuffs-symbols.map");
    let mut contents = String::new();
    for name in &symbols {
        contents.push_str(name);
        contents.push(' ');
        contents.push_str(PREFIX);
        contents.push_str(name);
        contents.push('\n');
    }
    fs::write(&map, contents)
        .unwrap_or_else(|error| panic!("could not write {}: {error}", map.display()));

    let output_archive = out_dir.join("libghostty-vt-namespaced.a");
    let result = Command::new(&objcopy)
        .arg(format!("--redefine-syms={}", map.display()))
        .arg(archive)
        .arg(&output_archive)
        .output()
        .unwrap_or_else(|error| panic!("could not run {}: {error}", objcopy.display()));
    if !result.status.success() {
        panic!(
            "{} could not namespace Ghostty Wuffs symbols: {}",
            objcopy.display(),
            String::from_utf8_lossy(&result.stderr)
        );
    }
    fs::copy(&output_archive, archive).unwrap_or_else(|error| {
        panic!(
            "could not replace {} with namespaced archive: {error}",
            archive.display()
        )
    });
    let _ = fs::remove_file(output_archive);

    let verification = Command::new(&nm)
        .arg("--defined-only")
        .arg("--format=posix")
        .arg(archive)
        .output()
        .unwrap_or_else(|error| panic!("could not run {}: {error}", nm.display()));
    if !verification.status.success() {
        panic!(
            "{} could not verify {}: {}",
            nm.display(),
            archive.display(),
            String::from_utf8_lossy(&verification.stderr)
        );
    }
    let verified = String::from_utf8_lossy(&verification.stdout);
    let namespaced = verified
        .lines()
        .filter_map(|line| line.split_whitespace().next())
        .filter(|name| name.starts_with(PREFIX) && name[PREFIX.len()..].starts_with("wuffs_"))
        .count();
    assert_eq!(
        namespaced,
        symbols.len(),
        "{} Wuffs symbols were listed for renaming but only {namespaced} were found afterward",
        symbols.len()
    );
    let _ = fs::remove_file(map);
}

fn tool(override_name: &str, default_name: &str) -> PathBuf {
    if let Some(path) = env::var_os(override_name).filter(|value| !value.is_empty()) {
        return PathBuf::from(path);
    }
    let ndk = ["ANDROID_NDK_HOME", "ANDROID_NDK_ROOT", "ANDROID_NDK"]
        .iter()
        .find_map(|name| env::var_os(name).filter(|value| !value.is_empty()));
    if let (Some(ndk), Some(host_tag)) = (ndk, ndk_host_tag()) {
        let executable = if cfg!(windows) {
            format!("{default_name}.exe")
        } else {
            default_name.to_owned()
        };
        let candidate = PathBuf::from(ndk)
            .join("toolchains/llvm/prebuilt")
            .join(host_tag)
            .join("bin")
            .join(executable);
        if candidate.is_file() {
            return candidate;
        }
    }
    PathBuf::from(default_name)
}

fn ndk_host_tag() -> Option<&'static str> {
    match (env::consts::OS, env::consts::ARCH) {
        ("linux", "x86_64") => Some("linux-x86_64"),
        ("linux", "aarch64") => Some("linux-aarch64"),
        ("macos", "x86_64") => Some("darwin-x86_64"),
        ("macos", "aarch64") => Some("darwin-arm64"),
        ("windows", "x86_64") => Some("windows-x86_64"),
        _ => None,
    }
}
