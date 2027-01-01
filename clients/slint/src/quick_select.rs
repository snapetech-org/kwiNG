// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

//! Bounded targets from the currently rendered terminal viewport.

use fancy_regex::{Regex, RegexBuilder};
use std::sync::OnceLock;

const MAX_TARGETS: usize = 512;
const MAX_CUSTOM_PATTERNS: usize = 16;
const MAX_CUSTOM_PATTERN_CHARS: usize = 128;
const MAX_CUSTOM_LINE_BYTES: usize = 16_384;
const MAX_CUSTOM_SCAN_BYTES: usize = 1_000_000;
const MAX_CUSTOM_MATCHES_PER_LINE: usize = 64;
const REGEX_BACKTRACK_LIMIT: usize = 25_000;
pub(crate) const DEFAULT_HINT_ALPHABET: &str = "ASDFGHJKLQWERTYUIOPZXCVBNM";

pub(crate) fn validate_hint_alphabet(alphabet: &str) -> Result<(), &'static str> {
    let characters = alphabet.chars().collect::<Vec<_>>();
    if !(2..=64).contains(&characters.len()) {
        return Err("The Quick Select hint alphabet must contain 2 to 64 characters.");
    }
    for (index, character) in characters.iter().enumerate() {
        if !('!'..='~').contains(character) {
            return Err("Use visible ASCII characters without spaces for Quick Select hints.");
        }
        if characters[..index].contains(character) {
            return Err("Each character in the Quick Select hint alphabet must be unique.");
        }
    }
    Ok(())
}

pub(crate) fn validate_hint_offset(offset: i32) -> Result<(), &'static str> {
    (0..=999_999)
        .contains(&offset)
        .then_some(())
        .ok_or("The Quick Select hint offset must be between 0 and 999999.")
}

pub(crate) fn hint_label(
    index: usize,
    count: usize,
    alphabet: &str,
    offset: i32,
) -> Option<String> {
    validate_hint_alphabet(alphabet).ok()?;
    validate_hint_offset(offset).ok()?;
    if index >= count || count == 0 {
        return None;
    }

    let base = alphabet.len();
    let first_index = usize::try_from(offset).ok()?;
    let end = first_index.checked_add(count)?;
    let mut width = 1usize;
    let mut capacity = base;
    while capacity < end {
        capacity = capacity.checked_mul(base)?;
        width += 1;
    }

    let mut value = first_index.checked_add(index)?;
    let symbols = alphabet.as_bytes();
    let mut label = vec![symbols[0]; width];
    for position in (0..width).rev() {
        label[position] = symbols[value % base];
        value /= base;
    }
    (value == 0).then(|| label.into_iter().map(char::from).collect())
}

fn compile_regex(source: &str) -> Option<Regex> {
    RegexBuilder::new(source)
        .backtrack_limit(REGEX_BACKTRACK_LIMIT)
        .build()
        .ok()
}

pub(crate) fn validate_patterns(source: &str) -> Result<(), &'static str> {
    if source.len() > 4096 {
        return Err("Quick Select patterns exceed the 4 KiB limit.");
    }
    let mut count = 0;
    for pattern in source.lines().map(|line| line.trim_end_matches('\r')) {
        if pattern.trim().is_empty() {
            continue;
        }
        count += 1;
        if count > MAX_CUSTOM_PATTERNS {
            return Err("Quick Select supports up to 16 custom patterns.");
        }
        if pattern.chars().count() > MAX_CUSTOM_PATTERN_CHARS {
            return Err("Each Quick Select pattern can be at most 128 characters.");
        }
        if compile_regex(pattern).is_none() {
            return Err("A Quick Select pattern is not a valid regular expression.");
        }
    }
    Ok(())
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Hint {
    pub text: String,
    pub kind: &'static str,
    pub start_row: usize,
    pub start_column: usize,
    pub end_row: usize,
    pub end_column: usize,
    pub pattern_index: usize,
    pub url: String,
    pub revision: u64,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct CellSpan {
    pub byte_start: usize,
    pub byte_end: usize,
    pub row: usize,
    pub column: usize,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct HyperlinkSpan {
    pub byte_start: usize,
    pub byte_end: usize,
    pub url: String,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub(crate) struct MappedLine {
    pub text: String,
    pub cells: Vec<CellSpan>,
    pub hyperlinks: Vec<HyperlinkSpan>,
}

impl MappedLine {
    pub fn push(&mut self, text: &str, row: usize, column: usize) {
        self.push_with_hyperlink(text, row, column, None);
    }

    pub fn push_with_hyperlink(
        &mut self,
        text: &str,
        row: usize,
        column: usize,
        hyperlink_url: Option<&str>,
    ) {
        let byte_start = self.text.len();
        self.text.push_str(text);
        let byte_end = self.text.len();
        self.cells.push(CellSpan {
            byte_start,
            byte_end,
            row,
            column,
        });
        if let Some(url) = hyperlink_url.filter(|url| !url.is_empty()) {
            if let Some(previous) = self
                .hyperlinks
                .last_mut()
                .filter(|previous| previous.byte_end == byte_start && previous.url == url)
            {
                previous.byte_end = byte_end;
            } else {
                self.hyperlinks.push(HyperlinkSpan {
                    byte_start,
                    byte_end,
                    url: url.to_owned(),
                });
            }
        }
    }
}

#[derive(Clone, Copy)]
struct Pattern {
    kind: &'static str,
    regex: &'static Regex,
    capture: usize,
}

fn patterns() -> &'static [Pattern] {
    static PATTERNS: OnceLock<Vec<Pattern>> = OnceLock::new();
    PATTERNS.get_or_init(|| {
        [
            (
                "url",
                r#"(?i)\b(?:https?|ftp|file)://[^\s<>"']+|\bwww\.[^\s<>"']+"#,
                0,
            ),
            (
                "path-line",
                r#"(?:File\s+)?(?:"[^"\r\n]+"|'[^'\r\n]+'),\s*line\s+[1-9][0-9]{0,8}"#,
                0,
            ),
            (
                "path-line",
                r#"(?:"[^"\r\n]+"|'[^'\r\n]+'):[0-9]+(?::[0-9]+)?"#,
                0,
            ),
            (
                "path-line",
                r#"(?:[A-Za-z]:[\\/]|[\\/]{2}|~[\\/]|\.{1,2}[\\/]|/|[\p{L}\p{N}_.@+-]+[\\/])[^\r\n<>"'`]*?[\p{L}\p{N}_+-][\p{L}\p{N}_.+-]*\.[\p{L}\p{N}_+-]{1,16}\([1-9][0-9]{0,8}(?:,[1-9][0-9]{0,8})?\)|[\p{L}\p{N}_@+-][\p{L}\p{N}_.@+-]*\.[\p{L}\p{N}_+-]{1,16}\([1-9][0-9]{0,8}(?:,[1-9][0-9]{0,8})?\)"#,
                0,
            ),
            (
                "path-line",
                r#"(?:[A-Za-z]:[\\/]|~[\\/]|\.{1,2}[\\/]|[\\/]{2}|[\p{L}\p{N}_.@+-]+[\\/])[^\r\n<>"'`]*?[\p{L}\p{N}_+-][\p{L}\p{N}_.+-]*\.[\p{L}\p{N}_+-]{1,16}:[0-9]+(?::[0-9]+)?"#,
                0,
            ),
            (
                "path-line",
                r#"(?:[A-Za-z]:[\\/]|~[\\/]|\.{1,2}[\\/]|[\\/]{2}|[\p{L}\p{N}_.@+-]+[\\/])[^\s<>"'`]+:[0-9]+(?::[0-9]+)?|[\p{L}\p{N}_.@+-]+(?:[\\/][\p{L}\p{N}_.@+-]+)+:[0-9]+(?::[0-9]+)?|[\p{L}\p{N}_@+-][\p{L}\p{N}_.@+-]*\.[\p{L}\p{N}_+-]{1,16}:[0-9]+(?::[0-9]+)?"#,
                0,
            ),
            (
                "path",
                r#"(?:[A-Za-z]:[\\/]|~[\\/]|\.{1,2}[\\/]|[\\/]{2}|[\p{L}\p{N}_.@+-]+[\\/])[^\s<>"'`]+|[\p{L}\p{N}_.@+-]+(?:[\\/][\p{L}\p{N}_.@+-]+)+|[\p{L}\p{N}_@+-][\p{L}\p{N}_.@+-]*\.[\p{L}\p{N}_+-]{1,16}"#,
                0,
            ),
            (
                "ip",
                r"(?:^|[^\p{L}\p{N}_])((?:[0-9]{1,3}\.){3}[0-9]{1,3})(?:$|[^\p{L}\p{N}_])",
                1,
            ),
            (
                "ip",
                r"(?<![0-9A-Fa-f:])((?:[0-9A-Fa-f]{0,4}:){2,7}[0-9A-Fa-f]{0,4})(?![0-9A-Fa-f:])",
                1,
            ),
            (
                "hash",
                r"(?:^|[^0-9A-Fa-f])([0-9A-Fa-f]{7,40})(?:$|[^0-9A-Fa-f])",
                1,
            ),
            (
                "number",
                r"(?<![\p{L}\p{N}_])([+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?)(?![\p{L}\p{N}_])",
                1,
            ),
            (
                "word",
                r"(?:^|[^\p{L}\p{N}_])([\p{L}\p{N}_]+(?:[-'][\p{L}\p{N}_]+)*)(?:$|[^\p{L}\p{N}_])",
                1,
            ),
        ]
        .into_iter()
        .filter_map(|(kind, source, capture)| {
            compile_regex(source).map(|regex| Pattern {
                kind,
                regex: Box::leak(Box::new(regex)),
                capture,
            })
        })
        .collect()
    })
}

fn trim_url_punctuation(value: &str) -> &str {
    value.trim_end_matches(['.', ',', ';', ':', '!', '?', ')', ']', '}'])
}

pub(crate) fn parse_file_location(candidate: &str) -> (String, u32, u32) {
    static PYTHON: OnceLock<Regex> = OnceLock::new();
    static PAREN: OnceLock<Regex> = OnceLock::new();
    static SUFFIX: OnceLock<Regex> = OnceLock::new();
    let python = PYTHON.get_or_init(|| {
        compile_regex(r#"^\s*(?:File\s+)?["'](.+)["'],\s*line\s+([1-9]\d{0,8})\s*$"#)
            .expect("static Python path pattern is valid")
    });
    let suffix = SUFFIX.get_or_init(|| {
        compile_regex(r"^(.+):([1-9]\d{0,8})(?::([1-9]\d{0,8}))?$")
            .expect("static file location pattern is valid")
    });
    let parenthesized = PAREN.get_or_init(|| {
        compile_regex(r"^(.+)\(([1-9]\d{0,8})(?:,([1-9]\d{0,8}))?\)$")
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

pub(crate) fn strip_path_quotes(path: &str) -> &str {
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

fn decode_url_path(path: &str) -> Option<String> {
    let mut decoded = Vec::with_capacity(path.len());
    let mut bytes = path.as_bytes().iter().copied();
    while let Some(byte) = bytes.next() {
        if byte != b'%' {
            decoded.push(byte);
            continue;
        }
        let high = bytes.next()?;
        let low = bytes.next()?;
        let hex = |digit: u8| match digit {
            b'0'..=b'9' => Some(digit - b'0'),
            b'a'..=b'f' => Some(digit - b'a' + 10),
            b'A'..=b'F' => Some(digit - b'A' + 10),
            _ => None,
        };
        decoded.push((hex(high)? << 4) | hex(low)?);
    }
    String::from_utf8(decoded).ok()
}

fn normalize_remote_absolute_path(path: &str) -> Option<String> {
    if !path.starts_with('/') || path.len() > 4096 || path.chars().any(char::is_control) {
        return None;
    }
    let mut components = Vec::new();
    for component in path.split('/') {
        match component {
            "" | "." => {}
            ".." => {
                components.pop()?;
            }
            component => components.push(component),
        }
    }
    Some(format!("/{}", components.join("/")))
}

fn is_windows_path(path: &str) -> bool {
    let bytes = path.as_bytes();
    (bytes.len() >= 3
        && bytes[0].is_ascii_alphabetic()
        && bytes[1] == b':'
        && matches!(bytes[2], b'/' | b'\\'))
        || path.starts_with("\\\\")
}

fn reported_remote_working_directory(value: &str, expected_host: &str) -> Option<String> {
    let path = if value.starts_with('/') {
        value.to_owned()
    } else {
        let url = url::Url::parse(value).ok()?;
        if !matches!(url.scheme(), "file" | "kitty-shell-cwd")
            || !url.username().is_empty()
            || url.password().is_some()
            || url.port().is_some()
            || url.query().is_some()
            || url.fragment().is_some()
        {
            return None;
        }
        let host = url.host_str()?;
        let normalize_host = |host: &str| {
            host.trim()
                .trim_matches(['[', ']'])
                .trim_end_matches('.')
                .to_ascii_lowercase()
        };
        if normalize_host(host) != normalize_host(expected_host) {
            return None;
        }
        decode_url_path(url.path())?
    };
    normalize_remote_absolute_path(&path)
}

pub(crate) struct RemoteFileTarget {
    pub path: String,
    pub line: u32,
    pub column: u32,
}

pub(crate) fn remote_file_target(
    candidate: &str,
    kind: &str,
    reported_cwd: Option<&str>,
    expected_host: Option<&str>,
) -> Result<RemoteFileTarget, String> {
    let candidate = candidate.trim();
    if candidate.is_empty() || candidate.len() > 4096 || candidate.contains('\0') {
        return Err("The selected remote path is empty or too long.".to_owned());
    }
    let (path, line, column) = match kind {
        "path" => (candidate.to_owned(), 0, 0),
        "path-line" => parse_file_location(candidate),
        _ => return Err("Choose a file path from Quick Select.".to_owned()),
    };
    let path = strip_path_quotes(&path).trim();
    if is_windows_path(path) {
        return Err("Remote file preview needs a POSIX path.".to_owned());
    }
    let path = if path.starts_with('/') {
        path.to_owned()
    } else {
        let Some(expected_host) = expected_host else {
            return Err("Relative remote paths need a verified SSH connection.".to_owned());
        };
        let Some(cwd) =
            reported_cwd.and_then(|cwd| reported_remote_working_directory(cwd, expected_host))
        else {
            return Err(
                "Relative remote paths need a current directory reported by this SSH host."
                    .to_owned(),
            );
        };
        if path == "~" || path.starts_with("~/") {
            return Err("Remote home-relative paths need an absolute path.".to_owned());
        }
        normalize_remote_absolute_path(&format!("{cwd}/{path}")).ok_or_else(|| {
            "The selected remote path escapes the remote filesystem root or is too long.".to_owned()
        })?
    };
    let path = crate::remote_files::validate_preview_path(&path)
        .map(str::to_owned)
        .map_err(str::to_owned)?;
    Ok(RemoteFileTarget { path, line, column })
}

pub(crate) fn find(
    lines: &[MappedLine],
    include_words: bool,
    custom_patterns: &str,
    revision: u64,
) -> Vec<Hint> {
    let mut hints = Vec::new();
    let custom = custom_patterns
        .lines()
        .take(MAX_CUSTOM_PATTERNS)
        .enumerate()
        .filter_map(|(index, source)| {
            let source = source.trim_end_matches('\r');
            (!source.trim().is_empty() && source.chars().count() <= MAX_CUSTOM_PATTERN_CHARS)
                .then(|| compile_regex(source).map(|regex| (index + 1, regex)))
                .flatten()
        })
        .collect::<Vec<_>>();
    let mut custom_scan_remaining = MAX_CUSTOM_SCAN_BYTES;

    for line in lines {
        if line.text.is_empty() {
            continue;
        }
        let mut matched_ranges = Vec::<(usize, usize)>::new();
        let mut matches = Vec::<(usize, usize, String, &'static str, usize, Option<String>)>::new();
        for hyperlink in &line.hyperlinks {
            let Some(text) = line.text.get(hyperlink.byte_start..hyperlink.byte_end) else {
                continue;
            };
            add_match(
                line,
                hyperlink.byte_start,
                hyperlink.byte_end,
                text,
                "url",
                0,
                Some(&hyperlink.url),
                &mut matches,
                &mut matched_ranges,
            );
        }
        for pattern in patterns() {
            if pattern.kind == "word" && !include_words {
                continue;
            }
            for found in pattern.regex.captures_iter(&line.text).flatten() {
                let Some(value) = found.get(pattern.capture) else {
                    continue;
                };
                if pattern.kind == "ip" {
                    let address = value.as_str();
                    let valid = if address.contains(':') {
                        address.parse::<std::net::Ipv6Addr>().is_ok()
                    } else {
                        address.parse::<std::net::Ipv4Addr>().is_ok()
                    };
                    if !valid {
                        continue;
                    }
                }
                if pattern.kind == "hash"
                    && value.as_str().bytes().all(|byte| byte.is_ascii_digit())
                {
                    let has_hex_prefix = value.start() >= 2
                        && line.text.as_bytes()[value.start() - 2..value.start()]
                            .eq_ignore_ascii_case(b"0x");
                    if !has_hex_prefix {
                        continue;
                    }
                }
                add_match(
                    line,
                    value.start(),
                    value.end(),
                    value.as_str(),
                    pattern.kind,
                    0,
                    None,
                    &mut matches,
                    &mut matched_ranges,
                );
            }
        }

        if line.text.len() <= MAX_CUSTOM_LINE_BYTES
            && custom_scan_remaining >= line.text.len()
            && matches.len() < MAX_TARGETS
        {
            custom_scan_remaining -= line.text.len();
            for (pattern_index, regex) in &custom {
                let mut count = 0;
                for found in regex.captures_iter(&line.text).flatten() {
                    if count >= MAX_CUSTOM_MATCHES_PER_LINE || matches.len() >= MAX_TARGETS {
                        break;
                    }
                    count += 1;
                    let Some(full_match) = found.get(0) else {
                        continue;
                    };
                    let value = found.name("target").unwrap_or(full_match);
                    add_match(
                        line,
                        value.start(),
                        value.end(),
                        value.as_str(),
                        "custom",
                        *pattern_index,
                        None,
                        &mut matches,
                        &mut matched_ranges,
                    );
                }
            }
        }

        matches.sort_by_key(|(start, _, _, _, _, _)| *start);
        for (start, end, text, kind, pattern_index, explicit_url) in matches {
            if hints.len() >= MAX_TARGETS {
                return hints;
            }
            let Some(first) = line.cells.iter().find(|cell| cell.byte_end > start) else {
                continue;
            };
            let has_explicit_url = explicit_url.is_some();
            let text = if kind == "url" && !has_explicit_url {
                trim_url_punctuation(&text).to_owned()
            } else {
                text
            };
            if text.chars().count()
                < if has_explicit_url {
                    1
                } else if kind == "word" {
                    2
                } else {
                    3
                }
            {
                continue;
            }
            let url = if let Some(url) = explicit_url {
                url
            } else if kind == "url" {
                let candidate = if text.starts_with("www.") {
                    format!("https://{text}")
                } else {
                    text.clone()
                };
                url::Url::parse(&candidate)
                    .ok()
                    .filter(|url| matches!(url.scheme(), "http" | "https" | "ftp" | "file"))
                    .map(|url| url.to_string())
                    .unwrap_or_default()
            } else {
                String::new()
            };
            let end_byte = if kind == "url" && !has_explicit_url {
                start.saturating_add(text.len()).min(end)
            } else {
                end
            };
            let Some(last) = line
                .cells
                .iter()
                .rev()
                .find(|cell| cell.byte_start < end_byte)
            else {
                continue;
            };
            hints.push(Hint {
                text,
                kind,
                start_row: first.row,
                start_column: first.column,
                end_row: last.row,
                end_column: last.column,
                pattern_index,
                url,
                revision,
            });
        }
    }
    hints
}

#[allow(clippy::too_many_arguments)]
fn add_match(
    line: &MappedLine,
    start: usize,
    end: usize,
    text: &str,
    kind: &'static str,
    pattern_index: usize,
    url: Option<&str>,
    matches: &mut Vec<(usize, usize, String, &'static str, usize, Option<String>)>,
    matched_ranges: &mut Vec<(usize, usize)>,
) {
    if end <= start || matches.len() >= MAX_TARGETS {
        return;
    }
    if !line
        .cells
        .iter()
        .any(|cell| cell.byte_end > start && cell.byte_start < end)
    {
        return;
    }
    if matched_ranges
        .iter()
        .any(|(other_start, other_end)| start < *other_end && *other_start < end)
    {
        return;
    }
    matched_ranges.push((start, end));
    matches.push((
        start,
        end,
        text.to_owned(),
        kind,
        pattern_index,
        url.map(str::to_owned),
    ));
}
