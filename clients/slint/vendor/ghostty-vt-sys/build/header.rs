use std::fs;
use std::io;
use std::path::Path;

/// Copy the pinned public headers when Zig did not install them.
///
/// The Rust bindings are checked in, but downstream build scripts can use the
/// include path emitted by this crate. Copying from the same pinned source
/// keeps that path complete on filesystems where Zig's install step omitted
/// the headers while still producing the static library.
pub fn install_if_missing(source: &Path, destination: &Path) -> io::Result<bool> {
    if destination.join("vt.h").is_file() {
        return Ok(true);
    }
    if !source.join("vt.h").is_file() {
        return Ok(false);
    }

    copy_headers(source, destination)?;
    Ok(destination.join("vt.h").is_file())
}

fn copy_headers(source: &Path, destination: &Path) -> io::Result<()> {
    fs::create_dir_all(destination)?;
    for entry in fs::read_dir(source)? {
        let entry = entry?;
        let path = entry.path();
        let output = destination.join(entry.file_name());
        let kind = entry.file_type()?;
        if kind.is_dir() {
            copy_headers(&path, &output)?;
        } else if kind.is_file() && path.extension().is_some_and(|extension| extension == "h") {
            fs::copy(path, output)?;
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::install_if_missing;
    use std::fs;
    use std::path::PathBuf;
    use std::time::{SystemTime, UNIX_EPOCH};

    fn temporary_directory() -> PathBuf {
        let nonce = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .expect("clock is after UNIX epoch")
            .as_nanos();
        let path = std::env::temp_dir().join(format!(
            "ghostty-vt-header-fallback-{}-{nonce}",
            std::process::id()
        ));
        fs::create_dir_all(&path).expect("create temporary test directory");
        path
    }

    #[test]
    fn copies_pinned_header_tree_when_install_output_is_missing() {
        let root = temporary_directory();
        let source = root.join("source");
        let destination = root.join("prefix/include/ghostty");
        fs::create_dir_all(source.join("vt")).expect("create source header directory");
        fs::write(source.join("vt.h"), "/* pinned public API */\n").expect("write public header");
        fs::write(source.join("vt/version.h"), "/* nested header */\n")
            .expect("write nested public header");

        assert!(install_if_missing(&source, &destination).expect("install header fallback"));
        assert_eq!(
            fs::read_to_string(destination.join("vt.h")).expect("read installed public header"),
            "/* pinned public API */\n"
        );
        assert_eq!(
            fs::read_to_string(destination.join("vt/version.h"))
                .expect("read installed nested header"),
            "/* nested header */\n"
        );
        fs::remove_dir_all(root).expect("remove temporary test directory");
    }

    #[test]
    fn reports_missing_source_header_without_creating_install_files() {
        let root = temporary_directory();
        let source = root.join("source");
        let destination = root.join("prefix/include/ghostty");
        fs::create_dir_all(&source).expect("create empty source directory");

        assert!(!install_if_missing(&source, &destination).expect("check missing header"));
        assert!(!destination.exists());
        fs::remove_dir_all(root).expect("remove temporary test directory");
    }
}
