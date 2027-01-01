// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

//! Reviewed local file references from Quick Select.

use std::ffi::OsString;
use std::fs::{self, File};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

const MAX_CANDIDATE_BYTES: usize = 4096;

#[derive(Clone, Debug)]
pub(crate) struct Editor {
    pub id: &'static str,
    pub label: &'static str,
    executable: PathBuf,
}

#[derive(Clone, Debug)]
pub(crate) struct Review {
    pub path: PathBuf,
    pub line: u32,
    pub column: u32,
    pub editors: Vec<Editor>,
}

const EDITORS: &[(&str, &str, &str)] = &[
    ("vscode", "Visual Studio Code", "code"),
    (
        "vscode-insiders",
        "Visual Studio Code Insiders",
        "code-insiders",
    ),
    ("codium", "VSCodium", "codium"),
    ("kate", "Kate", "kate"),
    ("idea", "IntelliJ IDEA", "idea"),
    ("pycharm", "PyCharm", "pycharm"),
    ("goland", "GoLand", "goland"),
    ("webstorm", "WebStorm", "webstorm"),
    ("clion", "CLion", "clion"),
    ("rider", "Rider", "rider"),
    ("datagrip", "DataGrip", "datagrip"),
    ("phpstorm", "PhpStorm", "phpstorm"),
];

fn executable_on_path(name: &str) -> Option<PathBuf> {
    let path = std::env::var_os("PATH")?;
    for directory in std::env::split_paths(&path) {
        let candidates = if cfg!(windows) {
            vec![directory.join(name), directory.join(format!("{name}.exe"))]
        } else {
            vec![directory.join(name)]
        };
        for candidate in candidates {
            let Ok(metadata) = fs::metadata(&candidate) else {
                continue;
            };
            if !metadata.is_file() {
                continue;
            }
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                if metadata.permissions().mode() & 0o111 == 0 {
                    continue;
                }
            }
            return Some(candidate);
        }
    }
    None
}

fn available_editors() -> Vec<Editor> {
    EDITORS
        .iter()
        .filter_map(|(id, label, executable)| {
            executable_on_path(executable).map(|executable| Editor {
                id,
                label,
                executable,
            })
        })
        .collect()
}

fn parse_location(candidate: &str) -> (String, u32, u32) {
    static PYTHON: std::sync::OnceLock<fancy_regex::Regex> = std::sync::OnceLock::new();
    static PAREN: std::sync::OnceLock<fancy_regex::Regex> = std::sync::OnceLock::new();
    static SUFFIX: std::sync::OnceLock<fancy_regex::Regex> = std::sync::OnceLock::new();
    let python = PYTHON.get_or_init(|| {
        fancy_regex::Regex::new(r#"^\s*(?:File\s+)?["'](.+)["'],\s*line\s+([1-9]\d{0,8})\s*$"#)
            .expect("static Python path pattern is valid")
    });
    let suffix = SUFFIX.get_or_init(|| {
        fancy_regex::Regex::new(r"^(.+):([1-9]\d{0,8})(?::([1-9]\d{0,8}))?$")
            .expect("static file location pattern is valid")
    });
    let parenthesized = PAREN.get_or_init(|| {
        fancy_regex::Regex::new(r"^(.+)\(([1-9]\d{0,8})(?:,([1-9]\d{0,8}))?\)$")
            .expect("static parenthesized file location pattern is valid")
    });
    if let Ok(Some(found)) = python.captures(candidate) {
        let path = found.get(1).map_or("", |value| value.as_str());
        let line = found
            .get(2)
            .and_then(|value| value.as_str().parse().ok())
            .unwrap_or(0);
        return (path.to_owned(), line, 0);
    }
    if let Ok(Some(found)) = parenthesized.captures(candidate) {
        let path = found.get(1).map_or("", |value| value.as_str());
        let line = found
            .get(2)
            .and_then(|value| value.as_str().parse().ok())
            .unwrap_or(0);
        let column = found
            .get(3)
            .and_then(|value| value.as_str().parse().ok())
            .unwrap_or(0);
        return (path.to_owned(), line, column);
    }
    if let Ok(Some(found)) = suffix.captures(candidate) {
        let path = found.get(1).map_or("", |value| value.as_str());
        let line = found
            .get(2)
            .and_then(|value| value.as_str().parse().ok())
            .unwrap_or(0);
        let column = found
            .get(3)
            .and_then(|value| value.as_str().parse().ok())
            .unwrap_or(0);
        return (path.to_owned(), line, column);
    }
    (candidate.to_owned(), 0, 0)
}

fn strip_quotes(path: &str) -> &str {
    let path = path.trim();
    if path.len() >= 2 {
        let mut chars = path.chars();
        let first = chars.next().unwrap_or_default();
        let last = path.chars().next_back().unwrap_or_default();
        if (first == '\'' || first == '"') && last == first {
            return &path[first.len_utf8()..path.len() - last.len_utf8()];
        }
    }
    path
}

fn home_directory() -> Option<PathBuf> {
    #[cfg(windows)]
    let home = std::env::var_os("USERPROFILE");
    #[cfg(not(windows))]
    let home = std::env::var_os("HOME");
    home.map(PathBuf::from)
}

fn resolve_path(path: &str, working_directory: Option<&Path>) -> Result<PathBuf, String> {
    let path = strip_quotes(path);
    let mut path = PathBuf::from(path);
    if let Some(value) = path.to_str() {
        if value == "~" || value.starts_with("~/") || (cfg!(windows) && value.starts_with("~\\")) {
            let home =
                home_directory().ok_or_else(|| "The home directory is unavailable.".to_owned())?;
            path = if value == "~" {
                home
            } else {
                home.join(&value[2..])
            };
        }
    }
    if !path.is_absolute() {
        let working_directory = working_directory
            .filter(|directory| directory.is_absolute() && directory.is_dir())
            .ok_or_else(|| {
                "Relative paths cannot be resolved because this shell has not reported a verified current folder. Use an absolute path.".to_owned()
            })?;
        path = working_directory.join(path);
    }
    let canonical = fs::canonicalize(&path).map_err(|_| {
        "The selected local file is missing, unreadable, or not a regular file.".to_owned()
    })?;
    let metadata = fs::metadata(&canonical).map_err(|_| {
        "The selected local file is missing, unreadable, or not a regular file.".to_owned()
    })?;
    if !metadata.is_file() || File::open(&canonical).is_err() {
        return Err(
            "The selected local file is missing, unreadable, or not a regular file.".to_owned(),
        );
    }
    Ok(canonical)
}

pub(crate) fn review(candidate: &str, working_directory: Option<&Path>) -> Result<Review, String> {
    let candidate = candidate.trim();
    if candidate.is_empty() || candidate.len() > MAX_CANDIDATE_BYTES || candidate.contains('\0') {
        return Err("The selected path is empty or too long.".to_owned());
    }
    let (path, line, column) = parse_location(candidate);
    let path = resolve_path(&path, working_directory)?;
    let editors = available_editors();
    if editors.is_empty() {
        return Err(
            "No supported line-aware editor was found. Install VS Code, VSCodium, Kate, or a JetBrains IDE and make its command available on PATH.".to_owned(),
        );
    }
    Ok(Review {
        path,
        line,
        column,
        editors,
    })
}

pub(crate) fn open(
    candidate: &str,
    working_directory: Option<&Path>,
    expected_path: &Path,
    editor_id: &str,
) -> Result<(), String> {
    let review = review(candidate, working_directory)?;
    if review.path != expected_path {
        return Err(
            "The resolved file changed after review. Review the target again before opening it."
                .to_owned(),
        );
    }
    let editor = review
        .editors
        .iter()
        .find(|editor| editor.id == editor_id)
        .ok_or_else(|| "Choose a supported editor from the review.".to_owned())?;
    let path = review.path.to_string_lossy();
    let mut command = Command::new(&editor.executable);
    if editor.id.starts_with("vscode") || editor.id == "codium" {
        if review.line > 0 {
            let location = if review.column > 0 {
                format!("{path}:{}:{}", review.line, review.column)
            } else {
                format!("{path}:{}", review.line)
            };
            command.args([OsString::from("--goto"), OsString::from(location)]);
        } else {
            command.arg(review.path.as_os_str());
        }
    } else {
        if review.line > 0 {
            command.args([
                OsString::from("--line"),
                OsString::from(review.line.to_string()),
            ]);
            if review.column > 0 {
                command.args([
                    OsString::from("--column"),
                    OsString::from(review.column.to_string()),
                ]);
            }
        }
        command.arg(review.path.as_os_str());
    }
    command
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()
        .map_err(|error| format!("Could not start the selected editor: {error}"))?;
    Ok(())
}
