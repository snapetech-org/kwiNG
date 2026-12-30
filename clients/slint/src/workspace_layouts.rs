// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};

use crate::pane_layout::{PaneLayout, PaneTemplate};

const VERSION: u8 = 1;
const MAX_FILE_BYTES: usize = 64 * 1024;
const MAX_LAYOUTS: usize = 32;

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Layout {
    pub name: String,
    pub root: PaneTemplate,
    pub active_pane: usize,
}

#[derive(Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Document {
    version: u8,
    layouts: Vec<Layout>,
}

type LayoutMap = BTreeMap<String, Layout>;

fn valid_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= 80
        && name.trim() == name
        && !name.chars().any(char::is_control)
}

fn valid_layout(layout: &Layout) -> bool {
    if !valid_name(&layout.name) {
        return false;
    }
    let count = layout.root.pane_count();
    if !(1..=4).contains(&count) || layout.active_pane >= count {
        return false;
    }
    let ids = (1..=count).map(|id| id as i32).collect::<Vec<_>>();
    PaneLayout::from_template(&layout.root, &ids, layout.active_pane).is_some()
}

fn parse(contents: &str) -> Option<LayoutMap> {
    if contents.len() > MAX_FILE_BYTES {
        return None;
    }
    let document = serde_json::from_str::<Document>(contents).ok()?;
    if document.version != VERSION || document.layouts.len() > MAX_LAYOUTS {
        return None;
    }
    let mut parsed = LayoutMap::new();
    for layout in document.layouts {
        if !valid_layout(&layout) || parsed.contains_key(&layout.name) {
            return None;
        }
        parsed.insert(layout.name.clone(), layout);
    }
    Some(parsed)
}

fn encode(layouts: &LayoutMap) -> Option<String> {
    let document = Document {
        version: VERSION,
        layouts: layouts.values().cloned().collect(),
    };
    let encoded = serde_json::to_string(&document).ok()?;
    (encoded.len() <= MAX_FILE_BYTES).then_some(encoded)
}

fn load() -> Result<LayoutMap, ()> {
    match storage::read().map_err(|_| ())? {
        Some(contents) => parse(&contents).ok_or(()),
        None => Ok(LayoutMap::new()),
    }
}

pub fn parse_json(contents: &str) -> Result<Vec<Layout>, &'static str> {
    parse(contents)
        .map(|layouts| layouts.into_values().collect())
        .ok_or("The layout file is invalid, unsupported, or too large.")
}

pub fn export_json() -> Result<String, &'static str> {
    let layouts = load()
        .map_err(|_| "Could not read saved layouts; the existing file was left untouched.")?;
    encode(&layouts).ok_or("The saved layout file would be too large.")
}

pub fn import_json(contents: &str, replace_matching: bool) -> Result<usize, &'static str> {
    let incoming = parse_json(contents)?;
    if incoming.is_empty() {
        return Err("The import contains no saved layouts.");
    }
    let mut layouts = load()
        .map_err(|_| "Could not read saved layouts; the existing file was left untouched.")?;
    let conflicts = incoming
        .iter()
        .filter(|layout| layouts.contains_key(&layout.name))
        .count();
    if conflicts > 0 && !replace_matching {
        return Err(
            "The import contains matching layout names. Select Replace matching layouts to continue.",
        );
    }
    let total = layouts.len()
        + incoming
            .iter()
            .filter(|layout| !layouts.contains_key(&layout.name))
            .count();
    if total > MAX_LAYOUTS {
        return Err("The saved layout limit would be exceeded by this import.");
    }
    let count = incoming.len();
    for layout in incoming {
        layouts.insert(layout.name.clone(), layout);
    }
    let contents = encode(&layouts).ok_or("The saved layout file would be too large.")?;
    if storage::write(&contents) {
        Ok(count)
    } else {
        Err("Could not save the imported workspace layouts.")
    }
}

pub fn list() -> Vec<Layout> {
    storage::read()
        .ok()
        .flatten()
        .as_deref()
        .and_then(parse)
        .unwrap_or_default()
        .into_values()
        .collect()
}

pub fn find(name: &str) -> Option<Layout> {
    list().into_iter().find(|layout| layout.name == name)
}

pub fn save(layout: Layout) -> Result<(), &'static str> {
    if !valid_layout(&layout) {
        return Err("Layout details are invalid. Use a name and one to four panes.");
    }
    let mut layouts = load()
        .map_err(|_| "Could not read saved layouts; the existing file was left untouched.")?;
    if !layouts.contains_key(&layout.name) && layouts.len() >= MAX_LAYOUTS {
        return Err("The saved layout limit was reached. Remove a layout before saving another.");
    }
    layouts.insert(layout.name.clone(), layout);
    let contents = encode(&layouts).ok_or("The saved layout file would be too large.")?;
    if storage::write(&contents) {
        Ok(())
    } else {
        Err("Could not save the workspace layout.")
    }
}

pub fn remove(name: &str) -> Result<bool, &'static str> {
    let mut layouts = load()
        .map_err(|_| "Could not read saved layouts; the existing file was left untouched.")?;
    if layouts.remove(name).is_none() {
        return Ok(false);
    }
    let contents = encode(&layouts).ok_or("The saved layout file would be too large.")?;
    if storage::write(&contents) {
        Ok(true)
    } else {
        Err("Could not remove the workspace layout.")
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
            .then(|| base.join("kwing-slint/workspace-layouts.json"))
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
        export function read() {
            try { return localStorage.getItem("kwing-slint.workspace-layouts"); }
            catch { return null; }
        }
        export function write(value) {
            try { localStorage.setItem("kwing-slint.workspace-layouts", value); return true; }
            catch { return false; }
        }
    "#)]
    extern "C" {
        #[wasm_bindgen(js_name = read)]
        fn read_raw() -> Option<String>;
        pub fn write(value: &str) -> bool;
    }

    pub fn read() -> Result<Option<String>, ()> {
        let value = read_raw();
        if value
            .as_ref()
            .is_some_and(|contents| contents.len() > super::MAX_FILE_BYTES)
        {
            return Err(());
        }
        Ok(value)
    }
}
