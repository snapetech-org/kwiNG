// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
use anyhow::Result;

/// The byte and resize contract shared by local and remote terminal sessions.
///
/// Network transports can feed this interface from their own background task;
/// the Slint event loop only drains already-received output and never waits on
/// a socket or child process.
pub trait SessionTransport: Send {
    fn write_input(&mut self, bytes: &[u8]) -> Result<()>;
    fn resize(&mut self, rows: u16, columns: u16) -> Result<()>;
    fn drain_output(&mut self, max_chunks: usize) -> Vec<Vec<u8>>;
    fn is_running(&self) -> bool;
    fn close(&mut self);
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
mod local_pty {
    use super::SessionTransport;
    use anyhow::Result;
    use portable_pty::{ChildKiller, CommandBuilder, MasterPty, PtySize, native_pty_system};
    use std::io::{Read, Write};
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex, mpsc};

    const OUTPUT_CHUNK_SIZE: usize = 8192;
    const MAX_OUTPUT_CHUNKS_PER_TICK: usize = 128;

    pub(super) struct LocalPtyTransport {
        pty: Arc<Mutex<Box<dyn MasterPty + Send>>>,
        writer: Option<Box<dyn Write + Send>>,
        output: Option<mpsc::Receiver<Vec<u8>>>,
        killer: Box<dyn ChildKiller + Send + Sync>,
        running: Arc<AtomicBool>,
        closed: bool,
    }

    impl LocalPtyTransport {
        pub(super) fn spawn(rows: u16, columns: u16) -> Result<Self> {
            let system = native_pty_system();
            let pair = system.openpty(PtySize {
                rows,
                cols: columns,
                pixel_width: 0,
                pixel_height: 0,
            })?;
            let pty = Arc::new(Mutex::new(pair.master));
            let reader = pty
                .lock()
                .map_err(|_| anyhow::anyhow!("PTY lock poisoned"))?
                .try_clone_reader()?;
            let writer = pty
                .lock()
                .map_err(|_| anyhow::anyhow!("PTY lock poisoned"))?
                .take_writer()?;

            let shell = std::env::var("SHELL")
                .ok()
                .filter(|shell| !shell.trim().is_empty())
                .unwrap_or_else(|| {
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
            let killer = child.clone_killer();
            let running = Arc::new(AtomicBool::new(true));
            let waiter_running = Arc::clone(&running);
            let wait_result = std::thread::Builder::new()
                .name("kwing-slint-pty-child".into())
                .spawn(move || {
                    let _ = child.wait();
                    waiter_running.store(false, Ordering::Release);
                });
            if let Err(error) = wait_result {
                let mut killer = killer;
                let _ = killer.kill();
                return Err(error.into());
            }

            let (output_sender, output) = mpsc::sync_channel::<Vec<u8>>(256);
            let reader_result = std::thread::Builder::new()
                .name("kwing-slint-pty-reader".into())
                .spawn(move || {
                    let mut reader = reader;
                    let mut buffer = [0_u8; OUTPUT_CHUNK_SIZE];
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
                });
            if let Err(error) = reader_result {
                let mut killer = killer;
                let _ = killer.kill();
                return Err(error.into());
            }

            Ok(Self {
                pty,
                writer: Some(writer),
                output: Some(output),
                killer,
                running,
                closed: false,
            })
        }
    }

    impl SessionTransport for LocalPtyTransport {
        fn write_input(&mut self, bytes: &[u8]) -> Result<()> {
            let writer = self
                .writer
                .as_mut()
                .ok_or_else(|| anyhow::anyhow!("terminal session is closed"))?;
            writer.write_all(bytes)?;
            writer.flush()?;
            Ok(())
        }

        fn resize(&mut self, rows: u16, columns: u16) -> Result<()> {
            self.pty
                .lock()
                .map_err(|_| anyhow::anyhow!("PTY lock poisoned"))?
                .resize(PtySize {
                    rows,
                    cols: columns,
                    pixel_width: 0,
                    pixel_height: 0,
                })?;
            Ok(())
        }

        fn drain_output(&mut self, max_chunks: usize) -> Vec<Vec<u8>> {
            let limit = max_chunks.min(MAX_OUTPUT_CHUNKS_PER_TICK);
            self.output
                .as_ref()
                .map(|output| output.try_iter().take(limit).collect())
                .unwrap_or_default()
        }

        fn is_running(&self) -> bool {
            self.running.load(Ordering::Acquire)
        }

        fn close(&mut self) {
            if self.closed {
                return;
            }
            self.closed = true;
            self.writer.take();
            self.output.take();
            let _ = self.killer.kill();
            self.running.store(false, Ordering::Release);
        }
    }

    impl Drop for LocalPtyTransport {
        fn drop(&mut self) {
            self.close();
        }
    }
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
use self::local_pty::LocalPtyTransport;

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub fn spawn_local_shell(rows: u16, columns: u16) -> Result<Box<dyn SessionTransport>> {
    Ok(Box::new(LocalPtyTransport::spawn(rows, columns)?))
}
