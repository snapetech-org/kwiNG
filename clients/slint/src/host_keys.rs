// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::collections::BTreeMap;

const MAX_FILE_BYTES: usize = 64 * 1024;
const MAX_HOSTS: usize = 200;

type HostKeyMap = BTreeMap<(String, u16), String>;

fn valid_fingerprint(value: &str) -> bool {
    value.len() == 50
        && value.starts_with("SHA256:")
        && value[7..]
            .chars()
            .all(|character| character.is_ascii_alphanumeric() || matches!(character, '+' | '/'))
}

fn valid_host(host: &str) -> bool {
    !host.is_empty()
        && host.len() <= 253
        && !host.chars().any(|character| {
            character.is_control() || character.is_whitespace() || matches!(character, '/' | '\\')
        })
}

fn parse(contents: &str) -> HostKeyMap {
    if contents.len() > MAX_FILE_BYTES {
        return HostKeyMap::new();
    }
    contents
        .lines()
        .filter_map(|line| {
            let mut fields = line.split('\t');
            let host = fields.next()?;
            let port = fields.next()?.parse::<u16>().ok()?;
            let fingerprint = fields.next()?;
            if fields.next().is_some()
                || !valid_host(host)
                || port == 0
                || !valid_fingerprint(fingerprint)
            {
                return None;
            }
            Some(((host.to_owned(), port), fingerprint.to_owned()))
        })
        .take(MAX_HOSTS)
        .collect()
}

fn encode(entries: &HostKeyMap) -> String {
    entries
        .iter()
        .take(MAX_HOSTS)
        .map(|((host, port), fingerprint)| format!("{host}\t{port}\t{fingerprint}\n"))
        .collect()
}

pub fn lookup(host: &str, port: u16) -> Option<String> {
    storage::read()
        .as_deref()
        .and_then(|contents| parse(contents).remove(&(host.to_owned(), port)))
}

pub fn remember(host: &str, port: u16, fingerprint: &str) -> bool {
    if !valid_host(host) || port == 0 || !valid_fingerprint(fingerprint) {
        return false;
    }
    let mut entries = storage::read().as_deref().map(parse).unwrap_or_default();
    let key = (host.to_owned(), port);
    if !entries.contains_key(&key)
        && entries.len() >= MAX_HOSTS
        && let Some(first_key) = entries.keys().next().cloned()
    {
        entries.remove(&first_key);
    }
    entries.insert(key, fingerprint.to_owned());
    storage::write(&encode(&entries))
}

#[cfg(not(target_arch = "wasm32"))]
mod storage {
    use std::{fs, path::PathBuf};

    fn file() -> Option<PathBuf> {
        #[cfg(target_os = "android")]
        let base = crate::appearance::DATA_DIR.get()?.clone();
        #[cfg(target_os = "windows")]
        let base = PathBuf::from(std::env::var_os("APPDATA")?);
        #[cfg(target_vendor = "apple")]
        let base = PathBuf::from(std::env::var_os("HOME")?).join("Library/Application Support");
        #[cfg(not(any(target_os = "android", target_os = "windows", target_vendor = "apple")))]
        let base = std::env::var_os("XDG_CONFIG_HOME")
            .map(PathBuf::from)
            .filter(|path| path.is_absolute())
            .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))?;
        base.is_absolute()
            .then(|| base.join("kwing-slint/known-host-keys"))
    }

    pub fn read() -> Option<String> {
        let path = file()?;
        let metadata = fs::metadata(&path).ok()?;
        if metadata.len() > super::MAX_FILE_BYTES as u64 || !metadata.is_file() {
            return None;
        }
        fs::read_to_string(path).ok()
    }

    pub fn write(contents: &str) -> bool {
        if contents.len() > super::MAX_FILE_BYTES {
            return false;
        }
        let Some(path) = file() else { return false };
        let Some(parent) = path.parent() else {
            return false;
        };
        if fs::create_dir_all(parent).is_err() {
            return false;
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            if fs::set_permissions(parent, fs::Permissions::from_mode(0o700)).is_err() {
                return false;
            }
        }
        let pending = path.with_extension(format!("{}.tmp", std::process::id()));
        if fs::write(&pending, contents).is_err() {
            return false;
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            if fs::set_permissions(&pending, fs::Permissions::from_mode(0o600)).is_err() {
                let _ = fs::remove_file(pending);
                return false;
            }
        }
        if fs::rename(&pending, path).is_err() {
            let _ = fs::remove_file(pending);
            return false;
        }
        true
    }
}

#[cfg(target_arch = "wasm32")]
mod storage {
    use wasm_bindgen::prelude::*;

    #[wasm_bindgen(inline_js = r#"
        export function readKnownHostKeys() {
            try { return localStorage.getItem("kwing-slint.known-host-keys"); }
            catch { return null; }
        }
        export function writeKnownHostKeys(value) {
            try { localStorage.setItem("kwing-slint.known-host-keys", value); return true; }
            catch { return false; }
        }
    "#)]
    extern "C" {
        #[wasm_bindgen(js_name = readKnownHostKeys)]
        pub fn read() -> Option<String>;
        #[wasm_bindgen(js_name = writeKnownHostKeys)]
        pub fn write(contents: &str) -> bool;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const KEY_A: &str = "SHA256:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
    const KEY_B: &str = "SHA256:BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB";

    #[test]
    fn parses_only_bounded_valid_host_pins() {
        let contents = format!(
            "host.example\t22\t{KEY_A}\n[2001:db8::1]\t2222\t{KEY_B}\n\
             bad-host\t0\t{KEY_A}\n\
             bad host\t22\t{KEY_A}\n\
             bad/host\t22\t{KEY_A}\n\
             bad-host\t22\tSHA256:bad\n\
             bad-host\t22\t{KEY_A}\textra\n"
        );
        let entries = parse(&contents);
        assert_eq!(entries.len(), 2);
        assert_eq!(
            entries.get(&("host.example".to_owned(), 22)),
            Some(&KEY_A.to_owned())
        );
        assert_eq!(
            entries.get(&("[2001:db8::1]".to_owned(), 2222)),
            Some(&KEY_B.to_owned())
        );
    }

    #[test]
    fn rejects_unbounded_storage_and_invalid_pins() {
        assert!(parse(&"x".repeat(MAX_FILE_BYTES + 1)).is_empty());
        assert!(!valid_fingerprint("SHA256:bad"));
        assert!(!valid_fingerprint(
            "SHA256:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="
        ));
    }

    #[test]
    fn caps_the_number_of_saved_host_pins() {
        let contents: String = (0..=MAX_HOSTS)
            .map(|index| format!("host-{index}.example\t22\t{KEY_A}\n"))
            .collect();
        assert_eq!(parse(&contents).len(), MAX_HOSTS);
    }

    #[test]
    fn encoding_is_stable_and_round_trips() {
        let mut entries = HostKeyMap::new();
        entries.insert(("b.example".to_owned(), 22), KEY_B.to_owned());
        entries.insert(("a.example".to_owned(), 2200), KEY_A.to_owned());
        let encoded = encode(&entries);
        assert!(encoded.starts_with("a.example\t2200\t"));
        assert_eq!(parse(&encoded), entries);
    }
}
