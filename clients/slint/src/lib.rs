// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
slint::include_modules!();

mod appearance;
mod host_keys;
mod input;
#[cfg(not(target_arch = "wasm32"))]
mod private_key_import;
#[cfg(not(target_arch = "wasm32"))]
mod native_workspace;
#[cfg(target_arch = "wasm32")]
mod web_workspace;
mod profiles;
mod terminal_search;
#[cfg(target_arch = "wasm32")]
mod web_accessibility;

#[cfg(not(target_arch = "wasm32"))]
pub mod session;

pub fn run() {
    let window = MainWindow::new().expect("failed to create kwiNG window");
    window.set_macos(cfg!(target_os = "macos"));
    window.set_default_font_pt(appearance::load());
    window.on_save_font(appearance::save);
    window.on_lookup_host_key(|host, port| {
        let Ok(port) = port.as_str().trim().parse::<u16>() else {
            return "".into();
        };
        host_keys::lookup(host.as_str(), port)
            .unwrap_or_default()
            .into()
    });
    let review = window.as_weak();
    window.on_review_search(move |query, backwards| {
        let Some(window) = review.upgrade() else { return };
        if !window.get_review_visible() || window.get_review_pending() { return; }
        let text = window.get_review_text();
        if let Some((start, index, total)) = terminal_search::occurrence(
            text.as_str(), query.as_str(), window.get_review_index(), backwards,
        ) {
            window.set_review_index(index as i32);
            window.set_review_count(format!("{}/{total}", index + 1).into());
            window.invoke_mark_range(start as i32, (start + query.len()) as i32);
        } else {
            window.set_review_index(-1);
            window.set_review_count("No match".into());
        }
    });
    window.set_status("Starting local shell…".into());
    refresh_saved_profiles(&window);
    install_profile_callbacks(&window);

    #[cfg(not(target_arch = "wasm32"))]
    window.set_ssh_supported(true);

    #[cfg(all(
        not(target_arch = "wasm32"),
        not(any(target_os = "android", target_os = "ios"))
    ))]
    window.set_ssh_agent_supported(true);

    #[cfg(not(target_arch = "wasm32"))]
    window.set_ssh_keyboard_interactive_supported(true);

    #[cfg(any(target_os = "android", target_os = "ios"))]
    window.set_mobile_input_supported(true);

    #[cfg(target_arch = "wasm32")]
    {
        window.set_ssh_supported(true);
        window.set_gateway_supported(true);
    }

    #[cfg(not(target_arch = "wasm32"))]
    let _native_session_timer = match run_native_terminal(&window) {
        Ok(timer) => Some(timer),
        Err(error) => {
            window.set_status(format!("Could not start terminal: {error}").into());
            None
        }
    };

    #[cfg(target_arch = "wasm32")]
    let _web_session_timer = run_web_terminal(&window);

    if let Err(error) = window.run() {
        eprintln!("kwiNG Slint client stopped: {error}");
    }
}

fn refresh_saved_profiles(window: &MainWindow) {
    let profiles = profiles::list();
    let names = profiles
        .iter()
        .map(|profile| profile.name.clone().into())
        .collect::<Vec<slint::SharedString>>();
    let profile_json = serde_json::to_string(&profiles).unwrap_or_else(|_| "[]".to_owned());
    window.set_saved_profile_json(profile_json.into());
    window.set_saved_profiles(std::rc::Rc::new(slint::VecModel::from(names)).into());
}

fn install_profile_callbacks(window: &MainWindow) {
    let load_window = window.as_weak();
    window.on_load_profile(move |name| {
        let Some(window) = load_window.upgrade() else { return };
        let Some(profile) = profiles::find(name.as_str()) else {
            window.set_status("Saved connection profile was not found.".into());
            return;
        };
        window.set_selected_profile(profile.name.clone().into());
        window.set_profile_name(profile.name.into());
        window.set_ssh_host(profile.host.into());
        window.set_ssh_port(profile.port.to_string().into());
        window.set_ssh_user(profile.username.into());
        window.set_ssh_fingerprint(profile.fingerprint.into());
        window.set_gateway_url(profile.gateway_url.into());
        window.set_status("Loaded saved connection profile. Enter the password to connect.".into());
    });

    let save_window = window.as_weak();
    window.on_save_profile(move |name, host, port, username, fingerprint, gateway_url| {
        let Some(window) = save_window.upgrade() else { return };
        let Ok(port) = port.as_str().trim().parse::<u16>() else {
            window.set_status("Enter a valid SSH port before saving the profile.".into());
            return;
        };
        let profile = profiles::Profile {
            name: name.to_string(),
            host: host.to_string(),
            port,
            username: username.to_string(),
            fingerprint: fingerprint.to_string(),
            gateway_url: gateway_url.to_string(),
        };
        match profiles::save(profile.clone()) {
            Ok(()) => {
                refresh_saved_profiles(&window);
                window.set_selected_profile(profile.name.clone().into());
                window.set_profile_name(profile.name.into());
                window.set_status("Saved connection profile. Passwords and gateway tokens are never stored.".into());
            }
            Err(error) => window.set_status(error.into()),
        }
    });

    let export_window = window.as_weak();
    window.on_export_profiles(move || {
        let Some(window) = export_window.upgrade() else {
            return "".into();
        };
        match profiles::export_json() {
            Ok(json) => {
                window.set_profile_transfer_json(json.clone().into());
                window.set_status("Exported versioned profile JSON. Passwords and gateway tokens are excluded.".into());
                json.into()
            }
            Err(error) => {
                window.set_status(error.into());
                window.get_profile_transfer_json()
            }
        }
    });

    let import_window = window.as_weak();
    window.on_import_profiles(move |json, replace_matching| {
        let Some(window) = import_window.upgrade() else { return };
        let json = json.to_string();
        window.set_profile_transfer_json(json.clone().into());
        match profiles::import_json(&json, replace_matching) {
            Ok(count) => {
                refresh_saved_profiles(&window);
                window.set_status(format!("Imported {count} connection profiles. Credentials were not imported.").into());
            }
            Err(error) => window.set_status(error.into()),
        }
    });

    let remove_window = window.as_weak();
    window.on_remove_profile(move |name| {
        let Some(window) = remove_window.upgrade() else { return };
        match profiles::remove(name.as_str()) {
            Ok(true) => {
                refresh_saved_profiles(&window);
                if window.get_selected_profile() == name {
                    window.set_selected_profile("".into());
                    window.set_profile_name("".into());
                }
                window.set_status("Removed saved connection profile.".into());
            }
            Ok(false) => window.set_status("Saved connection profile was not found.".into()),
            Err(error) => window.set_status(error.into()),
        }
    });
}

fn update_review(window: &MainWindow, parser: &mut vt100::Parser) {
    if !window.get_review_pending() { return; }
    let (text, start, end) = terminal_search::snapshot(
        parser.screen_mut(),
        (window.get_start_row(), window.get_start_column()),
        (window.get_end_row(), window.get_end_column()),
    );
    window.set_review_text(text.into());
    window.set_review_pending(false);
    window.invoke_mark_range(start as i32, end as i32);
    #[cfg(target_arch = "wasm32")]
    web_accessibility::show_review(window.get_review_text().as_str(), start, end);
}

fn terminal_grid(window: &MainWindow) -> (u16, u16) {
    let width = window.get_viewport_width();
    let height = window.get_viewport_height();
    if width <= 0.0 || height <= 0.0 {
        // The native surface may not have received its first layout yet.
        return (28, 96);
    }
    appearance::grid(
        width,
        height,
        window.get_cell_width(),
        window.get_cell_height(),
    )
}

#[cfg(not(target_arch = "wasm32"))]
fn run_native_terminal(window: &MainWindow) -> anyhow::Result<slint::Timer> {
    native_workspace::run(window)
}

fn terminal_rows(screen: &vt100::Screen, search_row: Option<usize>) -> Vec<TerminalRow> {
    use slint::Color;

    #[derive(Clone, Copy, PartialEq)]
    struct Style {
        foreground: Color,
        background: Color,
        bold: bool,
        italic: bool,
        underline: bool,
        dim: bool,
    }

    let (row_count, column_count) = screen.size();
    let first_absolute_row = screen.scrollback_len().saturating_sub(screen.scrollback());
    let (cursor_row, cursor_column) = screen.cursor_position();
    let cursor_visible = screen.scrollback() == 0 && !screen.hide_cursor();
    let default_foreground = Color::from_rgb_u8(216, 222, 232);
    let default_background = Color::from_rgb_u8(13, 17, 23);
    let mut rows = Vec::with_capacity(usize::from(row_count.get()));
    for row_index in 0..row_count.get() {
        let mut segments = Vec::<TerminalSegment>::new();
        let mut styles = Vec::<Style>::new();
        for column in 0..column_count.get() {
            let Some(cell) = screen.cell(row_index, column) else {
                continue;
            };
            if cell.is_wide_continuation() {
                continue;
            }

            let (mut foreground, mut background) = (
                terminal_color(cell.fgcolor(), default_foreground),
                terminal_color(cell.bgcolor(), default_background),
            );
            if cell.inverse() {
                std::mem::swap(&mut foreground, &mut background);
            }
            let style = Style {
                foreground,
                background,
                bold: cell.bold(),
                italic: cell.italic(),
                underline: cell.underline(),
                dim: cell.dim(),
            };
            let text = if cell.has_contents() {
                cell.contents()
            } else {
                " "
            };
            let width = if cell.is_wide() { 2 } else { 1 };
            if styles.last() == Some(&style) {
                if let Some(segment) = segments.last_mut() {
                    segment.text.push_str(text);
                    segment.columns += width;
                }
            } else {
                segments.push(TerminalSegment {
                    text: text.into(),
                    columns: width,
                    foreground: style.foreground,
                    background: style.background,
                    bold: style.bold,
                    italic: style.italic,
                    underline: style.underline,
                    dim: style.dim,
                });
                styles.push(style);
            }
        }
        rows.push(TerminalRow {
            columns: i32::from(column_count.get()),
            cursor_column: if cursor_visible && row_index == cursor_row {
                i32::from(cursor_column.min(column_count.get().saturating_sub(1)))
            } else {
                -1
            },
            cursor_visible: cursor_visible && row_index == cursor_row,
            search_highlight: search_row == Some(first_absolute_row + usize::from(row_index)),
            segments: std::rc::Rc::new(slint::VecModel::from(segments)).into(),
        });
    }
    rows
}

fn terminal_accessible_text(screen: &vt100::Screen) -> String {
    let (row_count, column_count) = screen.size();
    let mut text = String::with_capacity(usize::from(row_count.get()) * 80);
    for row in 0..row_count.get() {
        let mut line = String::new();
        for column in 0..column_count.get() {
            let Some(cell) = screen.cell(row, column) else {
                continue;
            };
            if cell.is_wide_continuation() {
                continue;
            }
            line.push_str(if cell.has_contents() { cell.contents() } else { " " });
        }
        text.push_str(line.trim_end());
        if row + 1 < row_count.get() {
            text.push('\n');
        }
    }
    text
}

fn terminal_color(color: vt100::Color, default: slint::Color) -> slint::Color {
    use slint::Color;

    const ANSI: [(u8, u8, u8); 16] = [
        (0, 0, 0),
        (205, 49, 49),
        (13, 188, 121),
        (229, 229, 16),
        (36, 114, 200),
        (188, 63, 188),
        (17, 168, 205),
        (229, 229, 229),
        (102, 102, 102),
        (241, 76, 76),
        (35, 209, 139),
        (245, 245, 67),
        (59, 142, 234),
        (214, 112, 214),
        (41, 184, 219),
        (255, 255, 255),
    ];

    match color {
        vt100::Color::Default => default,
        vt100::Color::Rgb(red, green, blue) => Color::from_rgb_u8(red, green, blue),
        vt100::Color::Idx(index @ 0..=15) => {
            let (red, green, blue) = ANSI[usize::from(index)];
            Color::from_rgb_u8(red, green, blue)
        }
        vt100::Color::Idx(index @ 16..=231) => {
            let index = index - 16;
            let component = |value: u8| if value == 0 { 0 } else { 55 + value * 40 };
            Color::from_rgb_u8(
                component(index / 36),
                component((index / 6) % 6),
                component(index % 6),
            )
        }
        vt100::Color::Idx(index) => {
            let gray = 8 + (index - 232) * 10;
            Color::from_rgb_u8(gray, gray, gray)
        }
    }
}

// Use one offset for the keyboard, wheel and on-screen controls. Never
// hold on to primary-screen history while a full-screen program is active.
fn update_history(window: &MainWindow, parser: &mut vt100::Parser) -> (usize, usize, bool) {
    let alternate = parser.screen().alternate_screen();
    let limit = if alternate { 0 } else { parser.screen().scrollback_len() };
    let offset = (window.get_history_offset().max(0) as usize).min(limit);
    let previous = parser.screen().scrollback();
    if offset != previous {
        parser.screen_mut().set_scrollback(offset);
    }
    let actual = parser.screen().scrollback();
    window.set_alternate_screen(alternate);
    window.set_history_lines(limit as i32);
    window.set_history_offset(actual as i32);
    (actual, limit, actual != previous)
}

#[cfg(test)]
mod input_tests {
    use super::{input::encode, terminal_accessible_text};
    use std::num::NonZeroU16;

    #[test]
    fn control_and_alt_reach_the_foreground_process() {
        for (text, byte) in [("c", 3), ("C", 3), (" ", 0), ("@", 0), ("?", 127), ("[", 27), ("7", 31)] {
            assert_eq!(encode(text, "", true, false, false, false), vec![byte]);
            assert_eq!(encode(text, "", true, true, false, false), vec![27, byte]);
        }
        assert_eq!(encode("", "up", false, false, false, true), b"\x1bOA");
        assert_eq!(encode("", "enter", false, false, false, false), b"\r");
    }

    #[test]
    fn accessible_terminal_text_keeps_lines_and_wide_glyphs_without_padding() {
        let mut parser = vt100::Parser::new(
            NonZeroU16::new(2).unwrap(),
            NonZeroU16::new(8).unwrap(),
            100,
        );
        parser.process("hello\r\n界".as_bytes());
        assert_eq!(terminal_accessible_text(parser.screen()), "hello\n界");
    }
}

#[cfg(target_arch = "wasm32")]
fn run_web_terminal(window: &MainWindow) -> slint::Timer {
    web_workspace::run(window)
}

#[cfg(target_arch = "wasm32")]
#[wasm_bindgen::prelude::wasm_bindgen(start)]
pub fn start_web() {
    run();
}

#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub fn android_main(app: slint::android::AndroidApp) {
    if let Some(path) = app.internal_data_path() {
        let _ = appearance::DATA_DIR.set(path);
    }
    if let Err(error) = slint::android::init(app) {
        eprintln!("failed to initialize Slint for Android: {error}");
        return;
    }
    run();
}
