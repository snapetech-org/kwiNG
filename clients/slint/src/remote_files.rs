// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::RemoteFileEntry;

pub(crate) const MAX_REMOTE_PATH_BYTES: usize = 4096;
pub(crate) const MAX_REMOTE_DIRECTORY_ENTRIES: usize = 4096;
const MAX_REMOTE_NAME_CHARS: usize = 1024;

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
    use super::{entry_from_wire, validate_requested_path};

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
}
