// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use slint::ComponentHandle;

// 10.5 pt at 96 logical pixels per inch preserves the original 14 px display.
pub const INITIAL_POINTS: f32 = 10.5;
pub const DEFAULT_THEME: &str = "Dark";
thread_local! {
    static SELECTED_TRANSLATION: std::cell::Cell<Option<&'static str>> = const {
        std::cell::Cell::new(None)
    };
}
const LOCALES: &[(&str, &str)] = &[
    ("ar", "العربية"),
    ("az", "Azərbaycan dili"),
    ("bg", "Български"),
    ("bn", "বাংলা"),
    ("ca", "Català"),
    ("ca@valencia", "Català (valencià)"),
    ("cs", "Čeština"),
    ("da", "Dansk"),
    ("de", "Deutsch"),
    ("en", "English"),
    ("es", "Español"),
    ("fa", "فارسی"),
    ("fi", "Suomi"),
    ("fr", "Français"),
    ("he", "עברית"),
    ("hi", "हिन्दी"),
    ("hu", "Magyar"),
    ("id", "Bahasa Indonesia"),
    ("it", "Italiano"),
    ("ja", "日本語"),
    ("ka", "ქართული"),
    ("kk", "Қазақ тілі"),
    ("ko", "한국어"),
    ("lt", "Lietuvių"),
    ("lv", "Latviešu"),
    ("ms", "Bahasa Melayu"),
    ("nb", "Norsk bokmål"),
    ("nl", "Nederlands"),
    ("nn", "Norsk nynorsk"),
    ("pl", "Polski"),
    ("pt", "Português"),
    ("pt_BR", "Português do Brasil"),
    ("ru", "Русский"),
    ("sk", "Slovenčina"),
    ("sl", "Slovenščina"),
    ("sr", "Српски"),
    ("sr@ijekavian", "Српски (ијекавски)"),
    ("sr@ijekavianlatin", "Srpski (ijekavski)"),
    ("sr@latin", "Srpski (latinica)"),
    ("sv", "Svenska"),
    ("th", "ไทย"),
    ("tr", "Türkçe"),
    ("ug", "ئۇيغۇرچە"),
    ("uk", "Українська"),
    ("uz", "Oʻzbekcha"),
    ("vi", "Tiếng Việt"),
    ("zh_CN", "简体中文"),
    ("zh_TW", "繁體中文"),
];
const SETTINGS_PROFILE_VERSION: u8 = 5;
const SETTINGS_PROFILE_STORE_KEY: &str = "preferences-v5";
const SETTINGS_PROFILE_LIMIT: usize = 32_768;
const NAMED_SETTINGS_PROFILE_STORE_KEY: &str = "settings-profiles-v1";
const NAMED_SETTINGS_PROFILE_VERSION: u8 = 1;
const MAX_NAMED_SETTINGS_PROFILES: usize = 8;
const MAX_SETTINGS_PROFILE_NAME_CHARS: usize = 48;
#[cfg(not(target_arch = "wasm32"))]
const WORKSPACE_RECOVERY_STORE_KEY: &str = "workspace-recovery-enabled";

#[derive(Clone, Debug, PartialEq, serde::Deserialize, serde::Serialize)]
#[serde(deny_unknown_fields)]
pub struct SettingsProfile {
    pub version: u8,
    pub theme: String,
    pub font_size_pt: f32,
    pub app_shortcuts: bool,
    pub locale: String,
    #[serde(default)]
    pub quick_select_patterns: String,
    #[serde(default = "default_quick_select_alphabet")]
    pub quick_select_alphabet: String,
    #[serde(default)]
    pub quick_select_hint_offset: i32,
    #[serde(default)]
    pub quick_select_actions: String,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
struct SettingsProfileDocument {
    version: u8,
    theme: String,
    font_size_pt: f32,
    app_shortcuts: bool,
    #[serde(default)]
    locale: Option<String>,
    #[serde(default)]
    quick_select_patterns: String,
    #[serde(default = "default_quick_select_alphabet")]
    quick_select_alphabet: String,
    #[serde(default)]
    quick_select_hint_offset: i32,
    #[serde(default)]
    quick_select_actions: String,
}

fn default_quick_select_alphabet() -> String {
    crate::quick_select::DEFAULT_HINT_ALPHABET.to_owned()
}

#[derive(Clone, Debug, PartialEq, serde::Deserialize, serde::Serialize)]
#[serde(deny_unknown_fields)]
struct NamedSettingsProfile {
    name: String,
    profile: SettingsProfile,
}

#[derive(serde::Deserialize, serde::Serialize)]
#[serde(deny_unknown_fields)]
struct NamedSettingsProfileDocument {
    version: u8,
    profiles: Vec<NamedSettingsProfile>,
}

impl SettingsProfile {
    fn defaults() -> Self {
        Self {
            version: SETTINGS_PROFILE_VERSION,
            theme: DEFAULT_THEME.to_owned(),
            font_size_pt: INITIAL_POINTS,
            app_shortcuts: false,
            locale: "auto".to_owned(),
            quick_select_patterns: String::new(),
            quick_select_alphabet: default_quick_select_alphabet(),
            quick_select_hint_offset: 0,
            quick_select_actions: String::new(),
        }
    }

    pub(crate) fn current() -> Self {
        if let Some(saved) = store::read(SETTINGS_PROFILE_STORE_KEY)
            && let Ok(saved) = parse_settings_profile(&saved)
        {
            return saved;
        }
        if let Some(saved) = store::read("preferences-v4")
            && let Ok(saved) = parse_settings_profile(&saved)
        {
            return saved;
        }
        if let Some(saved) = store::read("preferences-v3")
            && let Ok(saved) = parse_settings_profile(&saved)
        {
            return saved;
        }
        if let Some(saved) = store::read("preferences-v2")
            && let Ok(saved) = parse_settings_profile(&saved)
        {
            return saved;
        }
        if let Some(saved) = store::read("preferences-v1")
            && let Ok(saved) = parse_settings_profile(&saved)
        {
            return saved;
        }
        let mut profile = Self::defaults();
        profile.theme = store::read("theme")
            .as_deref()
            .and_then(parse_theme)
            .unwrap_or(DEFAULT_THEME)
            .to_owned();
        profile.font_size_pt = store::read("font-size-pt")
            .as_deref()
            .and_then(parse_size)
            .unwrap_or(INITIAL_POINTS);
        profile.app_shortcuts = store::read("keyboard-shortcuts")
            .as_deref()
            .and_then(parse_shortcut_mode)
            .unwrap_or(false);
        profile.locale = store::read("language")
            .as_deref()
            .and_then(parse_locale)
            .unwrap_or("auto")
            .to_owned();
        profile.quick_select_patterns = store::read("quick-select-patterns").unwrap_or_default();
        profile.quick_select_alphabet = store::read("quick-select-alphabet")
            .filter(|value| crate::quick_select::validate_hint_alphabet(value).is_ok())
            .unwrap_or_else(default_quick_select_alphabet);
        profile.quick_select_hint_offset = store::read("quick-select-hint-offset")
            .and_then(|value| value.parse().ok())
            .filter(|offset| crate::quick_select::validate_hint_offset(*offset).is_ok())
            .unwrap_or(0);
        profile.quick_select_actions = store::read("quick-select-actions").unwrap_or_default();
        profile
    }
}

pub fn parse_settings_profile(json: &str) -> Result<SettingsProfile, &'static str> {
    if json.len() > SETTINGS_PROFILE_LIMIT {
        return Err("Settings profile exceeds the 32 KiB limit.");
    }
    let document: SettingsProfileDocument =
        serde_json::from_str(json).map_err(|_| "Settings profile JSON is invalid.")?;
    let locale = match (document.version, document.locale) {
        (1, None) => "auto",
        (2 | 3 | 4 | SETTINGS_PROFILE_VERSION, Some(locale)) => {
            parse_locale(&locale).ok_or("Settings profile has an unsupported language.")?
        }
        _ => return Err("Settings profile version is not supported."),
    };
    let mut profile = SettingsProfile {
        version: SETTINGS_PROFILE_VERSION,
        theme: document.theme,
        font_size_pt: document.font_size_pt,
        app_shortcuts: document.app_shortcuts,
        locale: locale.to_owned(),
        quick_select_patterns: document.quick_select_patterns,
        quick_select_alphabet: document.quick_select_alphabet,
        quick_select_hint_offset: document.quick_select_hint_offset,
        quick_select_actions: document.quick_select_actions,
    };
    let Some(theme) = parse_theme(&profile.theme) else {
        return Err("Settings profile has an unsupported theme.");
    };
    if !valid_size(profile.font_size_pt) {
        return Err("Settings profile font size must be between 6 and 72 points.");
    }
    profile.theme = theme.to_owned();
    crate::quick_select::validate_patterns(&profile.quick_select_patterns)?;
    crate::quick_select::validate_hint_alphabet(&profile.quick_select_alphabet)?;
    crate::quick_select::validate_hint_offset(profile.quick_select_hint_offset)?;
    crate::quick_select::parse_url_actions(&profile.quick_select_actions)?;
    Ok(profile)
}

fn parse_named_settings_profiles(json: &str) -> Result<Vec<NamedSettingsProfile>, &'static str> {
    if json.len() > SETTINGS_PROFILE_LIMIT {
        return Err("Saved settings profiles exceed the 32 KiB limit.");
    }
    let document: NamedSettingsProfileDocument =
        serde_json::from_str(json).map_err(|_| "Saved settings profile data is invalid.")?;
    if document.version != NAMED_SETTINGS_PROFILE_VERSION {
        return Err("Saved settings profile data version is not supported.");
    }
    if document.profiles.len() > MAX_NAMED_SETTINGS_PROFILES {
        return Err("Too many saved settings profiles.");
    }

    let mut profiles = Vec::with_capacity(document.profiles.len());
    for mut named in document.profiles {
        named.name = validate_settings_profile_name(&named.name)?;
        let profile_json = serde_json::to_string(&named.profile)
            .map_err(|_| "Saved settings profile data is invalid.")?;
        named.profile = parse_settings_profile(&profile_json)?;
        if profiles.iter().any(|profile: &NamedSettingsProfile| {
            same_settings_profile_name(&profile.name, &named.name)
        }) {
            return Err("Saved settings profile names must be unique.");
        }
        profiles.push(named);
    }
    Ok(profiles)
}

fn same_settings_profile_name(left: &str, right: &str) -> bool {
    left.to_lowercase() == right.to_lowercase()
}

fn validate_settings_profile_name(name: &str) -> Result<String, &'static str> {
    let name = name.trim();
    if name.is_empty() {
        return Err("Enter a name for the settings profile.");
    }
    if name.chars().count() > MAX_SETTINGS_PROFILE_NAME_CHARS || name.chars().any(char::is_control)
    {
        return Err(
            "Settings profile names must be 48 characters or fewer and contain no control characters.",
        );
    }
    Ok(name.to_owned())
}

fn upsert_named_settings_profile(
    profiles: &mut Vec<NamedSettingsProfile>,
    name: &str,
    profile: SettingsProfile,
    replace: bool,
) -> Result<String, &'static str> {
    let name = validate_settings_profile_name(name)?;
    if let Some(existing) = profiles
        .iter_mut()
        .find(|existing| same_settings_profile_name(&existing.name, &name))
    {
        if !replace {
            return Err(
                "A settings profile with that name already exists. Select Replace matching settings profile first.",
            );
        }
        existing.name = name.clone();
        existing.profile = profile;
    } else {
        if profiles.len() >= MAX_NAMED_SETTINGS_PROFILES {
            return Err("You can save up to eight named settings profiles.");
        }
        profiles.push(NamedSettingsProfile {
            name: name.clone(),
            profile,
        });
    }
    Ok(name)
}

fn write_named_settings_profiles(profiles: &[NamedSettingsProfile]) -> Result<(), &'static str> {
    let document = NamedSettingsProfileDocument {
        version: NAMED_SETTINGS_PROFILE_VERSION,
        profiles: profiles.to_vec(),
    };
    let json = serde_json::to_string(&document)
        .map_err(|_| "Could not encode the saved settings profiles.")?;
    if json.len() > SETTINGS_PROFILE_LIMIT {
        return Err("Saved settings profiles exceed the 32 KiB limit.");
    }
    if !store::write(NAMED_SETTINGS_PROFILE_STORE_KEY, &json) {
        return Err("Could not save named settings profiles on this device.");
    }
    Ok(())
}

fn read_named_settings_profiles() -> Result<Vec<NamedSettingsProfile>, &'static str> {
    store::read(NAMED_SETTINGS_PROFILE_STORE_KEY)
        .map(|json| parse_named_settings_profiles(&json))
        .unwrap_or_else(|| Ok(Vec::new()))
}

pub fn saved_settings_profile_names() -> Vec<String> {
    let mut names = read_named_settings_profiles()
        .unwrap_or_default()
        .into_iter()
        .map(|profile| profile.name)
        .collect::<Vec<_>>();
    names.sort_by_key(|name| name.to_lowercase());
    names
}

pub fn save_named_settings_profile(name: &str, replace: bool) -> Result<String, &'static str> {
    let mut profiles = read_named_settings_profiles()?;
    let name =
        upsert_named_settings_profile(&mut profiles, name, SettingsProfile::current(), replace)?;
    write_named_settings_profiles(&profiles)?;
    Ok(name)
}

pub fn named_settings_profile_json(name: &str) -> Option<String> {
    let name = validate_settings_profile_name(name).ok()?;
    let profile = read_named_settings_profiles()
        .ok()?
        .into_iter()
        .find(|profile| same_settings_profile_name(&profile.name, &name))?;
    serde_json::to_string_pretty(&profile.profile).ok()
}

pub fn remove_named_settings_profile(name: &str) -> Result<String, &'static str> {
    let name = validate_settings_profile_name(name)?;
    let mut profiles = read_named_settings_profiles()?;
    let Some(index) = profiles
        .iter()
        .position(|profile| same_settings_profile_name(&profile.name, &name))
    else {
        return Err("Saved settings profile was not found.");
    };
    let removed = profiles.remove(index).name;
    write_named_settings_profiles(&profiles)?;
    Ok(removed)
}

pub fn export_settings_profile() -> String {
    serde_json::to_string_pretty(&SettingsProfile::current())
        .expect("settings profile serialization is infallible")
}

pub fn save_settings_profile(profile: &SettingsProfile) -> bool {
    let Ok(json) = serde_json::to_string(profile) else {
        return false;
    };
    parse_settings_profile(&json).is_ok() && store::write(SETTINGS_PROFILE_STORE_KEY, &json)
}

#[cfg(not(target_arch = "wasm32"))]
pub fn workspace_recovery_enabled() -> bool {
    parse_workspace_recovery_enabled(store::read(WORKSPACE_RECOVERY_STORE_KEY).as_deref())
}

#[cfg(not(target_arch = "wasm32"))]
fn parse_workspace_recovery_enabled(value: Option<&str>) -> bool {
    match value {
        None | Some("enabled") => true,
        Some(_) => false,
    }
}

#[cfg(not(target_arch = "wasm32"))]
pub fn save_workspace_recovery_enabled(enabled: bool) -> bool {
    store::write(
        WORKSPACE_RECOVERY_STORE_KEY,
        if enabled { "enabled" } else { "disabled" },
    )
}

fn valid_size(points: f32) -> bool {
    (6.0..=72.0).contains(&points)
}

fn parse_size(text: &str) -> Option<f32> {
    text.trim().parse().ok().filter(|size| valid_size(*size))
}

pub fn load() -> f32 {
    SettingsProfile::current().font_size_pt
}

pub fn save(points: f32) -> bool {
    if !valid_size(points) {
        return false;
    }
    let mut profile = SettingsProfile::current();
    profile.font_size_pt = points;
    save_settings_profile(&profile)
}

fn parse_shortcut_mode(value: &str) -> Option<bool> {
    match value {
        "terminal" => Some(false),
        "app" => Some(true),
        _ => None,
    }
}

pub fn load_app_shortcuts() -> bool {
    SettingsProfile::current().app_shortcuts
}

pub fn save_app_shortcuts(enabled: bool) -> bool {
    let mut profile = SettingsProfile::current();
    profile.app_shortcuts = enabled;
    save_settings_profile(&profile)
}

pub fn parse_theme(value: &str) -> Option<&'static str> {
    match value {
        "Dark" => Some("Dark"),
        "Light" => Some("Light"),
        "High contrast" => Some("High contrast"),
        _ => None,
    }
}

pub fn load_theme() -> &'static str {
    let profile = SettingsProfile::current();
    parse_theme(&profile.theme).unwrap_or(DEFAULT_THEME)
}

pub fn save_theme(value: &str) -> bool {
    let Some(theme) = parse_theme(value) else {
        return false;
    };
    let mut profile = SettingsProfile::current();
    profile.theme = theme.to_owned();
    save_settings_profile(&profile)
}

pub fn locale_names() -> Vec<slint::SharedString> {
    std::iter::once(translate("Automatic").into())
        .chain(LOCALES.iter().map(|(_, name)| (*name).into()))
        .collect()
}

pub fn locale_index() -> usize {
    locale_index_for(&SettingsProfile::current().locale)
}

pub fn select_initial_locale() {
    let profile = SettingsProfile::current();
    let _ = select_locale(&profile.locale);
}

pub fn save_locale(index: usize) -> bool {
    let Some(saved_locale) = index
        .checked_sub(1)
        .and_then(|index| LOCALES.get(index).map(|(code, _)| *code))
        .or_else(|| (index == 0).then_some("auto"))
    else {
        return false;
    };
    if !select_locale(saved_locale) {
        return false;
    }
    let mut profile = SettingsProfile::current();
    profile.locale = saved_locale.to_owned();
    save_settings_profile(&profile)
}

pub fn locale_index_for(locale: &str) -> usize {
    if locale == "auto" {
        return 0;
    }
    LOCALES
        .iter()
        .position(|(code, _)| *code == locale)
        .map_or(0, |index| index + 1)
}

pub fn locale_label(locale: &str) -> String {
    if locale == "auto" {
        return translate("Automatic");
    }
    LOCALES
        .iter()
        .find(|(code, _)| *code == locale)
        .map_or("English", |(_, name)| *name)
        .to_owned()
}

pub fn locale_is_right_to_left() -> bool {
    SELECTED_TRANSLATION.with(|selected| selected.get().is_some_and(is_right_to_left_locale))
}

fn is_right_to_left_locale(locale: &str) -> bool {
    matches!(
        locale.split(['-', '_', '@']).next().unwrap_or(locale),
        "ar" | "fa" | "he" | "ug"
    )
}

pub fn translate(message: &str) -> String {
    let arguments: &[String] = &[];
    i_slint_core::translations::translate(message, "", "kwing-slint-client", arguments, 1, "")
        .to_string()
}

fn parse_locale(locale: &str) -> Option<&'static str> {
    (locale == "auto").then_some("auto").or_else(|| {
        LOCALES
            .iter()
            .find(|(code, _)| *code == locale)
            .map(|(code, _)| *code)
    })
}

pub fn select_locale(locale: &str) -> bool {
    let Some(locale) = parse_locale(locale) else {
        return false;
    };
    select_translation(if locale == "auto" {
        detected_locale()
    } else {
        locale
    })
}

pub fn refresh_auto_locale() {
    if SettingsProfile::current().locale != "auto" {
        return;
    }
    let active_locale = detected_locale();
    let selected = SELECTED_TRANSLATION.with(std::cell::Cell::get);
    if should_refresh_auto_locale("auto", selected, active_locale) {
        let _ = select_translation(active_locale);
    }
}

fn should_refresh_auto_locale(preference: &str, selected: Option<&str>, detected: &str) -> bool {
    parse_locale(preference) == Some("auto") && selected != Some(detected)
}

fn select_translation(locale: &'static str) -> bool {
    if slint::select_bundled_translation(locale).is_err() {
        return false;
    }
    SELECTED_TRANSLATION.with(|selected| selected.set(Some(locale)));
    true
}

fn detected_locale() -> &'static str {
    detected_locale_from(sys_locale::get_locales())
}

fn detected_locale_from<T: AsRef<str>>(locales: impl IntoIterator<Item = T>) -> &'static str {
    locales
        .into_iter()
        .find_map(|locale| locale_for_system_tag(locale.as_ref()))
        .unwrap_or("")
}

fn locale_for_system_tag(locale: &str) -> Option<&'static str> {
    let locale = locale.to_ascii_lowercase().replace('_', "-");
    if locale.contains("valencia") {
        return Some("ca@valencia");
    }
    let parts = locale.split('-').collect::<Vec<_>>();
    let language = parts.first().copied().unwrap_or_default();
    if language == "pt" && parts.iter().any(|part| *part == "br") {
        return Some("pt_BR");
    }
    if language == "zh" {
        return Some(
            if parts
                .iter()
                .any(|part| matches!(*part, "tw" | "hk" | "mo" | "hant"))
            {
                "zh_TW"
            } else {
                "zh_CN"
            },
        );
    }
    if language == "sr" {
        return Some(if parts.iter().any(|part| *part == "ijekavian") {
            if parts.iter().any(|part| *part == "latn") {
                "sr@ijekavianlatin"
            } else {
                "sr@ijekavian"
            }
        } else if parts.iter().any(|part| *part == "latn") {
            "sr@latin"
        } else {
            "sr"
        });
    }
    LOCALES
        .iter()
        .find(|(code, _)| *code == language)
        .map(|(code, _)| *code)
}

pub fn start_locale_monitor(window: &crate::MainWindow) -> slint::Timer {
    let weak_window = window.as_weak();
    let timer = slint::Timer::default();
    timer.start(
        slint::TimerMode::Repeated,
        std::time::Duration::from_secs(1),
        move || {
            if let Some(window) = weak_window.upgrade() {
                refresh_auto_locale();
                window.set_locale_is_rtl(locale_is_right_to_left());
            }
        },
    );
    timer
}

pub fn terminal_colors(theme: &str) -> (ghostty_vt::style::RgbColor, ghostty_vt::style::RgbColor) {
    let (foreground, background) = match parse_theme(theme).unwrap_or(DEFAULT_THEME) {
        "Light" => ((25, 32, 40), (248, 250, 252)),
        "High contrast" => ((255, 255, 255), (0, 0, 0)),
        _ => ((216, 222, 232), (13, 17, 23)),
    };
    (
        ghostty_vt::style::RgbColor {
            r: foreground.0,
            g: foreground.1,
            b: foreground.2,
        },
        ghostty_vt::style::RgbColor {
            r: background.0,
            g: background.1,
            b: background.2,
        },
    )
}

#[cfg(target_os = "android")]
pub static DATA_DIR: std::sync::OnceLock<std::path::PathBuf> = std::sync::OnceLock::new();

#[cfg(not(target_arch = "wasm32"))]
pub(crate) mod store {
    use std::{fs, path::PathBuf};

    fn file(name: &str) -> Option<PathBuf> {
        #[cfg(target_os = "android")]
        let base = super::DATA_DIR.get()?.clone();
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

    pub fn read(name: &str) -> Option<String> {
        let path = file(name)?;
        if fs::metadata(&path).ok()?.len() > super::SETTINGS_PROFILE_LIMIT as u64 {
            return None;
        }
        fs::read_to_string(path).ok()
    }

    pub fn write(name: &str, value: &str) -> bool {
        let Some(path) = file(name) else { return false };
        let Some(parent) = path.parent() else {
            return false;
        };
        let pending = path.with_extension(format!("{}.tmp", std::process::id()));
        if fs::create_dir_all(parent).is_err() || fs::write(&pending, value).is_err() {
            return false;
        }
        if fs::rename(&pending, path).is_err() {
            let _ = fs::remove_file(pending);
            return false;
        }
        true
    }
}

#[cfg(target_arch = "wasm32")]
pub(crate) mod store {
    use wasm_bindgen::prelude::*;

    #[wasm_bindgen(inline_js = r#"
        export function read(name) {
            try { return localStorage.getItem("kwing-slint." + name); }
            catch { return null; }
        }
        export function write(name, value) {
            try { localStorage.setItem("kwing-slint." + name, value); return true; }
            catch { return false; }
        }
    "#)]
    extern "C" {
        #[wasm_bindgen(js_name = read)]
        fn read_raw(name: &str) -> Option<String>;
        pub fn write(name: &str, value: &str) -> bool;
    }

    pub fn read(name: &str) -> Option<String> {
        read_raw(name).filter(|value| value.len() <= super::SETTINGS_PROFILE_LIMIT)
    }
}

// Use the same logical cell dimensions as the renderer, including after
// a keyboard opens or a sidebar disappears on a narrow screen.
pub fn grid(width: f32, height: f32, cell_width: f32, cell_height: f32) -> (u16, u16) {
    let columns = ((width / cell_width.max(1.0)) as u16).clamp(2, 240);
    let rows = ((height / cell_height.max(1.0)) as u16).clamp(1, 100);
    (rows, columns)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_saved_points() {
        for text in ["", "-1", "NaN", "inf", "5.9", "72.1", "12pt"] {
            assert_eq!(parse_size(text), None);
        }
        for size in [6.0, INITIAL_POINTS, 16.5, 72.0] {
            assert_eq!(parse_size(&size.to_string()), Some(size));
        }
    }

    #[test]
    #[cfg(not(target_arch = "wasm32"))]
    fn workspace_recovery_defaults_on_but_bad_values_fail_closed() {
        assert!(parse_workspace_recovery_enabled(None));
        assert!(parse_workspace_recovery_enabled(Some("enabled")));
        assert!(!parse_workspace_recovery_enabled(Some("disabled")));
        assert!(!parse_workspace_recovery_enabled(Some("unexpected")));
    }

    #[test]
    fn parses_persisted_shortcut_mode_strictly() {
        assert_eq!(parse_shortcut_mode("app"), Some(true));
        assert_eq!(parse_shortcut_mode("terminal"), Some(false));
        for value in ["", "true", "false", "APP", "app ", "cli"] {
            assert_eq!(parse_shortcut_mode(value), None);
        }
    }

    #[test]
    fn detected_locale_maps_regions_and_scripts_to_bundled_catalogs() {
        for (system, expected) in [
            (&["pt-BR"][..], "pt_BR"),
            (&["zh-Hans-CN"][..], "zh_CN"),
            (&["zh-Hant-TW"][..], "zh_TW"),
            (&["sr-Latn-RS"][..], "sr@latin"),
            (&["ca-ES-valencia"][..], "ca@valencia"),
            (&["de-DE"][..], "de"),
            (&["xx-YY"][..], ""),
            (&["xx-YY", "fr-CA"][..], "fr"),
            (&["xx-YY", "en-GB"][..], "en"),
        ] {
            assert_eq!(
                detected_locale_from(system.iter().copied()),
                expected,
                "{system:?}"
            );
        }
        assert_eq!(detected_locale_from(std::iter::empty::<&str>()), "");
    }

    #[test]
    fn locale_direction_marks_supported_rtl_languages() {
        for locale in ["ar", "ar-EG", "fa", "he_IL", "ug", "ug@latin"] {
            assert!(is_right_to_left_locale(locale), "{locale}");
        }
        for locale in ["en", "az", "sr@latin", "zh_CN", "pt_BR", ""] {
            assert!(!is_right_to_left_locale(locale), "{locale}");
        }
    }

    #[test]
    fn explicit_language_is_not_replaced_by_automatic_locale_refresh() {
        assert_eq!(detected_locale_from(["ja-JP"]), "ja");
        assert!(!should_refresh_auto_locale("fr", Some("fr"), "ja"));
        assert!(should_refresh_auto_locale("auto", Some("en"), "ja"));
        assert!(!should_refresh_auto_locale("auto", Some("ja"), "ja"));
        assert!(!should_refresh_auto_locale("unknown", Some("en"), "ja"));
    }

    #[test]
    fn settings_profiles_are_versioned_bounded_and_strict() {
        let profile = SettingsProfile {
            version: SETTINGS_PROFILE_VERSION,
            theme: "High contrast".to_owned(),
            font_size_pt: 16.5,
            app_shortcuts: true,
            locale: "fr".to_owned(),
            quick_select_patterns: String::new(),
            quick_select_alphabet: crate::quick_select::DEFAULT_HINT_ALPHABET.to_owned(),
            quick_select_hint_offset: 0,
            quick_select_actions: String::new(),
        };
        let json = serde_json::to_string(&profile).expect("serialize settings profile");
        assert_eq!(parse_settings_profile(&json), Ok(profile.clone()));
        let migrated = parse_settings_profile(
            r#"{"version":1,"theme":"Dark","font_size_pt":10.5,"app_shortcuts":false}"#,
        )
        .expect("migrate a version 1 settings profile");
        assert_eq!(migrated.version, SETTINGS_PROFILE_VERSION);
        assert_eq!(migrated.locale, "auto");

        for json in [
            r#"{"version":2,"theme":"Dark","font_size_pt":10.5,"app_shortcuts":false}"#,
            r#"{"version":4,"theme":"Dark","font_size_pt":10.5,"app_shortcuts":false,"locale":"auto"}"#,
            r#"{"version":1,"theme":"Blue","font_size_pt":10.5,"app_shortcuts":false}"#,
            r#"{"version":1,"theme":"Dark","font_size_pt":5.9,"app_shortcuts":false}"#,
            r#"{"version":1,"theme":"Dark","font_size_pt":72.1,"app_shortcuts":false}"#,
            r#"{"version":1,"theme":"Dark","font_size_pt":10.5,"app_shortcuts":false,"gateway_token":"secret"}"#,
            r#"{"version":1,"theme":"Dark","font_size_pt":10.5,"font_size_pt":11,"app_shortcuts":false}"#,
        ] {
            assert!(parse_settings_profile(json).is_err(), "accepted {json}");
        }
        assert!(parse_settings_profile(&" ".repeat(SETTINGS_PROFILE_LIMIT + 1)).is_err());
    }

    #[test]
    fn named_settings_profile_names_are_trimmed_bounded_and_case_insensitive() {
        assert_eq!(
            validate_settings_profile_name("  Work  "),
            Ok("Work".to_owned())
        );
        assert!(validate_settings_profile_name("  ").is_err());
        assert!(validate_settings_profile_name("bad\nname").is_err());
        assert!(
            validate_settings_profile_name(&"x".repeat(MAX_SETTINGS_PROFILE_NAME_CHARS + 1))
                .is_err()
        );
        assert!(same_settings_profile_name("Cafe", "CAFE"));
        assert!(same_settings_profile_name("École", "éCOLE"));
    }

    #[test]
    fn named_settings_profiles_parse_strictly_and_enforce_unique_names() {
        let profile = SettingsProfile::defaults();
        let document = NamedSettingsProfileDocument {
            version: NAMED_SETTINGS_PROFILE_VERSION,
            profiles: vec![NamedSettingsProfile {
                name: "Work".to_owned(),
                profile: profile.clone(),
            }],
        };
        let json = serde_json::to_string(&document).expect("serialize named settings profiles");
        assert_eq!(
            parse_named_settings_profiles(&json).unwrap()[0].profile,
            profile
        );

        let duplicate_names = NamedSettingsProfileDocument {
            version: NAMED_SETTINGS_PROFILE_VERSION,
            profiles: vec![
                NamedSettingsProfile {
                    name: "Café".to_owned(),
                    profile: SettingsProfile::defaults(),
                },
                NamedSettingsProfile {
                    name: "CAFÉ".to_owned(),
                    profile: SettingsProfile::defaults(),
                },
            ],
        };
        let json = serde_json::to_string(&duplicate_names).expect("serialize duplicate names");
        assert!(parse_named_settings_profiles(&json).is_err());

        let too_many = NamedSettingsProfileDocument {
            version: NAMED_SETTINGS_PROFILE_VERSION,
            profiles: (0..=MAX_NAMED_SETTINGS_PROFILES)
                .map(|index| NamedSettingsProfile {
                    name: format!("Profile {index}"),
                    profile: SettingsProfile::defaults(),
                })
                .collect(),
        };
        let json = serde_json::to_string(&too_many).expect("serialize too many profiles");
        assert!(parse_named_settings_profiles(&json).is_err());
        assert!(parse_named_settings_profiles(&" ".repeat(SETTINGS_PROFILE_LIMIT + 1)).is_err());
        assert!(parse_named_settings_profiles(r#"{"version":2,"profiles":[]}"#).is_err());
        assert!(
            parse_named_settings_profiles(r#"{"version":1,"profiles":[],"extra":true}"#).is_err()
        );
    }

    #[test]
    fn named_settings_profile_replacement_requires_explicit_choice_and_respects_limit() {
        let mut profiles = vec![NamedSettingsProfile {
            name: "Work".to_owned(),
            profile: SettingsProfile::defaults(),
        }];
        assert!(
            upsert_named_settings_profile(
                &mut profiles,
                "work",
                SettingsProfile::defaults(),
                false,
            )
            .is_err()
        );
        let mut replacement = SettingsProfile::defaults();
        replacement.theme = "Light".to_owned();
        assert_eq!(
            upsert_named_settings_profile(&mut profiles, "work", replacement, true),
            Ok("work".to_owned())
        );
        assert_eq!(profiles.len(), 1);
        assert_eq!(profiles[0].profile.theme, "Light");

        for index in 1..MAX_NAMED_SETTINGS_PROFILES {
            upsert_named_settings_profile(
                &mut profiles,
                &format!("Profile {index}"),
                SettingsProfile::defaults(),
                false,
            )
            .expect("add a profile within the limit");
        }
        assert_eq!(profiles.len(), MAX_NAMED_SETTINGS_PROFILES);
        assert!(
            upsert_named_settings_profile(
                &mut profiles,
                "One too many",
                SettingsProfile::defaults(),
                false,
            )
            .is_err()
        );
    }

    #[test]
    fn settings_profile_export_is_portable_and_excludes_connection_secrets() {
        let profile = SettingsProfile::defaults();
        let json = serde_json::to_string_pretty(&profile).expect("serialize profile");
        assert_eq!(parse_settings_profile(&json), Ok(profile));
        assert!(!json.contains("password"));
        assert!(!json.contains("token"));
        assert!(!json.contains("private_key"));
    }

    #[test]
    fn accepts_only_supported_themes_and_provides_distinct_terminal_colors() {
        assert_eq!(parse_theme("Dark"), Some("Dark"));
        assert_eq!(parse_theme("Light"), Some("Light"));
        assert_eq!(parse_theme("High contrast"), Some("High contrast"));
        for value in ["", "dark", "Light ", "custom"] {
            assert_eq!(parse_theme(value), None);
        }

        let dark = terminal_colors("Dark");
        let light = terminal_colors("Light");
        let contrast = terminal_colors("High contrast");
        assert_ne!(dark, light);
        assert_ne!(light, contrast);
        assert_eq!(terminal_colors("unknown"), dark);
    }

    #[test]
    fn zoom_and_viewport_determine_the_pty_grid() {
        assert_eq!(grid(800., 360., 10., 18.), (20, 80));
        assert_eq!(grid(800., 360., 20., 36.), (10, 40));
        assert_eq!(grid(320., 144., 20., 36.), (4, 16));
        assert_eq!(grid(0., 0., 20., 36.), (1, 2));
        assert_eq!(grid(f32::NAN, f32::NAN, 0., 0.), (1, 2));
        assert_eq!(grid(8000., 5000., 10., 18.), (100, 240));
    }
}
