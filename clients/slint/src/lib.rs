// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
slint::include_modules!();

mod appearance;
mod host_keys;
mod input;
#[cfg(not(target_arch = "wasm32"))]
mod native_workspace;
#[cfg(not(target_arch = "wasm32"))]
mod private_key_import;
mod profiles;
mod terminal_core;
mod terminal_search;
#[cfg(target_arch = "wasm32")]
mod web_accessibility;
#[cfg(target_arch = "wasm32")]
mod web_workspace;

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
        let Some(window) = review.upgrade() else {
            return;
        };
        if !window.get_review_visible() || window.get_review_pending() {
            return;
        }
        let text = window.get_review_text();
        if let Some((start, index, total)) = terminal_search::occurrence(
            text.as_str(),
            query.as_str(),
            window.get_review_index(),
            backwards,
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
        let Some(window) = load_window.upgrade() else {
            return;
        };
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
    window.on_save_profile(
        move |name, host, port, username, fingerprint, gateway_url| {
            let Some(window) = save_window.upgrade() else {
                return;
            };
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
                    window.set_status(
                        "Saved connection profile. Passwords and gateway tokens are never stored."
                            .into(),
                    );
                }
                Err(error) => window.set_status(error.into()),
            }
        },
    );

    let export_window = window.as_weak();
    window.on_export_profiles(move || {
        let Some(window) = export_window.upgrade() else {
            return "".into();
        };
        match profiles::export_json() {
            Ok(json) => {
                window.set_profile_transfer_json(json.clone().into());
                window.set_status(
                    "Exported versioned profile JSON. Passwords and gateway tokens are excluded."
                        .into(),
                );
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
        let Some(window) = import_window.upgrade() else {
            return;
        };
        let json = json.to_string();
        window.set_profile_transfer_json(json.clone().into());
        match profiles::import_json(&json, replace_matching) {
            Ok(count) => {
                refresh_saved_profiles(&window);
                window.set_status(
                    format!("Imported {count} connection profiles. Credentials were not imported.")
                        .into(),
                );
            }
            Err(error) => window.set_status(error.into()),
        }
    });

    let remove_window = window.as_weak();
    window.on_remove_profile(move |name| {
        let Some(window) = remove_window.upgrade() else {
            return;
        };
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

fn update_review(window: &MainWindow, terminal: &terminal_core::TerminalCore) {
    if !window.get_review_pending() {
        return;
    }
    let Ok((text, start, end)) = terminal.review_snapshot(
        (window.get_start_row(), window.get_start_column()),
        (window.get_end_row(), window.get_end_column()),
    ) else {
        window.set_review_pending(false);
        window.set_status("Could not read terminal history for review.".into());
        return;
    };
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

pub(crate) fn update_history(
    window: &MainWindow,
    terminal: &mut terminal_core::TerminalCore,
) -> (usize, usize, bool) {
    let offset = window.get_history_offset().max(0) as usize;
    let (actual, limit, changed) = terminal.set_history_offset(offset);
    window.set_alternate_screen(terminal.is_alternate_screen());
    window.set_history_lines(limit.min(i32::MAX as usize) as i32);
    window.set_history_offset(actual.min(i32::MAX as usize) as i32);
    (actual, limit, changed)
}

pub(crate) fn update_terminal_view(
    window: &MainWindow,
    terminal: &mut terminal_core::TerminalCore,
) -> anyhow::Result<()> {
    let (text, rows) = terminal.render()?;
    window.set_terminal_accessible_text(text.into());
    window.set_terminal_rows(std::rc::Rc::new(slint::VecModel::from(rows)).into());
    Ok(())
}

#[cfg(not(target_arch = "wasm32"))]
fn run_native_terminal(window: &MainWindow) -> anyhow::Result<slint::Timer> {
    native_workspace::run(window)
}

#[cfg(test)]
mod input_tests {
    use super::{input::encode, terminal_core::TerminalCore};

    #[test]
    fn control_and_alt_reach_the_foreground_process() {
        for (text, byte) in [
            ("c", 3),
            ("C", 3),
            (" ", 0),
            ("@", 0),
            ("?", 127),
            ("[", 27),
            ("7", 31),
        ] {
            assert_eq!(encode(text, "", true, false, false, false), vec![byte]);
            assert_eq!(encode(text, "", true, true, false, false), vec![27, byte]);
        }
        assert_eq!(encode("", "up", false, false, false, true), b"\x1bOA");
        assert_eq!(encode("", "enter", false, false, false, false), b"\r");
    }

    #[test]
    fn accessible_terminal_text_keeps_lines_and_wide_glyphs_without_padding() {
        let mut terminal = TerminalCore::new(2, 8);
        let _ = terminal.process("hello\r\n界".as_bytes());
        assert_eq!(terminal.render().unwrap().0, "hello\n界");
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
