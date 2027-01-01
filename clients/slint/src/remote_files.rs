// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::RemoteFileEntry;

pub(crate) const MAX_REMOTE_PATH_BYTES: usize = 4096;
#[cfg(not(target_arch = "wasm32"))]
pub(crate) const MAX_REMOTE_DIRECTORY_ENTRIES: usize = 4096;
pub(crate) const MAX_REMOTE_TRANSFER_BYTES: u64 = 64 * 1024 * 1024;
pub(crate) const MAX_REMOTE_TEXT_PREVIEW_BYTES: usize = 1024 * 1024;
const MAX_REMOTE_NAME_CHARS: usize = 1024;

pub(crate) fn validate_transfer_size(size: u64) -> Result<(), &'static str> {
    if size > MAX_REMOTE_TRANSFER_BYTES {
        Err("Remote file transfers are limited to 64 MiB per file.")
    } else {
        Ok(())
    }
}

pub(crate) fn validate_requested_path(path: &str) -> Result<&str, &'static str> {
    let path = path.trim();
    if path.is_empty() {
        return Ok(".");
    }
    if path.len() > MAX_REMOTE_PATH_BYTES {
        return Err("Remote path is too long.");
    }
    if path.chars().any(char::is_control) {
        return Err("Remote path contains a control character.");
    }
    Ok(path)
}

pub(crate) fn decode_text_preview(bytes: &[u8]) -> Result<String, &'static str> {
    if bytes.len() > MAX_REMOTE_TEXT_PREVIEW_BYTES {
        return Err("Remote text previews are limited to 1 MiB.");
    }
    let text =
        std::str::from_utf8(bytes).map_err(|_| "This remote file is not valid UTF-8 text.")?;
    if text.chars().any(|character| {
        character == '\0' || (character.is_control() && !matches!(character, '\n' | '\r' | '\t'))
    }) {
        return Err("This remote file contains binary or unsupported control data.");
    }
    Ok(text.to_owned())
}

pub(crate) fn text_preview_byte_offset(text: &str, line: u32, column: u32) -> Option<i32> {
    if line == 0 {
        return None;
    }
    let mut line_start = 0usize;
    let mut line_text = text;
    for _ in 1..line {
        let newline = line_text.find('\n')?;
        line_start = line_start.checked_add(newline + 1)?;
        line_text = &line_text[newline + 1..];
    }
    let line_text = line_text.split('\n').next().unwrap_or_default();
    let column_index = column.saturating_sub(1) as usize;
    let column_offset = line_text
        .char_indices()
        .nth(column_index)
        .map_or(line_text.len(), |(offset, _)| offset);
    i32::try_from(line_start.checked_add(column_offset)?).ok()
}

pub(crate) fn validate_new_entry_name(name: &str) -> Result<&str, &'static str> {
    let name = name.trim();
    if name.is_empty() || name == "." || name == ".." {
        return Err("Enter a remote file or folder name.");
    }
    if name.len() > 255 {
        return Err("Remote file and folder names are limited to 255 bytes.");
    }
    if name.chars().any(char::is_control) || name.contains('/') || name.contains('\\') {
        return Err(
            "Remote file and folder names cannot contain path separators or control characters.",
        );
    }
    Ok(name)
}

pub(crate) fn validate_new_directory_name(name: &str) -> Result<&str, &'static str> {
    validate_new_entry_name(name)
}

pub(crate) fn validate_deletable_path(path: &str) -> Result<&str, &'static str> {
    let path = validate_requested_path(path)?;
    if path == "."
        || path == "/"
        || path
            .split('/')
            .any(|component| component == "." || component == "..")
    {
        return Err("The remote root cannot be deleted.");
    }
    Ok(path)
}

pub(crate) fn validate_preview_path(path: &str) -> Result<&str, &'static str> {
    let path = validate_requested_path(path)?;
    if path == "."
        || path == "/"
        || path
            .split('/')
            .any(|component| component == "." || component == "..")
    {
        return Err("Choose a specific remote file path without . or .. components.");
    }
    Ok(path)
}

pub(crate) fn validate_renamable_path(path: &str) -> Result<&str, &'static str> {
    let path = validate_requested_path(path)?;
    if path == "."
        || path == "/"
        || path
            .split('/')
            .any(|component| component == "." || component == "..")
    {
        return Err("The remote root cannot be renamed.");
    }
    Ok(path)
}

pub(crate) fn parent_directory(path: &str) -> &str {
    let absolute = path.starts_with('/');
    let path = path.trim_end_matches('/');
    if path.is_empty() && absolute {
        return "/";
    }
    path.rsplit_once('/')
        .map(|(parent, _)| if parent.is_empty() { "/" } else { parent })
        .unwrap_or(".")
}

pub(crate) fn renamed_entry_path(
    path: &str,
    name: &str,
    is_directory: bool,
) -> Result<String, &'static str> {
    let path = validate_renamable_path(path)?;
    let name = validate_new_entry_name(name)?;
    let parent = parent_directory(path);
    entry_from_wire(parent, name, is_directory, None)
        .map(|entry| entry.path.to_string())
        .ok_or("The new remote file name or path is too long or invalid.")
}

pub(crate) fn entry_from_wire(
    path: &str,
    name: &str,
    is_directory: bool,
    size: Option<u64>,
) -> Option<RemoteFileEntry> {
    if name.is_empty() || name == "." || name == ".." || name.contains('/') {
        return None;
    }
    let display_name: String = name
        .chars()
        .filter(|character| !character.is_control())
        .take(MAX_REMOTE_NAME_CHARS)
        .collect();
    if display_name.is_empty() || display_name != name {
        return None;
    }
    let child_path = if path == "/" {
        format!("/{name}")
    } else {
        format!("{}/{name}", path.trim_end_matches('/'))
    };
    (child_path.len() <= MAX_REMOTE_PATH_BYTES).then(|| RemoteFileEntry {
        name: display_name.into(),
        path: child_path.into(),
        is_directory,
        size_bytes: size
            .map(|value| value.min(i32::MAX as u64) as i32)
            .unwrap_or(-1),
        detail: if is_directory {
            "Folder".into()
        } else {
            "File".into()
        },
    })
}

#[cfg(test)]
mod tests {
    use super::{
        MAX_REMOTE_TEXT_PREVIEW_BYTES, MAX_REMOTE_TRANSFER_BYTES, decode_text_preview,
        entry_from_wire, parent_directory, renamed_entry_path, validate_deletable_path,
        validate_new_directory_name, validate_new_entry_name, validate_requested_path,
        validate_transfer_size,
    };

    #[test]
    fn requested_paths_are_bounded_and_terminal_controls_are_rejected() {
        assert_eq!(validate_requested_path("  /var/log  "), Ok("/var/log"));
        assert_eq!(validate_requested_path(""), Ok("."));
        assert!(validate_requested_path(&"x".repeat(4097)).is_err());
        assert!(validate_requested_path("/tmp/\u{1b}[2J").is_err());
    }

    #[test]
    fn remote_entries_keep_posix_paths_and_reject_ambiguous_names() {
        let entry = entry_from_wire("/srv", "a file.txt", false, Some(42))
            .expect("ordinary remote file should be displayed");
        assert_eq!(entry.path.as_str(), "/srv/a file.txt");
        assert_eq!(entry.size_bytes, 42);
        assert!(!entry.is_directory);

        let root = entry_from_wire("/", "folder", true, None).expect("directory is displayed");
        assert_eq!(root.path.as_str(), "/folder");
        assert!(root.is_directory);
        assert_eq!(root.size_bytes, -1);

        for unsafe_name in ["", ".", "..", "nested/name", "line\nbreak", "\u{1b}bell"] {
            assert!(entry_from_wire("/srv", unsafe_name, false, None).is_none());
        }
    }

    #[test]
    fn remote_entry_paths_are_bounded() {
        let parent = format!("/{}", "x".repeat(4091));
        assert!(entry_from_wire(&parent, "file", false, None).is_none());
    }

    #[test]
    fn new_directory_names_cannot_escape_the_reviewed_parent() {
        assert_eq!(validate_new_directory_name(" build "), Ok("build"));
        assert_eq!(validate_new_entry_name(" renamed.txt "), Ok("renamed.txt"));
        for invalid in [
            "",
            ".",
            "..",
            "nested/folder",
            "nested\\folder",
            "line\nbreak",
        ] {
            assert!(validate_new_directory_name(invalid).is_err());
        }
        assert!(validate_new_directory_name(&"x".repeat(256)).is_err());
    }

    #[test]
    fn renamed_remote_paths_stay_in_the_reviewed_parent() {
        assert_eq!(
            renamed_entry_path("/srv/file.txt", "renamed.txt", false),
            Ok("/srv/renamed.txt".to_owned())
        );
        assert_eq!(
            renamed_entry_path("/", "folder", true),
            Err("The remote root cannot be renamed.")
        );
        for name in ["", ".", "..", "nested/file", "nested\\file", "bad\nname"] {
            assert!(
                renamed_entry_path("/srv/file.txt", name, false).is_err(),
                "{name:?}"
            );
        }
        assert!(renamed_entry_path("/srv/file.txt", &"x".repeat(256), false).is_err());
        assert!(renamed_entry_path("/srv/file.txt", &"x".repeat(4090), false).is_err());
        assert!(renamed_entry_path("/srv/../outside", "new", false).is_err());
    }

    #[test]
    fn parent_paths_keep_remote_root_and_relative_paths_valid() {
        assert_eq!(parent_directory("/"), "/");
        assert_eq!(parent_directory("/srv/logs"), "/srv");
        assert_eq!(parent_directory("/srv"), "/");
        assert_eq!(parent_directory("relative/path"), "relative");
        assert_eq!(parent_directory("home"), ".");
    }

    #[test]
    fn remote_deletion_cannot_target_the_current_or_parent_directory() {
        assert_eq!(
            validate_deletable_path("/srv/file.txt"),
            Ok("/srv/file.txt")
        );
        for unsafe_path in ["", ".", "/", "..", "/srv/..", "/srv/.", "/srv/../outside"] {
            assert!(validate_deletable_path(unsafe_path).is_err());
        }
    }

    #[test]
    fn remote_file_transfer_size_is_bounded() {
        assert!(validate_transfer_size(0).is_ok());
        assert!(validate_transfer_size(MAX_REMOTE_TRANSFER_BYTES).is_ok());
        assert!(validate_transfer_size(MAX_REMOTE_TRANSFER_BYTES + 1).is_err());
    }

    #[test]
    fn text_previews_are_utf8_bounded_and_reject_binary_controls() {
        assert_eq!(
            decode_text_preview(b"first line\nsecond\tline").unwrap(),
            "first line\nsecond\tline"
        );
        assert!(decode_text_preview(&[0xff]).is_err());
        assert!(decode_text_preview(b"binary\0data").is_err());
        assert!(decode_text_preview(b"text\x1b[31m").is_err());
        assert!(decode_text_preview(&vec![b'x'; MAX_REMOTE_TEXT_PREVIEW_BYTES + 1]).is_err());
    }
}
