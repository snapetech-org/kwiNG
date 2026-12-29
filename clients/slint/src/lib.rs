// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
slint::include_modules!();

mod appearance;

#[cfg(not(target_arch = "wasm32"))]
mod session;

pub fn run() {
    let window = MainWindow::new().expect("failed to create kwiNG window");
    window.set_default_font_pt(appearance::load());
    window.on_save_font(appearance::save);
    window.set_status("Starting local shell…".into());

    #[cfg(not(target_arch = "wasm32"))]
    window.set_ssh_supported(true);

    #[cfg(any(target_os = "android", target_os = "ios"))]
    window.set_mobile_input_supported(true);

    #[cfg(target_arch = "wasm32")]
    window.set_ssh_supported(false);

    #[cfg(not(target_arch = "wasm32"))]
    let _native_session_timer = match run_native_terminal(&window) {
        Ok(timer) => Some(timer),
        Err(error) => {
            window.set_status(format!("Could not start terminal: {error}").into());
            None
        }
    };

    #[cfg(target_arch = "wasm32")]
    window.set_status("Connect through a user-managed secure gateway".into());

    if let Err(error) = window.run() {
        eprintln!("kwiNG Slint client stopped: {error}");
    }
}

#[cfg(not(target_arch = "wasm32"))]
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
    use session::{TransportState, spawn_ssh_session};
    use std::num::NonZeroU16;
    use std::sync::atomic::AtomicUsize;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex};
    use std::time::Duration;

    let initial_size = terminal_grid(window);
    let initial_transport: Option<Box<dyn session::SessionTransport>> = {
        #[cfg(all(not(target_os = "android"), not(target_os = "ios")))]
        {
            match spawn_local_shell(initial_size.0, initial_size.1) {
                Ok(transport) => Some(transport),
                Err(error) => {
                    window.set_status(format!("Could not start local shell: {error}").into());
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
    let transport = Arc::new(Mutex::new(initial_transport));
    let session_label = Arc::new(Mutex::new(initial_label));
    if transport
        .lock()
        .map(|current| current.is_none())
        .unwrap_or(true)
    {
        window.set_status("No session · connect to a remote SSH host".into());
    }
    let window_transport = Arc::clone(&transport);
    window.window().on_close_requested(move || {
        if let Ok(mut transport) = window_transport.lock()
            && let Some(transport) = transport.as_mut()
        {
            transport.close();
        }
        slint::CloseRequestResponse::HideWindow
    });

    let application_cursor = Arc::new(AtomicBool::new(false));
    let key_application_cursor = Arc::clone(&application_cursor);
    let alternate_screen = Arc::new(AtomicBool::new(false));
    let key_alternate_screen = Arc::clone(&alternate_screen);
    let scrollback_offset = Arc::new(AtomicUsize::new(0));
    let key_scrollback_offset = Arc::clone(&scrollback_offset);
    let scrollback_limit = Arc::new(AtomicUsize::new(0));
    let key_scrollback_limit = Arc::clone(&scrollback_limit);
    let page_rows = Arc::new(AtomicUsize::new(usize::from(initial_size.0)));
    let key_page_rows = Arc::clone(&page_rows);
    let key_transport = Arc::clone(&transport);
    window.on_send_key(move |text, control, alt, shift| {
        if shift
            && !key_alternate_screen.load(Ordering::Relaxed)
            && (text.as_str() == "page-up" || text.as_str() == "page-down")
        {
            let page = key_page_rows.load(Ordering::Relaxed).max(1);
            if text.as_str() == "page-up" {
                let limit = key_scrollback_limit.load(Ordering::Relaxed);
                update_atomic_usize(&key_scrollback_offset, |offset| {
                    offset.saturating_add(page).min(limit)
                });
            } else {
                update_atomic_usize(&key_scrollback_offset, |offset| offset.saturating_sub(page));
            }
            return;
        }
        let bytes = terminal_key_bytes(
            text.as_str(),
            control,
            alt,
            key_application_cursor.load(Ordering::Relaxed),
        );
        if !bytes.is_empty() {
            if let Ok(mut transport) = key_transport.lock()
                && let Some(transport) = transport.as_mut()
            {
                let _ = transport.write_input(&bytes);
            }
        }
    });

    let connect_transport = Arc::clone(&transport);
    let connect_label = Arc::clone(&session_label);
    let connect_window = window.as_weak();
    window.on_connect_ssh(
        move |host, port, username, expected_fingerprint, password| {
            let Some(window) = connect_window.upgrade() else {
                return;
            };
            let port = match port.as_str().parse::<u16>() {
                Ok(port) if port != 0 => port,
                _ => {
                    window.set_ssh_password("".into());
                    window.set_status("Enter an SSH port from 1 to 65535".into());
                    return;
                }
            };
            let host = host.to_string();
            let username = username.to_string();
            let label = format!("SSH · {username}@{host}:{port}");
            let (rows, cols) = terminal_grid(&window);
            match spawn_ssh_session(
                host,
                port,
                username,
                expected_fingerprint.to_string(),
                password.to_string(),
                rows,
                cols,
            ) {
                Ok(next_transport) => {
                    if let Ok(mut current) = connect_transport.lock() {
                        if let Some(mut old_transport) = current.replace(next_transport) {
                            old_transport.close();
                        }
                    }
                    if let Ok(mut current_label) = connect_label.lock() {
                        *current_label = label;
                    }
                    if let Ok(current_label) = connect_label.lock() {
                        window.set_session_title(current_label.clone().into());
                    }
                    window.set_ssh_password("".into());
                    window.set_connection_panel_visible(false);
                    window.set_status("SSH · Connecting after host-key verification…".into());
                }
                Err(error) => {
                    window.set_ssh_password("".into());
                    window.set_status(format!("Could not start SSH session: {error}").into());
                }
            }
        },
    );

    let disconnect_transport = Arc::clone(&transport);
    let disconnect_label = Arc::clone(&session_label);
    let disconnect_window = window.as_weak();
    window.on_disconnect_session(move || {
        if let Ok(mut current) = disconnect_transport.lock()
            && let Some(mut old_transport) = current.take()
        {
            old_transport.close();
        }
        if let Ok(mut label) = disconnect_label.lock() {
            label.clear();
        }
        if let Some(window) = disconnect_window.upgrade() {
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
    let timer_alternate_screen = Arc::clone(&alternate_screen);
    let timer_scrollback_offset = Arc::clone(&scrollback_offset);
    let timer_scrollback_limit = Arc::clone(&scrollback_limit);
    let timer_page_rows = Arc::clone(&page_rows);
    let timer_session_label = Arc::clone(&session_label);
    let mut previous_state = None;
    let mut previous_size = initial_size;
    let timer = slint::Timer::default();
    timer.start(
        slint::TimerMode::Repeated,
        Duration::from_millis(24),
        move || {
            let mut changed = false;
            if let Some(window) = weak_window.upgrade() {
                let (rows, cols) = terminal_grid(&window);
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
            changed |= current_state != previous_state;
            previous_state = current_state.clone();
            timer_application_cursor.store(parser.screen().application_cursor(), Ordering::Relaxed);
            timer_alternate_screen.store(parser.screen().alternate_screen(), Ordering::Relaxed);
            let (screen_rows, _) = parser.screen().size();
            timer_page_rows.store(usize::from(screen_rows.get()), Ordering::Relaxed);
            let history_limit = parser.screen().scrollback_len();
            timer_scrollback_limit.store(history_limit, Ordering::Relaxed);
            let requested_scrollback = timer_scrollback_offset.load(Ordering::Relaxed);
            let old_scrollback = parser.screen().scrollback();
            parser
                .screen_mut()
                .set_scrollback(requested_scrollback.min(history_limit));
            let actual_scrollback = parser.screen().scrollback();
            timer_scrollback_offset.store(actual_scrollback, Ordering::Relaxed);
            changed |= actual_scrollback != old_scrollback;
            if changed {
                if let Some(window) = weak_window.upgrade() {
                    window.set_terminal_rows(
                        std::rc::Rc::new(slint::VecModel::from(terminal_rows(parser.screen())))
                            .into(),
                    );
                    let label = timer_session_label
                        .lock()
                        .map(|label| label.clone())
                        .unwrap_or_default();
                    let status = match &current_state {
                        Some(TransportState::Connecting) => format!("{label} · Connecting…"),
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
                    window.set_status(status.into());
                }
            }
        },
    );

    Ok(timer)
}

#[cfg(not(target_arch = "wasm32"))]
fn terminal_rows(screen: &vt100::Screen) -> Vec<TerminalRow> {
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
            segments: std::rc::Rc::new(slint::VecModel::from(segments)).into(),
        });
    }
    rows
}

#[cfg(not(target_arch = "wasm32"))]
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

#[cfg(not(target_arch = "wasm32"))]
fn update_atomic_usize(value: &std::sync::atomic::AtomicUsize, update: impl Fn(usize) -> usize) {
    use std::sync::atomic::Ordering;

    let mut current = value.load(Ordering::Relaxed);
    loop {
        let next = update(current);
        match value.compare_exchange_weak(current, next, Ordering::Relaxed, Ordering::Relaxed) {
            Ok(_) => return,
            Err(observed) => current = observed,
        }
    }
}

#[cfg(not(target_arch = "wasm32"))]
fn terminal_key_bytes(text: &str, control: bool, alt: bool, application_cursor: bool) -> Vec<u8> {
    let special = match text {
        "enter" => "\r",
        "backspace" => "\u{7f}",
        "tab" => "\t",
        "escape" => "\u{1b}",
        "up" => {
            if application_cursor {
                "\u{1b}OA"
            } else {
                "\u{1b}[A"
            }
        }
        "down" => {
            if application_cursor {
                "\u{1b}OB"
            } else {
                "\u{1b}[B"
            }
        }
        "left" => {
            if application_cursor {
                "\u{1b}OD"
            } else {
                "\u{1b}[D"
            }
        }
        "right" => {
            if application_cursor {
                "\u{1b}OC"
            } else {
                "\u{1b}[C"
            }
        }
        "home" => "\u{1b}[H",
        "end" => "\u{1b}[F",
        "page-up" => "\u{1b}[5~",
        "page-down" => "\u{1b}[6~",
        "delete" => "\u{1b}[3~",
        "insert" => "\u{1b}[2~",
        _ => text,
    };
    if control && special.len() == 1 {
        let byte = special.as_bytes()[0].to_ascii_lowercase();
        if byte.is_ascii_lowercase() {
            return vec![byte - b'a' + 1];
        }
        if matches!(byte, b'[' | b'\\' | b']' | b'^' | b'_' | b'?') {
            return vec![byte & 0x1f];
        }
    }
    let mut bytes = Vec::with_capacity(special.len() + usize::from(alt));
    if alt {
        bytes.push(0x1b);
    }
    bytes.extend_from_slice(special.as_bytes());
    bytes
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
