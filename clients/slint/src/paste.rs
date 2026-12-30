// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

pub const MAX_PASTE_BYTES: usize = 64 * 1024;
const MAX_UNREVIEWED_PASTE_BYTES: usize = 4 * 1024;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PasteAssessment {
    Empty,
    Send,
    Review,
    TooLarge,
}

pub fn assess(text: &str) -> PasteAssessment {
    if text.is_empty() {
        return PasteAssessment::Empty;
    }
    if text.len() > MAX_PASTE_BYTES {
        return PasteAssessment::TooLarge;
    }
    if text.len() > MAX_UNREVIEWED_PASTE_BYTES || text.chars().any(char::is_control) {
        PasteAssessment::Review
    } else {
        PasteAssessment::Send
    }
}

pub fn review_preview(text: &str) -> String {
    text.chars()
        .map(|character| {
            if character.is_control() {
                character.escape_default().collect::<String>()
            } else {
                character.to_string()
            }
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_short_plain_text_pastes_without_review() {
        assert_eq!(assess("hello shell"), PasteAssessment::Send);
        assert_eq!(assess(""), PasteAssessment::Empty);
        assert_eq!(assess("two lines\nsecond command"), PasteAssessment::Review);
        assert_eq!(assess("tab\tseparated"), PasteAssessment::Review);
        assert_eq!(assess("c1\u{0085}control"), PasteAssessment::Review);
        assert_eq!(
            assess(&"x".repeat(MAX_UNREVIEWED_PASTE_BYTES + 1)),
            PasteAssessment::Review
        );
        assert_eq!(
            assess(&"x".repeat(MAX_PASTE_BYTES + 1)),
            PasteAssessment::TooLarge
        );
    }

    #[test]
    fn review_preview_makes_non_printing_characters_visible() {
        assert_eq!(
            review_preview("first\nsecond\t\u{001b}"),
            "first\\nsecond\\t\\u{1b}"
        );
        assert_eq!(review_preview("hello 🌎"), "hello 🌎");
    }
}
