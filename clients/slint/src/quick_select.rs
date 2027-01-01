// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

//! Bounded targets from the currently rendered terminal viewport.

use fancy_regex::{Regex, RegexBuilder};
use std::sync::OnceLock;

const MAX_TARGETS: usize = 512;
const MAX_CUSTOM_PATTERNS: usize = 16;
const MAX_CUSTOM_PATTERN_BYTES: usize = 128;
const MAX_CUSTOM_LINE_BYTES: usize = 16_384;
const MAX_CUSTOM_SCAN_BYTES: usize = 1_000_000;
const MAX_CUSTOM_MATCHES_PER_LINE: usize = 64;
const REGEX_BACKTRACK_LIMIT: usize = 25_000;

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
        if pattern.chars().count() > MAX_CUSTOM_PATTERN_BYTES {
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

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub(crate) struct MappedLine {
    pub text: String,
    pub cells: Vec<CellSpan>,
}

impl MappedLine {
    pub fn push(&mut self, text: &str, row: usize, column: usize) {
        let byte_start = self.text.len();
        self.text.push_str(text);
        let byte_end = self.text.len();
        self.cells.push(CellSpan {
            byte_start,
            byte_end,
            row,
            column,
        });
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
                "hash",
                r"(?:^|[^0-9A-Fa-f])([0-9A-Fa-f]{7,40})(?:$|[^0-9A-Fa-f])",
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
            (!source.trim().is_empty() && source.len() <= MAX_CUSTOM_PATTERN_BYTES)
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
        let mut matches = Vec::<(usize, usize, String, &'static str, usize)>::new();
        for pattern in patterns() {
            if pattern.kind == "word" && !include_words {
                continue;
            }
            for found in pattern.regex.captures_iter(&line.text).flatten() {
                let Some(value) = found.get(pattern.capture) else {
                    continue;
                };
                add_match(
                    line,
                    value.start(),
                    value.end(),
                    value.as_str(),
                    pattern.kind,
                    0,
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
                for found in regex.find_iter(&line.text).flatten() {
                    if count >= MAX_CUSTOM_MATCHES_PER_LINE || matches.len() >= MAX_TARGETS {
                        break;
                    }
                    count += 1;
                    add_match(
                        line,
                        found.start(),
                        found.end(),
                        found.as_str(),
                        "custom",
                        *pattern_index,
                        &mut matches,
                        &mut matched_ranges,
                    );
                }
            }
        }

        matches.sort_by_key(|(start, _, _, _, _)| *start);
        for (start, end, text, kind, pattern_index) in matches {
            if hints.len() >= MAX_TARGETS {
                return hints;
            }
            let Some(first) = line.cells.iter().find(|cell| cell.byte_end > start) else {
                continue;
            };
            let text = if kind == "url" {
                trim_url_punctuation(&text).to_owned()
            } else {
                text
            };
            if text.chars().count() < if kind == "word" { 2 } else { 3 } {
                continue;
            }
            let url = if kind == "url" {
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
            let end_byte = if kind == "url" {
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
    matches: &mut Vec<(usize, usize, String, &'static str, usize)>,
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
    matches.push((start, end, text.to_owned(), kind, pattern_index));
}
