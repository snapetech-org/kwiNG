// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
slint::include_modules!();

pub fn run() {
    let window = MainWindow::new().expect("failed to create kwiNG window");
    window.set_status("Starting local shell…".into());

    #[cfg(all(
        not(target_arch = "wasm32"),
        not(target_os = "android"),
        not(target_os = "ios")
    ))]
    let _local_shell_timer = match run_local_shell(&window) {
        Ok(timer) => Some(timer),
        Err(error) => {
            window.set_status(format!("Could not start local shell: {error}").into());
            None
        }
    };

    #[cfg(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))]
    window.set_status("Connect through a user-managed secure gateway".into());

    if let Err(error) = window.run() {
        eprintln!("kwiNG Slint client stopped: {error}");
    }
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
fn run_local_shell(window: &MainWindow) -> anyhow::Result<slint::Timer> {
    use portable_pty::{CommandBuilder, PtySize, native_pty_system};
    use std::io::{Read, Write};
    use std::num::NonZeroU16;
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex, mpsc};
    use std::time::Duration;

    let system = native_pty_system();
    let pair = system.openpty(PtySize {
        rows: 28,
        cols: 96,
        pixel_width: 0,
        pixel_height: 0,
    })?;

    let shell = std::env::var("SHELL").unwrap_or_else(|_| {
        if cfg!(windows) {
            std::env::var("COMSPEC").unwrap_or_else(|_| "cmd.exe".to_owned())
        } else {
            "sh".to_owned()
        }
    });
    let mut command = CommandBuilder::new(shell);
    command.env("TERM", "xterm-256color");
    command.env("COLORTERM", "truecolor");
    let mut child = pair.slave.spawn_command(command)?;
    let close_killer = Arc::new(Mutex::new(child.clone_killer()));
    let window_killer = Arc::clone(&close_killer);
    window.window().on_close_requested(move || {
        if let Ok(mut killer) = window_killer.lock() {
            let _ = killer.kill();
        }
        slint::CloseRequestResponse::HideWindow
    });
    std::thread::Builder::new()
        .name("kwing-slint-pty-child".into())
        .spawn(move || {
            let _ = child.wait();
        })?;

    let pty = Arc::new(Mutex::new(pair.master));
    let writer = Arc::new(Mutex::new(
        pty.lock().expect("PTY lock poisoned").take_writer()?,
    ));
    let mut reader = pty.lock().expect("PTY lock poisoned").try_clone_reader()?;
    let (output_sender, output_receiver) = mpsc::channel::<Vec<u8>>();
    std::thread::Builder::new()
        .name("kwing-slint-pty-reader".into())
        .spawn(move || {
            let mut buffer = [0_u8; 8192];
            loop {
                match reader.read(&mut buffer) {
                    Ok(0) | Err(_) => break,
                    Ok(length) => {
                        if output_sender.send(buffer[..length].to_vec()).is_err() {
                            break;
                        }
                    }
                }
            }
        })?;

    let key_writer = Arc::clone(&writer);
    let application_cursor = Arc::new(AtomicBool::new(false));
    let key_application_cursor = Arc::clone(&application_cursor);
    window.on_send_key(move |text, control, alt| {
        let bytes = terminal_key_bytes(
            text.as_str(),
            control,
            alt,
            key_application_cursor.load(Ordering::Relaxed),
        );
        if !bytes.is_empty() {
            if let Ok(mut writer) = key_writer.lock() {
                let _ = writer.write_all(&bytes);
                let _ = writer.flush();
            }
        }
    });

    let weak_window = window.as_weak();
    let mut parser = vt100::Parser::new(
        NonZeroU16::new(28).expect("nonzero terminal rows"),
        NonZeroU16::new(96).expect("nonzero terminal columns"),
        10_000,
    );
    let resize_pty = Arc::clone(&pty);
    let timer_application_cursor = Arc::clone(&application_cursor);
    let mut previous_size = (28_u16, 96_u16);
    let timer = slint::Timer::default();
    timer.start(
        slint::TimerMode::Repeated,
        Duration::from_millis(24),
        move || {
            if let Some(window) = weak_window.upgrade() {
                let window_width = window.get_viewport_width();
                let window_height = window.get_viewport_height();
                let sidebar = if window_width >= 720.0 { 220.0 } else { 0.0 };
                let cols = ((window_width - sidebar - 56.0) / 8.4).clamp(20.0, 240.0) as u16;
                let rows = ((window_height - 96.0) / 18.0).clamp(8.0, 100.0) as u16;
                if (rows, cols) != previous_size {
                    let resized = resize_pty
                        .lock()
                        .map(|pty| {
                            pty.resize(PtySize {
                                rows,
                                cols,
                                pixel_width: 0,
                                pixel_height: 0,
                            })
                            .is_ok()
                        })
                        .unwrap_or(false);
                    if resized {
                        parser.set_size(
                            NonZeroU16::new(rows).expect("clamped terminal rows"),
                            NonZeroU16::new(cols).expect("clamped terminal columns"),
                        );
                        previous_size = (rows, cols);
                    }
                }
            }

            let mut changed = false;
            for chunk in output_receiver.try_iter() {
                parser.process(&chunk);
                changed = true;
            }
            timer_application_cursor.store(parser.screen().application_cursor(), Ordering::Relaxed);
            if changed {
                if let Some(window) = weak_window.upgrade() {
                    window.set_terminal_output(parser.screen().contents().into());
                    window.set_status("Local shell · xterm-256color".into());
                }
            }
        },
    );

    Ok(timer)
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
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
    if let Err(error) = slint::android::init(app) {
        eprintln!("failed to initialize Slint for Android: {error}");
        return;
    }
    run();
}
