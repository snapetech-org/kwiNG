// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use crate::pane_layout::{PaneLayout, PaneTemplate};
use serde::{Deserialize, Serialize};

const VERSION: u8 = 1;
const MAX_FILE_BYTES: usize = 64 * 1024;
const MAX_SETS: usize = 16;
const MAX_WINDOWS: usize = 8;

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct WindowLayout {
    pub root: PaneTemplate,
    pub active_pane: usize,
    pub local_shell_panes: Vec<bool>,
}

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct WorkspaceSet {
    pub name: String,
    pub windows: Vec<WindowLayout>,
}

#[derive(Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Document {
    version: u8,
    sets: Vec<WorkspaceSet>,
}

#[derive(Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct RecoveryDocument {
    version: u8,
    windows: Vec<WindowLayout>,
}

fn valid_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= 80
        && name.trim() == name
        && !name.chars().any(char::is_control)
}

fn valid_window(window: &WindowLayout) -> bool {
    let count = window.root.pane_count();
    if !(1..=4).contains(&count)
        || window.active_pane >= count
        || window.local_shell_panes.len() != count
    {
        return false;
    }
    let ids = (1..=count).map(|id| id as i32).collect::<Vec<_>>();
    PaneLayout::from_template(&window.root, &ids, window.active_pane).is_some()
}

fn valid_windows(windows: &[WindowLayout]) -> bool {
    !windows.is_empty() && windows.len() <= MAX_WINDOWS && windows.iter().all(valid_window)
}

fn valid_set(set: &WorkspaceSet) -> bool {
    valid_name(&set.name) && valid_windows(&set.windows)
}

fn parse(contents: &str) -> Option<Vec<WorkspaceSet>> {
    if contents.len() > MAX_FILE_BYTES {
        return None;
    }
    let document = serde_json::from_str::<Document>(contents).ok()?;
    if document.version != VERSION || document.sets.len() > MAX_SETS {
        return None;
    }
    let mut names = std::collections::BTreeSet::new();
    if document
        .sets
        .iter()
        .any(|set| !valid_set(set) || !names.insert(set.name.as_str()))
    {
        return None;
    }
    Some(document.sets)
}

fn encode(sets: &[WorkspaceSet]) -> Option<String> {
    if sets.len() > MAX_SETS || sets.iter().any(|set| !valid_set(set)) {
        return None;
    }
    let document = Document {
        version: VERSION,
        sets: sets.to_vec(),
    };
    let encoded = serde_json::to_string(&document).ok()?;
    (encoded.len() <= MAX_FILE_BYTES).then_some(encoded)
}

fn recovery_json(windows: &[WindowLayout]) -> Option<String> {
    if !valid_windows(windows) {
        return None;
    }
    let encoded = serde_json::to_string(&RecoveryDocument {
        version: VERSION,
        windows: windows.to_vec(),
    })
    .ok()?;
    (encoded.len() <= MAX_FILE_BYTES).then_some(encoded)
}

fn parse_recovery(contents: &str) -> Option<Vec<WindowLayout>> {
    if contents.len() > MAX_FILE_BYTES {
        return None;
    }
    let recovery = serde_json::from_str::<RecoveryDocument>(contents).ok()?;
    (recovery.version == VERSION && valid_windows(&recovery.windows)).then_some(recovery.windows)
}

fn load_sets() -> Result<Vec<WorkspaceSet>, ()> {
    match storage::read("workspace-sets.json")? {
        Some(contents) => parse(&contents).ok_or(()),
        None => Ok(Vec::new()),
    }
}

pub fn list() -> Vec<WorkspaceSet> {
    storage::read("workspace-sets.json")
        .ok()
        .flatten()
        .as_deref()
        .and_then(parse)
        .unwrap_or_default()
}

#[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
pub fn find(name: &str) -> Option<WorkspaceSet> {
    list().into_iter().find(|set| set.name == name)
}

pub fn save(set: WorkspaceSet) -> Result<(), &'static str> {
    if !valid_set(&set) {
        return Err("Workspace set details are invalid. Use a name and one to eight windows.");
    }
    let mut sets = load_sets().map_err(
        |_| "Could not read saved workspace sets; the existing file was left untouched.",
    )?;
    if !sets.iter().any(|saved| saved.name == set.name) && sets.len() >= MAX_SETS {
        return Err(
            "The saved workspace set limit was reached. Remove a set before saving another.",
        );
    }
    if let Some(existing) = sets.iter_mut().find(|saved| saved.name == set.name) {
        *existing = set;
    } else {
        sets.push(set);
    }
    let contents = encode(&sets).ok_or("The saved workspace set file would be too large.")?;
    if storage::write("workspace-sets.json", &contents) {
        Ok(())
    } else {
        Err("Could not save the workspace set.")
    }
}

pub fn remove(name: &str) -> Result<bool, &'static str> {
    let mut sets = load_sets().map_err(
        |_| "Could not read saved workspace sets; the existing file was left untouched.",
    )?;
    let count = sets.len();
    sets.retain(|set| set.name != name);
    if sets.len() == count {
        return Ok(false);
    }
    let contents = encode(&sets).ok_or("The saved workspace set file would be too large.")?;
    if storage::write("workspace-sets.json", &contents) {
        Ok(true)
    } else {
        Err("Could not remove the workspace set.")
    }
}

pub fn export_json() -> Result<String, &'static str> {
    let sets = load_sets().map_err(
        |_| "Could not read saved workspace sets; the existing file was left untouched.",
    )?;
    encode(&sets).ok_or("The saved workspace set file would be too large.")
}

pub fn parse_json(contents: &str) -> Result<Vec<WorkspaceSet>, &'static str> {
    parse(contents).ok_or("The workspace set file is invalid, unsupported, or too large.")
}

pub fn import_json(contents: &str, replace_matching: bool) -> Result<usize, &'static str> {
    let incoming = parse_json(contents)?;
    if incoming.is_empty() {
        return Err("The import contains no saved workspace sets.");
    }
    let mut sets = load_sets().map_err(
        |_| "Could not read saved workspace sets; the existing file was left untouched.",
    )?;
    let collisions = incoming
        .iter()
        .filter(|set| sets.iter().any(|saved| saved.name == set.name))
        .count();
    if collisions > 0 && !replace_matching {
        return Err(
            "The import contains matching set names. Select Replace matching sets to continue.",
        );
    }
    let total = sets.len()
        + incoming
            .iter()
            .filter(|set| !sets.iter().any(|saved| saved.name == set.name))
            .count();
    if total > MAX_SETS {
        return Err("The saved workspace set limit would be exceeded by this import.");
    }
    let count = incoming.len();
    for set in incoming {
        if let Some(saved) = sets.iter_mut().find(|saved| saved.name == set.name) {
            *saved = set;
        } else {
            sets.push(set);
        }
    }
    let contents = encode(&sets).ok_or("The saved workspace set file would be too large.")?;
    if storage::write("workspace-sets.json", &contents) {
        Ok(count)
    } else {
        Err("Could not save the imported workspace sets.")
    }
}

pub fn save_recovery(windows: &[WindowLayout]) -> bool {
    let Some(contents) = recovery_json(windows) else {
        return false;
    };
    if storage::read("workspace-recovery.json")
        .ok()
        .flatten()
        .as_deref()
        == Some(&contents)
    {
        return true;
    }
    storage::write("workspace-recovery.json", &contents)
}

pub fn load_recovery() -> Option<Vec<WindowLayout>> {
    storage::read("workspace-recovery.json")
        .ok()
        .flatten()
        .as_deref()
        .and_then(parse_recovery)
}

pub fn clear_recovery() {
    let _ = storage::remove("workspace-recovery.json");
}

#[cfg(not(target_arch = "wasm32"))]
mod storage {
    use std::{fs, path::PathBuf};

    fn file(name: &str) -> Option<PathBuf> {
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
            .then(|| base.join("kwing-slint").join(name))
    }

    pub fn read(name: &str) -> Result<Option<String>, ()> {
        let path = file(name).ok_or(())?;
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

    pub fn write(name: &str, contents: &str) -> bool {
        if contents.len() > super::MAX_FILE_BYTES {
            return false;
        }
        let Some(path) = file(name) else { return false };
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

    pub fn remove(name: &str) -> Result<(), ()> {
        let Some(path) = file(name) else {
            return Err(());
        };
        match fs::remove_file(path) {
            Ok(()) => Ok(()),
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(()),
            Err(_) => Err(()),
        }
    }
}
