// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
//! Only explicit local UI requests reach this module. Never construct argv
//! from terminal output or retry a rejected request with another provider.
use std::os::unix::fs::MetadataExt;
use std::path::Path;

fn installed(name: &str) -> Option<String> {
    if !matches!(name, "run0" | "sudo" | "doas") {
        return None;
    }
    [
        "/usr/bin",
        "/bin",
        "/usr/local/bin",
        "/usr/sbin",
        "/usr/local/sbin",
        "/run/current-system/sw/bin",
    ]
    .iter()
    .map(|dir| format!("{dir}/{name}"))
    .find(|path| {
        std::fs::metadata(path).is_ok_and(|m| m.is_file() && m.uid() == 0 && m.mode() & 0o111 != 0)
    })
}

fn build(
    provider: &str,
    user: &str,
    file: &str,
    systemd: bool,
    lookup: impl Fn(&str) -> Option<String>,
) -> Option<Vec<String>> {
    if user.is_empty()
        || user.len() > 64
        || !user.bytes().enumerate().all(|(i, c)| {
            c.is_ascii_alphabetic()
                || c == b'_'
                || (i != 0 && (c.is_ascii_digit() || b".-".contains(&c)))
        })
    {
        return None;
    }
    if !file.is_empty() {
        if !Path::new(file).is_absolute() || file.trim() != file || file.len() > 4096
            || file.chars().any(|c| c.is_control() || matches!(c, '\u{061c}' | '\u{200b}'..='\u{200f}' | '\u{2028}'..='\u{202e}' | '\u{2060}'..='\u{206f}' | '\u{feff}')) {
            return None;
        }
        return Some(vec![
            lookup("sudo")?,
            "-e".into(),
            "-u".into(),
            user.into(),
            "--".into(),
            file.into(),
        ]);
    }
    let name = match provider {
        "auto" if systemd && lookup("run0").is_some() => "run0",
        "auto" if lookup("sudo").is_some() => "sudo",
        "auto" => "doas",
        "run0" | "sudo" | "doas" => provider,
        _ => return None,
    };
    let mut argv = vec![lookup(name)?, "-u".into(), user.into()];
    match name {
        "sudo" => argv.push("-i".into()),
        "doas" => argv.extend(["/bin/sh".into(), "-l".into()]),
        _ => {}
    }
    Some(argv)
}

pub fn command(provider: &str, user: &str, file: &str) -> Option<Vec<String>> {
    build(
        provider,
        user,
        file,
        Path::new("/run/systemd/system").is_dir(),
        installed,
    )
}

pub fn preview(argv: &[String]) -> String {
    serde_json::to_string(argv).unwrap_or_default()
}

#[cfg(test)]
mod tests {
    use super::*;
    fn all(name: &str) -> Option<String> {
        Some(format!("/usr/bin/{name}"))
    }

    #[test]
    fn provider_selection_and_shell_boundaries() {
        assert_eq!(
            build("auto", "root", "", true, all).unwrap(),
            ["/usr/bin/run0", "-u", "root"]
        );
        assert_eq!(
            build("auto", "svc", "", false, all).unwrap(),
            ["/usr/bin/sudo", "-u", "svc", "-i"]
        );
        assert_eq!(
            build("doas", "svc", "", false, all).unwrap(),
            ["/usr/bin/doas", "-u", "svc", "/bin/sh", "-l"]
        );
        assert!(
            build("run0", "root", "", true, |name| if name == "run0" {
                None
            } else {
                all(name)
            })
            .is_none()
        );
        assert_eq!(
            build("auto", "root", "", true, |n| (n == "doas")
                .then(|| n.to_string()))
            .unwrap()[0],
            "doas"
        );
        assert!(build("other", "root", "", true, all).is_none());
        for user in ["", "-i", "a b", "a\nb", "$(id)", "user;id"] {
            assert!(build("sudo", user, "", false, all).is_none());
        }
    }
    #[test]
    fn protected_edit_preserves_one_literal_filename() {
        let path = "/etc/name with spaces; $HOME";
        assert_eq!(
            build("run0", "root", path, true, all).unwrap(),
            ["/usr/bin/sudo", "-e", "-u", "root", "--", path]
        );
        for path in ["relative", "--help", "/etc/bad\npath", "/etc/\u{202e}bad"] {
            assert!(build("sudo", "root", path, true, all).is_none());
        }
    }
}
