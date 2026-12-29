// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
slint::include_modules!();

mod appearance;
mod host_keys;
mod input;
#[cfg(not(target_arch = "wasm32"))]
mod private_key_import;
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
    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    use session::spawn_local_shell;
    use session::{AuthenticationMethod, TransportState, spawn_ssh_session};
    use std::cell::RefCell;
    use std::num::NonZeroU16;
    use std::rc::Rc;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex};
    use std::time::Duration;
    use zeroize::Zeroizing;

    let initial_size = terminal_grid(window);
    let (private_key_sender, private_key_receiver) = std::sync::mpsc::sync_channel(1);
    private_key_import::install(private_key_sender).map_err(anyhow::Error::msg)?;
    let selected_private_key = Rc::new(RefCell::new(None::<Zeroizing<String>>));
    window.set_ssh_private_key_supported(true);
    let import_window = window.as_weak();
    window.on_import_ssh_private_key(move || {
        let Some(window) = import_window.upgrade() else { return };
        if window.get_connecting() {
            return;
        }
        window.set_status("Choose an SSH private-key file. It will stay on this device.".into());
        if let Err(error) = private_key_import::request() {
            window.set_status(error.into());
        }
    });
    let clear_key = Rc::clone(&selected_private_key);
    let clear_key_window = window.as_weak();
    window.on_clear_ssh_private_key(move || {
        clear_key.borrow_mut().take();
        if let Some(window) = clear_key_window.upgrade() {
            window.set_ssh_private_key_selected(false);
            window.set_ssh_private_key_passphrase("".into());
        }
    });
    let search_request = Rc::new(RefCell::new(None::<(String, bool)>));
    let callback_search_request = Rc::clone(&search_request);
    window.on_search_terminal(move |query, backwards| {
        *callback_search_request.borrow_mut() = Some((query.to_string(), backwards));
    });
    let initial_transport: Option<Box<dyn session::SessionTransport>> = {
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        {
            match spawn_local_shell(initial_size.0, initial_size.1) {
                Ok(transport) => Some(transport),
                Err(error) => {
                    window.set_input_error(format!("Could not start local shell: {error}").into());
                    None
                }
            }
        }
        #[cfg(any(target_os = "android", target_os = "ios"))]
        {
            None
        }
    };
    let initial_label = if initial_transport.is_some() {
        "Local shell".to_owned()
    } else {
        String::new()
    };
    window.set_session_title(if initial_label.is_empty() {
        "No session".into()
    } else {
        initial_label.clone().into()
    });
    window.set_session_active(initial_transport.is_some());
    let transport = Arc::new(Mutex::new(initial_transport));
    let pending = std::rc::Rc::new(std::cell::RefCell::new(
        None::<(
            Box<dyn session::SessionTransport>,
            String,
            Option<(String, u16, String)>,
        )>,
    ));
    let reset = std::rc::Rc::new(std::cell::Cell::new(false));
    let session_label = Arc::new(Mutex::new(initial_label));
    if transport
        .lock()
        .map(|current| current.is_none())
        .unwrap_or(true)
    {
        #[cfg(any(target_os = "android", target_os = "ios"))]
        window.set_status("No session · connect to a remote SSH host".into());
    }
    let window_transport = Arc::clone(&transport);
    let close_pending = pending.clone();
    window.window().on_close_requested(move || {
        close_pending.borrow_mut().take();
        if let Ok(mut transport) = window_transport.lock()
            && let Some(transport) = transport.as_mut()
        {
            transport.close();
        }
        slint::CloseRequestResponse::HideWindow
    });

    let application_cursor = Arc::new(AtomicBool::new(false));
    let key_application_cursor = Arc::clone(&application_cursor);
    let key_transport = Arc::clone(&transport);
    let input_window = window.as_weak();
    let send = std::rc::Rc::new(move |bytes: &[u8]| {
        let Some(window) = input_window.upgrade() else { return };
        if bytes.is_empty() || window.get_connection_panel_visible() || window.get_connecting() {
            return;
        }
        let sent = key_transport.lock().is_ok_and(|mut current| {
            current.as_mut().is_some_and(|transport| {
                transport.state() == TransportState::Running && transport.write_input(bytes).is_ok()
            })
        });
        if sent {
            window.set_history_offset(0);
        }
        window.set_input_error(if sent {
            "".into()
        } else {
            "Input not sent · check the connection and retry".into()
        });
    });
    let literal = send.clone();
    window.on_send_text(move |text| literal(text.as_str().as_bytes()));
    window.on_send_key(move |text, name, control, alt, shift| {
        let bytes = input::encode(
            text.as_str(),
            name.as_str(),
            control,
            alt,
            shift,
            key_application_cursor.load(Ordering::Relaxed),
        );
        send(&bytes);
    });

    #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
    {
        window.set_local_supported(true);
        let local_pending = pending.clone();
        let local_window = window.as_weak();
        window.on_open_local(move || {
            let Some(window) = local_window.upgrade() else { return };
            if window.get_session_active() || window.get_connecting() {
                return;
            }
            let (rows, cols) = terminal_grid(&window);
            match spawn_local_shell(rows, cols) {
                Ok(shell) => {
                    *local_pending.borrow_mut() = Some((shell, "Local shell".to_owned(), None));
                    window.set_connecting(true);
                }
                Err(error) => window.set_input_error(format!("Could not start local shell: {error}").into()),
            }
        });
    }

    let connect_pending = pending.clone();
    let connect_private_key = Rc::clone(&selected_private_key);
    let connect_window = window.as_weak();
    window.on_connect_ssh(
        move |gateway_url,
              gateway_token,
              host,
              port,
              username,
              expected_fingerprint,
              password,
              use_agent,
              use_keyboard_interactive,
              use_private_key,
              private_key_passphrase| {
            let Some(window) = connect_window.upgrade() else {
                return;
            };
            if window.get_connecting() {
                return;
            }
            if [use_agent, use_keyboard_interactive, use_private_key]
                .into_iter()
                .filter(|selected| *selected)
                .count() > 1
            {
                window.set_status("Choose one SSH authentication method.".into());
                return;
            }
            if use_private_key && connect_private_key.borrow().is_none() {
                window.set_status("Choose an SSH private-key file before connecting.".into());
                return;
            }
            window.set_input_error("".into());
            let _ = (gateway_url, gateway_token);
            let port = match port.as_str().trim().parse::<u16>() {
                Ok(port) if port != 0 => port,
                _ => {
                    // The form is still open and no connection was attempted.
                    window.set_port_error(true);
                    return;
                }
            };
            let host = host.to_string();
            let username = username.to_string();
            let expected_fingerprint = expected_fingerprint.to_string();
            let label = format!("SSH · {username}@{host}:{port}");
            let (rows, cols) = terminal_grid(&window);
            let private_key = connect_private_key.borrow_mut().take();
            window.set_ssh_private_key_selected(false);
            let private_key_passphrase = if use_private_key && !private_key_passphrase.is_empty() {
                Some(Zeroizing::new(private_key_passphrase.to_string()))
            } else {
                None
            };
            match spawn_ssh_session(
                host.clone(),
                port,
                username,
                expected_fingerprint.clone(),
                password.to_string(),
                match (use_agent, use_keyboard_interactive, use_private_key) {
                    (true, false, false) => AuthenticationMethod::Agent,
                    (false, true, false) => AuthenticationMethod::KeyboardInteractive,
                    (false, false, true) => AuthenticationMethod::PrivateKey,
                    (false, false, false) => AuthenticationMethod::Password,
                    _ => unreachable!("authentication methods validated above"),
                },
                private_key,
                private_key_passphrase,
                rows,
                cols,
            ) {
                Ok(next_transport) => {
                    *connect_pending.borrow_mut() = Some((
                        next_transport,
                        label,
                        Some((host, port, expected_fingerprint)),
                    ));
                    window.set_connecting(true);
                    window.set_ssh_password("".into());
                    window.set_ssh_private_key_passphrase("".into());
                    window.set_gateway_token("".into());
                    window.set_connection_panel_visible(false);
                    window.set_status("SSH · Verifying host and opening shell…".into());
                }
                Err(error) => {
                    window.set_ssh_password("".into());
                    window.set_ssh_private_key_passphrase("".into());
                    window.set_gateway_token("".into());
                    window.set_status(format!("Could not start SSH session: {error}").into());
                }
            }
        },
    );

    let auth_pending = pending.clone();
    let auth_window = window.as_weak();
    window.on_submit_ssh_authentication(move |response| {
        let Some(window) = auth_window.upgrade() else {
            return;
        };
        let submitted = auth_pending
            .borrow_mut()
            .as_mut()
            .map(|(candidate, _, _)| candidate.respond_to_authentication(response.to_string()));
        match submitted {
            Some(Ok(())) => {
                window.set_authentication_response("".into());
                window.set_authentication_prompt_visible(false);
                window.set_status("Waiting for the SSH server…".into());
            }
            Some(Err(error)) => window.set_status(error.to_string().into()),
            None => window.set_status("No SSH authentication challenge is active.".into()),
        }
    });

    let cancel_auth_window = window.as_weak();
    window.on_cancel_ssh_authentication(move || {
        if let Some(window) = cancel_auth_window.upgrade() {
            window.set_authentication_prompt_visible(false);
            window.set_authentication_response("".into());
            window.invoke_disconnect_session();
        }
    });

    let disconnect_pending = pending.clone();
    let disconnect_reset = reset.clone();
    let disconnect_transport = Arc::clone(&transport);
    let disconnect_label = Arc::clone(&session_label);
    let disconnect_window = window.as_weak();
    window.on_disconnect_session(move || {
        if let Some((mut candidate, _, _)) = disconnect_pending.borrow_mut().take() {
            candidate.close();
            if let Some(window) = disconnect_window.upgrade() {
                window.set_connecting(false);
                window.set_input_error("Connection cancelled".into());
            }
            return;
        }
        disconnect_reset.set(true);
        if let Ok(mut current) = disconnect_transport.lock()
            && let Some(mut old_transport) = current.take()
        {
            old_transport.close();
        }
        if let Ok(mut label) = disconnect_label.lock() {
            label.clear();
        }
        if let Some(window) = disconnect_window.upgrade() {
            window.set_session_active(false);
            window.set_input_error("".into());
            window.set_terminal_rows(Default::default());
            window.set_terminal_accessible_text("".into());
            window.set_session_title("No session".into());
            window.set_status("Session disconnected".into());
        }
    });

    let weak_window = window.as_weak();
    let mut parser = vt100::Parser::new(
        NonZeroU16::new(initial_size.0).expect("nonzero terminal rows"),
        NonZeroU16::new(initial_size.1).expect("nonzero terminal columns"),
        10_000,
    );
    let resize_transport = Arc::clone(&transport);
    let timer_application_cursor = Arc::clone(&application_cursor);
    let timer_session_label = Arc::clone(&session_label);
    let timer_search_request = Rc::clone(&search_request);
    let timer_private_key = Rc::clone(&selected_private_key);
    let mut search_query = String::new();
    let mut selected_search_row = None;
    let mut previous_state = None;
    let mut previous_size = initial_size;
    let mut previous_panel_visible = false;
    let timer = slint::Timer::default();
    timer.start(
        slint::TimerMode::Repeated,
        Duration::from_millis(24),
        move || {
            let mut changed = false;
            if let Some(window) = weak_window.upgrade() {
                while let Ok(result) = private_key_receiver.try_recv() {
                    match result {
                        Ok(mut bytes) => match private_key_import::parse_key_file(std::mem::take(&mut *bytes)) {
                            Ok(key) => {
                                *timer_private_key.borrow_mut() = Some(key);
                                window.set_ssh_private_key_selected(true);
                                window.set_use_ssh_private_key(true);
                                window.set_status("SSH private key loaded for the next connection attempt.".into());
                            }
                            Err(error) => {
                                timer_private_key.borrow_mut().take();
                                window.set_ssh_private_key_selected(false);
                                window.set_status(error.into());
                            }
                        },
                        Err(error) => window.set_status(error.into()),
                    }
                }
                let (rows, cols) = terminal_grid(&window);
                // Spawning a worker only starts the handshake. Keep the old PTY
                // and its history until the candidate actually owns a shell.
                let panel_visible = window.get_connection_panel_visible();
                changed |= previous_panel_visible && !panel_visible && !window.get_connecting();
                previous_panel_visible = panel_visible;
                let candidate_state = pending
                    .borrow()
                    .as_ref()
                    .map(|(next, _, _)| next.state());
                if let Some(state) = candidate_state
                    && state != TransportState::Connecting
                    && !matches!(&state, TransportState::AwaitingAuthentication(_))
                    && let Some((next, label, known_host_pin)) = pending.borrow_mut().take()
                {
                    window.set_connecting(false);
                    match state {
                        TransportState::Running => {
                            window.set_authentication_prompt_visible(false);
                            window.set_authentication_response("".into());
                            if let Some((host, port, fingerprint)) = known_host_pin {
                                let _ = host_keys::remember(&host, port, &fingerprint);
                            }
                            if let Ok(mut active) = transport.lock() {
                                if let Some(mut old) = active.replace(next) {
                                    old.close();
                                }
                                if let Ok(mut current) = timer_session_label.lock() {
                                    *current = label.clone();
                                }
                                window.set_session_title(label.into());
                                window.set_input_error("".into());
                                reset.set(true);
                            }
                        }
                        TransportState::Failed(error) => {
                            window.set_authentication_prompt_visible(false);
                            window.set_authentication_response("".into());
                            window.set_input_error(error.into());
                        }
                        _ => window.set_input_error("New session closed during startup".into()),
                    }
                }
                if reset.replace(false) {
                    parser = vt100::Parser::new(
                        NonZeroU16::new(rows).expect("clamped rows"),
                        NonZeroU16::new(cols).expect("clamped columns"),
                        10_000,
                    );
                    window.set_history_offset(0);
                    window.invoke_dismiss_review();
                    window.set_search_query("".into());
                    window.set_search_status("".into());
                    *timer_search_request.borrow_mut() = Some((String::new(), false));
                    previous_size = if transport.lock().is_ok_and(|t| t.is_some()) {
                        (0, 0)
                    } else {
                        (rows, cols)
                    };
                    previous_state = None;
                    changed = true;
                }
                if (rows, cols) != previous_size {
                    let resized = resize_transport
                        .lock()
                        .map(|mut transport| {
                            transport
                                .as_mut()
                                .is_some_and(|transport| transport.resize(rows, cols).is_ok())
                        })
                        .unwrap_or(false);
                    if resized {
                        parser.set_size(
                            NonZeroU16::new(rows).expect("clamped terminal rows"),
                            NonZeroU16::new(cols).expect("clamped terminal columns"),
                        );
                        previous_size = (rows, cols);
                        changed = true;
                    }
                }
            }

            let mut current_state = None;
            if let Ok(mut transport) = transport.lock() {
                if let Some(transport) = transport.as_mut() {
                    for chunk in transport.drain_output(256 * 1024) {
                        parser.process(&chunk);
                        changed = true;
                    }
                    current_state = Some(transport.state());
                }
            }
            if let Some((candidate, _, _)) = pending.borrow().as_ref() {
                let candidate_state = candidate.state();
                if matches!(&candidate_state, TransportState::AwaitingAuthentication(_)) {
                    current_state = Some(candidate_state);
                }
            }
            changed |= current_state != previous_state;
            previous_state = current_state.clone();
            timer_application_cursor.store(parser.screen().application_cursor(), Ordering::Relaxed);
            let Some(window) = weak_window.upgrade() else { return };
            if let Some((query, backwards)) = timer_search_request.borrow_mut().take() {
                if query.is_empty() {
                    search_query.clear();
                    selected_search_row = None;
                    window.set_search_status("".into());
                } else {
                    if query != search_query {
                        search_query = query;
                        selected_search_row = None;
                    }
                    if let Some(found) = terminal_search::navigate(
                        parser.screen_mut(),
                        &search_query,
                        selected_search_row,
                        backwards,
                    ) {
                        selected_search_row = Some(found.absolute_row);
                        window.set_history_offset(found.scrollback_offset as i32);
                        window.set_search_status(
                            format!("Match {} of {}", found.index, found.total).into(),
                        );
                    } else {
                        selected_search_row = None;
                        window.set_search_status("No matches".into());
                    }
                }
                changed = true;
            }
            let (actual_scrollback, history_limit, scrolled) = update_history(&window, &mut parser);
            changed |= scrolled;
            update_review(&window, &mut parser);
            if changed {
                window.set_terminal_accessible_text(terminal_accessible_text(parser.screen()).into());
                window.set_terminal_rows(
                    std::rc::Rc::new(slint::VecModel::from(terminal_rows(
                        parser.screen(),
                        selected_search_row,
                    )))
                    .into(),
                );
                let label = pending
                    .borrow()
                    .as_ref()
                    .map(|(_, label, _)| label.clone())
                    .or_else(|| timer_session_label.lock().ok().map(|label| label.clone()))
                    .unwrap_or_default();
                let status = match &current_state {
                    Some(TransportState::Connecting) => format!("{label} · Connecting…"),
                    Some(TransportState::AwaitingAuthentication(prompt)) => {
                        window.set_authentication_name(prompt.name.clone().into());
                        window.set_authentication_instructions(prompt.instructions.clone().into());
                        window.set_authentication_prompt(prompt.prompt.clone().into());
                        window.set_authentication_echo(prompt.echo);
                        window.set_authentication_prompt_visible(true);
                        format!("{label} · Additional authentication required")
                    }
                    Some(TransportState::Running) if actual_scrollback == 0 => {
                        format!("{label} · xterm-256color")
                    }
                    Some(TransportState::Running) => format!(
                        "{label} · scrollback {actual_scrollback}/{history_limit} lines"
                    ),
                    Some(TransportState::Closed) => format!("{label} · Session closed"),
                    Some(TransportState::Failed(error)) => format!("{label} · {error}"),
                    None => "No session · connect to a remote SSH host".to_owned(),
                };
                window.set_session_active(current_state == Some(TransportState::Running));
                if !window.get_connecting() && !window.get_connection_panel_visible() {
                    window.set_status(status.into());
                }
            }
        },
    );

    Ok(timer)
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
    use js_sys::ArrayBuffer;
    use std::cell::{Cell, RefCell};
    use std::collections::VecDeque;
    use std::num::NonZeroU16;
    use std::rc::Rc;
    use std::time::Duration;
    use wasm_bindgen::JsCast;
    use wasm_bindgen::closure::Closure;
    use wasm_bindgen_futures::{JsFuture, spawn_local};
    use web_sys::{
        BinaryType, CloseEvent, Event, Headers, MessageEvent, Request, RequestInit, Response, Url,
        WebSocket,
    };

    web_accessibility::install_review_close(window);
    web_accessibility::install_connection_events(window);
    use zeroize::Zeroize;

    #[derive(Clone, Debug, PartialEq, Eq)]
    enum BrowserState {
        Idle,
        Connecting,
        Running,
        Closed,
        Failed(String),
    }

    #[derive(serde::Deserialize)]
    struct GatewayStatus {
        state: String,
        #[serde(default)]
        message: String,
    }

    struct WebSocketHandlers {
        _open: Closure<dyn FnMut(Event)>,
        _message: Closure<dyn FnMut(MessageEvent)>,
        _close: Closure<dyn FnMut(CloseEvent)>,
        _error: Closure<dyn FnMut(Event)>,
    }

    const MAX_QUEUED_OUTPUT: usize = 1024 * 1024;
    let socket = Rc::new(RefCell::new(None::<WebSocket>));
    let handlers = Rc::new(RefCell::new(None::<WebSocketHandlers>));
    let output = Rc::new(RefCell::new(VecDeque::<Vec<u8>>::new()));
    let queued_bytes = Rc::new(Cell::new(0_usize));
    let state = Rc::new(RefCell::new(BrowserState::Idle));
    let session_label = Rc::new(RefCell::new(String::new()));
    let parser = Rc::new(RefCell::new(vt100::Parser::new(
        NonZeroU16::new(28).expect("nonzero terminal rows"),
        NonZeroU16::new(96).expect("nonzero terminal columns"),
        10_000,
    )));
    let application_cursor = Rc::new(Cell::new(false));
    let search_request = Rc::new(RefCell::new(None::<(String, bool)>));
    let search_generation = Rc::new(Cell::new(0_u64));

    fn detach(socket: WebSocket) {
        socket.set_onopen(None);
        socket.set_onmessage(None);
        socket.set_onclose(None);
        socket.set_onerror(None);
        let _ = socket.close();
    }

    let abort = Rc::new(RefCell::new(None::<web_sys::AbortController>));
    let reset = {
        let parser = parser.clone();
        let output = output.clone();
        let queued_bytes = queued_bytes.clone();
        let application_cursor = application_cursor.clone();
        let search_request = Rc::clone(&search_request);
        let search_generation = Rc::clone(&search_generation);
        Rc::new(move |window: &MainWindow| {
            let (rows, cols) = terminal_grid(window);
            *parser.borrow_mut() = vt100::Parser::new(
                NonZeroU16::new(rows).expect("clamped rows"),
                NonZeroU16::new(cols).expect("clamped columns"),
                10_000,
            );
            output.borrow_mut().clear();
            queued_bytes.set(0);
            window.set_history_offset(0);
            window.set_history_lines(0);
            window.invoke_dismiss_review();
            window.set_search_query("".into());
            window.set_search_status("".into());
            *search_request.borrow_mut() = Some((String::new(), false));
            search_generation.set(search_generation.get().wrapping_add(1));
            application_cursor.set(false);
            window.set_terminal_rows(Default::default());
            window.set_input_error("".into());
        })
    };
    window.set_session_title("No session".into());
    window.set_status("Connect through a user-managed secure gateway".into());

    let callback_search_request = Rc::clone(&search_request);
    window.on_search_terminal(move |query, backwards| {
        *callback_search_request.borrow_mut() = Some((query.to_string(), backwards));
    });

    let key_socket = Rc::clone(&socket);
    let key_state = state.clone();
    let input_window = window.as_weak();
    let send = Rc::new(move |bytes: &[u8]| {
        let Some(window) = input_window.upgrade() else { return };
        if bytes.is_empty() || window.get_connection_panel_visible() || window.get_connecting() {
            return;
        }
        let sent = *key_state.borrow() == BrowserState::Running
            && key_socket.borrow().as_ref().is_some_and(|socket| {
                socket.ready_state() == WebSocket::OPEN
                    && (socket.buffered_amount() as usize).saturating_add(bytes.len()) <= 1024 * 1024
                    && socket.send_with_u8_array(bytes).is_ok()
            });
        if sent {
            window.set_history_offset(0);
        }
        window.set_input_error(if sent {
            "".into()
        } else {
            "Input not sent · check the gateway and retry".into()
        });
    });
    let literal = send.clone();
    window.on_send_text(move |text| literal(text.as_str().as_bytes()));
    let key_application_cursor = Rc::clone(&application_cursor);
    window.on_send_key(move |text, name, control, alt, shift| {
        let bytes = input::encode(
            text.as_str(),
            name.as_str(),
            control,
            alt,
            shift,
            key_application_cursor.get(),
        );
        send(&bytes);
    });

    let connect_abort = abort.clone();
    let connect_reset = reset.clone();
    let connect_socket = Rc::clone(&socket);
    let connect_handlers = Rc::clone(&handlers);
    let connect_output = Rc::clone(&output);
    let connect_queued_bytes = Rc::clone(&queued_bytes);
    let connect_state = Rc::clone(&state);
    let connect_label = Rc::clone(&session_label);
    let connect_window = window.as_weak();
    window.on_connect_ssh(
        move |gateway_url,
              gateway_token,
              host,
              port,
              username,
              expected_fingerprint,
              password,
              use_agent,
              use_keyboard_interactive,
              use_private_key,
              private_key_passphrase| {
            let Some(window) = connect_window.upgrade() else {
                return;
            };
            window.set_ssh_password("".into());
            window.set_gateway_token("".into());
            if use_agent || use_keyboard_interactive || use_private_key || !private_key_passphrase.is_empty() {
                window.set_status(
                    "Native SSH agents, private keys and keyboard-interactive authentication are not available through the browser gateway.".into(),
                );
                return;
            }
            if matches!(*connect_state.borrow(), BrowserState::Connecting | BrowserState::Running) {
                window.set_status("Disconnect the current gateway session first".into());
                return;
            }
            let gateway_url = gateway_url.to_string().trim_end_matches('/').to_owned();
            let gateway_token = zeroize::Zeroizing::new(gateway_token.to_string());
            let host = host.to_string();
            let username = username.to_string();
            let expected_fingerprint = expected_fingerprint.to_string();
            let password = zeroize::Zeroizing::new(password.to_string());
            let port = match port.as_str().trim().parse::<u16>() {
                Ok(port) if port != 0 => port,
                _ => {
                    // The form is still open and no connection was attempted.
                    window.set_port_error(true);
                    return;
                }
            };
            let gateway_origin = Url::new(&gateway_url).ok().and_then(|url| {
                (url.protocol() == "https:"
                    && url.username().is_empty()
                    && url.password().is_empty()
                    && url.pathname() == "/"
                    && url.search().is_empty()
                    && url.hash().is_empty())
                .then(|| url.origin())
            });
            let Some(gateway_origin) = gateway_origin else {
                window.set_ssh_password("".into());
                window.set_gateway_token("".into());
                window.set_status(
                    "Enter the HTTPS gateway origin only, such as https://gateway.example".into(),
                );
                return;
            };
            if gateway_token.len() < 32 {
                window.set_ssh_password("".into());
                window.set_gateway_token("".into());
                window.set_status("Gateway token must contain at least 32 characters".into());
                return;
            }
            let Ok(controller) = web_sys::AbortController::new() else {
                window.set_status("This browser cannot cancel gateway requests".into());
                return;
            };
            let signal = controller.signal();
            if let Some(previous) = connect_abort.replace(Some(controller)) {
                previous.abort();
            }
            if let Some(old_socket) = connect_socket.borrow_mut().take() {
                detach(old_socket);
            }
            connect_handlers.borrow_mut().take();
            connect_reset(&window);
            window.set_connecting(true);
            *connect_state.borrow_mut() = BrowserState::Connecting;
            let label = format!("SSH · {username}@{host}:{port}");
            *connect_label.borrow_mut() = label.clone();
            window.set_session_title(label.into());
            window.set_ssh_password("".into());
            window.set_gateway_token("".into());
            window.set_connection_panel_visible(false);
            window.set_status("Requesting a one-use secure gateway ticket…".into());

            let ticket_window = window.as_weak();
            let ticket_state = Rc::clone(&connect_state);
            let ticket_socket = Rc::clone(&connect_socket);
            let ticket_handlers = Rc::clone(&connect_handlers);
            let ticket_output = Rc::clone(&connect_output);
            let ticket_queued_bytes = Rc::clone(&connect_queued_bytes);
            spawn_local(async move {
                let ticket_result = async {
                    let headers = Headers::new()?;
                    headers.set(
                        "Authorization",
                        &format!("Bearer {}", gateway_token.as_str()),
                    )?;
                    let options = RequestInit::new();
                    options.set_method("POST");
                    options.set_signal(Some(&signal));
                    options.set_headers(&headers);
                    let request = Request::new_with_str_and_init(
                        &format!("{gateway_origin}/api/ticket"),
                        &options,
                    )?;
                    let browser_window = web_sys::window().ok_or_else(|| {
                        wasm_bindgen::JsValue::from_str("browser window is unavailable")
                    })?;
                    let response_value =
                        JsFuture::from(browser_window.fetch_with_request(&request)).await?;
                    let response: Response = response_value.dyn_into()?;
                    if !response.ok() {
                        return Err(wasm_bindgen::JsValue::from_str(&format!(
                            "gateway ticket request returned HTTP {}",
                            response.status()
                        )));
                    }
                    let body = JsFuture::from(response.json()?).await?;
                    let ticket = js_sys::Reflect::get(&body, &"ticket".into())?
                        .as_string()
                        .filter(|value| !value.is_empty())
                        .ok_or_else(|| {
                            wasm_bindgen::JsValue::from_str("gateway returned no ticket")
                        })?;
                    Ok::<String, wasm_bindgen::JsValue>(ticket)
                }
                .await;

                // The response can already be queued when Cancel is pressed.
                if signal.aborted() {
                    return;
                }
                let Some(surface) = ticket_window.upgrade() else { return };
                let (rows, columns) = terminal_grid(&surface);
                let ticket = match ticket_result {
                    Ok(ticket) => ticket,
                    Err(error) => {
                        *ticket_state.borrow_mut() = BrowserState::Failed(
                            error
                                .as_string()
                                .unwrap_or_else(|| "secure gateway request failed".to_owned()),
                        );
                        if let Some(window) = ticket_window.upgrade() {
                            window.set_status("Could not obtain a secure gateway ticket".into());
                        }
                        return;
                    }
                };

                let websocket_url = format!(
                    "wss://{}/ws?ticket={ticket}",
                    gateway_origin.trim_start_matches("https://")
                );
                let ws = match WebSocket::new(&websocket_url) {
                    Ok(ws) => ws,
                    Err(_) => {
                        *ticket_state.borrow_mut() =
                            BrowserState::Failed("could not open secure gateway socket".to_owned());
                        if let Some(window) = ticket_window.upgrade() {
                            window.set_status("Could not open the secure gateway socket".into());
                        }
                        return;
                    }
                };
                ws.set_binary_type(BinaryType::Arraybuffer);

                let pin_host = host.clone();
                let pin_port = port;
                let pin_fingerprint = expected_fingerprint.clone();
                let connect_request = match serde_json::to_string(&serde_json::json!({
                    "host": host,
                    "port": port,
                    "username": username,
                    "expected_fingerprint": expected_fingerprint,
                    "password": password.as_str(),
                    "rows": rows,
                    "columns": columns
                })) {
                    Ok(value) => value,
                    Err(_) => {
                        *ticket_state.borrow_mut() = BrowserState::Failed(
                            "could not encode SSH connection request".to_owned(),
                        );
                        return;
                    }
                };

                let open_socket = ws.clone();
                let open_request =
                    Rc::new(RefCell::new(Some(zeroize::Zeroizing::new(connect_request))));
                let request_for_open = Rc::clone(&open_request);
                let open_state = Rc::clone(&ticket_state);
                let onopen = Closure::<dyn FnMut(Event)>::new(move |_| {
                    let Some(mut request) = request_for_open.borrow_mut().take() else {
                        return;
                    };
                    if open_socket.send_with_str(request.as_str()).is_err() {
                        *open_state.borrow_mut() = BrowserState::Failed(
                            "could not send SSH connection request".to_owned(),
                        );
                    }
                    request.zeroize();
                });

                let message_state = Rc::clone(&ticket_state);
                let message_output = Rc::clone(&ticket_output);
                let message_queued_bytes = Rc::clone(&ticket_queued_bytes);
                let message_window = ticket_window.clone();
                let message_socket = ws.clone();
                let onmessage =
                    Closure::<dyn FnMut(MessageEvent)>::new(move |event: MessageEvent| {
                        if let Some(text) = event.data().as_string() {
                            if let Ok(status) = serde_json::from_str::<GatewayStatus>(&text) {
                                match status.state.as_str() {
                                    "connecting" => {
                                        *message_state.borrow_mut() = BrowserState::Connecting
                                    }
                                    "running" => {
                                        *message_state.borrow_mut() = BrowserState::Running;
                                        let _ = host_keys::remember(
                                            &pin_host,
                                            pin_port,
                                            &pin_fingerprint,
                                        );
                                    }
                                    "closed" => *message_state.borrow_mut() = BrowserState::Closed,
                                    "failed" => {
                                        *message_state.borrow_mut() =
                                            BrowserState::Failed(if status.message.is_empty() {
                                                "SSH connection failed".to_owned()
                                            } else {
                                                status.message.clone()
                                            })
                                    }
                                    _ => {}
                                }
                                if let Some(window) = message_window.upgrade() {
                                    if status.state == "running" {
                                        window.set_status(
                                            "SSH session connected through the secure gateway"
                                                .into(),
                                        );
                                    } else if status.state == "failed" {
                                        window.set_status(
                                            format!("SSH gateway: {}", status.message).into(),
                                        );
                                    }
                                }
                            }
                        } else if let Ok(buffer) = event.data().dyn_into::<ArrayBuffer>() {
                            let bytes = js_sys::Uint8Array::new(&buffer).to_vec();
                            let queued = message_queued_bytes.get();
                            if queued.saturating_add(bytes.len()) > MAX_QUEUED_OUTPUT {
                                *message_state.borrow_mut() = BrowserState::Failed(
                                    "gateway output exceeded the browser buffer limit".to_owned(),
                                );
                                let _ = message_socket.close();
                                if let Some(window) = message_window.upgrade() {
                                    window.set_status(
                                        "Gateway output exceeded the browser buffer limit".into(),
                                    );
                                }
                            } else {
                                message_queued_bytes.set(queued + bytes.len());
                                message_output.borrow_mut().push_back(bytes);
                            }
                        }
                    });

                let close_state = Rc::clone(&ticket_state);
                let onclose = Closure::<dyn FnMut(CloseEvent)>::new(move |_| {
                    if !matches!(*close_state.borrow(), BrowserState::Failed(_)) {
                        *close_state.borrow_mut() = BrowserState::Closed;
                    }
                });
                let error_state = Rc::clone(&ticket_state);
                let onerror = Closure::<dyn FnMut(Event)>::new(move |_| {
                    *error_state.borrow_mut() =
                        BrowserState::Failed("secure gateway socket failed".to_owned());
                });

                ws.set_onopen(Some(onopen.as_ref().unchecked_ref()));
                ws.set_onmessage(Some(onmessage.as_ref().unchecked_ref()));
                ws.set_onclose(Some(onclose.as_ref().unchecked_ref()));
                ws.set_onerror(Some(onerror.as_ref().unchecked_ref()));
                *ticket_socket.borrow_mut() = Some(ws);
                *ticket_handlers.borrow_mut() = Some(WebSocketHandlers {
                    _open: onopen,
                    _message: onmessage,
                    _close: onclose,
                    _error: onerror,
                });
            });
        },
    );

    let disconnect_label = session_label.clone();
    let disconnect_socket = Rc::clone(&socket);
    let disconnect_handlers = Rc::clone(&handlers);
    let disconnect_state = Rc::clone(&state);
    let disconnect_window = window.as_weak();
    window.on_disconnect_session(move || {
        if let Some(controller) = abort.borrow_mut().take() {
            controller.abort();
        }
        if let Some(socket) = disconnect_socket.borrow_mut().take() {
            detach(socket);
        }
        disconnect_label.borrow_mut().clear();
        disconnect_handlers.borrow_mut().take();
        *disconnect_state.borrow_mut() = BrowserState::Closed;
        if let Some(window) = disconnect_window.upgrade() {
            reset(&window);
            window.set_connecting(false);
            window.set_session_active(false);
            window.set_session_title("No session".into());
            window.set_status("Session disconnected".into());
        }
    });

    let weak_window = window.as_weak();
    let timer_parser = Rc::clone(&parser);
    let timer_output = Rc::clone(&output);
    let timer_queued_bytes = Rc::clone(&queued_bytes);
    let timer_state = Rc::clone(&state);
    let timer_label = Rc::clone(&session_label);
    let timer_socket = Rc::clone(&socket);
    let timer_application_cursor = Rc::clone(&application_cursor);
    let timer_search_request = Rc::clone(&search_request);
    let timer_search_generation = Rc::clone(&search_generation);
    let mut search_query = String::new();
    let mut selected_search_row = None;
    let mut previous_search_generation = timer_search_generation.get();
    let mut previous_review_visible = false;
    let mut previous_state = BrowserState::Idle;
    let mut reported_size = None;
    let timer = slint::Timer::default();
    timer.start(
        slint::TimerMode::Repeated,
        Duration::from_millis(24),
        move || {
            let mut changed = false;
            let mut parser = timer_parser.borrow_mut();
            let current_state = timer_state.borrow().clone();
            if let Some(window) = weak_window.upgrade() {
                window.set_connecting(current_state == BrowserState::Connecting);
                window.set_session_active(current_state == BrowserState::Running);
                let (rows, cols) = terminal_grid(&window);
                let (old_rows, old_cols) = parser.screen().size();
                if (old_rows.get(), old_cols.get()) != (rows, cols) {
                    parser.set_size(
                        NonZeroU16::new(rows).expect("clamped terminal rows"),
                        NonZeroU16::new(cols).expect("clamped terminal columns"),
                    );
                    changed = true;
                }
                if current_state != BrowserState::Running {
                    reported_size = None;
                } else if reported_size != Some((rows, cols))
                    && let Some(socket) = timer_socket.borrow().as_ref()
                    && socket.ready_state() == WebSocket::OPEN
                    && let Ok(message) = serde_json::to_string(&serde_json::json!({
                        "type": "resize", "rows": rows, "columns": cols
                    }))
                    && socket.send_with_str(&message).is_ok()
                {
                    reported_size = Some((rows, cols));
                }
            }
            let mut drained = 0_usize;
            while drained < 256 * 1024 {
                let chunk = timer_output.borrow_mut().pop_front();
                let Some(chunk) = chunk else { break };
                drained += chunk.len();
                timer_queued_bytes.set(timer_queued_bytes.get().saturating_sub(chunk.len()));
                parser.process(&chunk);
                changed = true;
            }

            changed |= current_state != previous_state;
            previous_state = current_state.clone();
            timer_application_cursor.set(parser.screen().application_cursor());
            let Some(window) = weak_window.upgrade() else { return };
            let review_visible = window.get_review_visible();
            if previous_review_visible && !review_visible {
                web_accessibility::hide_review();
            }
            previous_review_visible = review_visible;
            let current_search_generation = timer_search_generation.get();
            if current_search_generation != previous_search_generation {
                previous_search_generation = current_search_generation;
                search_query.clear();
                selected_search_row = None;
            }
            if let Some((query, backwards)) = timer_search_request.borrow_mut().take() {
                if query.is_empty() {
                    search_query.clear();
                    selected_search_row = None;
                    window.set_search_status("".into());
                } else {
                    if query != search_query {
                        search_query = query;
                        selected_search_row = None;
                    }
                    if let Some(found) = terminal_search::navigate(
                        parser.screen_mut(),
                        &search_query,
                        selected_search_row,
                        backwards,
                    ) {
                        selected_search_row = Some(found.absolute_row);
                        window.set_history_offset(found.scrollback_offset as i32);
                        window.set_search_status(
                            format!("Match {} of {}", found.index, found.total).into(),
                        );
                    } else {
                        selected_search_row = None;
                        window.set_search_status("No matches".into());
                    }
                }
                changed = true;
            }
            let (actual_scrollback, history_limit, scrolled) = update_history(&window, &mut parser);
            changed |= scrolled;
            update_review(&window, &mut parser);

            if changed {
                let accessible_text = terminal_accessible_text(parser.screen());
                window.set_terminal_accessible_text(accessible_text.clone().into());
                web_accessibility::update(&accessible_text);
                window.set_terminal_rows(
                    std::rc::Rc::new(slint::VecModel::from(terminal_rows(
                        parser.screen(),
                        selected_search_row,
                    )))
                    .into(),
                );
                let label = timer_label.borrow().clone();
                let status = match &current_state {
                    BrowserState::Connecting => {
                        "SSH · Connecting through secure gateway…".to_owned()
                    }
                    BrowserState::Running if actual_scrollback == 0 => {
                        format!("{label} · xterm-256color")
                    }
                    BrowserState::Running => {
                        format!("{label} · scrollback {actual_scrollback}/{history_limit} lines")
                    }
                    BrowserState::Closed if label.is_empty() => {
                        "No session · connect through a secure gateway".to_owned()
                    }
                    BrowserState::Closed => format!("{label} · Session closed"),
                    BrowserState::Failed(error) => format!("{label} · {error}"),
                    BrowserState::Idle => {
                        "Connect through a user-managed secure gateway".to_owned()
                    }
                };
                if !window.get_connection_panel_visible() {
                    window.set_status(status.into());
                }
            }
            web_accessibility::sync_connection_controls(&window);
        },
    );
    timer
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
