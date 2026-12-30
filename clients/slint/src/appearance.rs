// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

// 10.5 pt at 96 logical pixels per inch preserves the original 14 px display.
pub const INITIAL_POINTS: f32 = 10.5;
pub const DEFAULT_THEME: &str = "Dark";

fn valid_size(points: f32) -> bool {
    (6.0..=72.0).contains(&points)
}

fn parse_size(text: &str) -> Option<f32> {
    text.trim().parse().ok().filter(|size| valid_size(*size))
}

pub fn load() -> f32 {
    store::read("font-size-pt")
        .as_deref()
        .and_then(parse_size)
        .unwrap_or(INITIAL_POINTS)
}

pub fn save(points: f32) -> bool {
    valid_size(points) && store::write("font-size-pt", &points.to_string())
}

fn parse_shortcut_mode(value: &str) -> Option<bool> {
    match value {
        "terminal" => Some(false),
        "app" => Some(true),
        _ => None,
    }
}

pub fn load_app_shortcuts() -> bool {
    store::read("keyboard-shortcuts")
        .as_deref()
        .and_then(parse_shortcut_mode)
        .unwrap_or(false)
}

pub fn save_app_shortcuts(enabled: bool) -> bool {
    store::write(
        "keyboard-shortcuts",
        if enabled { "app" } else { "terminal" },
    )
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
    store::read("theme")
        .as_deref()
        .and_then(parse_theme)
        .unwrap_or(DEFAULT_THEME)
}

pub fn save_theme(value: &str) -> bool {
    let Some(theme) = parse_theme(value) else {
        return false;
    };
    store::write("theme", theme)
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
mod store {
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
        if fs::metadata(&path).ok()?.len() > 32 {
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
mod store {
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
        pub fn read(name: &str) -> Option<String>;
        pub fn write(name: &str, value: &str) -> bool;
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
    fn parses_persisted_shortcut_mode_strictly() {
        assert_eq!(parse_shortcut_mode("app"), Some(true));
        assert_eq!(parse_shortcut_mode("terminal"), Some(false));
        for value in ["", "true", "false", "APP", "app ", "cli"] {
            assert_eq!(parse_shortcut_mode(value), None);
        }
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
