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

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Target {
    pub revision: u64,
    pub bracketed: bool,
    pub alternate_screen: bool,
    pub boundary: bool,
}

pub struct Review {
    target: Target,
    text: zeroize::Zeroizing<String>,
}

impl Review {
    pub fn new(target: Target, text: zeroize::Zeroizing<String>) -> Self {
        Self { target, text }
    }

    pub fn encode(self, current: Target) -> Option<zeroize::Zeroizing<Vec<u8>>> {
        if self.target != current || self.text.len() > MAX_PASTE_BYTES {
            return None;
        }
        // Never let a pasted ESC or C1 sequence terminate a bracketed paste.
        let clean = zeroize::Zeroizing::new(self.text.replace("\r\n", "\n"));
        let mut data = zeroize::Zeroizing::new(Vec::with_capacity(clean.len()));
        for ch in clean.chars() {
            if !ch.is_control() || matches!(ch, '\r' | '\n' | '\t') {
                data.extend_from_slice(ch.encode_utf8(&mut [0; 4]).as_bytes());
            }
        }
        if data.is_empty() {
            return None;
        }
        let mut output = zeroize::Zeroizing::new(vec![0; data.len() + 12]);
        let size = ghostty_vt::paste::encode(&mut data, current.bracketed, &mut output).ok()?;
        output.truncate(size);
        Some(output)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn paste_tracks_active_mode_and_original_context() {
        let mut terminal = crate::terminal_core::TerminalCore::new(24, 80);
        let old = terminal.paste_target();
        let pending = Review::new(old, zeroize::Zeroizing::new("old".into()));
        terminal.process(b"\x1b[?2004h");
        let target = terminal.paste_target();
        assert!(target.bracketed);
        assert!(pending.encode(target).is_none());
        let data = Review::new(
            target,
            zeroize::Zeroizing::new("one\r\ntwo\x1b[201~".into()),
        )
        .encode(target)
        .unwrap();
        assert_eq!(&data[..], b"\x1b[200~one\ntwo[201~\x1b[201~");
        terminal.process(b"\x1b]3008;start=abc;type=elevate\x07");
        assert!(terminal.paste_target().boundary);
        assert!(
            Review::new(target, zeroize::Zeroizing::new("old".into()))
                .encode(terminal.paste_target())
                .is_none()
        );
        let new = crate::terminal_core::TerminalCore::new(24, 80);
        assert_ne!(old, new.paste_target());
        let data = Review::new(old, zeroize::Zeroizing::new("one\ntwo".into()))
            .encode(old)
            .unwrap();
        assert_eq!(&data[..], b"one\rtwo");
    }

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
