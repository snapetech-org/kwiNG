// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SearchMatch {
    pub absolute_row: usize,
    pub scrollback_offset: usize,
    pub visible_row: usize,
    pub index: usize,
    pub total: usize,
}

/// Locate individual occurrences without keeping a second copy of the buffer.
pub fn occurrence(
    text: &str,
    query: &str,
    current: i32,
    backwards: bool,
) -> Option<(usize, usize, usize)> {
    if query.is_empty() {
        return None;
    }
    let total = text.matches(query).count();
    if total == 0 {
        return None;
    }
    let index = if backwards {
        if current <= 0 {
            total - 1
        } else {
            (current as usize - 1) % total
        }
    } else {
        (current.saturating_add(1).max(0) as usize) % total
    };
    Some((text.match_indices(query).nth(index)?.0, index, total))
}

/// Translate a Rust UTF-8 byte offset to the UTF-16 code-unit offset used by
/// browser text controls. Invalid byte boundaries map to the start of the text.
#[cfg(any(target_arch = "wasm32", test))]
pub fn utf16_offset(text: &str, byte_offset: usize) -> usize {
    text.get(..byte_offset)
        .map_or(0, |prefix| prefix.encode_utf16().count())
}

#[cfg(test)]
mod tests {
    #[test]
    fn finds_and_wraps_text_occurrences() {
        assert_eq!(super::occurrence("界aa", "a", -1, true), Some((4, 1, 2)));
        assert_eq!(super::occurrence("界aa", "a", 1, false), Some((3, 0, 2)));
        assert_eq!(super::occurrence("界aa", "", 0, true), None);
    }

    #[test]
    fn translates_utf8_selection_offsets_to_browser_utf16_offsets() {
        let text = "ab界🦀z";
        let byte_offset = "ab界🦀".len();
        assert_eq!(super::utf16_offset(text, byte_offset), 5);
        assert_eq!(super::utf16_offset(text, 4), 0);
    }
}
