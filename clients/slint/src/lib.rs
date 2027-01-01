// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
slint::include_modules!();
use slint::Model;
use zeroize::Zeroize;

#[cfg(target_os = "android")]
thread_local! {
    static ANDROID_MAIN_WINDOW: std::cell::RefCell<Option<slint::Weak<MainWindow>>> = const {
        std::cell::RefCell::new(None)
    };
}

mod action_catalog;
mod action_preferences;
mod appearance;
#[cfg(not(target_arch = "wasm32"))]
mod credentials;
#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
mod elevation;
mod host_keys;
mod kitty_transmit;
mod multiplexer;
#[cfg(not(target_arch = "wasm32"))]
mod native_workspace;
mod pane_layout;
mod paste;
#[cfg(not(target_arch = "wasm32"))]
mod private_key_import;
mod profiles;
mod quick_select;
#[cfg(all(
    not(target_arch = "wasm32"),
    not(any(target_os = "android", target_os = "ios"))
))]
mod quick_select_file;
mod reconnect;
#[cfg(any(target_os = "android", target_os = "ios"))]
mod remote_file_picker;
mod remote_files;
pub mod runbooks;
mod sixel;
mod snippets;
mod terminal_context;
mod terminal_core;
mod terminal_search;
#[cfg(not(target_arch = "wasm32"))]
pub(crate) mod transfer_queue;
#[cfg(target_arch = "wasm32")]
mod web_accessibility;
#[cfg(target_arch = "wasm32")]
mod web_transfer_queue;
#[cfg(target_arch = "wasm32")]
mod web_workspace;
mod workspace_layouts;
mod workspace_order;
#[cfg(not(target_arch = "wasm32"))]
mod workspace_sets;

pub(crate) fn translate_status(message: slint::SharedString) -> slint::SharedString {
    appearance::translate(message.as_str()).into()
}

pub(crate) fn set_status(window: &MainWindow, message: slint::SharedString) {
    window.set_status(translate_status(message));
}

#[cfg(not(target_arch = "wasm32"))]
pub(crate) fn set_workspace_set_status(window: &MainWindow, message: slint::SharedString) {
    window.set_workspace_set_status(translate_status(message));
}

#[cfg(not(target_arch = "wasm32"))]
pub mod session;

pub fn run() {
    let window = MainWindow::new().expect("failed to create kwiNG window");
    initialize_window(&window);

    #[cfg(target_os = "android")]
    ANDROID_MAIN_WINDOW.with_borrow_mut(|main_window| *main_window = Some(window.as_weak()));

    #[cfg(not(target_arch = "wasm32"))]
    let _native_session_timer = match run_native_terminal(&window) {
        Ok(timer) => Some(timer),
        Err(error) => {
            crate::set_status(&window, format!("Could not start terminal: {error}").into());
            None
        }
    };

    #[cfg(target_arch = "wasm32")]
    let _web_session_timer = run_web_terminal(&window);

    let _locale_timer = appearance::start_locale_monitor(&window);
    let run_result = window.run();

    #[cfg(target_os = "android")]
    ANDROID_MAIN_WINDOW.with_borrow_mut(|main_window| main_window.take());

    if let Err(error) = run_result {
        eprintln!("kwiNG Slint client stopped: {error}");
    }
}

fn quick_select_target_model(
    session_id: i32,
    hints: Vec<quick_select::Hint>,
    alphabet: &str,
    offset: i32,
) -> Vec<QuickSelectTarget> {
    let count = hints.len();
    hints
        .into_iter()
        .enumerate()
        .map(|(index, hint)| {
            let label = quick_select::hint_label(index, count, alphabet, offset)
                .or_else(|| {
                    quick_select::hint_label(index, count, quick_select::DEFAULT_HINT_ALPHABET, 0)
                })
                .unwrap_or_default();
            QuickSelectTarget {
                text: hint.text.into(),
                kind: hint.kind.into(),
                hint: label.into(),
                url: hint.url.into(),
                pattern_index: hint.pattern_index.min(i32::MAX as usize) as i32,
                start_row: hint.start_row.min(i32::MAX as usize) as i32,
                start_column: hint.start_column.min(i32::MAX as usize) as i32,
                end_row: hint.end_row.min(i32::MAX as usize) as i32,
                end_column: hint.end_column.min(i32::MAX as usize) as i32,
                session_id,
                revision: hint.revision.to_string().into(),
            }
        })
        .collect()
}

fn quick_select_batch_text(
    terminal: &terminal_core::TerminalCore,
    revision: &str,
    indices: &[i32],
    joiner: &str,
    selected_index: i32,
    trailing_space: &str,
    include_words: bool,
    custom_patterns: &str,
) -> Option<String> {
    const MAX_BATCH_TARGETS: usize = 64;
    const MAX_BATCH_BYTES: usize = 1024 * 1024;
    let revision = revision.parse::<u64>().ok()?;
    if indices.is_empty()
        || indices.len() > MAX_BATCH_TARGETS
        || !terminal.quick_select_revision_is_current(revision)
    {
        return None;
    }
    let mut unique = indices.to_vec();
    unique.sort_unstable();
    unique.dedup();
    if unique.len() != indices.len() {
        return None;
    }
    let hints = terminal.quick_select_hints(include_words, custom_patterns);
    let mut values = Vec::with_capacity(unique.len());
    for index in unique {
        let hint = hints.get(usize::try_from(index).ok()?)?;
        if hint.revision != revision {
            return None;
        }
        values.push((hint.text.as_str(), hint.kind));
    }
    let text = quick_select_join_text(&values, joiner, selected_index, trailing_space)?;
    (text.len() <= MAX_BATCH_BYTES).then_some(text)
}

fn quick_select_join_text(
    values: &[(&str, &str)],
    joiner: &str,
    selected_index: i32,
    trailing_space: &str,
) -> Option<String> {
    let texts = values.iter().map(|(text, _)| *text).collect::<Vec<_>>();
    let mut text = match joiner {
        "newline" => texts.join("\n"),
        "space" => texts.join(" "),
        "comma" => texts.join(", "),
        "empty" => texts.join(""),
        "json" => serde_json::to_string(&texts).ok()?,
        "auto" => {
            let word_like = values
                .iter()
                .all(|(_, kind)| matches!(*kind, "word" | "url" | "ip" | "number" | "hash"));
            texts.join(if word_like { " " } else { "\n" })
        }
        "index" => {
            let index = usize::try_from(selected_index.checked_sub(1)?).ok()?;
            texts.get(index)?.to_string()
        }
        _ => return None,
    };
    if !matches!(trailing_space, "auto" | "always" | "never") {
        return None;
    }
    if !text.is_empty()
        && (trailing_space == "always" || (trailing_space == "auto" && values.len() > 1))
    {
        text.push(' ');
    }
    Some(text)
}

#[cfg(test)]
mod quick_select_batch_tests {
    use super::quick_select_join_text;

    #[test]
    fn supports_all_batch_joiners_and_screen_order_indexing() {
        let targets = [
            ("https://one.invalid", "url"),
            ("10.0.0.2", "ip"),
            ("src/main.rs:12", "path-line"),
        ];
        assert_eq!(
            quick_select_join_text(&targets, "newline", 1, "never").as_deref(),
            Some("https://one.invalid\n10.0.0.2\nsrc/main.rs:12")
        );
        assert_eq!(
            quick_select_join_text(&targets, "space", 1, "never").as_deref(),
            Some("https://one.invalid 10.0.0.2 src/main.rs:12")
        );
        assert_eq!(
            quick_select_join_text(&targets, "comma", 1, "never").as_deref(),
            Some("https://one.invalid, 10.0.0.2, src/main.rs:12")
        );
        assert_eq!(
            quick_select_join_text(&targets, "empty", 1, "never").as_deref(),
            Some("https://one.invalid10.0.0.2src/main.rs:12")
        );
        assert_eq!(
            quick_select_join_text(&targets, "json", 1, "never").as_deref(),
            Some("[\"https://one.invalid\",\"10.0.0.2\",\"src/main.rs:12\"]")
        );
        assert_eq!(
            quick_select_join_text(&targets, "index", 2, "never").as_deref(),
            Some("10.0.0.2")
        );
        assert_eq!(quick_select_join_text(&targets, "index", 0, "never"), None);
        assert_eq!(quick_select_join_text(&targets, "index", 4, "never"), None);
    }

    #[test]
    fn automatic_joiner_and_trailing_space_match_target_types_and_policy() {
        let words = [("alpha", "word"), ("beta", "word"), ("gamma", "hash")];
        let mixed = [("alpha", "word"), ("/tmp/file", "path")];
        assert_eq!(
            quick_select_join_text(&words, "auto", 1, "never").as_deref(),
            Some("alpha beta gamma")
        );
        assert_eq!(
            quick_select_join_text(&mixed, "auto", 1, "never").as_deref(),
            Some("alpha\n/tmp/file")
        );
        assert_eq!(
            quick_select_join_text(&words, "newline", 1, "auto").as_deref(),
            Some("alpha\nbeta\ngamma ")
        );
        assert_eq!(
            quick_select_join_text(&words[..1], "space", 1, "auto").as_deref(),
            Some("alpha")
        );
        assert_eq!(
            quick_select_join_text(&words[..1], "space", 1, "always").as_deref(),
            Some("alpha ")
        );
        assert_eq!(
            quick_select_join_text(&words[..1], "space", 1, "never").as_deref(),
            Some("alpha")
        );
    }
}

#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub extern "system" fn Java_io_github_snapetech_1org_kwing_MainActivity_nativeBackPressed(
    _env: *mut jni::sys::JNIEnv,
    _class: jni::sys::jclass,
) {
    let _ = slint::invoke_from_event_loop(|| {
        ANDROID_MAIN_WINDOW.with_borrow(|main_window| {
            let Some(window) = main_window.as_ref().and_then(slint::Weak::upgrade) else {
                return;
            };
            window
                .window()
                .dispatch_event(slint::platform::WindowEvent::KeyPressed {
                    text: slint::platform::Key::Escape.into(),
                });
            window
                .window()
                .dispatch_event(slint::platform::WindowEvent::KeyReleased {
                    text: slint::platform::Key::Escape.into(),
                });
        });
    });
}

pub(crate) fn initialize_window(window: &MainWindow) {
    appearance::select_initial_locale();
    window.on_multiplexer_attach_command(|provider, name| {
        multiplexer::attach_command(provider.as_str(), name.as_str())
            .unwrap_or_default()
            .into()
    });
    #[cfg(not(target_arch = "wasm32"))]
    window.set_command_draft_vault_supported(true);
    install_snippet_callbacks(window);
    install_runbook_callbacks(window);
    refresh_saved_settings_profiles(window);
    window.set_locale_names(
        std::rc::Rc::new(slint::VecModel::from(appearance::locale_names())).into(),
    );
    window.set_locale_index(appearance::locale_index() as i32);
    window.set_locale_is_rtl(appearance::locale_is_right_to_left());
    window.on_load_locale(|| appearance::locale_index() as i32);
    let locale_window = window.as_weak();
    window.on_save_locale(move |index| {
        let saved = appearance::save_locale(index.max(0) as usize);
        if let Some(window) = locale_window.upgrade() {
            window.set_locale_is_rtl(appearance::locale_is_right_to_left());
        }
        saved
    });
    window.on_open_terminal_link(|value| {
        let Some(uri) = terminal_core::TerminalCore::normalize_hyperlink_uri(value.as_str()) else {
            return false;
        };
        webbrowser::open(&uri).is_ok()
    });
    window.set_macos(cfg!(target_os = "macos"));
    window.set_theme_name(appearance::load_theme().into());
    window.on_save_theme(|theme| appearance::save_theme(theme.as_str()));
    window.set_default_font_pt(appearance::load());
    window.on_save_font(appearance::save);
    window.set_app_shortcuts(appearance::load_app_shortcuts());
    window.on_save_app_shortcuts(appearance::save_app_shortcuts);
    let settings = appearance::SettingsProfile::current();
    let quick_select_action_names = quick_select::parse_url_actions(&settings.quick_select_actions)
        .map(|actions| {
            actions
                .into_iter()
                .map(|action| action.name)
                .collect::<Vec<_>>()
        })
        .unwrap_or_default();
    window.set_quick_select_patterns(settings.quick_select_patterns.clone().into());
    window.set_quick_select_patterns_draft(settings.quick_select_patterns.into());
    window.set_quick_select_actions(settings.quick_select_actions.clone().into());
    window.set_quick_select_actions_draft(settings.quick_select_actions.into());
    window.set_quick_select_action_names(
        std::rc::Rc::new(slint::VecModel::from(quick_select_action_names)).into(),
    );
    window.set_quick_select_hint_alphabet(settings.quick_select_alphabet.clone().into());
    window.set_quick_select_hint_alphabet_draft(settings.quick_select_alphabet.into());
    window.set_quick_select_hint_offset(settings.quick_select_hint_offset);
    window.set_quick_select_hint_offset_draft(settings.quick_select_hint_offset);
    let save_quick_select_window = window.as_weak();
    window.on_save_quick_select_patterns(move |patterns| {
        let Some(window) = save_quick_select_window.upgrade() else {
            return false;
        };
        let mut profile = appearance::SettingsProfile::current();
        profile.quick_select_patterns = patterns.to_string();
        let saved = appearance::save_settings_profile(&profile);
        if !saved {
            window.set_quick_select_patterns_status(crate::translate_status(
                "Quick Select patterns are invalid or could not be saved.".into(),
            ));
        }
        saved
    });
    let save_quick_select_actions_window = window.as_weak();
    window.on_save_quick_select_actions(move |actions| {
        let Some(window) = save_quick_select_actions_window.upgrade() else {
            return false;
        };
        let actions = actions.to_string();
        let mut profile = appearance::SettingsProfile::current();
        profile.quick_select_actions = actions.clone();
        if !appearance::save_settings_profile(&profile) {
            window.set_quick_select_actions_status(crate::translate_status(
                "Quick Select URL actions are invalid or could not be saved.".into(),
            ));
            return false;
        }
        let names = crate::quick_select::parse_url_actions(&actions)
            .map(|actions| {
                actions
                    .into_iter()
                    .map(|action| action.name)
                    .collect::<Vec<_>>()
            })
            .unwrap_or_default();
        window.set_quick_select_action_names(std::rc::Rc::new(slint::VecModel::from(names)).into());
        true
    });
    window.on_quick_select_hint_alphabet_error(|alphabet| {
        crate::quick_select::validate_hint_alphabet(alphabet.as_str())
            .err()
            .unwrap_or_default()
            .into()
    });
    window.on_save_quick_select_hint_settings(|alphabet, offset| {
        if crate::quick_select::validate_hint_alphabet(alphabet.as_str()).is_err()
            || crate::quick_select::validate_hint_offset(offset).is_err()
        {
            return false;
        }
        let mut profile = appearance::SettingsProfile::current();
        profile.quick_select_alphabet = alphabet.to_string();
        profile.quick_select_hint_offset = offset;
        appearance::save_settings_profile(&profile)
    });
    #[cfg(not(target_arch = "wasm32"))]
    {
        window.set_workspace_recovery_supported(true);
        window.set_workspace_recovery_enabled(appearance::workspace_recovery_enabled());
        let recovery_window = window.as_weak();
        window.on_save_workspace_recovery_enabled(move |enabled| {
            let Some(window) = recovery_window.upgrade() else {
                return false;
            };
            native_workspace::set_workspace_recovery_enabled(&window, enabled)
        });
    }
    let save_named_profile_window = window.as_weak();
    window.on_save_named_settings_profile(move |name, replace| {
        let Some(window) = save_named_profile_window.upgrade() else {
            return false;
        };
        match appearance::save_named_settings_profile(name.as_str(), replace) {
            Ok(saved_name) => {
                refresh_saved_settings_profiles(&window);
                window.set_selected_settings_profile(saved_name.clone().into());
                window.set_settings_profile_name(saved_name.into());
                window.set_settings_profile_status(crate::translate_status(
                    "Saved named settings profile on this device.".into(),
                ));
                true
            }
            Err(error) => {
                window.set_settings_profile_status(crate::translate_status(error.into()));
                false
            }
        }
    });
    window.on_load_named_settings_profile(|name| {
        appearance::named_settings_profile_json(name.as_str())
            .unwrap_or_default()
            .into()
    });
    let remove_named_profile_window = window.as_weak();
    window.on_remove_named_settings_profile(move |name| {
        let Some(window) = remove_named_profile_window.upgrade() else {
            return false;
        };
        match appearance::remove_named_settings_profile(name.as_str()) {
            Ok(removed_name) => {
                refresh_saved_settings_profiles(&window);
                if window.get_selected_settings_profile().as_str() == removed_name {
                    window.set_selected_settings_profile("".into());
                    window.set_settings_profile_name("".into());
                }
                window.set_settings_profile_status(crate::translate_status(
                    "Removed saved settings profile.".into(),
                ));
                true
            }
            Err(error) => {
                window.set_settings_profile_status(crate::translate_status(error.into()));
                false
            }
        }
    });
    let pending_settings_profile =
        std::rc::Rc::new(std::cell::RefCell::new(None::<appearance::SettingsProfile>));
    let export_settings_window = window.as_weak();
    window.on_export_settings_profile(move || {
        let Some(window) = export_settings_window.upgrade() else {
            return "".into();
        };
        let json = appearance::export_settings_profile();
        window.set_settings_profile_json(json.clone().into());
        window.set_settings_profile_status(crate::translate_status(
            "Exported the current preferences. Copy the JSON to move them to another device."
                .into(),
        ));
        json.into()
    });
    let preview_settings_window = window.as_weak();
    let preview_settings_profile = std::rc::Rc::clone(&pending_settings_profile);
    window.on_preview_settings_profile(move |json| {
        let Some(window) = preview_settings_window.upgrade() else {
            return;
        };
        match appearance::parse_settings_profile(json.as_str()) {
            Ok(profile) => {
                let shortcuts = if profile.app_shortcuts {
                    "app shortcuts"
                } else {
                    "terminal shortcuts"
                };
                let language = appearance::locale_label(&profile.locale);
                window.set_settings_profile_status(crate::translate_status(
                    format!(
                        "Ready to apply: {} theme, {:.1} pt default font, {shortcuts}, {language} language.",
                        profile.theme, profile.font_size_pt,
                    )
                    .into(),
                ));
                *preview_settings_profile.borrow_mut() = Some(profile);
                window.set_settings_profile_ready(true);
            }
            Err(error) => {
                preview_settings_profile.borrow_mut().take();
                window.set_settings_profile_status(crate::translate_status(error.into()));
                window.set_settings_profile_ready(false);
            }
        }
    });
    let apply_settings_window = window.as_weak();
    let apply_settings_profile = std::rc::Rc::clone(&pending_settings_profile);
    window.on_apply_settings_profile(move || {
        let Some(window) = apply_settings_window.upgrade() else {
            return;
        };
        let Some(profile) = apply_settings_profile.borrow_mut().take() else {
            window.set_settings_profile_status(crate::translate_status(
                "Review a valid settings profile before applying it.".into(),
            ));
            window.set_settings_profile_ready(false);
            return;
        };
        if !appearance::save_settings_profile(&profile) {
            window.set_settings_profile_status(crate::translate_status(
                "Could not save the settings profile on this device.".into(),
            ));
            window.set_settings_profile_ready(false);
            return;
        }
        if !appearance::select_locale(&profile.locale) {
            window.set_settings_profile_status(crate::translate_status(
                "Could not activate the language in this settings profile.".into(),
            ));
            window.set_settings_profile_ready(false);
            return;
        }
        window.set_locale_is_rtl(appearance::locale_is_right_to_left());
        window.invoke_apply_imported_settings(
            profile.theme.clone().into(),
            profile.font_size_pt,
            profile.app_shortcuts,
            appearance::locale_index_for(&profile.locale) as i32,
        );
        window.set_quick_select_patterns(profile.quick_select_patterns.clone().into());
        window.set_quick_select_patterns_draft(profile.quick_select_patterns.into());
        window.set_quick_select_actions(profile.quick_select_actions.clone().into());
        window.set_quick_select_actions_draft(profile.quick_select_actions.clone().into());
        let action_names = crate::quick_select::parse_url_actions(&profile.quick_select_actions)
            .map(|actions| {
                actions
                    .into_iter()
                    .map(|action| action.name)
                    .collect::<Vec<_>>()
            })
            .unwrap_or_default();
        window.set_quick_select_action_names(
            std::rc::Rc::new(slint::VecModel::from(action_names)).into(),
        );
        window.set_quick_select_hint_alphabet(profile.quick_select_alphabet.clone().into());
        window.set_quick_select_hint_alphabet_draft(profile.quick_select_alphabet.into());
        window.set_quick_select_hint_offset(profile.quick_select_hint_offset);
        window.set_quick_select_hint_offset_draft(profile.quick_select_hint_offset);
        window.set_settings_profile_json(appearance::export_settings_profile().into());
        window.set_settings_profile_status(crate::translate_status(
            "Preferences applied and saved on this device.".into(),
        ));
        window.set_settings_profile_ready(false);
        window.invoke_apply_terminal_theme(profile.theme.into());
    });
    let pending_layout_import = std::rc::Rc::new(std::cell::RefCell::new(None::<String>));
    let export_layout_window = window.as_weak();
    window.on_export_workspace_layouts(move || {
        let Some(window) = export_layout_window.upgrade() else {
            return "".into();
        };
        match workspace_layouts::export_json() {
            Ok(json) => {
                window.set_workspace_layout_profile_json(json.clone().into());
                window.set_workspace_layout_profile_status(crate::translate_status(
                    "Exported versioned pane layouts. The file contains no session data or credentials."
                        .into(),
                ));
                json.into()
            }
            Err(error) => {
                window.set_workspace_layout_profile_status(crate::translate_status(error.into()));
                window.get_workspace_layout_profile_json()
            }
        }
    });
    let preview_layout_window = window.as_weak();
    let preview_layout_pending = std::rc::Rc::clone(&pending_layout_import);
    window.on_preview_workspace_layout_import(move |json| {
        let Some(window) = preview_layout_window.upgrade() else {
            return;
        };
        match workspace_layouts::parse_json(json.as_str()) {
            Ok(layouts) if !layouts.is_empty() => {
                window.set_workspace_layout_profile_status(crate::translate_status(
                    format!("Ready to import {} saved pane layouts. Review matching names before applying.", layouts.len())
                        .into(),
                ));
                *preview_layout_pending.borrow_mut() = Some(json.to_string());
                window.set_workspace_layout_profile_ready(true);
            }
            Ok(_) => {
                preview_layout_pending.borrow_mut().take();
                window.set_workspace_layout_profile_status(crate::translate_status("The import contains no saved layouts.".into()));
                window.set_workspace_layout_profile_ready(false);
            }
            Err(error) => {
                preview_layout_pending.borrow_mut().take();
                window.set_workspace_layout_profile_status(crate::translate_status(error.into()));
                window.set_workspace_layout_profile_ready(false);
            }
        }
    });
    let apply_layout_window = window.as_weak();
    let apply_layout_pending = std::rc::Rc::clone(&pending_layout_import);
    window.on_apply_workspace_layout_import(move || {
        let Some(window) = apply_layout_window.upgrade() else {
            return;
        };
        let Some(json) = apply_layout_pending.borrow_mut().take() else {
            window.set_workspace_layout_profile_status(crate::translate_status(
                "Review a valid layout profile before applying it.".into(),
            ));
            window.set_workspace_layout_profile_ready(false);
            return;
        };
        match workspace_layouts::import_json(&json, window.get_workspace_layout_replace_matching())
        {
            Ok(count) => {
                refresh_saved_workspace_layouts(&window);
                window.set_workspace_layout_profile_json(
                    workspace_layouts::export_json().unwrap_or_default().into(),
                );
                window.set_workspace_layout_profile_status(crate::translate_status(
                    format!("Imported {count} saved pane layouts.").into(),
                ));
                window.set_workspace_layout_profile_ready(false);
            }
            Err(error) => {
                *apply_layout_pending.borrow_mut() = Some(json);
                window.set_workspace_layout_profile_status(crate::translate_status(error.into()));
                window.set_workspace_layout_profile_ready(true);
            }
        }
    });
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
    crate::set_status(&window, "Starting local shell…".into());
    refresh_saved_profiles(&window);
    install_profile_callbacks(&window);
    install_action_callbacks(&window);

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
        window.set_ssh_keyboard_interactive_supported(true);
        window.set_gateway_supported(true);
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

fn refresh_saved_settings_profiles(window: &MainWindow) {
    let names = appearance::saved_settings_profile_names()
        .into_iter()
        .map(Into::into)
        .collect::<Vec<slint::SharedString>>();
    window.set_saved_settings_profiles(std::rc::Rc::new(slint::VecModel::from(names)).into());
}

pub(crate) fn refresh_saved_workspace_layouts(window: &MainWindow) {
    let names = workspace_layouts::list()
        .into_iter()
        .map(|layout| layout.name.into())
        .collect::<Vec<slint::SharedString>>();
    window.set_saved_workspace_layouts(std::rc::Rc::new(slint::VecModel::from(names)).into());
}

fn install_profile_callbacks(window: &MainWindow) {
    let load_window = window.as_weak();
    window.on_load_profile(move |name| {
        let Some(window) = load_window.upgrade() else {
            return;
        };
        let Some(profile) = profiles::find(name.as_str()) else {
            crate::set_status(&window, "Saved connection profile was not found.".into());
            return;
        };
        window.set_selected_profile(profile.name.clone().into());
        window.set_profile_name(profile.name.into());
        window.set_ssh_host(profile.host.into());
        window.set_ssh_port(profile.port.to_string().into());
        window.set_ssh_user(profile.username.into());
        window.set_ssh_fingerprint(profile.fingerprint.into());
        window.set_gateway_url(profile.gateway_url.into());
        crate::set_status(
            &window,
            "Loaded saved connection profile. Enter the password to connect.".into(),
        );
    });

    let save_window = window.as_weak();
    window.on_save_profile(
        move |name, host, port, username, fingerprint, gateway_url| {
            let Some(window) = save_window.upgrade() else {
                return;
            };
            if window.get_ssh_private_session() || window.get_active_session_private() {
                window.set_status(crate::translate_status(
                    "Connection profiles are not saved for a private session.".into(),
                ));
                return;
            }
            let Ok(port) = port.as_str().trim().parse::<u16>() else {
                crate::set_status(
                    &window,
                    "Enter a valid SSH port before saving the profile.".into(),
                );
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
                    refresh_saved_workspace_layouts(&window);
                    window.set_selected_profile(profile.name.clone().into());
                    window.set_profile_name(profile.name.into());
                    crate::set_status(
                        &window,
                        "Saved connection profile. Passwords and gateway tokens are never stored."
                            .into(),
                    );
                }
                Err(error) => crate::set_status(&window, error.into()),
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
                crate::set_status(
                    &window,
                    "Exported versioned profile JSON. Passwords and gateway tokens are excluded."
                        .into(),
                );
                json.into()
            }
            Err(error) => {
                crate::set_status(&window, error.into());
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
                crate::set_status(
                    &window,
                    format!("Imported {count} connection profiles. Credentials were not imported.")
                        .into(),
                );
            }
            Err(error) => crate::set_status(&window, error.into()),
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
                crate::set_status(&window, "Removed saved connection profile.".into());
            }
            Ok(false) => {
                crate::set_status(&window, "Saved connection profile was not found.".into())
            }
            Err(error) => crate::set_status(&window, error.into()),
        }
    });
}

fn install_snippet_callbacks(window: &MainWindow) {
    let parameters = std::rc::Rc::new(std::cell::RefCell::new(Vec::<snippets::Parameter>::new()));
    let parameter_model = std::rc::Rc::new(slint::VecModel::from(Vec::<DraftParameter>::new()));
    let pending_remove = std::rc::Rc::new(std::cell::RefCell::new(String::new()));
    let reviewed_import = std::rc::Rc::new(std::cell::RefCell::new(Option::<(String, bool)>::None));
    window.set_command_draft_parameters(parameter_model.clone().into());

    let export_window = window.as_weak();
    window.on_export_command_snippets(move || {
        let Some(window) = export_window.upgrade() else {
            return "".into();
        };
        match snippets::export_json() {
            Ok(json) => {
                window.set_command_draft_transfer_json(json.clone().into());
                window.set_command_draft_import_ready(false);
                window.set_command_draft_status(crate::translate_status(
                    "Exported versioned snippet JSON without placeholder values or saved credentials."
                        .into(),
                ));
                json.into()
            }
            Err(error) => {
                window.set_command_draft_import_ready(false);
                window.set_command_draft_status(crate::translate_status(error.into()));
                window.get_command_draft_transfer_json()
            }
        }
    });

    let review_import_window = window.as_weak();
    let review_import_snapshot = std::rc::Rc::clone(&reviewed_import);
    window.on_review_command_snippet_import(move |json, replace_matching| {
        let Some(window) = review_import_window.upgrade() else {
            return;
        };
        let json = json.to_string();
        match snippets::review_import(&json, replace_matching) {
            Ok(count) => {
                *review_import_snapshot.borrow_mut() = Some((json, replace_matching));
                window.set_command_draft_import_ready(true);
                window.set_command_draft_status(crate::translate_status(
                    format!(
                        "Reviewed {count} versioned snippet(s). Apply the reviewed import to save them."
                    )
                    .into(),
                ));
            }
            Err(error) => {
                *review_import_snapshot.borrow_mut() = None;
                window.set_command_draft_import_ready(false);
                window.set_command_draft_status(crate::translate_status(error.into()));
            }
        }
    });

    let apply_import_window = window.as_weak();
    let apply_import_snapshot = std::rc::Rc::clone(&reviewed_import);
    window.on_apply_command_snippet_import(move |json, replace_matching| {
        let Some(window) = apply_import_window.upgrade() else {
            return;
        };
        if !window.get_command_draft_import_ready() {
            window.set_command_draft_status(crate::translate_status("Review this exact snippet import before applying it.".into()));
            return;
        }
        let json = json.to_string();
        let reviewed_matches = apply_import_snapshot
            .borrow_mut()
            .take()
            .is_some_and(|(reviewed_json, reviewed_replace)| {
                reviewed_json == json && reviewed_replace == replace_matching
            });
        if !reviewed_matches {
            window.set_command_draft_import_ready(false);
            window.set_command_draft_status(crate::translate_status("Review this exact snippet import before applying it.".into()));
            return;
        }
        #[cfg(not(target_arch = "wasm32"))]
        let previous_snippets = snippets::list().ok();
        match snippets::import_json(&json, replace_matching) {
            Ok(count) => {
                #[cfg(not(target_arch = "wasm32"))]
                let failed_secret_forgets = match (previous_snippets, snippets::list().ok()) {
                    (Some(previous), Some(current)) => previous
                        .iter()
                        .filter_map(|old| {
                            let next = current.iter().find(|snippet| snippet.name == old.name)?;
                            let previous_secrets = snippets::inspect(&old.text).ok()?;
                            let next_secrets = snippets::inspect(&next.text).ok()?;
                            Some(
                                previous_secrets
                                    .iter()
                                    .filter(|parameter| parameter.kind == "secret")
                                    .filter(|parameter| {
                                        !next_secrets.iter().any(|next_parameter| {
                                            next_parameter.kind == "secret"
                                                && next_parameter.name == parameter.name
                                        }) && credentials::forget_snippet_secret(
                                            &old.name,
                                            &parameter.name,
                                        )
                                        .is_err()
                                    })
                                    .count(),
                            )
                        })
                        .sum::<usize>(),
                    _ => 0,
                };
                window.set_command_draft_import_ready(false);
                refresh_snippet_model(&window, window.get_command_draft_query().as_str());
                #[cfg(not(target_arch = "wasm32"))]
                if failed_secret_forgets > 0 {
                    window.set_command_draft_status(crate::translate_status(
                        format!(
                            "Imported {count} snippets, but could not forget {failed_secret_forgets} replaced saved credential(s)."
                        )
                        .into(),
                    ));
                } else {
                    window.set_command_draft_status(crate::translate_status(
                        format!("Imported {count} versioned snippets. Placeholder values and credentials were not imported.")
                            .into(),
                    ));
                }
                #[cfg(target_arch = "wasm32")]
                window.set_command_draft_status(crate::translate_status(
                    format!("Imported {count} versioned snippets. Placeholder values and credentials were not imported.")
                        .into(),
                ));
            }
            Err(error) => {
                window.set_command_draft_import_ready(false);
                window.set_command_draft_status(crate::translate_status(error.into()));
            }
        }
    });

    let refresh_window = window.as_weak();
    let refresh_pending_remove = std::rc::Rc::clone(&pending_remove);
    window.on_refresh_command_snippets(move |query| {
        if let Some(window) = refresh_window.upgrade() {
            refresh_pending_remove.borrow_mut().clear();
            window.set_command_draft_delete_pending("".into());
            refresh_snippet_model(&window, query.as_str());
        }
    });

    let edit_window = window.as_weak();
    window.on_edit_command_draft(move |name, text, group, tags| {
        let Some(window) = edit_window.upgrade() else {
            return;
        };
        window.set_command_draft_name(name);
        window.set_command_draft_text(text);
        window.set_command_draft_group(group);
        window.set_command_draft_tags(tags);
    });

    let raw_window = window.as_weak();
    window.on_accept_command_draft_raw(move |accepted| {
        let Some(window) = raw_window.upgrade() else {
            return;
        };
        window.set_command_draft_raw_accepted(accepted);
        window.invoke_review_command_draft();
    });

    let reveal_window = window.as_weak();
    let reveal_parameters = std::rc::Rc::clone(&parameters);
    let reveal_model = std::rc::Rc::clone(&parameter_model);
    window.on_reveal_command_draft_secrets(move |revealed| {
        let Some(window) = reveal_window.upgrade() else {
            return;
        };
        if revealed && (!window.get_session_active() || !window.get_active_session_private()) {
            window.set_command_draft_secrets_revealed(false);
            window.set_command_draft_status(crate::translate_status(
                "Connect an active private terminal session before revealing secret values."
                    .into(),
            ));
            return;
        }
        if revealed {
            let active_id = window.get_active_workspace_tab_id();
            let target_id = window.get_command_draft_secret_context_id();
            if target_id >= 0 && target_id != active_id {
                window.invoke_reveal_command_draft_secrets(false);
                window.set_command_draft_status(crate::translate_status(
                    "The active terminal changed. Secret values were cleared; enter them again in the intended private session.".into(),
                ));
                return;
            }
            window.set_command_draft_secret_context_id(active_id);
        }
        window.set_command_draft_secrets_revealed(revealed);
        if !revealed {
            for parameter in reveal_parameters.borrow_mut().iter_mut() {
                if parameter.kind == "secret" {
                    parameter.value.zeroize();
                }
            }
            reveal_model.set_vec(
                reveal_parameters
                    .borrow()
                    .iter()
                    .map(draft_parameter_model)
                    .collect::<Vec<_>>(),
            );
            window.set_command_draft_secret_context_id(-1);
        }
        window.invoke_review_command_draft();
    });

    #[cfg(not(target_arch = "wasm32"))]
    {
        let save_vault_window = window.as_weak();
        let save_vault_parameters = std::rc::Rc::clone(&parameters);
        window.on_save_command_draft_secret(move |snippet_name, parameter_name| {
        let Some(window) = save_vault_window.upgrade() else {
            return;
        };
        if !window.get_session_active() || !window.get_active_session_private() {
            window.set_command_draft_status(crate::translate_status(
                "Connect an active private terminal session before saving a secret.".into(),
            ));
            return;
        }
        if window.get_command_draft_secret_context_id() != window.get_active_workspace_tab_id() {
            window.set_command_draft_status(crate::translate_status(
                "Enter the secret in the active private terminal session before saving it.".into(),
            ));
            return;
        }
        let parameters = save_vault_parameters.borrow();
        let Some(parameter) = parameters.iter().find(|parameter| {
            parameter.kind == "secret" && parameter.name == parameter_name.as_str()
        }) else {
            window.set_command_draft_status(crate::translate_status("Review this secret placeholder first.".into()));
            return;
        };
        if parameter.value.is_empty() {
            window.set_command_draft_status(crate::translate_status(
                "Enter a secret value before saving it to the device credential store.".into(),
            ));
            return;
        }
        match credentials::save_snippet_secret(
            snippet_name.as_str(),
            parameter_name.as_str(),
            &parameter.value,
        ) {
            Ok(()) => window.set_command_draft_status(crate::translate_status(
                "Saved this secret in the device credential store for the named snippet parameter.".into(),
            )),
            Err(error) => window.set_command_draft_status(crate::translate_status(
                format!("Could not save this secret in device credential storage: {error}").into(),
            )),
        }
    });

        let load_vault_window = window.as_weak();
        let load_vault_parameters = std::rc::Rc::clone(&parameters);
        let load_vault_model = std::rc::Rc::clone(&parameter_model);
        window.on_load_command_draft_secret(move |snippet_name, parameter_name| {
        let Some(window) = load_vault_window.upgrade() else {
            return;
        };
        if !window.get_session_active() || !window.get_active_session_private() {
            window.set_command_draft_status(crate::translate_status(
                "Connect an active private terminal session before loading a secret.".into(),
            ));
            return;
        }
        match credentials::load_snippet_secret(snippet_name.as_str(), parameter_name.as_str()) {
            Ok(Some(secret)) => {
                if window.get_command_draft_secrets_revealed() {
                    window.invoke_reveal_command_draft_secrets(false);
                }
                let mut parameters = load_vault_parameters.borrow_mut();
                let Some((index, parameter)) = parameters
                    .iter_mut()
                    .enumerate()
                    .find(|(_, parameter)| {
                        parameter.kind == "secret" && parameter.name == parameter_name.as_str()
                    })
                else {
                    window.set_command_draft_status(crate::translate_status("Review this secret placeholder first.".into()));
                    return;
                };
                parameter.value.zeroize();
                parameter.value = secret.to_string();
                load_vault_model.set_row_data(index, draft_parameter_model(parameter));
                window.set_command_draft_secret_context_id(window.get_active_workspace_tab_id());
                drop(parameters);
                update_command_draft_preview(&window, &load_vault_parameters.borrow());
                window.set_command_draft_status(crate::translate_status(
                    "Loaded a masked secret from device credential storage. Review and reveal it in this private terminal session.".into(),
                ));
            }
            Ok(None) => window.set_command_draft_status(crate::translate_status(
                "No saved device credential exists for this snippet parameter.".into(),
            )),
            Err(error) => window.set_command_draft_status(crate::translate_status(
                format!("Could not load this secret from device credential storage: {error}").into(),
            )),
        }
    });

        let forget_vault_window = window.as_weak();
        window.on_forget_command_draft_secret(move |snippet_name, parameter_name| {
            let Some(window) = forget_vault_window.upgrade() else {
                return;
            };
            match credentials::forget_snippet_secret(snippet_name.as_str(), parameter_name.as_str())
            {
                Ok(()) => window.set_command_draft_status(crate::translate_status(
                    "Forgot the saved device credential for this snippet parameter.".into(),
                )),
                Err(error) => window.set_command_draft_status(crate::translate_status(
                    format!("Could not forget this device credential: {error}").into(),
                )),
            }
        });
    }

    let copy_status_window = window.as_weak();
    window.on_set_command_draft_status(move |status| {
        if let Some(window) = copy_status_window.upgrade() {
            window.set_command_draft_status(crate::translate_status(status));
        }
    });

    let load_window = window.as_weak();
    let load_parameters = std::rc::Rc::clone(&parameters);
    let load_model = std::rc::Rc::clone(&parameter_model);
    let load_pending_remove = std::rc::Rc::clone(&pending_remove);
    window.on_load_command_snippet(move |name| {
        let Some(window) = load_window.upgrade() else {
            return;
        };
        match snippets::list() {
            Ok(items) => {
                if let Some(item) = items.into_iter().find(|item| item.name == name.as_str()) {
                    load_pending_remove.borrow_mut().clear();
                    window.set_command_draft_delete_pending("".into());
                    clear_parameter_values(&mut load_parameters.borrow_mut());
                    load_model.set_vec(Vec::new());
                    window.set_command_draft_name(item.name.into());
                    window.set_command_draft_group(item.group.into());
                    window.set_command_draft_tags(item.tags.join(", ").into());
                    window.set_command_draft_text(item.text.into());
                    window.set_command_draft_parameters(load_model.clone().into());
                    window.set_command_draft_preview("".into());
                    window.set_command_draft_preview_valid(false);
                    window.set_command_draft_has_secret(false);
                    window.set_command_draft_secrets_revealed(false);
                    window.set_command_draft_secret_context_id(-1);
                    window.set_command_draft_status(crate::translate_status(
                        "Loaded saved snippet. Review the template before pasting.".into(),
                    ));
                } else {
                    window.set_command_draft_status(crate::translate_status(
                        "Saved snippet was not found.".into(),
                    ));
                }
            }
            Err(error) => window.set_command_draft_status(crate::translate_status(error.into())),
        }
    });

    let save_window = window.as_weak();
    let save_pending_remove = std::rc::Rc::clone(&pending_remove);
    window.on_save_command_snippet(move |name, text, group, tags| {
        let Some(window) = save_window.upgrade() else {
            return;
        };
        #[cfg(not(target_arch = "wasm32"))]
        let previous_secret_names = snippets::list()
            .ok()
            .and_then(|items| {
                items
                    .into_iter()
                    .find(|item| item.name == name.as_str())
            })
            .and_then(|item| snippets::inspect(&item.text).ok())
            .map(|parameters| {
                parameters
                    .into_iter()
                    .filter(|parameter| parameter.kind == "secret")
                    .map(|parameter| parameter.name)
                    .collect::<Vec<_>>()
            });
        #[cfg(not(target_arch = "wasm32"))]
        let next_secret_names = snippets::inspect(text.as_str()).ok().map(|parameters| {
            parameters
                .into_iter()
                .filter(|parameter| parameter.kind == "secret")
                .map(|parameter| parameter.name)
                .collect::<Vec<_>>()
        });
        let tags = tags
            .as_str()
            .split(',')
            .map(str::trim)
            .filter(|tag| !tag.is_empty())
            .map(str::to_string)
            .collect();
        match snippets::save(
            snippets::Snippet {
                name: name.to_string(),
                text: text.to_string(),
                group: group.to_string(),
                tags,
            },
            true,
        ) {
            Ok(()) => {
                #[cfg(not(target_arch = "wasm32"))]
                let failed_secret_forgets = match (&previous_secret_names, &next_secret_names) {
                    (Some(previous), Some(next)) => previous
                        .iter()
                        .filter(|parameter| {
                            !next.contains(parameter)
                                && credentials::forget_snippet_secret(
                                    name.as_str(),
                                    parameter,
                                )
                                .is_err()
                        })
                        .count(),
                    _ => 0,
                };
                save_pending_remove.borrow_mut().clear();
                window.set_command_draft_delete_pending("".into());
                refresh_snippet_model(&window, window.get_command_draft_query().as_str());
                #[cfg(not(target_arch = "wasm32"))]
                if failed_secret_forgets > 0 {
                    window.set_command_draft_status(crate::translate_status(
                        format!(
                            "Saved the snippet, but could not forget {failed_secret_forgets} replaced device credential(s)."
                        )
                        .into(),
                    ));
                } else {
                    window.set_command_draft_status(crate::translate_status(
                        "Saved locally. Do not store passwords, tokens or other credentials in snippets.".into(),
                    ));
                }
                #[cfg(target_arch = "wasm32")]
                window.set_command_draft_status(crate::translate_status(
                    "Saved locally. Do not store passwords, tokens or other credentials in snippets.".into(),
                ));
            }
            Err(error) => window.set_command_draft_status(crate::translate_status(error.into())),
        }
    });

    let remove_window = window.as_weak();
    let remove_pending_name = std::rc::Rc::clone(&pending_remove);
    window.on_remove_command_snippet(move |name| {
        let Some(window) = remove_window.upgrade() else {
            return;
        };
        if remove_pending_name.borrow().as_str() != name.as_str() {
            *remove_pending_name.borrow_mut() = name.to_string();
            window.set_command_draft_delete_pending(name.clone());
            window.set_command_draft_status(crate::translate_status(
                format!("Select Confirm to remove {}.", name.as_str()).into(),
            ));
            return;
        }
        remove_pending_name.borrow_mut().clear();
        window.set_command_draft_delete_pending("".into());
        match snippets::remove(name.as_str()) {
            Ok(Some(removed)) => {
                #[cfg(target_arch = "wasm32")]
                let _ = removed;
                #[cfg(not(target_arch = "wasm32"))]
                let secret_names = snippets::inspect(&removed.text)
                    .unwrap_or_default()
                    .into_iter()
                    .filter(|parameter| parameter.kind == "secret")
                    .map(|parameter| parameter.name)
                    .collect::<Vec<_>>();
                #[cfg(not(target_arch = "wasm32"))]
                let failed_secret_forgets = secret_names
                    .iter()
                    .filter(|parameter| {
                        credentials::forget_snippet_secret(name.as_str(), parameter).is_err()
                    })
                    .count();
                if window.get_command_draft_name().as_str() == name.as_str() {
                    window.set_command_draft_name("".into());
                    window.set_command_draft_group("".into());
                    window.set_command_draft_tags("".into());
                    window.set_command_draft_text("".into());
                }
                refresh_snippet_model(&window, window.get_command_draft_query().as_str());
                #[cfg(not(target_arch = "wasm32"))]
                if failed_secret_forgets > 0 {
                    window.set_command_draft_status(crate::translate_status(
                        format!(
                            "Removed the snippet, but could not forget {failed_secret_forgets} saved device credential(s)."
                        )
                        .into(),
                    ));
                } else {
                    window.set_command_draft_status(crate::translate_status("Removed saved snippet and its saved secrets.".into()));
                }
                #[cfg(target_arch = "wasm32")]
                window.set_command_draft_status(crate::translate_status("Removed saved snippet.".into()));
            }
            Ok(None) => window.set_command_draft_status(crate::translate_status("Saved snippet was not found.".into())),
            Err(error) => window.set_command_draft_status(crate::translate_status(error.into())),
        }
    });

    let review_window = window.as_weak();
    let review_parameters = std::rc::Rc::clone(&parameters);
    let review_model = std::rc::Rc::clone(&parameter_model);
    window.on_review_command_draft(move || {
        let Some(window) = review_window.upgrade() else {
            return;
        };
        let text = window.get_command_draft_text().to_string();
        match snippets::inspect(&text) {
            Ok(mut parsed) => {
                let mut previous = review_parameters.borrow_mut();
                for parameter in &mut parsed {
                    if let Some(old) = previous.iter().find(|old| {
                        old.name == parameter.name
                            && old.kind == parameter.kind
                            && old.choices == parameter.choices
                    }) {
                        parameter.value.clone_from(&old.value);
                    }
                }
                window.set_command_draft_has_secret(
                    parsed.iter().any(|parameter| parameter.kind == "secret"),
                );
                if !parsed.iter().any(|parameter| parameter.kind == "secret") {
                    window.set_command_draft_secrets_revealed(false);
                    window.set_command_draft_secret_context_id(-1);
                }
                clear_parameter_values(&mut previous);
                review_model.set_vec(parsed.iter().map(draft_parameter_model).collect::<Vec<_>>());
                *previous = parsed;
                drop(previous);
                update_command_draft_preview(&window, &review_parameters.borrow());
            }
            Err(error) => {
                clear_parameter_values(&mut review_parameters.borrow_mut());
                review_model.set_vec(Vec::new());
                window.set_command_draft_preview("".into());
                window.set_command_draft_preview_valid(false);
                window.set_command_draft_has_secret(false);
                window.set_command_draft_secrets_revealed(false);
                window.set_command_draft_secret_context_id(-1);
                window.set_command_draft_status(crate::translate_status(error.into()));
            }
        }
    });

    let update_window = window.as_weak();
    let update_parameters = std::rc::Rc::clone(&parameters);
    let update_model = std::rc::Rc::clone(&parameter_model);
    window.on_update_command_parameter(move |index, value| {
        let Some(window) = update_window.upgrade() else {
            return;
        };
        let index = index.max(0) as usize;
        let mut value = value.to_string();
        let mut parameters = update_parameters.borrow_mut();
        if let Some(parameter) = parameters.get_mut(index) {
            if parameter.kind == "secret" {
                let active_id = window.get_active_workspace_tab_id();
                let target_id = window.get_command_draft_secret_context_id();
                if !window.get_session_active() || !window.get_active_session_private() {
                    value.zeroize();
                    parameter.value.zeroize();
                    update_model.set_row_data(index, draft_parameter_model(parameter));
                    drop(parameters);
                    update_command_draft_preview(&window, &update_parameters.borrow());
                    return;
                }
                if target_id >= 0 && target_id != active_id {
                    value.zeroize();
                    drop(parameters);
                    window.invoke_reveal_command_draft_secrets(false);
                    window.set_command_draft_status(crate::translate_status(
                        "The active terminal changed. Secret values were cleared; enter them again in the intended private session.".into(),
                    ));
                    return;
                }
                if !value.is_empty() && target_id < 0 {
                    window.set_command_draft_secret_context_id(active_id);
                }
                parameter.value.zeroize();
            }
            parameter.value = value;
            update_model.set_row_data(index, draft_parameter_model(parameter));
        }
        let has_secret_value = parameters
            .iter()
            .any(|parameter| parameter.kind == "secret" && !parameter.value.is_empty());
        if !has_secret_value {
            window.set_command_draft_secret_context_id(-1);
        }
        drop(parameters);
        update_command_draft_preview(&window, &update_parameters.borrow());
    });

    let close_window = window.as_weak();
    let close_parameters = std::rc::Rc::clone(&parameters);
    let close_model = std::rc::Rc::clone(&parameter_model);
    let close_pending_remove = std::rc::Rc::clone(&pending_remove);
    let close_import_review = std::rc::Rc::clone(&reviewed_import);
    window.on_close_command_draft(move || {
        if let Some(window) = close_window.upgrade() {
            clear_command_draft_review(&window, &close_parameters, &close_model);
            close_pending_remove.borrow_mut().clear();
            *close_import_review.borrow_mut() = None;
            window.set_command_draft_import_ready(false);
            window.set_command_draft_transfer_visible(false);
            window.set_command_draft_delete_pending("".into());
            window.set_command_draft_visible(false);
        }
    });

    let paste_window = window.as_weak();
    let paste_parameters = std::rc::Rc::clone(&parameters);
    let paste_model = std::rc::Rc::clone(&parameter_model);
    window.on_paste_command_draft(move || {
        let Some(window) = paste_window.upgrade() else {
            return;
        };
        if !window.get_command_draft_preview_valid() || !window.get_session_active() {
            window.set_command_draft_status(crate::translate_status(
                "Review a command and connect a terminal before pasting.".into(),
            ));
            return;
        }
        let text = window.get_command_draft_preview().to_string();
        let weak = window.as_weak();
        clear_command_draft_review(&window, &paste_parameters, &paste_model);
        window.set_command_draft_visible(false);
        let _ = slint::invoke_from_event_loop(move || {
            if let Some(window) = weak.upgrade() {
                window.invoke_request_terminal_paste(text.into());
            }
        });
    });
}

pub(crate) fn set_active_session_privacy(window: &MainWindow, private: bool) {
    window.set_active_session_private(private);
    let target_id = window.get_command_draft_secret_context_id();
    let context_changed = target_id >= 0 && target_id != window.get_active_workspace_tab_id();
    if (!private || !window.get_session_active() || context_changed)
        && (window.get_command_draft_secrets_revealed() || target_id >= 0)
    {
        window.invoke_reveal_command_draft_secrets(false);
        if context_changed {
            window.set_command_draft_status(crate::translate_status(
                "The active terminal changed. Secret values were cleared; enter them again in the intended private session.".into(),
            ));
        }
    }
}

fn install_runbook_callbacks(window: &MainWindow) {
    let refresh_window = window.as_weak();
    window.on_refresh_runbook_count(move || {
        let Some(window) = refresh_window.upgrade() else {
            return 0;
        };
        match runbooks::list() {
            Ok(items) => {
                let names = items
                    .iter()
                    .map(|runbook| slint::SharedString::from(runbook.name.as_str()))
                    .collect::<Vec<_>>();
                window.set_runbook_names(std::rc::Rc::new(slint::VecModel::from(names)).into());
                items.len().min(i32::MAX as usize) as i32
            }
            Err(error) => {
                window.set_runbook_names(
                    std::rc::Rc::new(slint::VecModel::from(Vec::<slint::SharedString>::new()))
                        .into(),
                );
                window.set_runbook_status(crate::translate_status(error.into()));
                0
            }
        }
    });

    let export_window = window.as_weak();
    window.on_export_runbooks(move || {
        let Some(window) = export_window.upgrade() else {
            return "".into();
        };
        match runbooks::export_json() {
            Ok(json) => {
                window.set_runbook_import_ready(false);
                window.set_runbook_review_token("".into());
                window.set_runbook_status(crate::translate_status(
                    "Exported saved runbooks. The document contains definitions and no execution history."
                        .into(),
                ));
                json.into()
            }
            Err(error) => {
                window.set_runbook_status(crate::translate_status(error.into()));
                "".into()
            }
        }
    });

    window.on_load_runbook(|name| {
        runbooks::portable_entry(name.as_str())
            .ok()
            .flatten()
            .unwrap_or_default()
            .into()
    });

    let step_list_window = window.as_weak();
    window.on_refresh_runbook_steps(move |json, name| {
        let Some(window) = step_list_window.upgrade() else {
            return;
        };
        let rows = runbooks::steps(json.as_str(), name.as_str())
            .unwrap_or_default()
            .into_iter()
            .enumerate()
            .map(|(index, step)| RunbookStepRow {
                index: index.min(i32::MAX as usize) as i32,
                label: step.label.into(),
                kind_index: runbooks::kind_index(step.kind),
            })
            .collect::<Vec<_>>();
        let selected = window.get_runbook_selected_step();
        if selected < 0 || selected as usize >= rows.len() {
            window.set_runbook_selected_step(-1);
        }
        window.set_runbook_step_rows(std::rc::Rc::new(slint::VecModel::from(rows)).into());
    });

    let select_step_window = window.as_weak();
    window.on_select_runbook_step(move |json, name, index| {
        let Some(window) = select_step_window.upgrade() else {
            return;
        };
        let Ok(steps) = runbooks::steps(json.as_str(), name.as_str()) else {
            return;
        };
        let Some(step) = usize::try_from(index)
            .ok()
            .and_then(|index| steps.get(index))
        else {
            return;
        };
        window.set_runbook_author_step_label(step.label.clone().into());
        window.set_runbook_author_step_kind(runbooks::kind_index(step.kind));
        window.set_runbook_author_step_text(step.text.clone().into());
        match runbooks::step_advanced_json(json.as_str(), name.as_str(), index.max(0) as usize) {
            Ok(advanced) => window.set_runbook_author_step_advanced(advanced.into()),
            Err(error) => window.set_runbook_status(crate::translate_status(error.into())),
        }
    });

    let append_window = window.as_weak();
    window.on_append_runbook_step(move |json, name, label, kind_index, text, advanced| {
        let Some(window) = append_window.upgrade() else {
            return "".into();
        };
        let Some(kind) = step_kind_from_index(kind_index) else {
            window.set_runbook_status(crate::translate_status(
                "Choose a valid runbook step type.".into(),
            ));
            return "".into();
        };
        match runbooks::append_step(
            json.as_str(),
            name.as_str(),
            label.as_str(),
            kind,
            text.as_str(),
            advanced.as_str(),
        ) {
            Ok(updated) => updated.into(),
            Err(error) => {
                window.set_runbook_status(crate::translate_status(error.into()));
                "".into()
            }
        }
    });

    let replace_step_window = window.as_weak();
    window.on_replace_runbook_step(
        move |json, name, index, label, kind_index, text, advanced| {
            let Some(window) = replace_step_window.upgrade() else {
                return "".into();
            };
            let Some(kind) = step_kind_from_index(kind_index) else {
                window.set_runbook_status(crate::translate_status(
                    "Choose a valid runbook step type.".into(),
                ));
                return "".into();
            };
            let Ok(index) = usize::try_from(index) else {
                window.set_runbook_status(crate::translate_status(
                    "Select a runbook step to update.".into(),
                ));
                return "".into();
            };
            match runbooks::replace_step(
                json.as_str(),
                name.as_str(),
                index,
                label.as_str(),
                kind,
                text.as_str(),
                advanced.as_str(),
            ) {
                Ok(updated) => updated.into(),
                Err(error) => {
                    window.set_runbook_status(crate::translate_status(error.into()));
                    "".into()
                }
            }
        },
    );

    let enable_graph_window = window.as_weak();
    window.on_enable_runbook_dependency_graph(move |json, name| {
        let Some(window) = enable_graph_window.upgrade() else {
            return "".into();
        };
        match runbooks::enable_dependency_graph(json.as_str(), name.as_str()) {
            Ok(updated) => updated.into(),
            Err(error) => {
                window.set_runbook_status(crate::translate_status(error.into()));
                "".into()
            }
        }
    });

    let remove_step_window = window.as_weak();
    window.on_remove_runbook_step(move |json, name, index| {
        let Some(window) = remove_step_window.upgrade() else {
            return "".into();
        };
        let Ok(index) = usize::try_from(index) else {
            window.set_runbook_status(crate::translate_status(
                "Select a runbook step to remove.".into(),
            ));
            return "".into();
        };
        match runbooks::remove_step(json.as_str(), name.as_str(), index) {
            Ok(updated) => updated.into(),
            Err(error) => {
                window.set_runbook_status(crate::translate_status(error.into()));
                "".into()
            }
        }
    });

    let move_step_window = window.as_weak();
    window.on_move_runbook_step(move |json, name, from, to| {
        let Some(window) = move_step_window.upgrade() else {
            return "".into();
        };
        let (Ok(from), Ok(to)) = (usize::try_from(from), usize::try_from(to)) else {
            window.set_runbook_status(crate::translate_status(
                "Select a runbook step to move.".into(),
            ));
            return "".into();
        };
        match runbooks::move_step(json.as_str(), name.as_str(), from, to) {
            Ok(updated) => updated.into(),
            Err(error) => {
                window.set_runbook_status(crate::translate_status(error.into()));
                "".into()
            }
        }
    });

    let removal_review_window = window.as_weak();
    window.on_review_runbook_removal(move |name| {
        let Some(window) = removal_review_window.upgrade() else {
            return "".into();
        };
        match runbooks::list() {
            Ok(items) => match items.iter().find(|runbook| runbook.name == name.as_str()) {
                Some(runbook) => runbooks::revision(runbook).unwrap_or_default().into(),
                None => {
                    window.set_runbook_status(crate::translate_status(
                        "The saved runbook changed or was removed. Refresh the list.".into(),
                    ));
                    "".into()
                }
            },
            Err(error) => {
                window.set_runbook_status(crate::translate_status(error.into()));
                "".into()
            }
        }
    });

    let removal_window = window.as_weak();
    window.on_remove_runbook(move |name, token| {
        let Some(window) = removal_window.upgrade() else {
            return;
        };
        match runbooks::remove(name.as_str(), token.as_str()) {
            Ok(Some(_)) => {
                window.set_runbook_count(window.invoke_refresh_runbook_count());
                window.set_runbook_status(crate::translate_status(
                    format!("Removed saved runbook {}.", name).into(),
                ));
            }
            Ok(None) => {
                window.set_runbook_count(window.invoke_refresh_runbook_count());
                window.set_runbook_status(crate::translate_status(
                    "The saved runbook was already removed. Refresh the list.".into(),
                ));
            }
            Err(error) => {
                window.set_runbook_status(crate::translate_status(error.into()));
            }
        }
    });

    let review_window = window.as_weak();
    window.on_review_runbook_import(move |json, replace_matching| {
        let Some(window) = review_window.upgrade() else {
            return;
        };
        match runbooks::review_import(json.as_str(), replace_matching) {
            Ok(review) => {
                let status = if review.conflicts.is_empty() {
                    format!(
                        "Reviewed {} runbook(s). Apply this exact import to save them.",
                        review.count
                    )
                } else {
                    format!(
                        "Reviewed {} runbook(s); matching names to replace: {}.",
                        review.count,
                        review.conflicts.join(", ")
                    )
                };
                window.set_runbook_review_token(review.token.into());
                window.set_runbook_import_ready(true);
                window.set_runbook_status(crate::translate_status(status.into()));
            }
            Err(error) => {
                window.set_runbook_review_token("".into());
                window.set_runbook_import_ready(false);
                window.set_runbook_status(crate::translate_status(error.into()));
            }
        }
    });

    let apply_window = window.as_weak();
    window.on_apply_runbook_import(move |json, replace_matching, token| {
        let Some(window) = apply_window.upgrade() else {
            return;
        };
        let current_token = window.get_runbook_review_token();
        if !window.get_runbook_import_ready()
            || token.as_str() != current_token.as_str()
            || token.is_empty()
        {
            window.set_runbook_import_ready(false);
            window.set_runbook_review_token("".into());
            window.set_runbook_status(crate::translate_status(
                "Review this exact runbook import before applying it.".into(),
            ));
            return;
        }
        window.set_runbook_import_ready(false);
        match runbooks::apply_import(json.as_str(), replace_matching, token.as_str()) {
            Ok(count) => {
                window.set_runbook_review_token("".into());
                window.set_runbook_remove_name("".into());
                window.set_runbook_remove_token("".into());
                window.set_runbook_count(window.invoke_refresh_runbook_count());
                window.set_runbook_status(crate::translate_status(
                    format!("Imported {count} reviewed runbook(s). No step was executed.").into(),
                ));
            }
            Err(error) => {
                window.set_runbook_review_token("".into());
                window.set_runbook_status(crate::translate_status(error.into()));
            }
        }
    });

    let close_window = window.as_weak();
    window.on_close_runbooks(move || {
        if let Some(window) = close_window.upgrade() {
            window.set_runbook_visible(false);
            window.set_runbook_import_ready(false);
            window.set_runbook_review_token("".into());
            window.set_runbook_remove_name("".into());
            window.set_runbook_remove_token("".into());
        }
    });
}

fn step_kind_from_index(index: i32) -> Option<runbooks::StepKind> {
    match index {
        0 => Some(runbooks::StepKind::Draft),
        1 => Some(runbooks::StepKind::Copy),
        2 => Some(runbooks::StepKind::Note),
        3 => Some(runbooks::StepKind::Command),
        4 => Some(runbooks::StepKind::Wait),
        _ => None,
    }
}

fn refresh_snippet_model(window: &MainWindow, query: &str) {
    let normalized = query.trim().to_lowercase();
    match snippets::list() {
        Ok(items) => {
            let rows = items
                .into_iter()
                .filter(|item| {
                    normalized.is_empty()
                        || item.name.to_lowercase().contains(&normalized)
                        || item.group.to_lowercase().contains(&normalized)
                        || item
                            .tags
                            .iter()
                            .any(|tag| tag.to_lowercase().contains(&normalized))
                })
                .map(|item| CommandSnippet {
                    name: item.name.into(),
                    text: item.text.into(),
                    group: item.group.into(),
                    tags: item.tags.join(", ").into(),
                })
                .collect::<Vec<_>>();
            window.set_command_snippets(std::rc::Rc::new(slint::VecModel::from(rows)).into());
            window.set_command_draft_status(crate::translate_status("".into()));
        }
        Err(error) => {
            window.set_command_snippets(
                std::rc::Rc::new(slint::VecModel::from(Vec::<CommandSnippet>::new())).into(),
            );
            window.set_command_draft_status(crate::translate_status(error.into()));
        }
    }
}

fn update_command_draft_preview(window: &MainWindow, parameters: &[snippets::Parameter]) {
    if parameters
        .iter()
        .any(|parameter| parameter.kind == "secret")
    {
        if !window.get_session_active() || !window.get_active_session_private() {
            window.set_command_draft_preview("".into());
            window.set_command_draft_preview_valid(false);
            window.set_command_draft_status(crate::translate_status(
                "Connect an active private terminal session before using secret values.".into(),
            ));
            return;
        }
        let target_id = window.get_command_draft_secret_context_id();
        if target_id >= 0 && target_id != window.get_active_workspace_tab_id() {
            window.set_command_draft_preview("".into());
            window.set_command_draft_preview_valid(false);
            window.set_command_draft_status(crate::translate_status(
                "The active terminal changed. Secret values were cleared; enter them again in the intended private session.".into(),
            ));
            return;
        }
        if !window.get_command_draft_secrets_revealed() {
            window.set_command_draft_preview("".into());
            window.set_command_draft_preview_valid(false);
            window.set_command_draft_status(crate::translate_status(
                "Reveal the secret values to review the exact command before pasting.".into(),
            ));
            return;
        }
    }
    match snippets::expand(
        window.get_command_draft_text().as_str(),
        parameters,
        window.get_command_draft_raw_accepted(),
    ) {
        Ok(preview) => {
            window.set_command_draft_preview(preview.into());
            window.set_command_draft_preview_valid(true);
            window.set_command_draft_status(crate::translate_status(
                "Review the exact text below. Pasting never adds Enter or runs it.".into(),
            ));
        }
        Err(error) => {
            window.set_command_draft_preview("".into());
            window.set_command_draft_preview_valid(false);
            window.set_command_draft_status(crate::translate_status(error.into()));
        }
    }
}

fn draft_parameter_model(parameter: &snippets::Parameter) -> DraftParameter {
    DraftParameter {
        name: parameter.name.clone().into(),
        kind: parameter.kind.clone().into(),
        choices: parameter.choices.join(" · ").into(),
        value: parameter.value.clone().into(),
    }
}

fn clear_command_draft_review(
    window: &MainWindow,
    parameters: &std::rc::Rc<std::cell::RefCell<Vec<snippets::Parameter>>>,
    model: &std::rc::Rc<slint::VecModel<DraftParameter>>,
) {
    clear_parameter_values(&mut parameters.borrow_mut());
    model.set_vec(Vec::new());
    window.set_command_draft_preview("".into());
    window.set_command_draft_preview_valid(false);
    window.set_command_draft_has_secret(false);
    window.set_command_draft_secrets_revealed(false);
    window.set_command_draft_secret_context_id(-1);
    window.set_command_draft_raw_accepted(false);
}

fn clear_parameter_values(parameters: &mut Vec<snippets::Parameter>) {
    for parameter in parameters.iter_mut() {
        if parameter.kind == "secret" {
            parameter.value.zeroize();
        }
    }
    parameters.clear();
}

fn install_action_callbacks(window: &MainWindow) {
    let refresh_window = window.as_weak();
    window.on_refresh_action_items(move |query| {
        if let Some(window) = refresh_window.upgrade() {
            let actions = action_catalog::search(query.as_str(), &window);
            window.set_workspace_actions_empty(actions.is_empty());
            window.set_workspace_actions(std::rc::Rc::new(slint::VecModel::from(actions)).into());
        }
    });

    let pin_window = window.as_weak();
    window.on_toggle_workspace_action_pin(move |id| {
        let Some(window) = pin_window.upgrade() else {
            return;
        };
        let id = id.to_string();
        if !action_catalog::contains_action_id(&id) {
            return;
        }
        let status = match action_preferences::toggle_pin(&id) {
            Ok(true) => "Action pinned.",
            Ok(false) => "Action unpinned.",
            Err(error) => error,
        };
        crate::set_status(&window, appearance::translate(status).into());
        window.invoke_refresh_action_items(window.get_action_query());
    });

    let quick_select_toggle_window = window.as_weak();
    let quick_select_is_selected_window = window.as_weak();
    window.on_quick_select_target_selected(move |index| {
        let Some(window) = quick_select_is_selected_window.upgrade() else {
            return false;
        };
        let model = window.get_quick_select_selected_target_indices();
        (0..model.row_count()).any(|row| model.row_data(row) == Some(index))
    });

    let quick_select_hint_window = window.as_weak();
    window.on_quick_select_hint_index(move |hint| {
        let Some(window) = quick_select_hint_window.upgrade() else {
            return -1;
        };
        let model = window.get_quick_select_targets();
        (0..model.row_count())
            .find(|row| {
                model
                    .row_data(*row)
                    .is_some_and(|target| target.hint.as_str() == hint.as_str())
            })
            .map_or(-1, |index| index as i32)
    });

    let quick_select_uppercase_hint_window = window.as_weak();
    window.on_quick_select_uppercase_hint_index(move |hint| {
        let typed = hint.as_str();
        let uppercase_typed = typed.to_ascii_uppercase();
        if typed.is_empty() || typed != uppercase_typed.as_str() {
            return -1;
        }
        let Some(window) = quick_select_uppercase_hint_window.upgrade() else {
            return -1;
        };
        let model = window.get_quick_select_targets();
        let mut match_index = None;
        for row in 0..model.row_count() {
            let Some(target) = model.row_data(row) else {
                continue;
            };
            let upper = target.hint.as_str().to_ascii_uppercase();
            if target.hint.as_str() != upper.as_str() && upper == uppercase_typed {
                if match_index.is_some() {
                    return -1;
                }
                match_index = Some(row as i32);
            }
        }
        match_index.unwrap_or(-1)
    });

    window.on_toggle_quick_select_target(move |index| {
        let Some(window) = quick_select_toggle_window.upgrade() else {
            return;
        };
        let model = window.get_quick_select_selected_target_indices();
        let mut indices = (0..model.row_count())
            .filter_map(|row| model.row_data(row))
            .collect::<Vec<_>>();
        if let Some(position) = indices.iter().position(|selected| *selected == index) {
            indices.remove(position);
        } else if indices.len() < 64 {
            indices.push(index);
        } else {
            crate::set_status(&window, "Quick Select can batch up to 64 targets.".into());
            return;
        }
        window.set_quick_select_selected_target_indices(
            std::rc::Rc::new(slint::VecModel::from(indices)).into(),
        );
    });

    let action_window = window.as_weak();
    window.on_run_workspace_action(move |id| {
        let Some(window) = action_window.upgrade() else {
            return;
        };
        let action_id = id.to_string();
        let Some(action) = action_catalog::search("", &window)
            .into_iter()
            .find(|action| action.id.as_str() == action_id)
        else {
            return;
        };
        if !action.enabled {
            crate::set_status(&window, action.unavailable_reason);
            return;
        }
        let _ = action_preferences::record_used(&action_id);
        if let Some(index) = action_id
            .strip_prefix("workspace.tab.select-")
            .and_then(|number| number.parse::<usize>().ok())
            .filter(|number| (1..=9).contains(number))
        {
            select_workspace_tab_index(&window, index - 1);
            return;
        }
        match action_id.as_str() {
            "terminal.command-draft" => {
                window.invoke_refresh_command_snippets(window.get_command_draft_query());
                window.set_command_draft_visible(true);
            }
            "workflow.runbooks" => window.invoke_open_runbooks(),
            "appearance.settings" => window.set_settings_visible(true),
            "appearance.font.set-default" => window.invoke_save_font_as_default(),
            "profiles.export-json" => window.invoke_open_profile_export(),
            "profiles.import-json" => window.invoke_open_profile_import(),
            "terminal.find" => window.invoke_open_search(),
            "terminal.quick-select" => window.invoke_open_quick_select(false),
            "terminal.quick-select.words" => window.invoke_open_quick_select(true),
            "terminal.search.previous" => {
                window.invoke_search_terminal(window.get_search_query(), true)
            }
            "terminal.search.next" => {
                window.invoke_search_terminal(window.get_search_query(), false)
            }
            "terminal.review" => window.invoke_open_review(0, 0, 0, 0),
            "terminal.paste" => window.invoke_paste_from_clipboard(),
            "terminal.scroll.older" => window.invoke_page_history(1),
            "terminal.scroll.newer" => window.invoke_page_history(-1),
            "terminal.scroll.latest" => window.set_history_offset(0),
            "terminal.zoom.in" => window.invoke_zoom(0.5),
            "terminal.zoom.out" => window.invoke_zoom(-0.5),
            "terminal.zoom.reset" => {
                window.invoke_zoom(window.get_default_font_pt() - window.get_font_pt())
            }
            "terminal.shortcut-mode" => window.invoke_toggle_app_shortcuts(),
            "session.local" => window.invoke_open_local(),
            "session.attach-multiplexer" => window.invoke_review_local_multiplexer(),
            "session.connect-ssh" => window.invoke_open_panel(),
            "session.connect-telnet" => window.invoke_open_telnet_panel(),
            "session.connect-mosh" => window.invoke_open_mosh_panel(),
            "session.connect-sftp-console" => window.invoke_open_sftp_console_panel(),
            "session.reconnect-ssh" => window.invoke_request_ssh_reconnect(),
            "files.remote-browse" => window.invoke_open_remote_files(),
            "session.disconnect" => {
                if window.get_connecting() {
                    window.invoke_disconnect_session();
                } else {
                    window.invoke_open_disconnect_review();
                }
            }
            "ssh.key.import" => window.invoke_import_ssh_private_key(),
            "ssh.key.clear" => window.invoke_clear_ssh_private_key(),
            "workspace.elevate.tab" => window.invoke_review_elevation(0),
            "workspace.elevate.split" => window.invoke_review_elevation(1),
            "workspace.elevate.edit" => window.invoke_review_elevation(2),
            "workspace.tab.new" => window.invoke_new_workspace_tab(),
            "workspace.tab.select-previous" => select_adjacent_workspace_tab(&window, -1),
            "workspace.tab.select-next" => select_adjacent_workspace_tab(&window, 1),
            "workspace.tab.close" => {
                let active_id = window.get_active_workspace_tab_id();
                if active_id > 0 {
                    window.invoke_request_close_workspace_tab(active_id);
                }
            }
            "workspace.tab.restore-closed" => window.invoke_restore_closed_workspace_tab(),
            "workspace.pane.split-right" => window.invoke_split_workspace_pane(0),
            "workspace.pane.split-down" => window.invoke_split_workspace_pane(1),
            "workspace.pane.focus-left" => window.invoke_focus_workspace_pane(0),
            "workspace.pane.focus-right" => window.invoke_focus_workspace_pane(1),
            "workspace.pane.focus-up" => window.invoke_focus_workspace_pane(2),
            "workspace.pane.focus-down" => window.invoke_focus_workspace_pane(3),
            "workspace.pane.resize-horizontal" => window.invoke_resize_workspace_pane(0, 0.05),
            "workspace.pane.resize-vertical" => window.invoke_resize_workspace_pane(1, 0.05),
            "workspace.pane.shrink-horizontal" => window.invoke_resize_workspace_pane(0, -0.05),
            "workspace.pane.shrink-vertical" => window.invoke_resize_workspace_pane(1, -0.05),
            "workspace.pane.close" => {
                let active_id = window.get_active_workspace_tab_id();
                if active_id > 0 {
                    window.invoke_request_close_workspace_tab(active_id);
                }
            }
            "workspace.pane.equalize" => window.invoke_equalize_workspace_panes(),
            "workspace.pane.maximize" => window.invoke_toggle_workspace_pane_maximize(),
            "workspace.layout.manage" => window.set_settings_visible(true),
            "workspace.window.new" => window.invoke_new_workspace_window(),
            "workspace.window-set.manage" => window.set_settings_visible(true),
            "workspace.tab.move-left" => window.invoke_move_workspace_tab(-1),
            "workspace.tab.move-right" => window.invoke_move_workspace_tab(1),
            _ => {}
        }
    });
}

fn select_adjacent_workspace_tab(window: &MainWindow, direction: i32) {
    let next_index = window.get_active_workspace_tab_index() + direction;
    if next_index < 0 {
        return;
    }
    select_workspace_tab_index(window, next_index as usize);
}

fn select_workspace_tab_index(window: &MainWindow, index: usize) {
    let tabs = window.get_workspace_tabs();
    if let Some(tab) = tabs.row_data(index) {
        window.invoke_select_workspace_tab(tab.id);
    }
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
        crate::set_status(
            &window,
            "Could not read terminal history for review.".into(),
        );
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

pub(crate) fn pane_terminal_grid(window: &MainWindow, rect: pane_layout::Rect) -> (u16, u16) {
    let width = (window.get_viewport_width() * rect.width - 4.0).max(0.0);
    let height = (window.get_viewport_height() * rect.height - 30.0).max(0.0);
    if width <= 0.0 || height <= 0.0 {
        return (2, 2);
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
    terminal.set_cell_pixel_size(
        window.get_cell_width().ceil().max(1.0) as u32,
        window.get_cell_height().ceil().max(1.0) as u32,
    )?;
    let (text, rows, images) = terminal.render()?;
    window.set_terminal_accessible_text(text.into());
    window.set_terminal_rows(std::rc::Rc::new(slint::VecModel::from(rows)).into());
    window.set_terminal_images(std::rc::Rc::new(slint::VecModel::from(images)).into());
    Ok(())
}

#[cfg(not(target_arch = "wasm32"))]
fn run_native_terminal(window: &MainWindow) -> anyhow::Result<slint::Timer> {
    native_workspace::run(window)
}

#[cfg(target_arch = "wasm32")]
fn run_web_terminal(window: &MainWindow) -> slint::Timer {
    web_workspace::run(window)
}

#[cfg(target_arch = "wasm32")]
#[wasm_bindgen::prelude::wasm_bindgen(start)]
pub fn start_web() {
    std::panic::set_hook(Box::new(|panic| {
        web_sys::console::error_1(&format!("kwiNG WebAssembly panic: {panic}").into());
    }));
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

#[cfg(all(test, target_os = "linux"))]
mod accessibility_tests {
    use super::*;
    use i_slint_backend_testing::{AccessibleRole, ElementHandle};

    fn accessible_id_at_any_settings_scroll(
        window: &MainWindow,
        label: &str,
        expected_accessible_id: &str,
    ) -> Option<String> {
        for step in 0..=40 {
            let offset = -40.0 * step as f32;
            window.set_settings_scroll_y(offset);
            for control in ElementHandle::find_by_accessible_label(window, label) {
                if let Some(accessible_id) = control.accessible_id()
                    && accessible_id.as_str() == expected_accessible_id
                {
                    return Some(accessible_id.to_string());
                }
            }
        }
        None
    }

    fn accessible_id_at_any_command_draft_scroll(
        window: &MainWindow,
        label: &str,
    ) -> Option<String> {
        for offset in [0.0, -80.0, -160.0, -240.0, -320.0, -400.0, -480.0, -560.0] {
            window.set_command_draft_scroll_y(offset);
            if let Some(control) = ElementHandle::find_by_accessible_label(window, label).next() {
                return control
                    .accessible_id()
                    .map(|accessible_id| accessible_id.to_string());
            }
        }
        None
    }

    #[test]
    fn terminal_rows_expose_accessible_values_and_ids() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint accessibility test window");
        let row = TerminalRow {
            columns: 96,
            cursor_column: -1,
            cursor_visible: false,
            search_highlight: false,
            accessible_label: "Shell prompt".into(),
            accessible_value: "user@host$ whoami".into(),
            segments: std::rc::Rc::new(slint::VecModel::default()).into(),
        };
        let output = TerminalRow {
            accessible_label: "Command output".into(),
            accessible_value: "build completed".into(),
            ..row.clone()
        };
        window.set_terminal_rows(std::rc::Rc::new(slint::VecModel::from(vec![row, output])).into());

        let rows =
            ElementHandle::find_by_accessible_label(&window, "Shell prompt").collect::<Vec<_>>();
        assert_eq!(rows.len(), 1);
        assert_eq!(rows[0].accessible_role(), Some(AccessibleRole::Text));
        assert_eq!(
            rows[0].accessible_value().unwrap().as_str(),
            "user@host$ whoami"
        );
        assert_eq!(rows[0].accessible_id().unwrap().as_str(), "terminal-row-0");

        let output = ElementHandle::find_by_accessible_label(&window, "Command output")
            .next()
            .expect("command output row in Slint accessibility tree");
        assert_eq!(output.accessible_role(), Some(AccessibleRole::Text));
        assert_eq!(
            output.accessible_value().unwrap().as_str(),
            "build completed"
        );
        assert_eq!(output.accessible_id().unwrap().as_str(), "terminal-row-1");
    }

    #[test]
    fn appearance_settings_expose_the_theme_selector_accessibly() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint settings test window");
        window.set_settings_visible(true);
        window.set_settings_profile_status(crate::translate_status(
            "Review a settings profile.".into(),
        ));

        let theme = ElementHandle::find_by_accessible_label(
            &window,
            "Application and terminal color theme",
        )
        .next()
        .expect("theme selector in Slint accessibility tree");
        assert_eq!(theme.accessible_role(), Some(AccessibleRole::Combobox));
        assert_eq!(theme.accessible_id().unwrap().as_str(), "settings-theme");
        assert_eq!(theme.accessible_value().unwrap().as_str(), "Dark");

        for (label, accessible_id) in [
            (
                "Appearance and keyboard settings profile JSON",
                "settings-profile-json",
            ),
            ("Export", "settings-profile-export"),
            ("Copy JSON", "settings-profile-copy"),
            ("Review import", "settings-profile-review"),
            ("Apply reviewed settings", "settings-profile-apply"),
            ("Settings profile review status", "settings-profile-status"),
        ] {
            assert_eq!(
                accessible_id_at_any_settings_scroll(&window, label, accessible_id).as_deref(),
                Some(accessible_id),
                "{label} control in Slint accessibility tree"
            );
        }
    }

    #[test]
    fn named_settings_profiles_expose_accessible_controls() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create named settings profile test window");
        window.set_saved_settings_profiles(
            std::rc::Rc::new(slint::VecModel::from(vec!["Work".into()])).into(),
        );
        window.set_selected_settings_profile("Work".into());
        window.set_settings_visible(true);
        for (label, accessible_id) in [
            (
                "Named appearance and keyboard profile name",
                "settings-profile-name",
            ),
            (
                "Saved appearance and keyboard settings profiles",
                "settings-profile-select",
            ),
            (
                "Replace matching settings profile",
                "settings-profile-replace",
            ),
            ("Save current settings", "settings-profile-save"),
            ("Review saved settings", "settings-profile-load"),
            ("Remove saved settings", "settings-profile-remove"),
        ] {
            assert_eq!(
                accessible_id_at_any_settings_scroll(&window, label, accessible_id).as_deref(),
                Some(accessible_id),
                "{label} control in Slint accessibility tree"
            );
        }
    }

    #[test]
    fn workspace_recovery_setting_is_searchable_and_accessible_on_native_clients() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create workspace recovery settings test window");
        window.set_workspace_recovery_supported(true);
        window.set_settings_visible(true);
        window.set_settings_search_query("recovery privacy".into());

        assert_eq!(
            accessible_id_at_any_settings_scroll(
                &window,
                "Offer workspace recovery on next launch",
                "settings-workspace-recovery"
            )
            .as_deref(),
            Some("settings-workspace-recovery")
        );
        let recovery = ElementHandle::find_by_accessible_label(
            &window,
            "Offer workspace recovery on next launch",
        )
        .next()
        .expect("workspace recovery checkbox in the Slint accessibility tree");
        assert_eq!(recovery.accessible_role(), Some(AccessibleRole::Checkbox));
        assert_eq!(recovery.accessible_checked(), Some(true));
        assert!(
            ElementHandle::find_by_accessible_label(
                &window,
                "Application and terminal color theme"
            )
            .next()
            .is_none(),
            "recovery search should filter unrelated appearance settings"
        );
    }

    #[test]
    fn settings_search_filters_sections_case_insensitively() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint settings search test window");
        window.set_settings_visible(true);

        let search =
            ElementHandle::find_by_accessible_label(&window, "Search settings by name or task")
                .next()
                .expect("accessible settings search field");
        assert_eq!(search.accessible_role(), Some(AccessibleRole::TextInput));
        assert_eq!(search.accessible_id().unwrap().as_str(), "settings-search");

        window.set_settings_search_query("  LaYoUt  ".into());
        let search_value =
            ElementHandle::find_by_accessible_label(&window, "Search settings by name or task")
                .next()
                .expect("settings search field remains visible");
        assert_eq!(
            search_value.accessible_value().unwrap().as_str(),
            "  LaYoUt  "
        );
        let empty_results_visible =
            ElementHandle::find_by_accessible_label(&window, "No settings match your search")
                .next()
                .is_some();
        assert!(
            ElementHandle::find_by_accessible_label(&window, "Saved pane layout name")
                .next()
                .is_some(),
            "layout result should be visible (empty state visible: {empty_results_visible})"
        );
        assert!(
            ElementHandle::find_by_accessible_label(
                &window,
                "Application and terminal color theme"
            )
            .next()
            .is_none()
        );

        window.set_settings_search_query("named profile".into());
        assert!(
            ElementHandle::find_by_accessible_label(
                &window,
                "Named appearance and keyboard profile name"
            )
            .next()
            .is_some()
        );
        assert!(
            ElementHandle::find_by_accessible_label(
                &window,
                "Application and terminal color theme"
            )
            .next()
            .is_none()
        );

        window.set_settings_search_query("not-in-settings".into());
        assert!(
            ElementHandle::find_by_accessible_label(&window, "No settings match your search")
                .next()
                .is_some()
        );
        assert!(
            ElementHandle::find_by_accessible_label(&window, "Saved pane layout name")
                .next()
                .is_none()
        );
    }

    #[test]
    fn terminal_toolbar_controls_expose_stable_accessible_ids() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint toolbar accessibility test window");
        for (label, accessible_id) in [
            ("Open appearance settings", "settings-open"),
            (
                "Open saved command snippets and reviewed draft",
                "command-snippets-open",
            ),
            ("Find text in terminal scrollback", "terminal-find-open"),
            (
                "Paste text from the system clipboard into the terminal",
                "terminal-paste",
            ),
            (
                "Open terminal text input for input methods",
                "terminal-text-input-open",
            ),
            ("Open searchable terminal actions", "terminal-actions-open"),
            (
                "Select, search and copy terminal output",
                "terminal-review-open",
            ),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("toolbar control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }
        window.set_session_active(true);
        window.invoke_open_terminal_text_input();
        window.set_terminal_image_transmit_supported(true);
        let image_button = ElementHandle::find_by_accessible_label(
            &window,
            "Choose a PNG image to send to the active terminal",
        )
        .next()
        .expect("native Kitty image send button");
        assert_eq!(
            image_button.accessible_id().unwrap().as_str(),
            "terminal-image-send"
        );
        let text_input = ElementHandle::find_by_accessible_label(
            &window,
            "Terminal text input for keyboard and IME entry. Characters are sent immediately.",
        )
        .next()
        .expect("desktop IME text input");
        assert_eq!(
            text_input.accessible_role(),
            Some(AccessibleRole::TextInput)
        );
        assert_eq!(
            text_input.accessible_id().unwrap().as_str(),
            "terminal-text-input"
        );
        window.invoke_close_terminal_text_input();

        window.set_mobile_input_supported(true);
        let paste =
            ElementHandle::find_by_accessible_label(&window, "Paste from clipboard into terminal")
                .next()
                .expect("mobile paste button");
        assert_eq!(
            paste.accessible_id().unwrap().as_str(),
            "terminal-mobile-paste"
        );
    }

    #[test]
    fn terminal_search_match_controls_expose_stable_accessible_ids() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint search accessibility test window");
        window.set_search_visible(true);
        for (label, accessible_id) in [
            ("Previous search match", "terminal-search-previous"),
            ("Next search match", "terminal-search-next"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("search control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }
    }

    #[test]
    fn ssh_connection_fields_expose_stable_accessible_ids() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint SSH accessibility test window");
        window.set_ssh_supported(true);
        window.set_connection_panel_visible(true);

        let profiles =
            ElementHandle::find_by_accessible_label(&window, "Saved SSH connection profiles")
                .next()
                .expect("saved SSH profiles selector");
        assert_eq!(profiles.accessible_role(), Some(AccessibleRole::Combobox));
        assert_eq!(
            profiles.accessible_id().unwrap().as_str(),
            "ssh-profile-select"
        );

        let profile_name =
            ElementHandle::find_by_accessible_label(&window, "Connection profile name")
                .next()
                .expect("SSH profile-name field");
        assert_eq!(
            profile_name.accessible_role(),
            Some(AccessibleRole::TextInput)
        );
        assert_eq!(
            profile_name.accessible_id().unwrap().as_str(),
            "ssh-profile-name"
        );

        let private_session =
            ElementHandle::find_by_accessible_label(
                &window,
                "Do not save this session's host key, password, connection profile, or workspace recovery details",
            )
            .next()
            .expect("private SSH session option");
        assert_eq!(
            private_session.accessible_role(),
            Some(AccessibleRole::Checkbox)
        );
        assert_eq!(
            private_session.accessible_id().unwrap().as_str(),
            "ssh-private-session"
        );

        window.set_session_active(true);
        let private_toggle =
            ElementHandle::find_by_accessible_label(&window, "Mark this session private")
                .next()
                .expect("active session privacy control");
        assert_eq!(
            private_toggle.accessible_id().unwrap().as_str(),
            "session-private-toggle"
        );
    }

    #[test]
    fn telnet_panel_exposes_host_port_and_plaintext_confirmation_accessibly() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint Telnet accessibility test window");
        window.set_telnet_supported(true);
        window.set_telnet_panel_visible(true);

        let panel = ElementHandle::find_by_accessible_label(&window, "Connect to a Telnet host")
            .next()
            .expect("Telnet connection panel");
        assert_eq!(panel.accessible_role(), Some(AccessibleRole::Region));

        for (label, accessible_id, role) in [
            (
                "Telnet host name or IP address",
                "telnet-host",
                AccessibleRole::TextInput,
            ),
            (
                "Telnet port, from 1 to 65535",
                "telnet-port",
                AccessibleRole::TextInput,
            ),
            (
                "Telnet sends data without encryption. Other people on the network may read or change it. Use SSH whenever possible, and never send passwords or sensitive data over an untrusted network.",
                "telnet-plaintext-warning",
                AccessibleRole::Text,
            ),
            (
                "Confirm that Telnet sends data without encryption and can be read or changed in transit",
                "telnet-plaintext-consent",
                AccessibleRole::Checkbox,
            ),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("Telnet control {label}"));
            assert_eq!(control.accessible_role(), Some(role));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }
    }

    #[test]
    fn mosh_panel_exposes_route_and_system_openssh_limitations_accessibly() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint Mosh accessibility test window");
        window.set_mosh_supported(true);
        window.set_mosh_panel_visible(true);

        let panel = ElementHandle::find_by_accessible_label(&window, "Connect to a Mosh host")
            .next()
            .expect("Mosh connection panel");
        assert_eq!(panel.accessible_role(), Some(AccessibleRole::Region));

        for (label, accessible_id, role) in [
            (
                "Mosh host name or IPv4 address",
                "mosh-host",
                AccessibleRole::TextInput,
            ),
            (
                "Optional Mosh username",
                "mosh-username",
                AccessibleRole::TextInput,
            ),
            (
                "Mosh SSH port, from 1 to 65535",
                "mosh-ssh-port",
                AccessibleRole::TextInput,
            ),
            (
                "Optional absolute path to remote mosh-server",
                "mosh-server-path",
                AccessibleRole::TextInput,
            ),
            (
                "Optional Mosh UDP port or range from 1 to 65535",
                "mosh-udp-port-range",
                AccessibleRole::TextInput,
            ),
            (
                "Mosh uses the system OpenSSH client, SSH configuration and known_hosts file. kwiNG's saved SSH fingerprints and credentials are not used; authenticate through OpenSSH in the terminal.",
                "mosh-ssh-warning",
                AccessibleRole::Text,
            ),
            (
                "Mosh requires UDP. The default remote port range is 60000–61000; enter another single UDP port or range below when needed. It does not send complete historical scrollback after reconnect; use tmux or screen to retain command history. If mosh-server is outside the remote login PATH, enter its absolute path below.",
                "mosh-network-warning",
                AccessibleRole::Text,
            ),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("Mosh control {label}"));
            assert_eq!(control.accessible_role(), Some(role));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }
    }

    #[test]
    fn interactive_sftp_panel_exposes_route_and_system_openssh_limitations_accessibly() {
        i_slint_backend_testing::init_no_event_loop();

        let window =
            MainWindow::new().expect("create Slint SFTP console accessibility test window");
        window.set_sftp_console_supported(true);
        window.set_sftp_console_panel_visible(true);

        let panel =
            ElementHandle::find_by_accessible_label(&window, "Open an interactive SFTP console")
                .next()
                .expect("interactive SFTP console panel");
        assert_eq!(panel.accessible_role(), Some(AccessibleRole::Region));

        for (label, accessible_id, role) in [
            (
                "SFTP host name or IP address",
                "sftp-console-host",
                AccessibleRole::TextInput,
            ),
            (
                "Optional SFTP username",
                "sftp-console-username",
                AccessibleRole::TextInput,
            ),
            (
                "SFTP SSH port, from 1 to 65535",
                "sftp-console-port",
                AccessibleRole::TextInput,
            ),
            (
                "The interactive SFTP console uses the system OpenSSH client, SSH configuration, known_hosts file and authentication. kwiNG's saved SSH fingerprints and credentials are not used. Use Remote files on a pinned SSH connection for kwiNG-managed verification and transfers.",
                "sftp-console-ssh-warning",
                AccessibleRole::Text,
            ),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("SFTP console control {label}"));
            assert_eq!(control.accessible_role(), Some(role));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }
    }

    #[test]
    fn ssh_authentication_challenge_exposes_masked_and_echo_inputs() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint SSH authentication test window");
        window.set_authentication_name("Multi-factor authentication".into());
        window.set_authentication_instructions("Enter the one-time code.".into());
        window.set_authentication_prompt("Verification code:".into());
        window.set_authentication_echo(false);
        window.set_authentication_prompt_visible(true);

        let secret = ElementHandle::find_by_accessible_label(&window, "Verification code:")
            .find(|control| {
                control
                    .accessible_id()
                    .is_some_and(|id| id.as_str() == "ssh-auth-secret-response")
            })
            .expect("masked SSH authentication response field");
        assert_eq!(secret.accessible_role(), Some(AccessibleRole::TextInput));
        assert_eq!(
            secret.accessible_id().unwrap().as_str(),
            "ssh-auth-secret-response"
        );
        assert!(
            ElementHandle::find_by_accessible_label(&window, "Continue")
                .next()
                .is_some()
        );
        assert!(
            ElementHandle::find_by_accessible_label(&window, "Cancel connection")
                .next()
                .is_some()
        );

        window.set_authentication_echo(true);
        let visible = ElementHandle::find_by_accessible_label(&window, "Verification code:")
            .find(|control| {
                control
                    .accessible_id()
                    .is_some_and(|id| id.as_str() == "ssh-auth-visible-response")
            })
            .expect("echo-enabled SSH authentication response field");
        assert_eq!(visible.accessible_role(), Some(AccessibleRole::TextInput));
        assert_eq!(
            visible.accessible_id().unwrap().as_str(),
            "ssh-auth-visible-response"
        );
    }

    #[test]
    fn action_palette_exposes_search_and_available_actions() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint action palette test window");
        window.set_workspace_actions(
            std::rc::Rc::new(slint::VecModel::from(vec![WorkspaceAction {
                id: "terminal.find".into(),
                label: "Find in scrollback".into(),
                description: "Search the current terminal history.".into(),
                shortcut: "".into(),
                enabled: true,
                unavailable_reason: "".into(),
                pinned: true,
                recent: true,
            }]))
            .into(),
        );
        window.set_workspace_actions_empty(false);
        window.set_action_palette_visible(true);

        let dialog = ElementHandle::find_by_accessible_label(&window, "Terminal actions")
            .next()
            .expect("action palette in Slint accessibility tree");
        assert_eq!(dialog.accessible_role(), Some(AccessibleRole::Groupbox));

        let query = ElementHandle::find_by_accessible_label(
            &window,
            "Search terminal actions by name or task",
        )
        .next()
        .expect("action search field");
        assert_eq!(query.accessible_role(), Some(AccessibleRole::TextInput));
        assert_eq!(
            query.accessible_id().unwrap().as_str(),
            "action-search-input"
        );

        let action = ElementHandle::find_by_accessible_label(&window, "Find in scrollback")
            .next()
            .expect("terminal find action");
        assert_eq!(action.accessible_role(), Some(AccessibleRole::Button));
        assert_eq!(action.accessible_id().unwrap().as_str(), "terminal.find");
        let pin =
            ElementHandle::find_by_accessible_label(&window, "Unpin action, Find in scrollback")
                .next()
                .expect("pinned action control");
        assert_eq!(
            pin.accessible_id().unwrap().as_str(),
            "action-pin-terminal.find"
        );
        window.window().set_size(slint::PhysicalSize::new(320, 640));
        assert!(
            pin.absolute_position().x >= 0.0
                && pin.absolute_position().x + pin.size().width <= 320.0,
            "action pin control stays inside a 320px viewport",
        );
    }

    #[test]
    fn workspace_tab_controls_expose_stable_accessible_ids() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint workspace accessibility test window");
        window.set_workspace_tabs_supported(true);
        window.set_workspace_tabs(
            std::rc::Rc::new(slint::VecModel::from(vec![WorkspaceTab {
                id: 7,
                title: "Production".into(),
                connected: true,
                active: true,
            }]))
            .into(),
        );
        window.set_workspace_can_move_left(true);
        window.set_workspace_can_move_right(true);
        window.set_workspace_can_restore(true);
        window.set_workspace_can_split(true);
        window.set_workspace_panes(
            std::rc::Rc::new(slint::VecModel::from(vec![
                WorkspacePane {
                    id: 7,
                    title: "Production".into(),
                    active: true,
                    x: 0.0,
                    y: 0.0,
                    width: 0.5,
                    height: 1.0,
                    rows: std::rc::Rc::new(slint::VecModel::from(Vec::<TerminalRow>::new())).into(),
                    images: std::rc::Rc::new(slint::VecModel::from(Vec::<TerminalImage>::new()))
                        .into(),
                },
                WorkspacePane {
                    id: 8,
                    title: "Build".into(),
                    active: false,
                    x: 0.5,
                    y: 0.0,
                    width: 0.5,
                    height: 1.0,
                    rows: std::rc::Rc::new(slint::VecModel::from(Vec::<TerminalRow>::new())).into(),
                    images: std::rc::Rc::new(slint::VecModel::from(Vec::<TerminalImage>::new()))
                        .into(),
                },
            ]))
            .into(),
        );

        for (label, accessible_id) in [
            ("Move current tab left", "workspace-tab-move-left"),
            ("Move current tab right", "workspace-tab-move-right"),
            ("Current tab, Production", "workspace-tab-7"),
            ("Close tab, Production", "workspace-tab-close-7"),
            ("Open a new terminal tab", "workspace-tab-new"),
            ("Restore recently closed tab", "workspace-tab-restore"),
            ("Split pane right", "workspace-pane-split-right"),
            ("Split pane down", "workspace-pane-split-down"),
            ("Close focused pane", "workspace-pane-close"),
            ("Equalize pane sizes", "workspace-pane-equalize"),
            ("Maximize focused pane", "workspace-pane-maximize"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("workspace control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }

        window.set_workspace_pane_maximized(true);
        let restore = ElementHandle::find_by_accessible_label(&window, "Restore pane layout")
            .next()
            .expect("pane restore control");
        assert_eq!(
            restore.accessible_id().unwrap().as_str(),
            "workspace-pane-maximize"
        );
    }

    #[test]
    fn narrow_window_toolbars_scroll_to_trailing_touch_controls() {
        use slint::platform::PointerEventButton;

        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create narrow-window toolbar test window");
        window.window().set_size(slint::PhysicalSize::new(390, 844));
        window.set_workspace_tabs_supported(true);
        window.set_workspace_can_restore(true);
        window.set_workspace_can_split(true);
        window.set_workspace_tabs(
            std::rc::Rc::new(slint::VecModel::from(vec![
                WorkspaceTab {
                    id: 1,
                    title: "A long production session title".into(),
                    connected: true,
                    active: true,
                },
                WorkspaceTab {
                    id: 2,
                    title: "Another long development session".into(),
                    connected: false,
                    active: false,
                },
                WorkspaceTab {
                    id: 3,
                    title: "A third long staging session".into(),
                    connected: false,
                    active: false,
                },
            ]))
            .into(),
        );
        window.set_ssh_supported(true);
        window.set_session_active(true);
        window.set_mobile_input_supported(true);

        for (scroll_id, action_label) in [
            ("MainWindow::session-toolbar-scroll", "Disconnect"),
            (
                "MainWindow::workspace-tab-toolbar-scroll",
                "Split pane down",
            ),
            (
                "MainWindow::terminal-actions-toolbar-scroll",
                "Open searchable terminal actions",
            ),
        ] {
            let scroll = ElementHandle::find_by_element_id(&window, scroll_id)
                .next()
                .unwrap_or_else(|| panic!("narrow toolbar scroll view {scroll_id}"));
            assert_eq!(scroll.size().width, 390.0, "{scroll_id} viewport width");

            let scroll_origin = scroll.absolute_position();
            let scroll_size = scroll.size();
            let mut action = ElementHandle::find_by_accessible_label(&window, action_label).next();
            let initial_x = action.as_ref().map(|item| item.absolute_position().x);
            for _ in 0..12 {
                let action_is_visible = action.as_ref().is_some_and(|item| {
                    let item_x = item.absolute_position().x;
                    let item_right = item_x + item.size().width;
                    item_x >= scroll_origin.x && item_right <= scroll_origin.x + scroll_size.width
                });
                if action_is_visible {
                    break;
                }
                scroll.mock_drag(
                    slint::LogicalPosition::new(
                        scroll_origin.x + 12.0,
                        scroll_origin.y + scroll_size.height / 2.0,
                    ),
                    PointerEventButton::Left,
                );
                action = ElementHandle::find_by_accessible_label(&window, action_label).next();
            }
            let action =
                action.unwrap_or_else(|| panic!("touch scroll did not reveal {action_label}"));
            let action_id = action.accessible_id().unwrap();

            if let Some(initial_x) = initial_x {
                assert!(
                    action.absolute_position().x < initial_x,
                    "touch scrolling should move {action_id} into the narrow viewport",
                );
            }
            assert!(
                action.absolute_position().x + action.size().width
                    <= scroll_origin.x + scroll_size.width,
                "touch scrolling should reveal {action_id} inside its viewport",
            );
        }

        let mobile_window = MainWindow::new().expect("create narrow mobile-key test window");
        mobile_window
            .window()
            .set_size(slint::PhysicalSize::new(480, 640));
        mobile_window.set_session_active(true);
        mobile_window.set_mobile_input_supported(true);

        let right_key = ElementHandle::find_by_accessible_label(&mobile_window, "Right arrow")
            .next()
            .expect("right-arrow terminal key control");
        assert_eq!(
            right_key.accessible_id().unwrap().as_str(),
            "mobile-key-right"
        );
        let initial_x = right_key.absolute_position().x;

        mobile_window
            .window()
            .set_size(slint::PhysicalSize::new(320, 640));
        let scroll_id = "MainWindow::mobile-key-strip-scroll";
        let scroll = ElementHandle::find_by_element_id(&mobile_window, scroll_id)
            .next()
            .expect("mobile special-key strip scroll view");
        assert_eq!(
            scroll.size().width,
            320.0,
            "mobile-key strip viewport width"
        );
        let scroll_origin = scroll.absolute_position();
        let scroll_size = scroll.size();
        for _ in 0..8 {
            scroll.mock_drag(
                slint::LogicalPosition::new(
                    scroll_origin.x + 12.0,
                    scroll_origin.y + scroll_size.height / 2.0,
                ),
                PointerEventButton::Left,
            );
        }
        let right_key = ElementHandle::find_by_accessible_label(&mobile_window, "Right arrow")
            .next()
            .expect("right-arrow terminal key remains available");
        assert!(
            right_key.absolute_position().x < initial_x,
            "touch scrolling should move the right-arrow key into the narrow viewport",
        );
        assert!(
            right_key.absolute_position().x >= scroll_origin.x
                && right_key.absolute_position().x + right_key.size().width
                    <= scroll_origin.x + scroll_size.width,
            "touch scrolling should reveal the right-arrow key inside its viewport",
        );
    }

    #[test]
    fn remote_file_browser_exposes_path_status_and_directory_controls() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create remote file browser test window");
        window.set_remote_files_visible(true);
        window.set_remote_files_supported(true);
        window.set_remote_file_transfers_supported(true);
        window.set_remote_files_path("/srv".into());
        window.set_remote_files_new_directory_name("reports".into());
        window.set_remote_files_status(crate::translate_status("1 remote entry.".into()));
        window.set_remote_files_entries(
            std::rc::Rc::new(slint::VecModel::from(vec![
                RemoteFileEntry {
                    name: "config".into(),
                    path: "/srv/config".into(),
                    is_directory: true,
                    size_bytes: -1,
                    detail: "Folder".into(),
                },
                RemoteFileEntry {
                    name: "file.txt".into(),
                    path: "/srv/file.txt".into(),
                    is_directory: false,
                    size_bytes: 42,
                    detail: "42 bytes".into(),
                },
            ]))
            .into(),
        );

        let panel = ElementHandle::find_by_accessible_label(&window, "Remote files over SSH")
            .next()
            .expect("remote file browser panel");
        assert_eq!(panel.accessible_role(), Some(AccessibleRole::Groupbox));

        for (label, id) in [
            ("Remote directory path", "remote-files-path"),
            ("Remote file browser status", "remote-files-status"),
            ("New remote folder name", "remote-files-new-directory-name"),
            ("Open parent remote directory", "remote-files-parent"),
            ("Open remote folder, config", "remote-files-entry-config"),
            ("Remote file, file.txt", "remote-files-entry-file.txt"),
            (
                "Review deletion of remote item, config",
                "remote-files-delete-config",
            ),
            (
                "Review deletion of remote item, file.txt",
                "remote-files-delete-file.txt",
            ),
            (
                "Review rename of remote item, config",
                "remote-files-rename-config",
            ),
            (
                "Review rename of remote item, file.txt",
                "remote-files-rename-file.txt",
            ),
            ("Create folder", "remote-files-create-directory"),
            ("Upload file…", "remote-files-upload"),
            (
                "Download remote file, file.txt",
                "remote-files-download-file.txt",
            ),
            (
                "Preview remote text file, file.txt",
                "remote-files-preview-file.txt",
            ),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("remote file control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), id);
        }
        let file = ElementHandle::find_by_accessible_label(&window, "Remote file, file.txt")
            .next()
            .expect("remote file entry");
        assert_eq!(file.accessible_role(), Some(AccessibleRole::Text));
        window.window().set_size(slint::PhysicalSize::new(320, 640));
        for label in [
            "Review rename of remote item, file.txt",
            "Review deletion of remote item, file.txt",
            "Preview remote text file, file.txt",
            "Download remote file, file.txt",
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("narrow remote file control {label}"));
            assert!(
                control.absolute_position().x >= 0.0
                    && control.absolute_position().x + control.size().width <= 320.0,
                "remote file control fits a 320px viewport: {label}",
            );
        }

        window.set_remote_files_text_preview_path("/srv/file.txt".into());
        window.set_remote_files_text_preview_content("preview contents".into());
        window.set_remote_files_text_preview_original("preview contents".into());
        window.set_remote_files_text_preview_visible(true);
        let preview = ElementHandle::find_by_accessible_label(&window, "Remote text preview")
            .next()
            .expect("remote text preview dialog");
        assert_eq!(preview.accessible_role(), Some(AccessibleRole::Region));
        let preview_content =
            ElementHandle::find_by_accessible_label(&window, "Remote text file contents")
                .next()
                .expect("remote text preview contents");
        assert_eq!(
            preview_content.accessible_id().unwrap().as_str(),
            "remote-files-preview-content"
        );
        let save_button = ElementHandle::find_by_accessible_label(&window, "Save changes")
            .next()
            .expect("remote text save button");
        assert_eq!(
            save_button.accessible_id().unwrap().as_str(),
            "remote-files-preview-save"
        );
        window.set_remote_files_text_preview_content("edited contents".into());
        window.set_remote_files_text_discard_review_visible(true);
        let discard_review =
            ElementHandle::find_by_accessible_label(&window, "Review unsaved remote text changes")
                .next()
                .expect("unsaved remote text review");
        assert_eq!(
            discard_review.accessible_role(),
            Some(AccessibleRole::Region)
        );
        for (label, id) in [
            ("Keep editing", "remote-files-preview-keep-editing"),
            ("Discard changes", "remote-files-preview-discard"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("unsaved remote text review control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), id);
        }
        window.set_remote_files_text_discard_review_visible(false);
        window.set_remote_files_text_preview_visible(false);

        window.set_remote_files_delete_path("/srv/config".into());
        window.set_remote_files_delete_is_directory(true);
        window.set_remote_files_delete_review_visible(true);
        let review = ElementHandle::find_by_accessible_label(&window, "Review remote deletion")
            .next()
            .expect("remote deletion review");
        assert_eq!(review.accessible_role(), Some(AccessibleRole::Region));
        for (label, id) in [
            ("Cancel", "remote-files-delete-cancel"),
            ("Delete permanently", "remote-files-delete-confirm"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("remote deletion review control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), id);
        }

        window.set_remote_files_delete_review_visible(false);
        window.set_remote_files_rename_path("/srv/file.txt".into());
        window.set_remote_files_rename_name("renamed.txt".into());
        window.set_remote_files_rename_is_directory(false);
        window.set_remote_files_rename_review_visible(true);
        let rename_review =
            ElementHandle::find_by_accessible_label(&window, "Review remote rename")
                .next()
                .expect("remote rename review");
        assert_eq!(
            rename_review.accessible_role(),
            Some(AccessibleRole::Region)
        );
        let rename_name =
            ElementHandle::find_by_accessible_label(&window, "New name in the same remote folder")
                .next()
                .expect("remote rename name input");
        assert_eq!(
            rename_name.accessible_id().unwrap().as_str(),
            "remote-files-rename-name"
        );
        for (label, id) in [
            ("Cancel", "remote-files-rename-cancel"),
            ("Rename item", "remote-files-rename-confirm"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("remote rename control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), id);
        }
        window.set_remote_files_rename_review_visible(false);
        window.set_remote_files_transfer_kind("upload".into());
        window.set_remote_files_transfer_remote_path("/srv/file.txt".into());
        window.set_remote_files_transfer_local_path("/tmp/file.txt".into());
        window.set_remote_files_transfer_overwrite(true);
        window.set_remote_files_transfer_review_visible(true);
        let transfer_review =
            ElementHandle::find_by_accessible_label(&window, "Review remote file transfer")
                .next()
                .expect("remote transfer review");
        assert_eq!(
            transfer_review.accessible_role(),
            Some(AccessibleRole::Region)
        );
        for (label, id) in [
            ("Cancel transfer", "remote-files-transfer-cancel"),
            ("Start transfer", "remote-files-transfer-confirm"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("remote transfer review control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), id);
        }
    }

    #[test]
    fn remote_transfer_queue_exposes_review_retry_and_remove_controls() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create transfer queue test window");
        window.set_remote_files_visible(true);
        window.set_remote_files_transfer_queue_supported(true);
        window.set_remote_files_transfer_queue(
            std::rc::Rc::new(slint::VecModel::from(vec![
                RemoteTransferQueueItem {
                    id: "transfer-1".into(),
                    direction: "upload".into(),
                    remote_path: "/srv/release.tar".into(),
                    local_path: "/tmp/release.tar".into(),
                    state: "interrupted".into(),
                    error: "The app closed while this transfer was running.".into(),
                    overwrite: false,
                },
                RemoteTransferQueueItem {
                    id: "transfer-2".into(),
                    direction: "download".into(),
                    remote_path: "/srv/archive.tar".into(),
                    local_path: "Private app storage".into(),
                    state: "export_pending".into(),
                    error: "The export location was cancelled.".into(),
                    overwrite: true,
                },
            ]))
            .into(),
        );
        window.set_remote_files_transfer_queue_visible(true);

        let queue =
            ElementHandle::find_by_accessible_label(&window, "Reviewed remote transfer queue")
                .next()
                .expect("remote transfer queue dialog");
        assert_eq!(queue.accessible_role(), Some(AccessibleRole::Region));
        for (label, id) in [
            (
                "Start queued transfers",
                "remote-files-transfer-queue-start",
            ),
            ("Retry", "remote-files-transfer-retry-transfer-1"),
            ("Export", "remote-files-transfer-export-transfer-2"),
            ("Remove", "remote-files-transfer-remove-transfer-1"),
            ("Close queue", "remote-files-transfer-queue-close"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("transfer queue control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), id);
        }
        assert!(
            ElementHandle::find_by_accessible_label(&window, "Remote: /srv/release.tar")
                .next()
                .is_some()
        );
        assert!(
            ElementHandle::find_by_accessible_label(&window, "Local: /tmp/release.tar")
                .next()
                .is_some()
        );
    }

    #[test]
    fn unreadable_transfer_queue_exposes_a_reviewed_reset() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create transfer queue recovery test window");
        window.set_remote_files_visible(true);
        window.set_remote_files_transfer_queue_supported(false);
        window.set_remote_files_transfer_queue_recovery_available(true);
        window.set_remote_files_transfer_queue_status(crate::translate_status(
            "The saved transfer queue is damaged or unsupported.".into(),
        ));
        window.set_remote_files_transfer_queue_visible(true);

        let reset = ElementHandle::find_by_accessible_label(&window, "Forget unreadable queue…")
            .next()
            .expect("queue reset is available for review");
        assert_eq!(
            reset.accessible_id().unwrap().as_str(),
            "remote-files-transfer-queue-discard"
        );

        window.set_remote_files_transfer_queue_discard_review_visible(true);
        let review =
            ElementHandle::find_by_accessible_label(&window, "Review saved transfer queue removal")
                .next()
                .expect("queue removal review dialog");
        assert_eq!(review.accessible_role(), Some(AccessibleRole::Region));
        for (label, id) in [
            ("Cancel", "remote-files-transfer-queue-discard-cancel"),
            (
                "Forget saved queue",
                "remote-files-transfer-queue-discard-confirm",
            ),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("transfer queue reset control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), id);
        }
    }

    #[test]
    fn window_close_review_exposes_named_choices_and_accessible_ids() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint window-close review window");
        window.set_window_close_review_visible(true);

        for (label, accessible_id) in [
            ("Keep sessions open", "window-close-cancel"),
            ("Close kwiNG", "window-close-confirm"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("window-close control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }
    }

    #[test]
    fn elevation_review_can_be_dismissed_without_launching() {
        i_slint_backend_testing::init_no_event_loop();
        let window = MainWindow::new().expect("create Slint elevation review");
        window.set_elevation_supported(true);
        window.set_session_active(true);
        install_action_callbacks(&window);
        window.on_elevation_preview(|_, _, _| "provider".into());
        window.on_open_elevation(|_, _, _, _, _, _| panic!("unexpected local launch"));
        window.invoke_run_workspace_action("workspace.elevate.tab".into());
        assert!(!window.get_input_ready());
        let open = ElementHandle::find_by_accessible_label(&window, "Open locally")
            .next()
            .expect("local confirmation button");
        assert_eq!(open.accessible_id().unwrap().as_str(), "elevation-confirm");
        window.invoke_dismiss_elevation();
        assert!(window.get_input_ready());
    }

    #[test]
    fn terminal_paste_review_exposes_preview_and_named_choices() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint paste-review window");
        window.set_terminal_paste_text("command\\n\\u{1b}".into());
        window.set_terminal_paste_review_visible(true);

        for (label, accessible_id) in [
            (
                "Text waiting to be pasted into the terminal",
                "terminal-paste-review-text",
            ),
            ("Cancel paste", "terminal-paste-review-cancel"),
            ("Send paste", "terminal-paste-review-confirm"),
        ] {
            let control = ElementHandle::find_by_accessible_label(&window, label)
                .next()
                .unwrap_or_else(|| panic!("terminal-paste control {label}"));
            assert_eq!(control.accessible_id().unwrap().as_str(), accessible_id);
        }
    }

    #[test]
    fn action_palette_runs_font_default_and_reset_actions() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint action dispatch test window");
        window.on_save_font(|_| true);
        install_action_callbacks(&window);
        window.set_font_pt(15.0);

        window.invoke_run_workspace_action("appearance.font.set-default".into());
        assert_eq!(window.get_default_font_pt(), 15.0);

        window.set_font_pt(13.5);
        window.invoke_run_workspace_action("terminal.zoom.reset".into());
        assert_eq!(window.get_font_pt(), 15.0);
    }

    #[test]
    fn action_palette_opens_secret_free_profile_transfer() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint profile action test window");
        window.on_export_profiles(|| "{\"version\":1,\"profiles\":[]}".into());
        install_action_callbacks(&window);

        window.invoke_run_workspace_action("profiles.export-json".into());
        assert!(window.get_connection_panel_visible());
        assert_eq!(
            window.get_profile_transfer_json().as_str(),
            "{\"version\":1,\"profiles\":[]}"
        );
    }

    #[test]
    fn action_palette_selects_the_adjacent_session_tab() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint tab selection test window");
        window.set_workspace_tabs_supported(true);
        window.set_workspace_tabs(
            std::rc::Rc::new(slint::VecModel::from(vec![
                WorkspaceTab {
                    id: 7,
                    title: "First".into(),
                    connected: true,
                    active: true,
                },
                WorkspaceTab {
                    id: 9,
                    title: "Second".into(),
                    connected: true,
                    active: false,
                },
            ]))
            .into(),
        );
        window.set_active_workspace_tab_index(0);
        window.set_workspace_can_move_right(true);
        let selected = std::rc::Rc::new(std::cell::Cell::new(0));
        let selected_tab = std::rc::Rc::clone(&selected);
        window.on_select_workspace_tab(move |id| selected_tab.set(id));
        install_action_callbacks(&window);

        window.invoke_run_workspace_action("workspace.tab.select-next".into());
        assert_eq!(selected.get(), 9);
    }

    #[test]
    fn action_palette_explains_empty_search_results() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create Slint empty action palette test window");
        window.set_workspace_actions_empty(true);
        window.set_action_palette_visible(true);

        let message =
            ElementHandle::find_by_accessible_label(&window, "No actions match this search.")
                .next()
                .expect("empty search explanation in Slint accessibility tree");
        assert_eq!(message.accessible_role(), Some(AccessibleRole::Text));
    }

    #[test]
    fn command_snippet_dialog_exposes_review_and_paste_controls() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create command snippet accessibility test window");
        install_snippet_callbacks(&window);
        window.set_command_draft_vault_supported(true);
        window.set_command_draft_name("Deploy".into());
        window.set_command_draft_text("login --token {{token:secret}}".into());
        window.set_session_active(true);
        window.set_active_session_private(true);
        window.set_command_draft_visible(true);
        window.set_command_draft_transfer_visible(true);
        window.invoke_review_command_draft();
        window.invoke_update_command_parameter(0, "masked-test-credential".into());
        window.invoke_reveal_command_draft_secrets(true);
        let panel = ElementHandle::find_by_accessible_label(
            &window,
            "Saved command snippets and reviewed draft",
        )
        .next()
        .expect("command snippet dialog in accessibility tree");
        assert_eq!(panel.accessible_role(), Some(AccessibleRole::Region));
        for (label, accessible_id) in [
            (
                "Search saved snippets by name, group or tag",
                "command-snippet-search",
            ),
            ("Saved snippet name", "command-snippet-name"),
            (
                "Hide portable command snippet JSON transfer",
                "command-snippet-transfer-toggle",
            ),
            (
                "Versioned command snippet JSON import and export",
                "command-snippet-transfer-json",
            ),
            (
                "Replace saved snippets with matching names",
                "command-snippet-replace-matching",
            ),
            ("Export snippet JSON", "command-snippet-export"),
            ("Copy snippet JSON", "command-snippet-copy-json"),
            (
                "Review snippet JSON import",
                "command-snippet-review-import",
            ),
            (
                "Apply reviewed snippet import",
                "command-snippet-apply-import",
            ),
            ("Snippet group, optional", "command-snippet-group"),
            ("Snippet tags, separated by commas", "command-snippet-tags"),
            ("Command or command template", "command-draft-editor"),
            (
                "Allow raw values without shell quoting",
                "command-draft-raw-accepted",
            ),
            (
                "Reveal secret values only in a private terminal session",
                "command-draft-secrets-revealed",
            ),
            (
                "Load saved secret for token from the device credential store",
                "command-draft-secret-load-token",
            ),
            (
                "Save secret for token in the device credential store",
                "command-draft-secret-save-token",
            ),
            (
                "Forget saved secret for token from the device credential store",
                "command-draft-secret-forget-token",
            ),
            (
                "Exact command text for review before paste",
                "command-draft-preview",
            ),
            (
                "Copy reviewed text only. No terminal input is sent.",
                "command-draft-copy-only",
            ),
            ("Paste reviewed text", "command-draft-paste"),
        ] {
            assert_eq!(
                accessible_id_at_any_command_draft_scroll(&window, label).as_deref(),
                Some(accessible_id),
                "command snippet control {label}"
            );
        }

        assert!(window.get_command_draft_preview_valid());
        let copy_only = ElementHandle::find_by_accessible_label(
            &window,
            "Copy reviewed text only. No terminal input is sent.",
        )
        .next()
        .expect("secret-bearing command copy control");
        assert_eq!(copy_only.accessible_enabled(), Some(false));

        window.set_command_draft_text("echo reviewed".into());
        window.invoke_review_command_draft();
        assert!(window.get_command_draft_preview_valid());
        let copy_only = ElementHandle::find_by_accessible_label(
            &window,
            "Copy reviewed text only. No terminal input is sent.",
        )
        .next()
        .expect("non-secret command copy control");
        assert_eq!(copy_only.accessible_enabled(), Some(true));
    }

    #[test]
    fn command_secret_reveal_is_private_and_bound_to_active_tab() {
        i_slint_backend_testing::init_no_event_loop();

        let window = MainWindow::new().expect("create command secret review window");
        install_snippet_callbacks(&window);
        window.set_command_draft_text("login --token {{token:secret}}".into());
        window.invoke_review_command_draft();
        assert!(window.get_command_draft_has_secret());

        window.invoke_reveal_command_draft_secrets(true);
        assert!(!window.get_command_draft_secrets_revealed());
        assert!(
            window
                .get_command_draft_status()
                .contains("Connect an active private terminal session")
        );
        window.invoke_update_command_parameter(0, "premature-secret".into());
        let parameters = window.get_command_draft_parameters();
        assert_eq!(
            parameters
                .row_data(0)
                .expect("secret parameter exists")
                .value,
            "",
            "secret input is discarded outside an active private session"
        );

        window.set_session_active(true);
        window.set_active_workspace_tab_id(4);
        set_active_session_privacy(&window, true);
        window.invoke_reveal_command_draft_secrets(true);
        assert!(window.get_command_draft_secrets_revealed());
        assert_eq!(window.get_command_draft_secret_context_id(), 4);

        window.invoke_update_command_parameter(0, "one-time-secret".into());
        assert!(window.get_command_draft_preview_valid());
        assert!(
            window
                .get_command_draft_preview()
                .contains("one-time-secret")
        );

        window.set_active_workspace_tab_id(5);
        set_active_session_privacy(&window, true);
        assert!(!window.get_command_draft_secrets_revealed());
        assert!(!window.get_command_draft_preview_valid());
        assert_eq!(window.get_command_draft_secret_context_id(), -1);
        let parameters = window.get_command_draft_parameters();
        assert_eq!(
            parameters
                .row_data(0)
                .expect("secret parameter remains")
                .value,
            "",
            "switching private terminal tabs clears the secret value"
        );

        window.invoke_reveal_command_draft_secrets(true);
        window.invoke_update_command_parameter(0, "one-time-secret".into());
        assert!(window.get_command_draft_preview_valid());

        set_active_session_privacy(&window, false);
        assert!(!window.get_command_draft_secrets_revealed());
        assert!(!window.get_command_draft_preview_valid());
        assert!(
            !window
                .get_command_draft_preview()
                .contains("one-time-secret")
        );
        let parameters = window.get_command_draft_parameters();
        assert_eq!(
            parameters
                .row_data(0)
                .expect("secret parameter remains")
                .value,
            "",
            "leaving a private session clears the transient secret value"
        );
    }
}
