// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

/// Encode a Slint key press for both the local PTY and the browser SSH client.
/// Only the key handler supplies a name. IME commits and pasted text never do.
pub fn encode(
    text: &str,
    name: &str,
    control: bool,
    alt: bool,
    shift: bool,
    application_cursor: bool,
) -> Vec<u8> {
    let shift = shift || name == "backtab";
    let modifier = 1 + u8::from(shift) + 2 * u8::from(alt) + 4 * u8::from(control);
    let cursor = |suffix: char, application: bool| {
        if modifier != 1 {
            format!("\x1b[1;{modifier}{suffix}").into_bytes()
        } else if application {
            vec![0x1b, b'O', suffix as u8]
        } else {
            vec![0x1b, b'[', suffix as u8]
        }
    };
    let tilde = |number: u8| {
        if modifier == 1 {
            format!("\x1b[{number}~").into_bytes()
        } else {
            format!("\x1b[{number};{modifier}~").into_bytes()
        }
    };

    match name {
        "up" => return cursor('A', application_cursor),
        "down" => return cursor('B', application_cursor),
        "right" => return cursor('C', application_cursor),
        "left" => return cursor('D', application_cursor),
        "home" => return cursor('H', application_cursor),
        "end" => return cursor('F', application_cursor),
        "insert" => return tilde(2),
        "delete" => return tilde(3),
        "page-up" | "history-up" => return tilde(5),
        "page-down" | "history-down" => return tilde(6),
        "tab" | "backtab" if modifier == 2 => return b"\x1b[Z".to_vec(),
        "tab" | "backtab" if control || shift => {
            return format!("\x1b[27;{modifier};9~").into_bytes();
        }
        "enter" if control || shift => return format!("\x1b[27;{modifier};13~").into_bytes(),
        key if key.starts_with('f') => {
            return match key[1..].parse::<u8>() {
                Ok(n @ 1..=4) => cursor(char::from(b'P' + n - 1), true),
                Ok(n @ 5..=24) => {
                    let codes = [
                        15, 17, 18, 19, 20, 21, 23, 24, 25, 26, 28, 29, 31, 32, 33, 34, 42, 43, 44,
                        45,
                    ];
                    tilde(codes[usize::from(n - 5)])
                }
                _ => Vec::new(),
            };
        }
        _ => {}
    }

    let value = match name {
        "enter" => "\r",
        "backspace" if control => "\x08",
        "backspace" => "\x7f",
        "tab" => "\t",
        "escape" => "\x1b",
        "" => text,
        _ => return Vec::new(),
    };
    if value.is_empty() {
        return Vec::new();
    }
    let mut bytes = Vec::with_capacity(value.len() + 1);
    if alt {
        bytes.push(0x1b);
    }
    if control && name.is_empty() && value.len() == 1 {
        let ch = value.as_bytes()[0].to_ascii_lowercase();
        // Never collapse a copy attempt into an interrupt.
        if shift && matches!(ch, b'c' | 3) {
            return format!("\x1b[99;{modifier}u").into_bytes();
        }
        let byte = match ch {
            b'a'..=b'z' => ch - b'a' + 1,
            b' ' | b'@' | b'2' => 0,
            b'3'..=b'7' => ch - b'3' + 27,
            b'[' | b'\\' | b']' | b'^' | b'_' => ch & 0x1f,
            b'/' => 31,
            b'?' | b'8' => 127,
            0..=31 | 127 => ch,
            _ => return format!("\x1b[{};{modifier}u", ch).into_bytes(),
        };
        bytes.push(byte);
    } else {
        bytes.extend_from_slice(value.as_bytes());
    }
    bytes
}

#[cfg(test)]
mod tests {
    use super::encode;

    #[test]
    fn literal_commits_cannot_become_terminal_commands() {
        for text in ["home", "up", "enter", "f1", "history-up", "é水"] {
            assert_eq!(encode(text, "", false, false, false, true), text.as_bytes());
        }
    }

    #[test]
    fn control_bytes_keep_the_alt_prefix() {
        for ch in b'a'..=b'z' {
            let text = char::from(ch).to_string();
            assert_eq!(encode(&text, "", true, false, false, false), [ch - 96]);
            assert_eq!(encode(&text, "", true, true, false, false), [27, ch - 96]);
        }
        assert_eq!(encode(" ", "", true, false, false, false), [0]);
        assert_eq!(encode("?", "", true, false, true, false), [127]);
        assert_eq!(encode("C", "", true, false, true, false), b"\x1b[99;6u");
        assert_eq!(encode("\x03", "", true, false, true, false), b"\x1b[99;6u");
        assert_eq!(
            encode("é", "", false, true, false, false),
            "\x1bé".as_bytes()
        );
    }

    #[test]
    fn navigation_and_function_keys_keep_modifiers() {
        assert_eq!(encode("", "tab", false, false, true, false), b"\x1b[Z");
        assert_eq!(
            encode("", "backtab", true, false, true, false),
            b"\x1b[27;6;9~"
        );
        assert_eq!(encode("", "left", true, false, false, true), b"\x1b[1;5D");
        assert_eq!(encode("", "right", false, true, true, false), b"\x1b[1;4C");
        assert_eq!(encode("", "up", false, false, false, true), b"\x1bOA");
        assert_eq!(
            encode("", "history-up", false, false, true, false),
            b"\x1b[5;2~"
        );
        assert_eq!(
            encode("", "page-down", true, true, true, false),
            b"\x1b[6;8~"
        );
        assert_eq!(encode("", "f3", false, false, false, false), b"\x1bOR");
        assert_eq!(encode("", "f6", true, false, false, false), b"\x1b[17;5~");
        assert_eq!(encode("", "f24", false, false, false, false), b"\x1b[45~");
    }
}
