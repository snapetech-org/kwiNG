// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};

const VERSION: u8 = 1;
const MAX_FILE_BYTES: usize = 128 * 1024;
const MAX_PROFILES: usize = 100;

#[derive(Clone, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Profile {
    pub name: String,
    pub host: String,
    pub port: u16,
    pub username: String,
    pub fingerprint: String,
    pub gateway_url: String,
}

#[derive(Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Document {
    version: u8,
    profiles: Vec<Profile>,
}

type ProfileMap = BTreeMap<String, Profile>;

fn valid_profile(profile: &Profile) -> bool {
    !profile.name.is_empty()
        && profile.name.len() <= 80
        && profile.name.trim() == profile.name
        && !profile.name.chars().any(char::is_control)
        && !profile.host.is_empty()
        && profile.host.len() <= 253
        && !profile.host.chars().any(|character| {
            character.is_control() || character.is_whitespace() || matches!(character, '/' | '\\')
        })
        && profile.port != 0
        && !profile.username.is_empty()
        && profile.username.len() <= 128
        && !profile.username.chars().any(char::is_control)
        && valid_fingerprint(&profile.fingerprint)
        && valid_gateway_url(&profile.gateway_url)
}

fn valid_gateway_url(value: &str) -> bool {
    if value.is_empty() {
        return true;
    }
    if value.len() > 2048 || value.chars().any(char::is_control) {
        return false;
    }
    let Ok(url) = url::Url::parse(value) else {
        return false;
    };
    url.scheme() == "https"
        && !url.host_str().unwrap_or_default().is_empty()
        && url.username().is_empty()
        && url.password().is_none()
        && url.path() == "/"
        && url.query().is_none()
        && url.fragment().is_none()
}

fn valid_fingerprint(value: &str) -> bool {
    value.len() == 50
        && value.starts_with("SHA256:")
        && value[7..]
            .chars()
            .all(|character| character.is_ascii_alphanumeric() || matches!(character, '+' | '/'))
}

fn parse(contents: &str) -> Option<ProfileMap> {
    if contents.len() > MAX_FILE_BYTES {
        return None;
    }
    let document = serde_json::from_str::<Document>(contents).ok()?;
    if document.version != VERSION || document.profiles.len() > MAX_PROFILES {
        return None;
    }
    let mut parsed = ProfileMap::new();
    for profile in document.profiles {
        if !valid_profile(&profile) || parsed.contains_key(&profile.name) {
            return None;
        }
        parsed.insert(profile.name.clone(), profile);
    }
    Some(parsed)
}

fn encode(profiles: &ProfileMap) -> Option<String> {
    let document = Document {
        version: VERSION,
        profiles: profiles.values().cloned().collect(),
    };
    let encoded = serde_json::to_string(&document).ok()?;
    (encoded.len() <= MAX_FILE_BYTES).then_some(encoded)
}

pub fn export_json() -> Result<String, &'static str> {
    let profiles = load().map_err(
        |_| "Could not read the saved connection profiles; the existing file was left untouched.",
    )?;
    encode(&profiles).ok_or("The saved profile file would be too large.")
}

pub fn import_json(contents: &str, replace_matching: bool) -> Result<usize, &'static str> {
    let incoming =
        parse(contents).ok_or("The profile file is invalid, unsupported, or too large.")?;
    let mut profiles = load().map_err(
        |_| "Could not read the saved connection profiles; the existing file was left untouched.",
    )?;
    let imported = merge(&mut profiles, incoming, replace_matching)?;
    let contents = encode(&profiles).ok_or("The saved profile file would be too large.")?;
    if storage::write(&contents) {
        Ok(imported)
    } else {
        Err("Could not save the imported connection profiles.")
    }
}

fn merge(
    profiles: &mut ProfileMap,
    incoming: ProfileMap,
    replace_matching: bool,
) -> Result<usize, &'static str> {
    if incoming.is_empty() {
        return Err("The import file contains no connection profiles.");
    }
    let conflicts = incoming
        .keys()
        .filter(|name| profiles.contains_key(*name))
        .count();
    if conflicts > 0 && !replace_matching {
        return Err(
            "The import contains matching profile names. Select Replace matching profiles to continue.",
        );
    }
    let total = profiles.len()
        + incoming
            .keys()
            .filter(|name| !profiles.contains_key(*name))
            .count();
    if total > MAX_PROFILES {
        return Err("The saved profile limit would be exceeded by this import.");
    }
    let count = incoming.len();
    profiles.extend(incoming);
    Ok(count)
}

pub fn list() -> Vec<Profile> {
    storage::read()
        .ok()
        .flatten()
        .as_deref()
        .and_then(parse)
        .unwrap_or_default()
        .into_values()
        .collect()
}

pub fn find(name: &str) -> Option<Profile> {
    storage::read()
        .ok()
        .flatten()
        .as_deref()
        .and_then(parse)
        .unwrap_or_default()
        .remove(name)
}

pub fn save(profile: Profile) -> Result<(), &'static str> {
    if !valid_profile(&profile) {
        return Err(
            "Profile details are invalid. Check its name, SSH endpoint, host pin, and HTTPS gateway URL.",
        );
    }
    let mut profiles = load().map_err(
        |_| "Could not read the saved connection profiles; the existing file was left untouched.",
    )?;
    if !profiles.contains_key(&profile.name) && profiles.len() >= MAX_PROFILES {
        return Err("The saved profile limit was reached. Remove a profile before saving another.");
    }
    profiles.insert(profile.name.clone(), profile);
    let contents = encode(&profiles).ok_or("The saved profile file would be too large.")?;
    if storage::write(&contents) {
        Ok(())
    } else {
        Err("Could not save the connection profile.")
    }
}

pub fn remove(name: &str) -> Result<bool, &'static str> {
    let mut profiles = load().map_err(
        |_| "Could not read the saved connection profiles; the existing file was left untouched.",
    )?;
    if profiles.remove(name).is_none() {
        return Ok(false);
    }
    let contents = encode(&profiles).ok_or("The saved profile file would be too large.")?;
    if storage::write(&contents) {
        Ok(true)
    } else {
        Err("Could not update the saved connection profiles.")
    }
}

fn load() -> Result<ProfileMap, ()> {
    match storage::read().map_err(|_| ())? {
        Some(contents) => parse(&contents).ok_or(()),
        None => Ok(ProfileMap::new()),
    }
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
            .then(|| base.join("kwing-slint/connection-profiles.json"))
    }

    pub fn read() -> Result<Option<String>, ()> {
        let path = file().ok_or(())?;
        let metadata = match fs::metadata(&path) {
            Ok(metadata) => metadata,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
            Err(_) => return Err(()),
        };
        if metadata.len() > super::MAX_FILE_BYTES as u64 || !metadata.is_file() {
            return Err(());
        }
        fs::read_to_string(path).map(Some).map_err(|_| ())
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
        export function readSavedConnectionProfiles() {
            try { return localStorage.getItem("kwing-slint.connection-profiles"); }
            catch { return "__KWING_STORAGE_ERROR__"; }
        }
        export function writeSavedConnectionProfiles(value) {
            try { localStorage.setItem("kwing-slint.connection-profiles", value); return true; }
            catch { return false; }
        }
    "#)]
    extern "C" {
        #[wasm_bindgen(js_name = readSavedConnectionProfiles)]
        fn read_raw() -> Option<String>;
        #[wasm_bindgen(js_name = writeSavedConnectionProfiles)]
        pub fn write(contents: &str) -> bool;
    }

    pub fn read() -> Result<Option<String>, ()> {
        match read_raw() {
            Some(contents) if contents == "__KWING_STORAGE_ERROR__" => Err(()),
            contents => Ok(contents),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const KEY: &str = "SHA256:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";

    fn profile(name: &str) -> Profile {
        Profile {
            name: name.to_owned(),
            host: "shell.example".to_owned(),
            port: 2222,
            username: "keith".to_owned(),
            fingerprint: KEY.to_owned(),
            gateway_url: "https://gateway.example".to_owned(),
        }
    }

    #[test]
    fn versioned_profile_documents_round_trip_and_sort() {
        let mut profiles = ProfileMap::new();
        profiles.insert("zeta".to_owned(), profile("zeta"));
        profiles.insert("alpha".to_owned(), profile("alpha"));
        let encoded = encode(&profiles).unwrap();
        let parsed = parse(&encoded).unwrap();
        assert_eq!(parsed, profiles);
        assert_eq!(
            parsed.keys().map(String::as_str).collect::<Vec<_>>(),
            ["alpha", "zeta"]
        );
    }

    #[test]
    fn rejects_unsupported_versions_invalid_endpoints_and_unbounded_files() {
        assert!(parse(r#"{"version":2,"profiles":[]}"#).is_none());
        assert!(parse(&"x".repeat(MAX_FILE_BYTES + 1)).is_none());
        assert!(parse(r#"{"version":1,"profiles":[{"name":"bad","host":"bad host","port":22,"username":"user","fingerprint":"SHA256:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA","gateway_url":""}]}"#).is_none());
        let duplicate = profile("same");
        assert!(
            parse(
                &serde_json::to_string(&Document {
                    version: VERSION,
                    profiles: vec![duplicate.clone(), duplicate],
                })
                .unwrap()
            )
            .is_none()
        );
        let mut invalid = profile("bad");
        invalid.gateway_url = "http://gateway.example".to_owned();
        assert!(!valid_profile(&invalid));
        invalid = profile("bad");
        invalid.gateway_url = "https://user:token@gateway.example".to_owned();
        assert!(!valid_profile(&invalid));
        invalid = profile("bad");
        invalid.gateway_url = "https://gateway.example/?token=secret".to_owned();
        assert!(!valid_profile(&invalid));
        invalid = profile("bad");
        invalid.gateway_url = "https://gateway.example/private".to_owned();
        assert!(!valid_profile(&invalid));
        invalid = profile("bad");
        invalid.fingerprint = "SHA256:bad".to_owned();
        assert!(!valid_profile(&invalid));
        invalid = profile("bad\nname");
        assert!(!valid_profile(&invalid));
    }

    #[test]
    fn profile_document_does_not_contain_authentication_secrets() {
        let encoded = encode(&ProfileMap::from([(
            profile("prod").name.clone(),
            profile("prod"),
        )]))
        .unwrap();
        assert!(!encoded.contains("password"));
        assert!(!encoded.contains("token"));
        assert!(encoded.contains("fingerprint"));
    }

    #[test]
    fn imports_merge_without_replacing_profiles_unless_requested() {
        let original = profile("prod");
        let mut profiles = ProfileMap::from([("prod".to_owned(), original.clone())]);
        let mut changed = profile("prod");
        changed.host = "replacement.example".to_owned();
        assert!(
            merge(
                &mut profiles,
                ProfileMap::from([("prod".to_owned(), changed.clone())]),
                false
            )
            .is_err()
        );
        assert_eq!(profiles.get("prod"), Some(&original));
        assert_eq!(
            merge(
                &mut profiles,
                ProfileMap::from([("prod".to_owned(), changed.clone())]),
                true
            ),
            Ok(1)
        );
        assert_eq!(profiles.get("prod"), Some(&changed));
    }

    #[test]
    fn import_merge_enforces_profile_count_and_nonempty_documents() {
        let mut profiles = ProfileMap::new();
        assert!(merge(&mut profiles, ProfileMap::new(), false).is_err());
        for index in 0..MAX_PROFILES {
            let name = format!("profile-{index}");
            profiles.insert(name.clone(), profile(&name));
        }
        assert!(
            merge(
                &mut profiles,
                ProfileMap::from([("extra".to_owned(), profile("extra"))]),
                false
            )
            .is_err()
        );
        assert_eq!(profiles.len(), MAX_PROFILES);
    }
}
