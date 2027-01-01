// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
use anyhow::Result;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum TransportState {
    Connecting,
    AwaitingAuthentication(AuthenticationPrompt),
    Running,
    Closed,
    Failed(String),
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct AuthenticationPrompt {
    pub name: String,
    pub instructions: String,
    pub prompt: String,
    pub echo: bool,
    pub round: u16,
    pub index: u16,
}

#[derive(Clone, Debug, PartialEq)]
pub struct RemoteDirectoryListing {
    pub path: String,
    pub entries: Vec<crate::RemoteFileEntry>,
    pub truncated: bool,
    pub notice: Option<String>,
    pub completed_download: Option<std::path::PathBuf>,
    pub completed_text_preview: Option<RemoteTextPreview>,
    pub transfer_completion: Option<RemoteTransferCompletion>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RemoteTransferCompletion {
    pub id: String,
    pub succeeded: bool,
    pub error: Option<String>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RemoteTextPreview {
    pub path: String,
    pub text: String,
    pub saved: bool,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RemoteTransferDirection {
    Upload,
    Download,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct RemoteTransferProgress {
    pub direction: RemoteTransferDirection,
    pub transferred_bytes: u64,
    pub total_bytes: Option<u64>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RemoteQueuedTransfer {
    pub id: String,
    pub direction: RemoteTransferDirection,
    pub remote_path: String,
    pub local_path: std::path::PathBuf,
    pub overwrite: bool,
    pub size_bytes: u64,
    pub modified_unix_nanos: Option<u128>,
    pub state: String,
    pub error: Option<String>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AuthenticationMethod {
    Password,
    PasswordOnly,
    Agent,
    KeyboardInteractive,
    PrivateKey,
}

/// The byte and resize contract shared by local and remote terminal sessions.
///
/// Network transports can feed this interface from their own background task;
/// the Slint event loop only drains already-received output and never waits on
/// a socket or child process.
pub trait SessionTransport: Send {
    fn write_input(&mut self, bytes: &[u8]) -> Result<()>;
    fn resize(&mut self, rows: u16, columns: u16) -> Result<()>;
    fn drain_output(&mut self, max_bytes: usize) -> Vec<Vec<u8>>;
    fn state(&self) -> TransportState;
    fn foreground_helper(&self) -> &'static str {
        ""
    }
    fn is_local_shell(&self) -> bool {
        false
    }
    fn local_working_directory(&self) -> Option<std::path::PathBuf> {
        None
    }
    fn supports_remote_files(&self) -> bool {
        false
    }
    fn request_remote_directory(&mut self, _path: String) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote file browsing is unavailable for this session"
        ))
    }
    fn create_remote_directory(&mut self, _parent: String, _name: String) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote directory creation is unavailable for this session"
        ))
    }
    fn rename_remote_entry(
        &mut self,
        _path: String,
        _name: String,
        _is_directory: bool,
    ) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote file renaming is unavailable for this session"
        ))
    }
    fn delete_remote_entry(&mut self, _path: String, _is_directory: bool) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote file deletion is unavailable for this session"
        ))
    }
    fn upload_remote_file(
        &mut self,
        _parent: String,
        _name: String,
        _local_path: std::path::PathBuf,
        _overwrite: bool,
        _cleanup_local: bool,
    ) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote file upload is unavailable for this session"
        ))
    }
    fn download_remote_file(
        &mut self,
        _remote_path: String,
        _local_path: std::path::PathBuf,
        _overwrite: bool,
    ) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote file download is unavailable for this session"
        ))
    }
    fn preview_remote_text(&mut self, _remote_path: String) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote text preview is unavailable for this session"
        ))
    }
    fn save_remote_text_preview(&mut self, _remote_path: String, _text: String) -> Result<()> {
        Err(anyhow::anyhow!(
            "remote text editing is unavailable for this session"
        ))
    }
    fn drain_remote_directory_updates(&mut self) -> Vec<Result<RemoteDirectoryListing, String>> {
        Vec::new()
    }
    fn drain_remote_transfer_progress(&mut self) -> Vec<RemoteTransferProgress> {
        Vec::new()
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn persistent_transfer_queue_supported(&self) -> bool {
        false
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn transfer_queue_entries(&self) -> Vec<RemoteQueuedTransfer> {
        Vec::new()
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn transfer_queue_status(&self) -> Option<String> {
        None
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn transfer_queue_recovery_available(&self) -> bool {
        false
    }
    fn enqueue_reviewed_transfer(&mut self, _entry: RemoteQueuedTransfer) -> Result<()> {
        Err(anyhow::anyhow!(
            "saved transfer queues are unavailable for this session"
        ))
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn start_transfer_queue(&mut self) -> Result<()> {
        Err(anyhow::anyhow!(
            "saved transfer queues are unavailable for this session"
        ))
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn retry_queued_transfer(&mut self, _id: &str) -> Result<()> {
        Err(anyhow::anyhow!(
            "saved transfer queues are unavailable for this session"
        ))
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn remove_queued_transfer(&mut self, _id: &str) -> Result<()> {
        Err(anyhow::anyhow!(
            "saved transfer queues are unavailable for this session"
        ))
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn discard_unreadable_transfer_queue(&mut self) -> Result<()> {
        Err(anyhow::anyhow!(
            "saved transfer queue recovery is unavailable for this session"
        ))
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn queued_download_stage(&self, _id: &str) -> Result<std::path::PathBuf> {
        Err(anyhow::anyhow!(
            "queued download export is unavailable for this session"
        ))
    }
    #[cfg(not(target_arch = "wasm32"))]
    fn finish_queued_download_export(&mut self, _id: &str, _result: Result<()>) -> Result<()> {
        Err(anyhow::anyhow!(
            "queued download export is unavailable for this session"
        ))
    }
    fn set_transfer_queue_private(&mut self, _private: bool) -> Result<()> {
        Ok(())
    }
    fn respond_to_authentication(&mut self, _response: String) -> Result<()> {
        Err(anyhow::anyhow!(
            "session is not waiting for authentication input"
        ))
    }
    fn close(&mut self);
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
mod local_pty {
    use super::{SessionTransport, TransportState};
    use anyhow::Result;
    use portable_pty::{ChildKiller, CommandBuilder, MasterPty, PtySize, native_pty_system};
    use std::io::{Read, Write};
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Arc, Mutex, mpsc};

    const OUTPUT_CHUNK_SIZE: usize = 8192;
    const MAX_OUTPUT_BYTES_PER_TICK: usize = 256 * 1024;

    pub(super) struct LocalPtyTransport {
        pty: Arc<Mutex<Box<dyn MasterPty + Send>>>,
        writer: Option<Box<dyn Write + Send>>,
        output: Option<mpsc::Receiver<Vec<u8>>>,
        killer: Box<dyn ChildKiller + Send + Sync>,
        running: Arc<AtomicBool>,
        #[cfg(target_os = "linux")]
        process_id: Option<u32>,
        local_shell: bool,
        closed: bool,
    }

    impl LocalPtyTransport {
        pub(super) fn spawn(rows: u16, columns: u16) -> Result<Self> {
            Self::spawn_with(rows, columns, None)
        }

        pub(super) fn spawn_with(rows: u16, columns: u16, argv: Option<&[String]>) -> Result<Self> {
            let local_shell = argv.is_none();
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
            let mut command = match argv {
                Some([program, args @ ..]) => {
                    let mut command = CommandBuilder::new(program.as_str());
                    for argument in args {
                        command.arg(argument.as_str());
                    }
                    #[cfg(unix)]
                    command.cwd("/");
                    command
                }
                Some(_) => anyhow::bail!("Missing PTY command"),
                None => CommandBuilder::new(shell),
            };
            command.env("TERM", "xterm-256color");
            command.env("COLORTERM", "truecolor");
            let mut child = pair.slave.spawn_command(command)?;
            #[cfg(target_os = "linux")]
            let process_id = child.process_id();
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
                #[cfg(target_os = "linux")]
                process_id,
                local_shell,
                closed: false,
            })
        }
    }

    impl SessionTransport for LocalPtyTransport {
        #[cfg(target_os = "linux")]
        fn foreground_helper(&self) -> &'static str {
            let Some(group) = self.pty.lock().ok().and_then(|m| m.process_group_leader()) else {
                return "";
            };
            let Ok(comm) = std::fs::read_to_string(format!("/proc/{group}/comm")) else {
                return "";
            };
            [
                "sudo", "sudo-rs", "sudoedit", "run0", "su", "doas", "pkexec",
            ]
            .into_iter()
            .find(|name| *name == comm.trim())
            .unwrap_or("")
        }

        fn is_local_shell(&self) -> bool {
            self.local_shell
        }

        #[cfg(target_os = "linux")]
        fn local_working_directory(&self) -> Option<std::path::PathBuf> {
            let process_id = self.process_id?;
            let path = std::fs::canonicalize(format!("/proc/{process_id}/cwd")).ok()?;
            std::fs::metadata(&path)
                .ok()
                .filter(|metadata| metadata.is_dir())?;
            Some(path)
        }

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

        fn drain_output(&mut self, max_bytes: usize) -> Vec<Vec<u8>> {
            let limit = max_bytes.min(MAX_OUTPUT_BYTES_PER_TICK);
            let Some(output) = self.output.as_ref() else {
                return Vec::new();
            };
            let mut chunks = Vec::new();
            let mut total = 0;
            while total < limit {
                match output.try_recv() {
                    Ok(chunk) => {
                        total += chunk.len();
                        chunks.push(chunk);
                    }
                    Err(_) => break,
                }
            }
            chunks
        }

        fn state(&self) -> TransportState {
            if self.running.load(Ordering::Acquire) {
                TransportState::Running
            } else {
                TransportState::Closed
            }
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

    #[cfg(all(test, unix))]
    mod tests {
        use super::LocalPtyTransport;
        use crate::session::SessionTransport;
        use std::thread;
        use std::time::{Duration, Instant};

        #[test]
        fn local_pty_runs_a_shell_round_trip_and_resizes() {
            let mut session = LocalPtyTransport::spawn(24, 80).expect("local PTY should start");
            session
                .resize(32, 96)
                .expect("local PTY should accept a terminal resize");
            let size = session
                .pty
                .lock()
                .expect("local PTY lock should remain available")
                .get_size()
                .expect("local PTY should report its resized dimensions");
            assert_eq!((size.rows, size.cols), (32, 96));

            session
                .write_input(
                    b"stty -echo; printf '\\113\\127\\111\\116\\107\\137\\120\\124\\131\\137\\122\\105\\101\\104\\131\\n'\n",
                )
                .expect("local PTY should accept shell input");
            let ready = collect_until(&mut session, b"KWING_PTY_READY", Duration::from_secs(5));
            assert!(
                ready
                    .windows(b"KWING_PTY_READY".len())
                    .any(|window| window == b"KWING_PTY_READY"),
                "shell did not report readiness; output was {:?}",
                String::from_utf8_lossy(&ready)
            );

            session
                .write_input(
                    b"printf '\\113\\127\\111\\116\\107\\137\\120\\124\\131\\137\\117\\125\\124\\120\\125\\124\\n'; exit\n",
                )
                .expect("local PTY should accept the final shell command");
            let output = collect_until(&mut session, b"KWING_PTY_OUTPUT", Duration::from_secs(5));
            assert!(
                output
                    .windows(b"KWING_PTY_OUTPUT".len())
                    .any(|window| window == b"KWING_PTY_OUTPUT"),
                "shell output did not arrive; output was {:?}",
                String::from_utf8_lossy(&output)
            );
        }

        fn collect_until(
            session: &mut LocalPtyTransport,
            expected: &[u8],
            timeout: Duration,
        ) -> Vec<u8> {
            let deadline = Instant::now() + timeout;
            let mut output = Vec::new();
            while Instant::now() < deadline {
                for chunk in session.drain_output(64 * 1024) {
                    output.extend_from_slice(&chunk);
                }
                if output
                    .windows(expected.len())
                    .any(|window| window == expected)
                {
                    break;
                }
                thread::sleep(Duration::from_millis(10));
            }
            output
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

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub fn local_telnet_command(
    host: &str,
    port: &str,
    confirmed_plaintext: bool,
) -> Option<Vec<String>> {
    if !confirmed_plaintext {
        return None;
    }
    let host = host.trim();
    let port = port.trim();
    if !valid_native_host(host)
        || port.is_empty()
        || !port.bytes().all(|byte| byte.is_ascii_digit())
    {
        return None;
    }
    let port = port.parse::<u16>().ok().filter(|port| *port != 0)?;
    Some(vec!["telnet".to_owned(), host.to_owned(), port.to_string()])
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
fn valid_native_host(host: &str) -> bool {
    if host.is_empty() || host.len() > 255 || host.contains('@') {
        return false;
    }
    if host
        .chars()
        .next()
        .is_some_and(|character| character.is_ascii_alphanumeric() || character == '_')
        && host
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'_' | b'.' | b'-'))
    {
        return true;
    }
    host.parse::<std::net::Ipv6Addr>().is_ok()
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub fn local_telnet_available() -> bool {
    let Some(path) = std::env::var_os("PATH") else {
        return false;
    };
    let executable = if cfg!(windows) {
        "telnet.exe"
    } else {
        "telnet"
    };
    std::env::split_paths(&path).any(|directory| {
        let candidate = directory.join(executable);
        let Ok(metadata) = std::fs::metadata(candidate) else {
            return false;
        };
        if !metadata.is_file() {
            return false;
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            metadata.permissions().mode() & 0o111 != 0
        }
        #[cfg(not(unix))]
        {
            true
        }
    })
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub fn spawn_local_telnet(
    rows: u16,
    columns: u16,
    host: &str,
    port: &str,
    confirmed_plaintext: bool,
) -> Result<Box<dyn SessionTransport>> {
    let argv = local_telnet_command(host, port, confirmed_plaintext).ok_or_else(|| {
        anyhow::anyhow!("Review a valid Telnet host and confirm the plaintext warning.")
    })?;
    Ok(Box::new(LocalPtyTransport::spawn_with(
        rows,
        columns,
        Some(&argv),
    )?))
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
pub fn local_mosh_command(
    host: &str,
    username: &str,
    ssh_port: &str,
    server_path: &str,
    udp_port_range: &str,
) -> Option<Vec<String>> {
    let host = host.trim();
    let username = username.trim();
    let ssh_port = ssh_port.trim();
    let server_path = server_path.trim();
    let udp_port_range = udp_port_range.trim();
    if !valid_mosh_host(host)
        || (!username.is_empty() && !valid_mosh_username(username))
        || (!server_path.is_empty() && !valid_mosh_server_path(server_path))
        || (!udp_port_range.is_empty() && !valid_mosh_udp_port_range(udp_port_range))
        || ssh_port.is_empty()
        || !ssh_port.bytes().all(|byte| byte.is_ascii_digit())
    {
        return None;
    }
    let ssh_port = ssh_port.parse::<u16>().ok().filter(|port| *port != 0)?;
    let mut argv = vec!["mosh".to_owned()];
    if ssh_port != 22 {
        // Mosh accepts one OpenSSH command string. It contains only a fixed
        // executable, a fixed option, and the validated decimal port.
        argv.push(format!("--ssh=ssh -p {ssh_port}"));
    }
    if !server_path.is_empty() {
        argv.push(format!("--server={server_path}"));
    }
    if !udp_port_range.is_empty() {
        argv.push(format!("--port={udp_port_range}"));
    }
    argv.push(if username.is_empty() {
        host.to_owned()
    } else {
        format!("{username}@{host}")
    });
    Some(argv)
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
fn valid_mosh_udp_port_range(range: &str) -> bool {
    let parse_port = |port: &str| {
        (!port.is_empty() && port.bytes().all(|byte| byte.is_ascii_digit()))
            .then(|| port.parse::<u16>().ok())
            .flatten()
    };
    if let Some((first, last)) = range.split_once(':') {
        let Some(first) = parse_port(first).filter(|port| *port != 0) else {
            return false;
        };
        let Some(last) = parse_port(last).filter(|port| *port != 0) else {
            return false;
        };
        first <= last
    } else {
        parse_port(range).is_some_and(|port| port != 0)
    }
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
fn valid_mosh_server_path(path: &str) -> bool {
    if !path.starts_with('/') || path.len() > 1024 || path.ends_with('/') {
        return false;
    }
    path.split('/').skip(1).all(|component| {
        !component.is_empty()
            && component != "."
            && component != ".."
            && component
                .bytes()
                .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'_' | b'-' | b'.'))
    })
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
fn valid_mosh_host(host: &str) -> bool {
    !host.is_empty()
        && host.len() <= 255
        && host
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'.' | b'_' | b'-'))
        && host
            .bytes()
            .next()
            .is_some_and(|byte| byte.is_ascii_alphanumeric() || byte == b'_')
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
fn valid_mosh_username(username: &str) -> bool {
    username.len() <= 64
        && username
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'.' | b'_' | b'-'))
        && username
            .bytes()
            .next()
            .is_some_and(|byte| byte.is_ascii_alphanumeric() || byte == b'_')
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
pub fn local_mosh_available() -> bool {
    let Some(path) = std::env::var_os("PATH") else {
        return false;
    };
    let directories = std::env::split_paths(&path).collect::<Vec<_>>();
    ["mosh", "ssh"].into_iter().all(|executable| {
        directories.iter().any(|directory| {
            let Ok(metadata) = std::fs::metadata(directory.join(executable)) else {
                return false;
            };
            if !metadata.is_file() {
                return false;
            }
            use std::os::unix::fs::PermissionsExt;
            metadata.permissions().mode() & 0o111 != 0
        })
    })
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
pub fn spawn_local_mosh(
    rows: u16,
    columns: u16,
    host: &str,
    username: &str,
    ssh_port: &str,
    server_path: &str,
    udp_port_range: &str,
) -> Result<Box<dyn SessionTransport>> {
    let argv = local_mosh_command(host, username, ssh_port, server_path, udp_port_range)
        .ok_or_else(|| {
            anyhow::anyhow!(
                "Review a valid Mosh host, username, SSH port, server path, and UDP port range."
            )
        })?;
    Ok(Box::new(LocalPtyTransport::spawn_with(
        rows,
        columns,
        Some(&argv),
    )?))
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub fn local_sftp_command(host: &str, username: &str, port: &str) -> Option<Vec<String>> {
    let host = host.trim();
    let username = username.trim();
    let port = port.trim();
    if !valid_native_host(host)
        || (!username.is_empty() && !valid_sftp_username(username))
        || port.is_empty()
        || !port.bytes().all(|byte| byte.is_ascii_digit())
    {
        return None;
    }
    let port = port.parse::<u16>().ok().filter(|port| *port != 0)?;
    let host = if host.parse::<std::net::Ipv6Addr>().is_ok() {
        format!("[{host}]")
    } else {
        host.to_owned()
    };
    let target = if username.is_empty() {
        host
    } else {
        format!("{username}@{host}")
    };
    let mut argv = vec!["sftp".to_owned()];
    if port != 22 {
        argv.push("-P".to_owned());
        argv.push(port.to_string());
    }
    argv.push(target);
    Some(argv)
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
fn valid_sftp_username(username: &str) -> bool {
    username.len() <= 64
        && username
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'.' | b'_' | b'-'))
        && username
            .bytes()
            .next()
            .is_some_and(|byte| byte.is_ascii_alphanumeric() || byte == b'_')
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub fn local_sftp_available() -> bool {
    let Some(path) = std::env::var_os("PATH") else {
        return false;
    };
    let executable = |name: &str| {
        let name = if cfg!(windows) {
            format!("{name}.exe")
        } else {
            name.to_owned()
        };
        std::env::split_paths(&path).any(|directory| {
            let Ok(metadata) = std::fs::metadata(directory.join(&name)) else {
                return false;
            };
            if !metadata.is_file() {
                return false;
            }
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                metadata.permissions().mode() & 0o111 != 0
            }
            #[cfg(not(unix))]
            {
                true
            }
        })
    };
    executable("sftp") && executable("ssh")
}

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub fn spawn_local_sftp(
    rows: u16,
    columns: u16,
    host: &str,
    username: &str,
    port: &str,
) -> Result<Box<dyn SessionTransport>> {
    let argv = local_sftp_command(host, username, port)
        .ok_or_else(|| anyhow::anyhow!("Review a valid SFTP host, username, and port."))?;
    Ok(Box::new(LocalPtyTransport::spawn_with(
        rows,
        columns,
        Some(&argv),
    )?))
}

#[cfg(all(
    test,
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
mod local_telnet_tests {
    use super::local_telnet_command;

    #[test]
    fn telnet_requires_plaintext_confirmation_and_uses_fixed_arguments() {
        assert_eq!(local_telnet_command("example.org", "23", false), None);
        assert_eq!(
            local_telnet_command(" example.org ", " 23 ", true),
            Some(vec!["telnet".into(), "example.org".into(), "23".into()])
        );
        for port in ["1", "65535"] {
            assert_eq!(
                local_telnet_command("192.0.2.1", port, true),
                Some(vec!["telnet".into(), "192.0.2.1".into(), port.into()])
            );
        }
        assert_eq!(
            local_telnet_command("2001:db8::10", "23", true),
            Some(vec!["telnet".into(), "2001:db8::10".into(), "23".into()])
        );
    }

    #[test]
    fn telnet_rejects_ambiguous_hosts_and_invalid_ports() {
        for host in [
            "",
            "-option",
            "user@host",
            "two words",
            "host;command",
            "host|command",
            "host\nname",
            "https://host",
            "host:23",
            ":",
            "2001:db8:zz",
            ":::",
        ] {
            assert_eq!(local_telnet_command(host, "23", true), None, "{host:?}");
        }
        assert_eq!(local_telnet_command(&"a".repeat(256), "23", true), None);
        for port in ["", "0", "65536", "+23", "23;command", "23 45"] {
            assert_eq!(
                local_telnet_command("example.org", port, true),
                None,
                "{port:?}"
            );
        }
    }

    #[test]
    fn telnet_spawn_requires_review_before_starting_a_child() {
        assert!(super::spawn_local_telnet(24, 80, "example.org", "23", false).is_err());
    }
}

#[cfg(all(
    test,
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
mod local_mosh_tests {
    use super::local_mosh_command;

    #[test]
    fn mosh_uses_system_ssh_configuration_and_fixed_arguments() {
        assert_eq!(
            local_mosh_command(" example.org ", " alice ", "22", "", ""),
            Some(vec!["mosh".into(), "alice@example.org".into()])
        );
        assert_eq!(
            local_mosh_command(
                "example.org",
                "",
                "2222",
                "/usr/local/bin/mosh-server",
                "60000:60010"
            ),
            Some(vec![
                "mosh".into(),
                "--ssh=ssh -p 2222".into(),
                "--server=/usr/local/bin/mosh-server".into(),
                "--port=60000:60010".into(),
                "example.org".into()
            ])
        );
    }

    #[test]
    fn mosh_rejects_command_syntax_and_invalid_ports() {
        let long_username = "a".repeat(65);
        for host in [
            "",
            "-oProxyCommand=bad",
            "user@host",
            "host;command",
            "a b",
            "https://host",
        ] {
            assert_eq!(
                local_mosh_command(host, "alice", "22", "", ""),
                None,
                "{host:?}"
            );
        }
        for username in [
            "-oProxyCommand=bad",
            "two words",
            "name;command",
            "x@y",
            long_username.as_str(),
        ] {
            assert_eq!(
                local_mosh_command("example.org", username, "22", "", ""),
                None,
                "{username:?}"
            );
        }
        for port in ["", "0", "65536", "+22", "22;command", "22 23"] {
            assert_eq!(
                local_mosh_command("example.org", "alice", port, "", ""),
                None,
                "{port:?}"
            );
        }
        for server_path in [
            "relative/mosh-server",
            "/tmp/../bin/mosh-server",
            "/tmp/mosh-server;id",
            "/tmp/my server",
        ] {
            assert_eq!(
                local_mosh_command("example.org", "alice", "22", server_path, ""),
                None,
                "{server_path:?}"
            );
        }
        for udp_port_range in [
            "-1",
            "0",
            "0:22",
            "22:0",
            "23:",
            ":24",
            "24:23",
            "65536",
            "23;command",
            "23 24",
        ] {
            assert_eq!(
                local_mosh_command("example.org", "alice", "22", "", udp_port_range),
                None,
                "{udp_port_range:?}"
            );
        }
    }

    #[test]
    fn mosh_spawn_rejects_invalid_routes_before_starting_a_child() {
        assert!(super::spawn_local_mosh(24, 80, "example.org", "", "22;command", "", "").is_err());
    }
}

#[cfg(all(
    test,
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
mod local_sftp_tests {
    use super::local_sftp_command;

    #[test]
    fn sftp_uses_fixed_openssh_arguments_for_the_reviewed_route() {
        assert_eq!(
            local_sftp_command(" example.org ", " alice ", "22"),
            Some(vec!["sftp".into(), "alice@example.org".into()])
        );
        assert_eq!(
            local_sftp_command("192.0.2.1", "", "2200"),
            Some(vec![
                "sftp".into(),
                "-P".into(),
                "2200".into(),
                "192.0.2.1".into()
            ])
        );
        assert_eq!(
            local_sftp_command("2001:db8::10", "alice", "22"),
            Some(vec!["sftp".into(), "alice@[2001:db8::10]".into()])
        );
    }

    #[test]
    fn sftp_rejects_option_injection_and_invalid_ports() {
        for host in [
            "",
            "-oProxyCommand=bad",
            "user@host",
            "host;command",
            "two words",
        ] {
            assert_eq!(local_sftp_command(host, "alice", "22"), None, "{host:?}");
        }
        for username in ["-oProxyCommand=bad", "two words", "name;command", "x@y"] {
            assert_eq!(
                local_sftp_command("example.org", username, "22"),
                None,
                "{username:?}"
            );
        }
        for port in ["", "0", "65536", "+22", "22;command", "22 23"] {
            assert_eq!(
                local_sftp_command("example.org", "alice", port),
                None,
                "{port:?}"
            );
        }
    }

    #[test]
    fn sftp_spawn_rejects_invalid_routes_before_starting_a_child() {
        assert!(super::spawn_local_sftp(24, 80, "example.org", "", "22;command").is_err());
    }
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
pub fn local_multiplexer_command(provider: &str, name: &str) -> Option<Vec<String>> {
    crate::multiplexer::local_argv(provider, name)
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
pub fn spawn_local_multiplexer(
    rows: u16,
    columns: u16,
    provider: &str,
    name: &str,
    reviewed: &str,
) -> Result<Box<dyn SessionTransport>> {
    let argv = local_multiplexer_command(provider, name)
        .ok_or_else(|| anyhow::anyhow!("Review a supported multiplexer and session name."))?;
    anyhow::ensure!(
        argv.join(" ") == reviewed,
        "The multiplexer request changed. Review it again."
    );
    Ok(Box::new(LocalPtyTransport::spawn_with(
        rows,
        columns,
        Some(&argv),
    )?))
}

#[cfg(all(
    test,
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
mod local_multiplexer_tests {
    use super::{local_multiplexer_command, spawn_local_multiplexer};

    #[test]
    fn multiplexer_attach_commands_are_fixed_and_keep_the_session_as_one_argument() {
        assert_eq!(
            local_multiplexer_command("tmux", "build-42.prod"),
            Some(vec![
                "tmux".into(),
                "attach-session".into(),
                "-t".into(),
                "build-42.prod".into(),
            ])
        );
        assert_eq!(
            local_multiplexer_command("zellij", "build-42.prod"),
            Some(vec![
                "zellij".into(),
                "attach".into(),
                "build-42.prod".into()
            ])
        );
        assert_eq!(
            local_multiplexer_command("screen", "1234.pts-2.host"),
            Some(vec!["screen".into(), "-r".into(), "1234.pts-2.host".into()])
        );
    }

    #[test]
    fn multiplexer_attach_rejects_unsupported_providers_and_ambiguous_names() {
        for provider in ["", "bash", "TMUX"] {
            assert_eq!(local_multiplexer_command(provider, "safe"), None);
        }
        for name in ["", "-option", "two words", "bad;name", "line\nbreak"] {
            assert_eq!(local_multiplexer_command("tmux", name), None);
        }
        assert_eq!(local_multiplexer_command("tmux", &"a".repeat(129)), None);
    }

    #[test]
    fn multiplexer_attach_requires_the_exact_reviewed_command() {
        assert!(
            spawn_local_multiplexer(24, 80, "tmux", "safe", "tmux attach-session -t changed")
                .is_err()
        );
        assert!(spawn_local_multiplexer(24, 80, "unsupported", "safe", "anything").is_err());
    }
}

#[cfg(all(
    unix,
    not(any(target_arch = "wasm32", target_os = "android", target_os = "ios"))
))]
pub(crate) fn spawn_elevation(
    rows: u16,
    columns: u16,
    argv: &[String],
) -> Result<Box<dyn SessionTransport>> {
    anyhow::ensure!(!argv.is_empty(), "Missing elevation provider");
    Ok(Box::new(LocalPtyTransport::spawn_with(
        rows,
        columns,
        Some(argv),
    )?))
}

#[cfg(not(target_arch = "wasm32"))]
mod ssh {
    #[cfg(not(target_arch = "wasm32"))]
    use super::RemoteQueuedTransfer;
    use super::{
        AuthenticationMethod, AuthenticationPrompt, RemoteDirectoryListing, RemoteTextPreview,
        RemoteTransferCompletion, RemoteTransferDirection, RemoteTransferProgress,
        SessionTransport, TransportState,
    };
    use anyhow::{Context, Result, bail};
    use russh::client::{self, AuthResult, Handler, KeyboardInteractiveAuthResponse};
    use russh::keys::agent::{AgentIdentity, client::AgentClient};
    use russh::keys::{PrivateKeyWithHashAlg, PublicKeyOrCertificate, ssh_key::HashAlg};
    use russh::{ChannelMsg, Disconnect};
    use russh_sftp::client::SftpSession;
    use russh_sftp::protocol::{FileAttributes, OpenFlags};
    use sha2::{Digest, Sha256};
    use std::path::PathBuf;
    use std::sync::{Arc, Mutex};
    use std::time::Duration;
    use tokio::io::{AsyncReadExt, AsyncSeek, AsyncSeekExt, AsyncWriteExt, SeekFrom};
    use tokio::sync::{mpsc, watch};

    const CONNECT_TIMEOUT: Duration = Duration::from_secs(20);
    const AUTH_TIMEOUT: Duration = Duration::from_secs(30);
    const AUTH_INTERACTION_TIMEOUT: Duration = Duration::from_secs(300);
    const MAX_AUTH_ROUNDS: u16 = 8;
    const MAX_AUTH_PROMPTS: usize = 8;
    const MAX_AUTH_RESPONSE_BYTES: usize = 4096;
    const INPUT_QUEUE_CAPACITY: usize = 128;
    const OUTPUT_QUEUE_CAPACITY: usize = 256;
    const REMOTE_FILE_EVENT_CAPACITY: usize = 8;
    const REMOTE_FILE_COMMAND_CAPACITY: usize = 8;
    const SFTP_START_TIMEOUT: Duration = Duration::from_secs(10);

    enum Command {
        Input(Vec<u8>),
        Resize(u16, u16),
        AuthenticationResponse(String),
        BrowseRemote(String),
        CreateRemoteDirectory {
            parent: String,
            name: String,
        },
        RenameRemoteEntry {
            path: String,
            name: String,
            is_directory: bool,
        },
        DeleteRemoteEntry {
            path: String,
            is_directory: bool,
        },
        UploadRemoteFile {
            parent: String,
            name: String,
            local_path: PathBuf,
            overwrite: bool,
            cleanup_local: bool,
            transfer_id: Option<String>,
        },
        DownloadRemoteFile {
            remote_path: String,
            local_path: PathBuf,
            overwrite: bool,
            transfer_id: Option<String>,
        },
        PreviewRemoteText(String),
        SaveRemoteTextPreview {
            path: String,
            text: String,
        },
        Close,
    }

    enum SftpCommand {
        Browse(String),
        CreateDirectory {
            parent: String,
            name: String,
        },
        RenameEntry {
            path: String,
            name: String,
            is_directory: bool,
        },
        DeleteEntry {
            path: String,
            is_directory: bool,
        },
        UploadFile {
            parent: String,
            name: String,
            local_path: PathBuf,
            overwrite: bool,
            cleanup_local: bool,
            transfer_id: Option<String>,
        },
        DownloadFile {
            remote_path: String,
            local_path: PathBuf,
            overwrite: bool,
            transfer_id: Option<String>,
        },
        PreviewText(String),
        SaveTextPreview {
            path: String,
            text: String,
        },
    }

    enum AgentAuthOutcome {
        Authenticated,
        Rejected,
        AdditionalStep,
    }

    struct VerifyPinnedHostKey {
        expected: String,
        observed: Arc<Mutex<Option<String>>>,
    }

    impl Handler for VerifyPinnedHostKey {
        type Error = russh::Error;

        async fn check_server_key(
            &mut self,
            server_public_key: &PublicKeyOrCertificate,
        ) -> Result<bool, Self::Error> {
            let fingerprint = server_public_key
                .public_key()
                .fingerprint(HashAlg::Sha256)
                .to_string();
            if let Ok(mut observed) = self.observed.lock() {
                *observed = Some(fingerprint.clone());
            }
            Ok(fingerprint == self.expected)
        }
    }

    pub(super) struct SshSessionTransport {
        commands: mpsc::Sender<Command>,
        output: mpsc::Receiver<Vec<u8>>,
        pending_output: Option<Vec<u8>>,
        remote_output: mpsc::Receiver<Result<RemoteDirectoryListing, String>>,
        remote_progress: mpsc::UnboundedReceiver<RemoteTransferProgress>,
        state: Arc<Mutex<TransportState>>,
        cancelled: watch::Sender<bool>,
        closed: bool,
        #[cfg(not(target_arch = "wasm32"))]
        transfer_queue: Option<crate::transfer_queue::TransferQueue>,
        #[cfg(not(target_arch = "wasm32"))]
        transfer_queue_error: Option<String>,
        #[cfg(not(target_arch = "wasm32"))]
        transfer_queue_endpoint: (String, u16, String, String),
        #[cfg(not(target_arch = "wasm32"))]
        private_session: bool,
    }

    impl SshSessionTransport {
        pub(super) fn spawn(
            host: String,
            port: u16,
            username: String,
            expected_fingerprint: String,
            password: String,
            authentication: AuthenticationMethod,
            private_key: Option<zeroize::Zeroizing<String>>,
            private_key_passphrase: Option<zeroize::Zeroizing<String>>,
            private_session: bool,
            rows: u16,
            columns: u16,
        ) -> Result<Self> {
            #[cfg(any(target_os = "android", target_os = "ios"))]
            let _ = private_session;
            if host.is_empty()
                || host.len() > 253
                || host
                    .chars()
                    .any(|c| c.is_control() || c.is_whitespace() || matches!(c, '/' | '\\'))
            {
                bail!("enter a valid SSH host name");
            }
            if username.is_empty() || username.len() > 128 || username.chars().any(char::is_control)
            {
                bail!("enter a valid SSH user name");
            }
            if expected_fingerprint.len() != 50
                || !expected_fingerprint.starts_with("SHA256:")
                || !expected_fingerprint[7..]
                    .chars()
                    .all(|c| c.is_ascii_alphanumeric() || c == '+' || c == '/')
            {
                bail!("enter the complete SHA256 SSH host-key fingerprint");
            }
            if matches!(
                authentication,
                AuthenticationMethod::Password | AuthenticationMethod::PasswordOnly
            ) && (password.is_empty() || password.len() > 4096 || password.contains('\0'))
            {
                bail!("enter a valid SSH password");
            }
            if authentication == AuthenticationMethod::PrivateKey
                && private_key.as_ref().is_none_or(|key| {
                    key.is_empty() || key.len() > 128 * 1024 || key.contains('\0')
                })
            {
                bail!("select a valid SSH private-key file");
            }
            if private_key_passphrase
                .as_ref()
                .is_some_and(|value| value.len() > 4096 || value.contains('\0'))
            {
                bail!("enter a valid private-key passphrase");
            }
            if rows == 0 || columns == 0 {
                bail!("terminal size must be nonzero");
            }

            let (command_tx, command_rx) = mpsc::channel(INPUT_QUEUE_CAPACITY);
            let (output_tx, output_rx) = mpsc::channel(OUTPUT_QUEUE_CAPACITY);
            let (remote_output_tx, remote_output) = mpsc::channel(REMOTE_FILE_EVENT_CAPACITY);
            let (remote_progress_tx, remote_progress) = mpsc::unbounded_channel();
            let (cancel_tx, cancel_rx) = watch::channel(false);
            let state = Arc::new(Mutex::new(TransportState::Connecting));
            let worker_state = Arc::clone(&state);
            #[cfg(not(target_arch = "wasm32"))]
            let (transfer_queue, transfer_queue_error) = if private_session {
                (
                    None,
                    Some("Private sessions do not save transfer queues.".to_owned()),
                )
            } else {
                match crate::transfer_queue::TransferQueue::open(
                    &host,
                    port,
                    &username,
                    &expected_fingerprint,
                ) {
                    Ok(queue) => (Some(queue), None),
                    Err(error) => (None, Some(error)),
                }
            };
            #[cfg(not(target_arch = "wasm32"))]
            let transfer_queue_endpoint = (
                host.clone(),
                port,
                username.clone(),
                expected_fingerprint.clone(),
            );
            std::thread::Builder::new()
                .name("kwing-slint-ssh".into())
                .spawn(move || {
                    let runtime = tokio::runtime::Builder::new_current_thread()
                        .enable_all()
                        .build();
                    let result = match runtime {
                        Ok(runtime) => runtime.block_on(run_session(
                            host,
                            port,
                            username,
                            expected_fingerprint,
                            password,
                            authentication,
                            private_key,
                            private_key_passphrase,
                            rows,
                            columns,
                            command_rx,
                            output_tx,
                            remote_output_tx,
                            remote_progress_tx,
                            Arc::clone(&worker_state),
                            cancel_rx,
                        )),
                        Err(error) => Err(error.into()),
                    };
                    if let Err(error) = result {
                        set_state(&worker_state, TransportState::Failed(error.to_string()));
                    } else if matches!(get_state(&worker_state), TransportState::Running) {
                        set_state(&worker_state, TransportState::Closed);
                    }
                })
                .context("could not start SSH worker")?;

            Ok(Self {
                commands: command_tx,
                output: output_rx,
                pending_output: None,
                remote_output,
                remote_progress,
                state,
                cancelled: cancel_tx,
                closed: false,
                #[cfg(not(target_arch = "wasm32"))]
                transfer_queue,
                #[cfg(not(target_arch = "wasm32"))]
                transfer_queue_error,
                #[cfg(not(target_arch = "wasm32"))]
                transfer_queue_endpoint,
                #[cfg(not(target_arch = "wasm32"))]
                private_session,
            })
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn start_next_queued_transfer(&mut self) -> Result<bool> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file transfer");
            }
            let Some(queue) = self.transfer_queue.as_mut() else {
                bail!(
                    "{}",
                    self.transfer_queue_error
                        .as_deref()
                        .unwrap_or("saved transfer queue is unavailable")
                );
            };
            if queue
                .entries()
                .iter()
                .any(|entry| entry.state == crate::transfer_queue::State::Transferring)
            {
                bail!("A transfer is already running for this endpoint.");
            }
            if queue
                .entries()
                .iter()
                .any(|entry| entry.state == crate::transfer_queue::State::ExportPending)
            {
                bail!("Export the completed download before starting the next queued transfer.");
            }
            let Some(entry) = queue
                .entries()
                .iter()
                .find(|entry| entry.state == crate::transfer_queue::State::Queued)
                .cloned()
            else {
                return Ok(false);
            };
            #[cfg(any(target_os = "android", target_os = "ios"))]
            if !queue
                .is_expected_stage_file(&entry.id, entry.direction, &entry.local_path)
                .unwrap_or(false)
            {
                let message = "The queued transfer stage is outside private app storage.";
                queue
                    .update(
                        &entry.id,
                        crate::transfer_queue::State::Failed,
                        Some(message.to_owned()),
                    )
                    .map_err(anyhow::Error::msg)?;
                bail!("{message}");
            }
            if entry.direction == crate::transfer_queue::Direction::Upload {
                let metadata = match std::fs::symlink_metadata(&entry.local_path) {
                    Ok(metadata) => metadata,
                    Err(error) => {
                        let message = format!(
                            "Could not inspect the queued upload source: {error}. Review and queue it again."
                        );
                        queue
                            .update(
                                &entry.id,
                                crate::transfer_queue::State::Failed,
                                Some(message.clone()),
                            )
                            .map_err(anyhow::Error::msg)?;
                        bail!("{message}");
                    }
                };
                let modified_unix_nanos = metadata
                    .modified()
                    .ok()
                    .and_then(|modified| modified.duration_since(std::time::UNIX_EPOCH).ok())
                    .map(|duration| duration.as_nanos());
                if !metadata.is_file()
                    || metadata.file_type().is_symlink()
                    || metadata.len() != entry.size_bytes
                    || entry
                        .modified_unix_nanos
                        .is_some_and(|expected| modified_unix_nanos != Some(expected))
                {
                    queue
                        .update(
                            &entry.id,
                            crate::transfer_queue::State::Failed,
                            Some(
                                "The local upload source changed. Review and queue it again."
                                    .to_owned(),
                            ),
                        )
                        .map_err(anyhow::Error::msg)?;
                    bail!("The local upload source changed. Review and queue it again.");
                }
            }
            crate::remote_files::validate_deletable_path(&entry.remote_path)
                .map_err(anyhow::Error::msg)?;
            let command = match entry.direction {
                crate::transfer_queue::Direction::Upload => {
                    let name = entry
                        .remote_path
                        .rsplit('/')
                        .next()
                        .filter(|name| !name.is_empty())
                        .ok_or_else(|| anyhow::anyhow!("The queued upload path is invalid."))?;
                    let parent = crate::remote_files::parent_directory(&entry.remote_path);
                    crate::remote_files::validate_new_directory_name(name)
                        .map_err(anyhow::Error::msg)?;
                    Command::UploadRemoteFile {
                        parent: parent.to_owned(),
                        name: name.to_owned(),
                        local_path: entry.local_path,
                        overwrite: entry.overwrite,
                        cleanup_local: false,
                        transfer_id: Some(entry.id.clone()),
                    }
                }
                crate::transfer_queue::Direction::Download => Command::DownloadRemoteFile {
                    remote_path: entry.remote_path,
                    local_path: entry.local_path,
                    overwrite: entry.overwrite,
                    transfer_id: Some(entry.id.clone()),
                },
            };
            queue
                .update(&entry.id, crate::transfer_queue::State::Transferring, None)
                .map_err(anyhow::Error::msg)?;
            if let Err(error) = self.commands.try_send(command) {
                let message = format!("Remote transfer could not start: {error}");
                if let Some(queue) = self.transfer_queue.as_mut() {
                    let _ = queue.update(
                        &entry.id,
                        crate::transfer_queue::State::Failed,
                        Some(message.clone()),
                    );
                }
                bail!("{message}");
            }
            Ok(true)
        }
    }

    impl SessionTransport for SshSessionTransport {
        fn write_input(&mut self, bytes: &[u8]) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for input");
            }
            self.commands
                .try_send(Command::Input(bytes.to_vec()))
                .map_err(|error| anyhow::anyhow!("SSH input queue is unavailable: {error}"))
        }

        fn resize(&mut self, rows: u16, columns: u16) -> Result<()> {
            self.commands
                .try_send(Command::Resize(rows, columns))
                .map_err(|error| anyhow::anyhow!("SSH resize queue is unavailable: {error}"))
        }

        fn drain_output(&mut self, max_bytes: usize) -> Vec<Vec<u8>> {
            let limit = max_bytes.min(256 * 1024);
            if limit == 0 {
                return Vec::new();
            }
            let mut chunks = Vec::new();
            let mut total = 0;
            if let Some(pending) = self.pending_output.take() {
                total += pending.len();
                chunks.push(pending);
            }
            while total < limit {
                match self.output.try_recv() {
                    Ok(chunk) if total + chunk.len() <= limit => {
                        total += chunk.len();
                        chunks.push(chunk);
                    }
                    Ok(chunk) => {
                        self.pending_output = Some(chunk);
                        break;
                    }
                    Err(_) => break,
                }
            }
            chunks
        }

        fn state(&self) -> TransportState {
            get_state(&self.state)
        }

        fn supports_remote_files(&self) -> bool {
            true
        }

        fn request_remote_directory(&mut self, path: String) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file browsing");
            }
            self.commands
                .try_send(Command::BrowseRemote(path))
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn create_remote_directory(&mut self, parent: String, name: String) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file browsing");
            }
            self.commands
                .try_send(Command::CreateRemoteDirectory { parent, name })
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn rename_remote_entry(
            &mut self,
            path: String,
            name: String,
            is_directory: bool,
        ) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file browsing");
            }
            self.commands
                .try_send(Command::RenameRemoteEntry {
                    path,
                    name,
                    is_directory,
                })
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn delete_remote_entry(&mut self, path: String, is_directory: bool) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file browsing");
            }
            self.commands
                .try_send(Command::DeleteRemoteEntry { path, is_directory })
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn upload_remote_file(
            &mut self,
            parent: String,
            name: String,
            local_path: PathBuf,
            overwrite: bool,
            cleanup_local: bool,
        ) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file transfer");
            }
            self.commands
                .try_send(Command::UploadRemoteFile {
                    parent,
                    name,
                    local_path,
                    overwrite,
                    cleanup_local,
                    transfer_id: None,
                })
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn download_remote_file(
            &mut self,
            remote_path: String,
            local_path: PathBuf,
            overwrite: bool,
        ) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file transfer");
            }
            self.commands
                .try_send(Command::DownloadRemoteFile {
                    remote_path,
                    local_path,
                    overwrite,
                    transfer_id: None,
                })
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn preview_remote_text(&mut self, remote_path: String) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file browsing");
            }
            self.commands
                .try_send(Command::PreviewRemoteText(remote_path))
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn save_remote_text_preview(&mut self, remote_path: String, text: String) -> Result<()> {
            if self.state() != TransportState::Running {
                bail!("SSH session is not ready for remote file editing");
            }
            crate::remote_files::decode_text_preview(text.as_bytes())
                .map_err(|error| anyhow::anyhow!(error))?;
            self.commands
                .try_send(Command::SaveRemoteTextPreview {
                    path: remote_path,
                    text,
                })
                .map_err(|error| {
                    anyhow::anyhow!("remote file request queue is unavailable: {error}")
                })
        }

        fn drain_remote_directory_updates(
            &mut self,
        ) -> Vec<Result<RemoteDirectoryListing, String>> {
            let mut updates = Vec::new();
            while let Ok(update) = self.remote_output.try_recv() {
                #[cfg(not(target_arch = "wasm32"))]
                {
                    let completion = update
                        .as_ref()
                        .ok()
                        .and_then(|listing| listing.transfer_completion.clone());
                    let mut start_next = false;
                    if let Some(completion) = completion
                        && let Some(queue) = self.transfer_queue.as_mut()
                    {
                        #[cfg(any(target_os = "android", target_os = "ios"))]
                        let entry = queue
                            .entries()
                            .iter()
                            .find(|entry| entry.id == completion.id)
                            .cloned();
                        if completion.succeeded {
                            #[cfg(any(target_os = "android", target_os = "ios"))]
                            let needs_export = entry.as_ref().is_some_and(|entry| {
                                entry.direction == crate::transfer_queue::Direction::Download
                            });
                            #[cfg(not(any(target_os = "android", target_os = "ios")))]
                            let needs_export = false;
                            if needs_export {
                                if let Err(error) = queue.update(
                                    &completion.id,
                                    crate::transfer_queue::State::ExportPending,
                                    None,
                                ) {
                                    let _ = queue.update(
                                        &completion.id,
                                        crate::transfer_queue::State::Failed,
                                        Some(format!(
                                            "The download completed, but its export state could not be saved: {error}"
                                        )),
                                    );
                                }
                            } else if let Err(error) = queue.remove(&completion.id) {
                                let _ = queue.update(
                                    &completion.id,
                                    crate::transfer_queue::State::Failed,
                                    Some(format!(
                                        "Transfer finished, but its queue record could not be cleared: {error}"
                                    )),
                                );
                            } else {
                                #[cfg(any(target_os = "android", target_os = "ios"))]
                                if let Some(entry) = entry.as_ref()
                                    && entry.direction == crate::transfer_queue::Direction::Upload
                                {
                                    let _ = queue.remove_stage_file(&entry.local_path);
                                }
                                start_next = true;
                            }
                        } else {
                            let _ = queue.update(
                                &completion.id,
                                crate::transfer_queue::State::Failed,
                                completion.error.clone(),
                            );
                        }
                    }
                    if start_next {
                        let _ = self.start_next_queued_transfer();
                    }
                }
                updates.push(update);
            }
            updates
        }

        fn drain_remote_transfer_progress(&mut self) -> Vec<RemoteTransferProgress> {
            let mut progress = Vec::new();
            while let Ok(update) = self.remote_progress.try_recv() {
                progress.push(update);
            }
            progress
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn persistent_transfer_queue_supported(&self) -> bool {
            self.transfer_queue.is_some()
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn transfer_queue_entries(&self) -> Vec<RemoteQueuedTransfer> {
            self.transfer_queue
                .as_ref()
                .map(|queue| {
                    queue
                        .entries()
                        .iter()
                        .map(|entry| RemoteQueuedTransfer {
                            id: entry.id.clone(),
                            direction: match entry.direction {
                                crate::transfer_queue::Direction::Upload => {
                                    RemoteTransferDirection::Upload
                                }
                                crate::transfer_queue::Direction::Download => {
                                    RemoteTransferDirection::Download
                                }
                            },
                            remote_path: entry.remote_path.clone(),
                            local_path: entry.local_path.clone(),
                            overwrite: entry.overwrite,
                            size_bytes: entry.size_bytes,
                            modified_unix_nanos: entry.modified_unix_nanos,
                            state: match entry.state {
                                crate::transfer_queue::State::Queued => "queued",
                                crate::transfer_queue::State::Transferring => "transferring",
                                crate::transfer_queue::State::ExportPending => "export_pending",
                                crate::transfer_queue::State::Interrupted => "interrupted",
                                crate::transfer_queue::State::Failed => "failed",
                            }
                            .to_owned(),
                            error: entry.error.clone(),
                        })
                        .collect()
                })
                .unwrap_or_default()
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn transfer_queue_status(&self) -> Option<String> {
            self.transfer_queue_error.clone()
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn transfer_queue_recovery_available(&self) -> bool {
            !self.private_session && self.transfer_queue.is_none()
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn enqueue_reviewed_transfer(&mut self, entry: RemoteQueuedTransfer) -> Result<()> {
            let queue = self.transfer_queue.as_mut().ok_or_else(|| {
                anyhow::anyhow!(
                    "{}",
                    self.transfer_queue_error
                        .as_deref()
                        .unwrap_or("saved transfer queue is unavailable")
                )
            })?;
            #[allow(unused_mut)]
            let mut local_path = entry.local_path;
            #[allow(unused_mut)]
            let mut size_bytes = entry.size_bytes;
            #[allow(unused_mut)]
            let mut modified_unix_nanos = entry.modified_unix_nanos;
            #[cfg(any(target_os = "android", target_os = "ios"))]
            let mut staged_upload = None;
            #[cfg(any(target_os = "android", target_os = "ios"))]
            match entry.direction {
                RemoteTransferDirection::Upload => {
                    let (path, size, modified) = queue
                        .stage_upload_source(&entry.id, &local_path)
                        .map_err(anyhow::Error::msg)?;
                    local_path = path.clone();
                    size_bytes = size;
                    modified_unix_nanos = modified;
                    staged_upload = Some(path);
                }
                RemoteTransferDirection::Download => {
                    local_path = queue
                        .download_stage_path(&entry.id)
                        .map_err(anyhow::Error::msg)?;
                }
            }
            #[cfg(any(target_os = "android", target_os = "ios"))]
            let overwrite = if entry.direction == RemoteTransferDirection::Download {
                true
            } else {
                entry.overwrite
            };
            #[cfg(not(any(target_os = "android", target_os = "ios")))]
            let overwrite = entry.overwrite;
            let add_result = queue.add(crate::transfer_queue::Entry {
                id: entry.id,
                direction: match entry.direction {
                    RemoteTransferDirection::Upload => crate::transfer_queue::Direction::Upload,
                    RemoteTransferDirection::Download => crate::transfer_queue::Direction::Download,
                },
                remote_path: entry.remote_path,
                local_path,
                overwrite,
                size_bytes,
                modified_unix_nanos,
                state: crate::transfer_queue::State::Queued,
                error: None,
            });
            if let Err(error) = add_result {
                #[cfg(any(target_os = "android", target_os = "ios"))]
                if let Some(path) = staged_upload {
                    let _ = queue.remove_stage_file(&path);
                }
                return Err(anyhow::Error::msg(error));
            }
            Ok(())
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn start_transfer_queue(&mut self) -> Result<()> {
            self.start_next_queued_transfer()?;
            Ok(())
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn retry_queued_transfer(&mut self, id: &str) -> Result<()> {
            let queue = self.transfer_queue.as_mut().ok_or_else(|| {
                anyhow::anyhow!(
                    "{}",
                    self.transfer_queue_error
                        .as_deref()
                        .unwrap_or("saved transfer queue is unavailable")
                )
            })?;
            let entry = queue
                .entries()
                .iter()
                .find(|entry| entry.id == id)
                .ok_or_else(|| anyhow::anyhow!("The queued transfer no longer exists."))?;
            if !matches!(
                entry.state,
                crate::transfer_queue::State::Interrupted | crate::transfer_queue::State::Failed
            ) {
                bail!("Only an interrupted or failed transfer can be retried.");
            }
            queue
                .update(id, crate::transfer_queue::State::Queued, None)
                .map_err(anyhow::Error::msg)
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn remove_queued_transfer(&mut self, id: &str) -> Result<()> {
            let queue = self.transfer_queue.as_mut().ok_or_else(|| {
                anyhow::anyhow!(
                    "{}",
                    self.transfer_queue_error
                        .as_deref()
                        .unwrap_or("saved transfer queue is unavailable")
                )
            })?;
            if queue.remove(id).map_err(anyhow::Error::msg)? {
                Ok(())
            } else {
                bail!("The queued transfer no longer exists.");
            }
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn queued_download_stage(&self, id: &str) -> Result<std::path::PathBuf> {
            let queue = self.transfer_queue.as_ref().ok_or_else(|| {
                anyhow::anyhow!(
                    "{}",
                    self.transfer_queue_error
                        .as_deref()
                        .unwrap_or("saved transfer queue is unavailable")
                )
            })?;
            let entry = queue
                .entries()
                .iter()
                .find(|entry| entry.id == id)
                .ok_or_else(|| anyhow::anyhow!("The queued transfer no longer exists."))?;
            if entry.direction != crate::transfer_queue::Direction::Download
                || entry.state != crate::transfer_queue::State::ExportPending
            {
                bail!("Only a completed queued download can be exported.");
            }
            #[cfg(any(target_os = "android", target_os = "ios"))]
            if !queue
                .is_expected_stage_file(
                    &entry.id,
                    crate::transfer_queue::Direction::Download,
                    &entry.local_path,
                )
                .map_err(anyhow::Error::msg)?
            {
                bail!("The completed download stage is outside private app storage.");
            }
            let metadata = std::fs::symlink_metadata(&entry.local_path)
                .map_err(|_| anyhow::anyhow!("The completed download stage is unavailable."))?;
            if !metadata.is_file() || metadata.file_type().is_symlink() {
                bail!("The completed download stage is not a regular file.");
            }
            Ok(entry.local_path.clone())
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn finish_queued_download_export(&mut self, id: &str, result: Result<()>) -> Result<()> {
            let queue = self.transfer_queue.as_mut().ok_or_else(|| {
                anyhow::anyhow!(
                    "{}",
                    self.transfer_queue_error
                        .as_deref()
                        .unwrap_or("saved transfer queue is unavailable")
                )
            })?;
            let entry = queue
                .entries()
                .iter()
                .find(|entry| entry.id == id)
                .cloned()
                .ok_or_else(|| anyhow::anyhow!("The queued transfer no longer exists."))?;
            if entry.direction != crate::transfer_queue::Direction::Download
                || entry.state != crate::transfer_queue::State::ExportPending
            {
                bail!("Only a completed queued download can be exported.");
            }
            match result {
                Ok(()) => {
                    queue.remove(id).map_err(anyhow::Error::msg)?;
                    #[cfg(any(target_os = "android", target_os = "ios"))]
                    queue
                        .remove_stage_file(&entry.local_path)
                        .map_err(anyhow::Error::msg)?;
                    let _ = self.start_next_queued_transfer();
                }
                Err(error) => queue
                    .update(
                        id,
                        crate::transfer_queue::State::ExportPending,
                        Some(error.to_string()),
                    )
                    .map_err(anyhow::Error::msg)?,
            }
            Ok(())
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn discard_unreadable_transfer_queue(&mut self) -> Result<()> {
            if self.private_session {
                bail!("Private sessions do not save transfer queues.");
            }
            if self.transfer_queue.is_some() {
                bail!("The saved transfer queue is readable and does not need recovery.");
            }
            let (host, port, username, fingerprint) = &self.transfer_queue_endpoint;
            crate::transfer_queue::TransferQueue::discard_saved(host, *port, username, fingerprint)
                .map_err(anyhow::Error::msg)?;
            self.transfer_queue = Some(
                crate::transfer_queue::TransferQueue::open(host, *port, username, fingerprint)
                    .map_err(anyhow::Error::msg)?,
            );
            self.transfer_queue_error = None;
            Ok(())
        }

        #[cfg(not(target_arch = "wasm32"))]
        fn set_transfer_queue_private(&mut self, private: bool) -> Result<()> {
            if self.private_session == private {
                return Ok(());
            }
            if private {
                if self
                    .transfer_queue
                    .as_ref()
                    .is_some_and(|queue| !queue.entries().is_empty())
                {
                    bail!("Remove or finish saved transfers before making this session private.");
                }
                self.transfer_queue.take();
                self.transfer_queue_error =
                    Some("Private sessions do not save transfer queues.".to_owned());
            } else {
                let (host, port, username, fingerprint) = &self.transfer_queue_endpoint;
                let queue =
                    crate::transfer_queue::TransferQueue::open(host, *port, username, fingerprint)
                        .map_err(anyhow::Error::msg)?;
                self.transfer_queue = Some(queue);
                self.transfer_queue_error = None;
            }
            self.private_session = private;
            Ok(())
        }

        fn respond_to_authentication(&mut self, response: String) -> Result<()> {
            if !matches!(self.state(), TransportState::AwaitingAuthentication(_)) {
                bail!("SSH session is not waiting for authentication input");
            }
            if !valid_auth_response(&response) {
                bail!("authentication response is invalid or too long");
            }
            self.commands
                .try_send(Command::AuthenticationResponse(response))
                .map_err(|error| {
                    anyhow::anyhow!("SSH authentication queue is unavailable: {error}")
                })
        }

        fn close(&mut self) {
            if self.closed {
                return;
            }
            self.closed = true;
            let _ = self.cancelled.send(true);
            let _ = self.commands.try_send(Command::Close);
        }
    }

    impl Drop for SshSessionTransport {
        fn drop(&mut self) {
            self.close();
        }
    }

    async fn run_session(
        host: String,
        port: u16,
        username: String,
        expected_fingerprint: String,
        password: String,
        authentication: AuthenticationMethod,
        private_key: Option<zeroize::Zeroizing<String>>,
        private_key_passphrase: Option<zeroize::Zeroizing<String>>,
        rows: u16,
        columns: u16,
        mut commands: mpsc::Receiver<Command>,
        output: mpsc::Sender<Vec<u8>>,
        remote_output: mpsc::Sender<Result<RemoteDirectoryListing, String>>,
        remote_progress: mpsc::UnboundedSender<RemoteTransferProgress>,
        state: Arc<Mutex<TransportState>>,
        mut cancelled: watch::Receiver<bool>,
    ) -> Result<()> {
        let observed = Arc::new(Mutex::new(None));
        let handler = VerifyPinnedHostKey {
            expected: expected_fingerprint.clone(),
            observed: Arc::clone(&observed),
        };
        let mut config = client::Config::default();
        config.inactivity_timeout = Some(Duration::from_secs(45));
        config.keepalive_interval = Some(Duration::from_secs(15));
        let connection = tokio::select! {
            result = tokio::time::timeout(
                CONNECT_TIMEOUT,
                client::connect(Arc::new(config), (host.as_str(), port), handler),
            ) => result.context("SSH connection timed out")?,
            _ = cancelled.changed() => bail!("SSH connection cancelled"),
        };
        let mut session = match connection {
            Ok(session) => session,
            Err(error) => {
                let presented = observed.lock().ok().and_then(|key| key.clone());
                if let Some(presented) = presented
                    && presented != expected_fingerprint
                {
                    bail!("SSH host-key fingerprint mismatch: received {presented}");
                }
                return Err(error.into());
            }
        };

        let needs_keyboard_interactive = match authentication {
            AuthenticationMethod::Password => {
                let authenticated = tokio::select! {
                    result = tokio::time::timeout(
                        AUTH_TIMEOUT,
                        session.authenticate_password(username.clone(), password),
                    ) => result.context("SSH authentication timed out")??,
                    _ = cancelled.changed() => bail!("SSH connection cancelled"),
                };
                match authenticated {
                    AuthResult::Success => false,
                    AuthResult::Failure {
                        partial_success: true,
                        ..
                    } => true,
                    AuthResult::Failure { .. } => {
                        bail!("SSH server rejected password authentication");
                    }
                }
            }
            AuthenticationMethod::PasswordOnly => {
                let authenticated = tokio::select! {
                    result = tokio::time::timeout(
                        AUTH_TIMEOUT,
                        session.authenticate_password(username.clone(), password),
                    ) => result.context("SSH authentication timed out")??,
                    _ = cancelled.changed() => bail!("SSH connection cancelled"),
                };
                if !authenticated.success() {
                    bail!("SSH server rejected password authentication");
                }
                false
            }
            AuthenticationMethod::Agent => tokio::select! {
                result = tokio::time::timeout(AUTH_TIMEOUT, async {
                    let mut agent = connect_ssh_agent().await?;
                    authenticate_with_agent(&mut session, &username, &mut agent).await
                }) => match result.context("SSH agent authentication timed out")?? {
                    AgentAuthOutcome::Authenticated => false,
                    AgentAuthOutcome::AdditionalStep => true,
                    AgentAuthOutcome::Rejected => {
                        bail!("The SSH server rejected all identities from the SSH agent.");
                    }
                },
                _ = cancelled.changed() => bail!("SSH connection cancelled"),
            },
            AuthenticationMethod::KeyboardInteractive => true,
            AuthenticationMethod::PrivateKey => tokio::select! {
                result = tokio::time::timeout(AUTH_TIMEOUT, async {
                    async {
                        let encoded = private_key
                            .as_ref()
                            .context("SSH private-key material is unavailable")?;
                        let key = russh::keys::decode_secret_key(
                            encoded.as_str(),
                            private_key_passphrase.as_ref().map(|value| value.as_str()),
                        )
                        .context("could not read the SSH private key; check the file and passphrase")?;
                        let hash_alg = if key.algorithm().is_rsa() {
                            session.best_supported_rsa_hash().await?.unwrap_or(Some(HashAlg::Sha512))
                        } else {
                            None
                        };
                        session.authenticate_publickey(
                            username.clone(),
                            PrivateKeyWithHashAlg::new(Arc::new(key), hash_alg),
                        ).await.map_err(anyhow::Error::from)
                    }.await
                }) => match result.context("SSH private-key authentication timed out")?? {
                    AuthResult::Success => false,
                    AuthResult::Failure { partial_success: true, .. } => true,
                    AuthResult::Failure { .. } => bail!("SSH server rejected the private key"),
                },
                _ = cancelled.changed() => bail!("SSH connection cancelled"),
            },
        };
        drop(private_key);
        drop(private_key_passphrase);
        if needs_keyboard_interactive {
            authenticate_keyboard_interactive(
                &mut session,
                &username,
                &mut commands,
                &state,
                &mut cancelled,
            )
            .await?;
        }

        let mut channel = tokio::select! {
            result = tokio::time::timeout(CONNECT_TIMEOUT, async {
                let mut channel = session.channel_open_session().await?;
                // A completed send does not mean that the server granted the
                // request. Match each response before sending the next request.
                for request in ["terminal", "shell"] {
                    if request == "terminal" {
                        channel.request_pty(
                            true, "xterm-256color", u32::from(columns), u32::from(rows), 0, 0, &[],
                        ).await?;
                    } else {
                        channel.request_shell(true).await?;
                    }
                    loop {
                        match channel.wait().await {
                            Some(ChannelMsg::Success) => break,
                            Some(ChannelMsg::Failure) => bail!("SSH server rejected the {request} request"),
                            Some(ChannelMsg::Data { data }) | Some(ChannelMsg::ExtendedData { data, .. }) => {
                                output.try_send(data.to_vec()).context("SSH startup output queue unavailable")?;
                            }
                            None | Some(ChannelMsg::Eof | ChannelMsg::Close |
                                ChannelMsg::ExitStatus { .. } | ChannelMsg::ExitSignal { .. }) => {
                                bail!("SSH channel closed during {request} startup");
                            }
                            _ => {}
                        }
                    }
                }
                Ok::<_, anyhow::Error>(channel)
            }) => result.context("SSH shell startup timed out")??,
            _ = cancelled.changed() => bail!("SSH connection cancelled"),
        };
        set_state(&state, TransportState::Running);
        let mut sftp_commands = None;

        loop {
            tokio::select! {
                command = commands.recv() => {
                    match command {
                        Some(Command::Input(bytes)) => channel.data_bytes(bytes).await?,
                        Some(Command::Resize(rows, columns)) => {
                            channel.window_change(u32::from(columns), u32::from(rows), 0, 0).await?;
                        }
                        Some(Command::BrowseRemote(path)) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::Browse(path))
                                    {
                                        let _ = remote_output.try_send(Err(format!("Remote file request was not queued: {error}")));
                                    }
                                }
                                Err(error) => { let _ = remote_output.try_send(Err(error.to_string())); }
                            }
                        }
                        Some(Command::CreateRemoteDirectory { parent, name }) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::CreateDirectory { parent, name })
                                    {
                                        let _ = remote_output.try_send(Err(format!("Remote file request was not queued: {error}")));
                                    }
                                }
                                Err(error) => { let _ = remote_output.try_send(Err(error.to_string())); }
                            }
                        }
                        Some(Command::RenameRemoteEntry { path, name, is_directory }) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::RenameEntry { path, name, is_directory })
                                    {
                                        let _ = remote_output.try_send(Err(format!("Remote file request was not queued: {error}")));
                                    }
                                }
                                Err(error) => { let _ = remote_output.try_send(Err(error.to_string())); }
                            }
                        }
                        Some(Command::DeleteRemoteEntry { path, is_directory }) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::DeleteEntry { path, is_directory })
                                    {
                                        let _ = remote_output.try_send(Err(format!("Remote file request was not queued: {error}")));
                                    }
                                }
                                Err(error) => { let _ = remote_output.try_send(Err(error.to_string())); }
                            }
                        }
                        Some(Command::UploadRemoteFile { parent, name, local_path, overwrite, cleanup_local, transfer_id }) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::UploadFile { parent, name, local_path, overwrite, cleanup_local, transfer_id: transfer_id.clone() })
                                    {
                                        emit_transfer_start_failure(&remote_output, transfer_id, format!("Remote file request was not queued: {error}"));
                                    }
                                }
                                Err(error) => { emit_transfer_start_failure(&remote_output, transfer_id, error); }
                            }
                        }
                        Some(Command::DownloadRemoteFile { remote_path, local_path, overwrite, transfer_id }) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::DownloadFile { remote_path, local_path, overwrite, transfer_id: transfer_id.clone() })
                                    {
                                        emit_transfer_start_failure(&remote_output, transfer_id, format!("Remote file request was not queued: {error}"));
                                    }
                                }
                                Err(error) => { emit_transfer_start_failure(&remote_output, transfer_id, error.to_string()); }
                            }
                        }
                        Some(Command::PreviewRemoteText(path)) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::PreviewText(path))
                                    {
                                        let _ = remote_output.try_send(Err(format!("Remote file request was not queued: {error}")));
                                    }
                                }
                                Err(error) => { let _ = remote_output.try_send(Err(error.to_string())); }
                            }
                        }
                        Some(Command::SaveRemoteTextPreview { path, text }) => {
                            match ensure_sftp_browser(
                                &session,
                                &mut sftp_commands,
                                remote_output.clone(),
                                remote_progress.clone(),
                            )
                            .await {
                                Ok(()) => {
                                    if let Some(sender) = &sftp_commands
                                        && let Err(error) = sender.try_send(SftpCommand::SaveTextPreview { path, text })
                                    {
                                        let _ = remote_output.try_send(Err(format!("Remote file request was not queued: {error}")));
                                    }
                                }
                                Err(error) => { let _ = remote_output.try_send(Err(error.to_string())); }
                            }
                        }
                        Some(Command::AuthenticationResponse(_)) => {}
                        Some(Command::Close) | None => {
                            let _ = channel.eof().await;
                            let _ = channel.close().await;
                            break;
                        }
                    }
                }
                _ = cancelled.changed() => {
                    let _ = channel.eof().await;
                    let _ = channel.close().await;
                    break;
                }
                message = channel.wait() => {
                    match message {
                        Some(ChannelMsg::Data { data }) | Some(ChannelMsg::ExtendedData { data, .. }) => {
                            if output.send(data.to_vec()).await.is_err() {
                                break;
                            }
                        }
                        Some(ChannelMsg::Eof) | Some(ChannelMsg::Close) | None => break,
                        _ => {}
                    }
                }
            }
        }

        let _ = session
            .disconnect(Disconnect::ByApplication, "Session closed", "en")
            .await;
        Ok(())
    }

    async fn ensure_sftp_browser(
        session: &client::Handle<VerifyPinnedHostKey>,
        sftp_commands: &mut Option<mpsc::Sender<SftpCommand>>,
        remote_output: mpsc::Sender<Result<RemoteDirectoryListing, String>>,
        remote_progress: mpsc::UnboundedSender<RemoteTransferProgress>,
    ) -> std::result::Result<(), String> {
        if sftp_commands.is_some() {
            return Ok(());
        }
        let sender = tokio::time::timeout(
            SFTP_START_TIMEOUT,
            start_sftp_browser(session, remote_output, remote_progress),
        )
        .await
        .map_err(|_| "SFTP startup timed out.".to_owned())?
        .map_err(|error| format!("SFTP could not start: {error}"))?;
        *sftp_commands = Some(sender);
        Ok(())
    }

    async fn start_sftp_browser(
        session: &client::Handle<VerifyPinnedHostKey>,
        remote_output: mpsc::Sender<Result<RemoteDirectoryListing, String>>,
        remote_progress: mpsc::UnboundedSender<RemoteTransferProgress>,
    ) -> Result<mpsc::Sender<SftpCommand>> {
        let mut channel = session
            .channel_open_session()
            .await
            .context("could not open an SSH channel for SFTP")?;
        channel
            .request_subsystem(true, "sftp")
            .await
            .context("could not request the SFTP subsystem")?;
        loop {
            match channel
                .wait()
                .await
                .context("SSH channel closed before SFTP startup")?
            {
                ChannelMsg::Success => break,
                ChannelMsg::Failure => bail!("SSH server rejected the SFTP subsystem"),
                ChannelMsg::Data { .. } | ChannelMsg::ExtendedData { .. } => {
                    bail!("SSH server sent unexpected data before SFTP startup")
                }
                ChannelMsg::Eof | ChannelMsg::Close => {
                    bail!("SFTP channel closed during startup")
                }
                _ => {}
            }
        }
        let sftp = SftpSession::new(channel.into_stream())
            .await
            .context("could not initialize the SFTP subsystem")?;
        let (command_tx, command_rx) = mpsc::channel(REMOTE_FILE_COMMAND_CAPACITY);
        tokio::spawn(run_sftp_browser(
            sftp,
            command_rx,
            remote_output,
            remote_progress,
        ));
        Ok(command_tx)
    }

    fn emit_transfer_start_failure(
        output: &mpsc::Sender<Result<RemoteDirectoryListing, String>>,
        transfer_id: Option<String>,
        error: String,
    ) {
        let result = transfer_id
            .map(|id| attach_transfer_completion(Err(error.clone()), id))
            .unwrap_or(Err(error));
        let _ = output.try_send(result);
    }

    fn attach_transfer_completion(
        result: Result<RemoteDirectoryListing, String>,
        id: String,
    ) -> Result<RemoteDirectoryListing, String> {
        match result {
            Ok(mut listing) => {
                listing.transfer_completion = Some(RemoteTransferCompletion {
                    id,
                    succeeded: true,
                    error: None,
                });
                Ok(listing)
            }
            Err(error) => Ok(RemoteDirectoryListing {
                path: String::new(),
                entries: Vec::new(),
                truncated: false,
                notice: None,
                completed_download: None,
                completed_text_preview: None,
                transfer_completion: Some(RemoteTransferCompletion {
                    id,
                    succeeded: false,
                    error: Some(error),
                }),
            }),
        }
    }

    async fn run_sftp_browser(
        sftp: SftpSession,
        mut commands: mpsc::Receiver<SftpCommand>,
        remote_output: mpsc::Sender<Result<RemoteDirectoryListing, String>>,
        remote_progress: mpsc::UnboundedSender<RemoteTransferProgress>,
    ) {
        while let Some(command) = commands.recv().await {
            let transfer_id = match &command {
                SftpCommand::UploadFile { transfer_id, .. }
                | SftpCommand::DownloadFile { transfer_id, .. } => transfer_id.clone(),
                _ => None,
            };
            let result = match command {
                SftpCommand::Browse(path) => list_remote_directory(&sftp, &path).await,
                SftpCommand::CreateDirectory { parent, name } => {
                    create_remote_directory(&sftp, &parent, &name).await
                }
                SftpCommand::RenameEntry {
                    path,
                    name,
                    is_directory,
                } => rename_remote_entry(&sftp, &path, &name, is_directory).await,
                SftpCommand::DeleteEntry { path, is_directory } => {
                    delete_remote_entry(&sftp, &path, is_directory).await
                }
                SftpCommand::UploadFile {
                    parent,
                    name,
                    local_path,
                    overwrite,
                    cleanup_local,
                    transfer_id: _,
                } => upload_remote_file(
                    &sftp,
                    &parent,
                    &name,
                    &local_path,
                    overwrite,
                    cleanup_local,
                    &remote_progress,
                )
                .await
                .map_err(transfer_resume_hint),
                SftpCommand::DownloadFile {
                    remote_path,
                    local_path,
                    overwrite,
                    transfer_id: _,
                } => download_remote_file(
                    &sftp,
                    &remote_path,
                    &local_path,
                    overwrite,
                    &remote_progress,
                )
                .await
                .map_err(transfer_resume_hint),
                SftpCommand::PreviewText(path) => preview_remote_text(&sftp, &path).await,
                SftpCommand::SaveTextPreview { path, text } => {
                    save_remote_text_preview(&sftp, &path, &text).await
                }
            };
            let result = if let Some(id) = transfer_id {
                attach_transfer_completion(result, id)
            } else {
                result
            };
            if remote_output.send(result).await.is_err() {
                break;
            }
        }
        let _ = sftp.close().await;
    }

    async fn list_remote_directory(
        sftp: &SftpSession,
        requested_path: &str,
    ) -> Result<RemoteDirectoryListing, String> {
        let path =
            crate::remote_files::validate_requested_path(requested_path).map_err(str::to_owned)?;
        let path = sftp
            .canonicalize(path)
            .await
            .map_err(|error| format!("Could not resolve remote directory: {error}"))?
            .to_string();
        if path.is_empty()
            || path.len() > crate::remote_files::MAX_REMOTE_PATH_BYTES
            || path.chars().any(char::is_control)
        {
            return Err("The server returned an invalid remote directory path.".to_owned());
        }
        let directory = sftp
            .read_dir(&path)
            .await
            .map_err(|error| format!("Could not read remote directory: {error}"))?;
        let mut entries = Vec::new();
        let mut truncated = false;
        for entry in directory.take(crate::remote_files::MAX_REMOTE_DIRECTORY_ENTRIES + 1) {
            if entries.len() == crate::remote_files::MAX_REMOTE_DIRECTORY_ENTRIES {
                truncated = true;
                break;
            }
            let name = entry.file_name().to_string();
            let file_type = entry.file_type();
            let metadata = entry.metadata();
            let Some(mut entry) = crate::remote_files::entry_from_wire(
                &path,
                &name,
                file_type.is_dir(),
                metadata.size,
            ) else {
                continue;
            };
            entry.detail = if file_type.is_dir() {
                "Folder".into()
            } else if file_type.is_symlink() {
                "Symbolic link · not followed".into()
            } else if file_type.is_file() {
                metadata
                    .size
                    .map(|size| format!("{size} bytes").into())
                    .unwrap_or_else(|| "File".into())
            } else {
                "Other item".into()
            };
            entries.push(entry);
        }
        entries.sort_by(|left, right| {
            right
                .is_directory
                .cmp(&left.is_directory)
                .then_with(|| {
                    left.name
                        .as_str()
                        .to_lowercase()
                        .cmp(&right.name.as_str().to_lowercase())
                })
                .then_with(|| left.name.as_str().cmp(right.name.as_str()))
        });
        Ok(RemoteDirectoryListing {
            path,
            entries,
            truncated,
            notice: None,
            completed_download: None,
            completed_text_preview: None,
            transfer_completion: None,
        })
    }

    async fn preview_remote_text(
        sftp: &SftpSession,
        remote_path: &str,
    ) -> Result<RemoteDirectoryListing, String> {
        let path =
            crate::remote_files::validate_deletable_path(remote_path).map_err(str::to_owned)?;
        let metadata = sftp
            .symlink_metadata(path)
            .await
            .map_err(|error| format!("Could not inspect the remote text file: {error}"))?;
        if !metadata.file_type().is_file() {
            return Err(
                "Only regular remote files can be previewed; symbolic links are not followed."
                    .to_owned(),
            );
        }
        if metadata
            .size
            .is_some_and(|size| size > crate::remote_files::MAX_REMOTE_TEXT_PREVIEW_BYTES as u64)
        {
            return Err("Remote text previews are limited to 1 MiB.".to_owned());
        }
        let remote = sftp
            .open(path)
            .await
            .map_err(|error| format!("Could not open the remote text file: {error}"))?;
        let mut bytes = Vec::new();
        remote
            .take((crate::remote_files::MAX_REMOTE_TEXT_PREVIEW_BYTES + 1) as u64)
            .read_to_end(&mut bytes)
            .await
            .map_err(|error| format!("Could not read the remote text file: {error}"))?;
        let text = crate::remote_files::decode_text_preview(&bytes).map_err(str::to_owned)?;
        let parent = crate::remote_files::parent_directory(path).to_owned();
        let mut listing = list_remote_directory(sftp, &parent).await?;
        listing.completed_text_preview = Some(RemoteTextPreview {
            path: path.to_owned(),
            text,
            saved: false,
        });
        Ok(listing)
    }

    async fn save_remote_text_preview(
        sftp: &SftpSession,
        remote_path: &str,
        text: &str,
    ) -> Result<RemoteDirectoryListing, String> {
        let path =
            crate::remote_files::validate_deletable_path(remote_path).map_err(str::to_owned)?;
        crate::remote_files::decode_text_preview(text.as_bytes()).map_err(str::to_owned)?;
        let metadata = sftp
            .symlink_metadata(path)
            .await
            .map_err(|error| format!("Could not inspect the remote text file: {error}"))?;
        if !metadata.file_type().is_file() {
            return Err(
                "Only regular remote files can be edited; symbolic links are not followed."
                    .to_owned(),
            );
        }
        let parent = crate::remote_files::parent_directory(path).to_owned();
        let temp_name = format!(".{}", next_transfer_suffix());
        let temp_path = crate::remote_files::entry_from_wire(&parent, &temp_name, false, None)
            .ok_or_else(|| "Could not create a safe temporary remote path.".to_owned())?
            .path
            .to_string();
        let transfer = async {
            let mut remote = sftp
                .open_with_flags(
                    temp_path.as_str(),
                    OpenFlags::CREATE | OpenFlags::WRITE | OpenFlags::EXCLUDE,
                )
                .await
                .map_err(|error| format!("Could not create a temporary remote file: {error}"))?;
            remote
                .write_all(text.as_bytes())
                .await
                .map_err(|error| format!("Could not write the remote text file: {error}"))?;
            remote
                .close()
                .await
                .map_err(|error| format!("Could not finish the remote text file: {error}"))?;
            Ok::<_, String>(())
        }
        .await;
        if let Err(error) = transfer {
            let _ = sftp.remove_file(temp_path.as_str()).await;
            return Err(error);
        }
        let current = sftp
            .symlink_metadata(path)
            .await
            .map_err(|error| format!("Could not recheck the remote text file: {error}"))?;
        if !current.file_type().is_file() {
            let _ = sftp.remove_file(temp_path.as_str()).await;
            return Err("The remote item changed type. Review it again before saving.".to_owned());
        }
        match sftp.posix_rename(temp_path.as_str(), path).await {
            Ok(true) => {}
            Ok(false) => {
                let _ = sftp.remove_file(temp_path.as_str()).await;
                return Err(
                    "The SSH server does not support safe replacement of this remote file."
                        .to_owned(),
                );
            }
            Err(error) => {
                let _ = sftp.remove_file(temp_path.as_str()).await;
                return Err(format!(
                    "Could not safely replace the remote text file: {error}"
                ));
            }
        }
        let mut listing = list_remote_directory(sftp, &parent).await?;
        listing.notice = Some("Remote text file saved.".to_owned());
        listing.completed_text_preview = Some(RemoteTextPreview {
            path: path.to_owned(),
            text: text.to_owned(),
            saved: true,
        });
        Ok(listing)
    }

    async fn create_remote_directory(
        sftp: &SftpSession,
        parent: &str,
        name: &str,
    ) -> Result<RemoteDirectoryListing, String> {
        let parent = crate::remote_files::validate_requested_path(parent).map_err(str::to_owned)?;
        let name = crate::remote_files::validate_new_directory_name(name).map_err(str::to_owned)?;
        let parent = sftp
            .canonicalize(parent)
            .await
            .map_err(|error| format!("Could not resolve remote parent directory: {error}"))?
            .to_string();
        let entry = crate::remote_files::entry_from_wire(&parent, name, true, None)
            .ok_or_else(|| "The new remote folder path is too long or invalid.".to_owned())?;
        sftp.create_dir(entry.path.as_str())
            .await
            .map_err(|error| format!("Could not create remote folder: {error}"))?;
        let mut listing = list_remote_directory(sftp, &parent).await?;
        listing.notice = Some("Remote folder created.".to_owned());
        Ok(listing)
    }

    async fn rename_remote_entry(
        sftp: &SftpSession,
        path: &str,
        name: &str,
        expected_directory: bool,
    ) -> Result<RemoteDirectoryListing, String> {
        let path = crate::remote_files::validate_renamable_path(path).map_err(str::to_owned)?;
        let name = crate::remote_files::validate_new_entry_name(name).map_err(str::to_owned)?;
        let metadata = sftp
            .symlink_metadata(path)
            .await
            .map_err(|error| format!("Could not recheck the reviewed remote entry: {error}"))?;
        let actual_directory = metadata.file_type().is_dir();
        if actual_directory != expected_directory {
            return Err(
                "The remote entry changed type. Review it again before renaming.".to_owned(),
            );
        }
        let parent = crate::remote_files::parent_directory(path);
        let parent = sftp
            .canonicalize(parent)
            .await
            .map_err(|error| format!("Could not resolve remote parent directory: {error}"))?
            .to_string();
        let destination =
            crate::remote_files::entry_from_wire(&parent, name, actual_directory, None)
                .ok_or_else(|| {
                    "The new remote file name or path is too long or invalid.".to_owned()
                })?;
        match sftp.symlink_metadata(destination.path.as_str()).await {
            Ok(_) => {
                return Err("A remote item already uses that name. Choose another name.".to_owned());
            }
            Err(russh_sftp::client::error::Error::Status(status))
                if status.status_code == russh_sftp::protocol::StatusCode::NoSuchFile => {}
            Err(error) => {
                return Err(format!("Could not check the new remote name: {error}"));
            }
        }
        sftp.rename(path, destination.path.as_str())
            .await
            .map_err(|error| format!("Could not rename the remote item: {error}"))?;
        let mut listing = list_remote_directory(sftp, &parent).await?;
        listing.notice = Some(if actual_directory {
            "Remote folder renamed.".to_owned()
        } else {
            "Remote file renamed.".to_owned()
        });
        Ok(listing)
    }

    async fn delete_remote_entry(
        sftp: &SftpSession,
        path: &str,
        expected_directory: bool,
    ) -> Result<RemoteDirectoryListing, String> {
        let path = crate::remote_files::validate_deletable_path(path).map_err(str::to_owned)?;
        let metadata = sftp
            .symlink_metadata(path)
            .await
            .map_err(|error| format!("Could not recheck the reviewed remote entry: {error}"))?;
        let actual_directory = metadata.file_type().is_dir();
        if actual_directory != expected_directory {
            return Err(
                "The remote entry changed type. Review it again before deleting.".to_owned(),
            );
        }
        if actual_directory {
            sftp.remove_dir(path)
                .await
                .map_err(|error| format!("Could not delete remote folder: {error}"))?;
        } else {
            sftp.remove_file(path)
                .await
                .map_err(|error| format!("Could not delete remote file: {error}"))?;
        }
        let parent = crate::remote_files::parent_directory(path).to_owned();
        let mut listing = list_remote_directory(sftp, &parent).await?;
        listing.notice = Some(if actual_directory {
            "Remote folder deleted.".to_owned()
        } else if metadata.file_type().is_symlink() {
            "Remote symbolic link deleted without following it.".to_owned()
        } else {
            "Remote file deleted.".to_owned()
        });
        Ok(listing)
    }

    fn next_transfer_suffix() -> String {
        use std::sync::atomic::{AtomicU64, Ordering};
        static SEQUENCE: AtomicU64 = AtomicU64::new(1);
        format!(
            "kwing-transfer-{}-{}",
            std::process::id(),
            SEQUENCE.fetch_add(1, Ordering::Relaxed)
        )
    }

    fn stable_transfer_stage_name(identity: &str) -> String {
        let digest = Sha256::digest(identity.as_bytes());
        let mut suffix = String::with_capacity(32);
        for byte in digest.iter().take(16) {
            use std::fmt::Write as _;
            let _ = write!(&mut suffix, "{byte:02x}");
        }
        format!(".kwing-transfer-{suffix}")
    }

    fn transfer_resume_hint(error: String) -> String {
        format!(
            "{error} If a partial stage exists, choose the same file and destination to verify and resume it."
        )
    }

    #[cfg(test)]
    mod transfer_resume_tests {
        use super::{compare_prefix, stable_transfer_stage_name};
        use std::sync::atomic::{AtomicU64, Ordering};

        #[test]
        fn stage_names_are_stable_bounded_and_do_not_expose_paths() {
            let first = stable_transfer_stage_name("/srv/builds/release.tar");
            assert_eq!(first, stable_transfer_stage_name("/srv/builds/release.tar"));
            assert_ne!(first, stable_transfer_stage_name("/srv/builds/debug.tar"));
            assert_eq!(first.len(), 48);
            assert!(!first.contains("release"));
            assert!(first.starts_with(".kwing-transfer-"));
        }

        #[tokio::test]
        async fn resume_prefix_must_match_every_saved_byte() {
            static SEQUENCE: AtomicU64 = AtomicU64::new(1);
            let folder = std::env::temp_dir().join(format!(
                "kwing-slint-resume-test-{}-{}",
                std::process::id(),
                SEQUENCE.fetch_add(1, Ordering::Relaxed)
            ));
            std::fs::create_dir(&folder).expect("create task-owned test folder");
            let remote_path = folder.join("remote-stage");
            let local_path = folder.join("local-source");
            std::fs::write(&remote_path, b"verified prefix").expect("write remote test data");
            std::fs::write(&local_path, b"verified prefix plus rest")
                .expect("write local test data");
            let mut remote = tokio::fs::File::open(&remote_path)
                .await
                .expect("open remote test stage");
            let mut local = tokio::fs::File::open(&local_path)
                .await
                .expect("open selected source");
            assert!(compare_prefix(&mut remote, &mut local, 15).await.is_ok());

            std::fs::write(&local_path, b"different prefix and rest")
                .expect("replace local test data");
            let mut remote = tokio::fs::File::open(&remote_path)
                .await
                .expect("reopen remote test stage");
            let mut local = tokio::fs::File::open(&local_path)
                .await
                .expect("reopen selected source");
            assert!(compare_prefix(&mut remote, &mut local, 15).await.is_err());
            std::fs::remove_dir_all(folder).expect("remove task-owned test folder");
        }
    }

    async fn compare_prefix<R, L>(remote: &mut R, local: &mut L, length: u64) -> Result<(), String>
    where
        R: tokio::io::AsyncRead + AsyncSeek + Unpin,
        L: tokio::io::AsyncRead + AsyncSeek + Unpin,
    {
        remote
            .seek(SeekFrom::Start(0))
            .await
            .map_err(|error| format!("Could not seek the remote staging file: {error}"))?;
        local
            .seek(SeekFrom::Start(0))
            .await
            .map_err(|error| format!("Could not seek the local transfer file: {error}"))?;
        let mut remote_bytes = [0_u8; 64 * 1024];
        let mut local_bytes = [0_u8; 64 * 1024];
        let mut compared = 0_u64;
        while compared < length {
            let count = (length - compared).min(remote_bytes.len() as u64) as usize;
            remote
                .read_exact(&mut remote_bytes[..count])
                .await
                .map_err(|error| format!("Could not verify the saved remote prefix: {error}"))?;
            local
                .read_exact(&mut local_bytes[..count])
                .await
                .map_err(|error| format!("Could not read the selected local file: {error}"))?;
            if remote_bytes[..count] != local_bytes[..count] {
                return Err(
                    "Saved partial bytes differ from the selected file. Nothing was published."
                        .to_owned(),
                );
            }
            compared += count as u64;
        }
        Ok(())
    }

    struct RemoveLocalFileOnDrop(Option<PathBuf>);

    impl Drop for RemoveLocalFileOnDrop {
        fn drop(&mut self) {
            let Some(path) = self.0.take() else { return };
            let parent = path
                .parent()
                .filter(|parent| {
                    parent
                        .file_name()
                        .and_then(|name| name.to_str())
                        .is_some_and(|name| name.starts_with("kwing-remote-upload-"))
                })
                .map(PathBuf::from);
            let _ = std::fs::remove_file(path);
            if let Some(parent) = parent {
                let _ = std::fs::remove_dir(parent);
            }
        }
    }

    async fn upload_remote_file(
        sftp: &SftpSession,
        parent: &str,
        name: &str,
        local_path: &PathBuf,
        overwrite: bool,
        cleanup_local: bool,
        remote_progress: &mpsc::UnboundedSender<RemoteTransferProgress>,
    ) -> Result<RemoteDirectoryListing, String> {
        let _cleanup = RemoveLocalFileOnDrop(cleanup_local.then(|| local_path.clone()));
        let parent = crate::remote_files::validate_requested_path(parent).map_err(str::to_owned)?;
        let name = crate::remote_files::validate_new_directory_name(name).map_err(str::to_owned)?;
        let parent = sftp
            .canonicalize(parent)
            .await
            .map_err(|error| format!("Could not resolve remote upload folder: {error}"))?
            .to_string();
        let target = crate::remote_files::entry_from_wire(&parent, name, false, None)
            .ok_or_else(|| "The remote upload path is too long or invalid.".to_owned())?
            .path
            .to_string();
        let local_metadata = tokio::fs::symlink_metadata(local_path)
            .await
            .map_err(|error| format!("Could not inspect the selected local file: {error}"))?;
        if !local_metadata.is_file() || local_metadata.file_type().is_symlink() {
            return Err("Select a regular local file to upload.".to_owned());
        }
        crate::remote_files::validate_transfer_size(local_metadata.len()).map_err(str::to_owned)?;
        let target_exists = sftp
            .try_exists(target.as_str())
            .await
            .map_err(|error| format!("Could not check the remote upload destination: {error}"))?;
        if target_exists && !overwrite {
            return Err(
                "A remote item with this name already exists. Review replacement first.".to_owned(),
            );
        }

        let temp_name = stable_transfer_stage_name(&target);
        let temp_path = crate::remote_files::entry_from_wire(&parent, &temp_name, false, None)
            .ok_or_else(|| "Could not create a safe temporary remote path.".to_owned())?
            .path
            .to_string();
        let stage_exists = sftp
            .try_exists(temp_path.as_str())
            .await
            .map_err(|error| format!("Could not inspect the saved upload stage: {error}"))?;
        let mut remote = if stage_exists {
            let stage_metadata = sftp
                .symlink_metadata(temp_path.as_str())
                .await
                .map_err(|error| format!("Could not inspect the saved upload stage: {error}"))?;
            if !stage_metadata.file_type().is_file() {
                return Err(
                    "The saved upload stage is not a regular file. It was left untouched."
                        .to_owned(),
                );
            }
            if stage_metadata.size.unwrap_or(u64::MAX) > local_metadata.len() {
                return Err(
                    "The saved upload stage is larger than the selected file. It was left untouched."
                        .to_owned(),
                );
            }
            sftp.open_with_flags(temp_path.as_str(), OpenFlags::READ | OpenFlags::WRITE)
                .await
                .map_err(|error| format!("Could not open the saved upload stage: {error}"))?
        } else {
            sftp.open_with_flags_and_attributes(
                temp_path.as_str(),
                OpenFlags::CREATE | OpenFlags::READ | OpenFlags::WRITE | OpenFlags::EXCLUDE,
                FileAttributes {
                    permissions: Some(0o600),
                    ..FileAttributes::default()
                },
            )
            .await
            .map_err(|error| format!("Could not create a temporary remote file: {error}"))?
        };
        let mut input = tokio::fs::File::open(local_path)
            .await
            .map_err(|error| format!("Could not open the selected local file: {error}"))?;
        let stage_size = remote
            .metadata()
            .await
            .map_err(|error| format!("Could not inspect the saved upload stage: {error}"))?
            .size
            .unwrap_or(0);
        compare_prefix(&mut remote, &mut input, stage_size).await?;
        remote
            .seek(SeekFrom::Start(stage_size))
            .await
            .map_err(|error| format!("Could not resume the remote upload stage: {error}"))?;
        input
            .seek(SeekFrom::Start(stage_size))
            .await
            .map_err(|error| format!("Could not resume the selected local file: {error}"))?;
        let mut total = stage_size;
        let mut reported = 0_u64;
        if stage_size > 0 {
            let _ = remote_progress.send(RemoteTransferProgress {
                direction: RemoteTransferDirection::Upload,
                transferred_bytes: stage_size,
                total_bytes: Some(local_metadata.len()),
            });
        }
        let mut buffer = [0_u8; 64 * 1024];
        loop {
            let count = input
                .read(&mut buffer)
                .await
                .map_err(|error| format!("Could not read the selected local file: {error}"))?;
            if count == 0 {
                break;
            }
            total += count as u64;
            if total > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES {
                return Err("Remote file transfers are limited to 64 MiB per file.".to_owned());
            }
            remote
                .write_all(&buffer[..count])
                .await
                .map_err(|error| format!("Could not write the temporary remote file: {error}"))?;
            if total == local_metadata.len() || total.saturating_sub(reported) >= 1024 * 1024 {
                let _ = remote_progress.send(RemoteTransferProgress {
                    direction: RemoteTransferDirection::Upload,
                    transferred_bytes: total,
                    total_bytes: Some(local_metadata.len()),
                });
                reported = total;
            }
        }
        if total != local_metadata.len() {
            return Err(
                "The selected local file changed during upload. The stage was retained.".to_owned(),
            );
        }
        remote
            .sync_all()
            .await
            .map_err(|error| format!("Could not sync the remote upload stage: {error}"))?;
        compare_prefix(&mut remote, &mut input, total).await?;
        remote
            .set_metadata(FileAttributes {
                permissions: Some(0o600),
                ..FileAttributes::default()
            })
            .await
            .map_err(|error| format!("Could not make the remote upload stage private: {error}"))?;
        if remote
            .metadata()
            .await
            .map_err(|error| format!("Could not verify the remote upload stage: {error}"))?
            .size
            != Some(total)
        {
            return Err(
                "The remote upload stage has an unexpected final size. It was retained.".to_owned(),
            );
        }
        remote
            .close()
            .await
            .map_err(|error| format!("Could not finish the remote file: {error}"))?;

        let target_exists = match sftp.try_exists(target.as_str()).await {
            Ok(exists) => exists,
            Err(error) => {
                return Err(format!(
                    "Could not recheck the remote upload destination: {error}. The verified stage was retained."
                ));
            }
        };
        if target_exists && !overwrite {
            return Err(
                "A remote item with this name appeared during upload. Review replacement first."
                    .to_owned(),
            );
        }
        if target_exists {
            match sftp.posix_rename(temp_path.as_str(), target.as_str()).await {
                Ok(true) => {}
                Ok(false) => {
                    return Err("The SSH server does not support safe replacement of an existing remote file.".to_owned());
                }
                Err(error) => {
                    return Err(format!(
                        "Could not replace the reviewed remote file: {error}. The verified stage was retained."
                    ));
                }
            }
        } else if let Err(error) = sftp.rename(temp_path.as_str(), target.as_str()).await {
            return Err(format!(
                "Could not place the uploaded remote file: {error}. The verified stage was retained."
            ));
        }

        let mut listing = list_remote_directory(sftp, &parent).await?;
        listing.notice = Some("Remote file uploaded.".to_owned());
        Ok(listing)
    }

    async fn download_remote_file(
        sftp: &SftpSession,
        remote_path: &str,
        local_path: &PathBuf,
        overwrite: bool,
        remote_progress: &mpsc::UnboundedSender<RemoteTransferProgress>,
    ) -> Result<RemoteDirectoryListing, String> {
        let remote_path =
            crate::remote_files::validate_deletable_path(remote_path).map_err(str::to_owned)?;
        let metadata = sftp
            .symlink_metadata(remote_path)
            .await
            .map_err(|error| format!("Could not recheck the remote download item: {error}"))?;
        if !metadata.file_type().is_file() {
            return Err(
                "Only regular remote files can be downloaded; symbolic links are not followed."
                    .to_owned(),
            );
        }
        if let Some(size) = metadata.size {
            crate::remote_files::validate_transfer_size(size).map_err(str::to_owned)?;
        }
        let target_metadata = match tokio::fs::symlink_metadata(local_path).await {
            Ok(metadata) => Some(metadata),
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => None,
            Err(error) => {
                return Err(format!(
                    "Could not inspect the local download destination: {error}"
                ));
            }
        };
        if target_metadata
            .as_ref()
            .is_some_and(|metadata| metadata.is_dir())
        {
            return Err("Choose a file path, not a folder, for the download.".to_owned());
        }
        if target_metadata.is_some() && !overwrite {
            return Err(
                "A local file with this name already exists. Review replacement first.".to_owned(),
            );
        }
        let local_name = local_path
            .file_name()
            .ok_or_else(|| "Choose a valid local file name for the download.".to_owned())?;
        let temp_path =
            local_path.with_file_name(stable_transfer_stage_name(&local_path.to_string_lossy()));
        let stage_metadata = match tokio::fs::symlink_metadata(&temp_path).await {
            Ok(metadata) => {
                if !metadata.is_file() || metadata.file_type().is_symlink() {
                    return Err(
                        "The saved local download stage is not a regular file. It was left untouched."
                            .to_owned(),
                    );
                }
                if metadata.len() > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES {
                    return Err("The saved local download stage has invalid metadata. It was left untouched.".to_owned());
                }
                Some(metadata)
            }
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => None,
            Err(error) => {
                return Err(format!(
                    "Could not inspect the saved local download stage: {error}"
                ));
            }
        };
        if stage_metadata
            .as_ref()
            .is_some_and(|stage| metadata.size.is_some_and(|size| stage.len() > size))
        {
            return Err(
                "The saved local download stage is larger than the remote file. It was left untouched."
                    .to_owned(),
            );
        }
        let mut remote = sftp
            .open(remote_path)
            .await
            .map_err(|error| format!("Could not open the remote file: {error}"))?;
        let mut output = match stage_metadata {
            Some(_) => tokio::fs::OpenOptions::new()
                .read(true)
                .write(true)
                .open(&temp_path)
                .await
                .map_err(|error| {
                    format!("Could not open the saved local download stage: {error}")
                })?,
            None => {
                let mut options = tokio::fs::OpenOptions::new();
                options.read(true).write(true).create_new(true);
                #[cfg(unix)]
                options.mode(0o600);
                options.open(&temp_path).await.map_err(|error| {
                    format!("Could not create a temporary local download file: {error}")
                })?
            }
        };
        let stage_size = output
            .metadata()
            .await
            .map_err(|error| format!("Could not inspect the local download stage: {error}"))?
            .len();
        compare_prefix(&mut remote, &mut output, stage_size).await?;
        remote
            .seek(SeekFrom::Start(stage_size))
            .await
            .map_err(|error| format!("Could not resume the remote download: {error}"))?;
        output
            .seek(SeekFrom::Start(stage_size))
            .await
            .map_err(|error| format!("Could not resume the local download stage: {error}"))?;
        let mut total = stage_size;
        let mut reported = 0_u64;
        if stage_size > 0 {
            let _ = remote_progress.send(RemoteTransferProgress {
                direction: RemoteTransferDirection::Download,
                transferred_bytes: stage_size,
                total_bytes: metadata.size,
            });
        }
        let mut buffer = [0_u8; 64 * 1024];
        loop {
            let count = remote
                .read(&mut buffer)
                .await
                .map_err(|error| format!("Could not read the remote file: {error}"))?;
            if count == 0 {
                break;
            }
            total += count as u64;
            if total > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES {
                return Err("Remote file transfers are limited to 64 MiB per file.".to_owned());
            }
            output
                .write_all(&buffer[..count])
                .await
                .map_err(|error| format!("Could not write the local download file: {error}"))?;
            if metadata.size.is_some_and(|size| total == size)
                || total.saturating_sub(reported) >= 1024 * 1024
            {
                let _ = remote_progress.send(RemoteTransferProgress {
                    direction: RemoteTransferDirection::Download,
                    transferred_bytes: total,
                    total_bytes: metadata.size,
                });
                reported = total;
            }
        }
        if metadata.size.is_some_and(|size| size != total) {
            return Err(
                "The remote file changed size during download. The partial stage was retained."
                    .to_owned(),
            );
        }
        remote
            .close()
            .await
            .map_err(|error| format!("Could not finish reading the remote file: {error}"))?;
        output.flush().await.map_err(|error| {
            format!("Could not finish writing the local download file: {error}")
        })?;
        output
            .sync_all()
            .await
            .map_err(|error| format!("Could not sync the local download file: {error}"))?;
        drop(output);
        let mut source_for_verify = sftp.open(remote_path).await.map_err(|error| {
            format!("Could not reopen the remote file for verification: {error}")
        })?;
        let mut stage_for_verify = tokio::fs::File::open(&temp_path).await.map_err(|error| {
            format!("Could not reopen the local stage for verification: {error}")
        })?;
        if stage_for_verify
            .metadata()
            .await
            .map_err(|error| {
                format!("Could not inspect the local stage for verification: {error}")
            })?
            .len()
            != total
        {
            return Err(
                "The local download stage has an unexpected final size. It was retained."
                    .to_owned(),
            );
        }
        compare_prefix(&mut source_for_verify, &mut stage_for_verify, total).await?;
        source_for_verify
            .seek(SeekFrom::Start(total))
            .await
            .map_err(|error| format!("Could not verify the remote file length: {error}"))?;
        if source_for_verify
            .read(&mut [0_u8; 1])
            .await
            .map_err(|error| format!("Could not verify the remote file length: {error}"))?
            != 0
        {
            return Err(
                "The remote source grew during download. The stage was retained.".to_owned(),
            );
        }
        let final_source_metadata = sftp
            .symlink_metadata(remote_path)
            .await
            .map_err(|error| format!("Could not recheck the remote download source: {error}"))?;
        if !final_source_metadata.file_type().is_file()
            || final_source_metadata.size.is_some_and(|size| size != total)
        {
            return Err(
                "The remote source changed during download. The verified stage was retained."
                    .to_owned(),
            );
        }

        let target_metadata = match tokio::fs::symlink_metadata(local_path).await {
            Ok(metadata) => Some(metadata),
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => None,
            Err(error) => {
                return Err(format!(
                    "Could not recheck the local download destination: {error}. The verified stage was retained."
                ));
            }
        };
        if target_metadata
            .as_ref()
            .is_some_and(|metadata| metadata.is_dir())
        {
            return Err(
                "The local download destination became a folder. The verified stage was retained."
                    .to_owned(),
            );
        }
        if target_metadata.is_some() && overwrite {
            let backup_path =
                local_path.with_file_name(format!(".{}.backup", next_transfer_suffix()));
            tokio::fs::rename(local_path, &backup_path)
                .await
                .map_err(|error| {
                    format!("Could not move the reviewed local destination aside: {error}. The verified stage was retained.")
                })?;
            if let Err(error) = tokio::fs::rename(&temp_path, local_path).await {
                let _ = tokio::fs::rename(&backup_path, local_path).await;
                return Err(format!(
                    "Could not install the downloaded file: {error}. The verified stage was retained."
                ));
            }
            tokio::fs::remove_file(backup_path)
                .await
                .map_err(|error| format!("The download completed, but the previous local file could not be removed: {error}"))?;
        } else {
            tokio::fs::hard_link(&temp_path, local_path)
                .await
                .map_err(|error| {
                    format!(
                        "Could not install the download without replacing a local file: {error}. The verified stage was retained."
                    )
                })?;
            tokio::fs::remove_file(&temp_path).await.map_err(|error| {
                format!(
                    "The download completed, but its temporary file could not be removed: {error}"
                )
            })?;
        }

        let parent = crate::remote_files::parent_directory(remote_path);
        let mut listing = list_remote_directory(sftp, parent).await?;
        listing.notice = Some(format!(
            "Downloaded {} locally.",
            local_name.to_string_lossy()
        ));
        listing.completed_download = Some(local_path.clone());
        Ok(listing)
    }

    #[cfg(unix)]
    async fn connect_ssh_agent() -> Result<AgentClient<tokio::net::UnixStream>> {
        AgentClient::connect_env()
            .await
            .context("Could not connect to the SSH agent. Check SSH_AUTH_SOCK and retry.")
    }

    #[cfg(windows)]
    async fn connect_ssh_agent()
    -> Result<AgentClient<tokio::net::windows::named_pipe::NamedPipeClient>> {
        AgentClient::connect_named_pipe(r"\\.\pipe\openssh-ssh-agent")
            .await
            .context("Could not connect to the Windows OpenSSH agent service.")
    }

    async fn authenticate_with_agent<H, S>(
        session: &mut client::Handle<H>,
        username: &str,
        agent: &mut AgentClient<S>,
    ) -> Result<AgentAuthOutcome>
    where
        H: Handler,
        S: russh::keys::agent::client::AgentStream + Send + Unpin,
    {
        let identities = agent
            .request_identities()
            .await
            .context("Could not list identities from the SSH agent")?;
        if identities.is_empty() {
            bail!("The SSH agent has no identities loaded.");
        }

        let mut last_error = None;
        for identity in identities {
            let result = match identity {
                AgentIdentity::PublicKey { key, .. } => {
                    session
                        .authenticate_publickey_with(username, key, None, agent)
                        .await
                }
                AgentIdentity::Certificate { certificate, .. } => {
                    session
                        .authenticate_certificate_with(username, certificate, None, agent)
                        .await
                }
            };
            let result = match result {
                Ok(result) => result,
                Err(error) => {
                    last_error = Some(error.to_string());
                    continue;
                }
            };
            match result {
                AuthResult::Success => return Ok(AgentAuthOutcome::Authenticated),
                AuthResult::Failure {
                    partial_success: true,
                    ..
                } => return Ok(AgentAuthOutcome::AdditionalStep),
                AuthResult::Failure { .. } => {}
            }
        }

        if let Some(error) = last_error {
            bail!("SSH agent signing failed for all identities: {error}");
        }
        Ok(AgentAuthOutcome::Rejected)
    }

    async fn authenticate_keyboard_interactive<H>(
        session: &mut client::Handle<H>,
        username: &str,
        commands: &mut mpsc::Receiver<Command>,
        state: &Mutex<TransportState>,
        cancelled: &mut watch::Receiver<bool>,
    ) -> Result<()>
    where
        H: Handler,
    {
        let mut round = 0;
        let mut response = tokio::select! {
            result = tokio::time::timeout(
                AUTH_TIMEOUT,
                session.authenticate_keyboard_interactive_start(username, None),
            ) => result.context("SSH keyboard-interactive authentication timed out")??,
            _ = cancelled.changed() => bail!("SSH connection cancelled"),
        };

        loop {
            match response {
                KeyboardInteractiveAuthResponse::Success => return Ok(()),
                KeyboardInteractiveAuthResponse::Failure {
                    remaining_methods,
                    partial_success: true,
                } => {
                    if round >= MAX_AUTH_ROUNDS
                        || !remaining_methods.contains(&russh::MethodKind::KeyboardInteractive)
                    {
                        bail!(
                            "SSH accepted one authentication factor but requires another unsupported factor."
                        );
                    }
                    round += 1;
                    response = tokio::select! {
                        result = tokio::time::timeout(
                            AUTH_TIMEOUT,
                            session.authenticate_keyboard_interactive_start(username, None),
                        ) => result.context("SSH keyboard-interactive authentication timed out")??,
                        _ = cancelled.changed() => bail!("SSH connection cancelled"),
                    };
                }
                KeyboardInteractiveAuthResponse::Failure { .. } => {
                    bail!("SSH keyboard-interactive authentication was rejected.")
                }
                KeyboardInteractiveAuthResponse::InfoRequest {
                    name,
                    instructions,
                    prompts,
                } => {
                    round += 1;
                    if round > MAX_AUTH_ROUNDS {
                        bail!("SSH requested too many authentication rounds.");
                    }
                    if prompts.len() > MAX_AUTH_PROMPTS {
                        bail!("SSH requested too many authentication responses at once.");
                    }

                    let safe_name = display_text(&name, 256);
                    let safe_instructions = display_text(&instructions, 2048);
                    let mut responses = Vec::with_capacity(prompts.len());
                    for (index, prompt) in prompts.into_iter().enumerate() {
                        let safe_prompt = display_text(&prompt.prompt, 512);
                        set_state(
                            state,
                            TransportState::AwaitingAuthentication(AuthenticationPrompt {
                                name: safe_name.clone(),
                                instructions: safe_instructions.clone(),
                                prompt: if safe_prompt.is_empty() {
                                    format!("Response {}", index + 1)
                                } else {
                                    safe_prompt
                                },
                                echo: prompt.echo,
                                round,
                                index: index as u16,
                            }),
                        );
                        let answer = tokio::select! {
                            result = tokio::time::timeout(AUTH_INTERACTION_TIMEOUT, async {
                                loop {
                                    match commands.recv().await {
                                        Some(Command::AuthenticationResponse(response)) => return Ok(response),
                                        Some(Command::Close) | None => bail!("SSH connection cancelled"),
                                        Some(
                                            Command::Input(_)
                                            | Command::Resize(_, _)
                                            | Command::BrowseRemote(_)
                                            | Command::CreateRemoteDirectory { .. }
                                            | Command::RenameRemoteEntry { .. }
                                            | Command::DeleteRemoteEntry { .. }
                                            | Command::UploadRemoteFile { .. }
                                            | Command::DownloadRemoteFile { .. }
                                            | Command::PreviewRemoteText(_)
                                            | Command::SaveRemoteTextPreview { .. },
                                        ) => {}
                                    }
                                }
                            }) => result.context("SSH authentication response timed out")??,
                            _ = cancelled.changed() => bail!("SSH connection cancelled"),
                        };
                        responses.push(answer);
                    }

                    response = tokio::select! {
                        result = tokio::time::timeout(
                            AUTH_TIMEOUT,
                            session.authenticate_keyboard_interactive_respond(responses),
                        ) => result.context("SSH keyboard-interactive authentication timed out")??,
                        _ = cancelled.changed() => bail!("SSH connection cancelled"),
                    };
                }
            }
        }
    }

    fn display_text(value: &str, max_chars: usize) -> String {
        value
            .chars()
            .filter(|character| !character.is_control() || matches!(character, '\n' | '\t'))
            .take(max_chars)
            .collect()
    }

    fn valid_auth_response(response: &str) -> bool {
        response.len() <= MAX_AUTH_RESPONSE_BYTES && !response.contains('\0')
    }

    #[cfg(test)]
    mod authentication_tests {
        use super::{display_text, valid_auth_response};

        #[test]
        fn server_prompt_text_cannot_inject_terminal_controls() {
            assert_eq!(
                display_text("Password:\u{1b}[2J\nCode:\t", 64),
                "Password:[2J\nCode:\t"
            );
            assert_eq!(display_text("abcdef", 3), "abc");
        }

        #[test]
        fn authentication_responses_are_bounded_and_reject_nul() {
            assert!(valid_auth_response("1234"));
            assert!(valid_auth_response(&"x".repeat(4096)));
            assert!(!valid_auth_response(&"x".repeat(4097)));
            assert!(!valid_auth_response("one\0two"));
        }
    }

    fn set_state(state: &Mutex<TransportState>, value: TransportState) {
        if let Ok(mut current) = state.lock() {
            *current = value;
        }
    }

    fn get_state(state: &Mutex<TransportState>) -> TransportState {
        state
            .lock()
            .map(|value| value.clone())
            .unwrap_or_else(|_| TransportState::Failed("SSH state became unavailable".to_owned()))
    }
}

#[cfg(not(target_arch = "wasm32"))]
use self::ssh::SshSessionTransport;

#[cfg(not(target_arch = "wasm32"))]
pub fn spawn_ssh_session(
    host: String,
    port: u16,
    username: String,
    expected_fingerprint: String,
    password: String,
    authentication: AuthenticationMethod,
    private_key: Option<zeroize::Zeroizing<String>>,
    private_key_passphrase: Option<zeroize::Zeroizing<String>>,
    private_session: bool,
    rows: u16,
    columns: u16,
) -> Result<Box<dyn SessionTransport>> {
    Ok(Box::new(SshSessionTransport::spawn(
        host,
        port,
        username,
        expected_fingerprint,
        password,
        authentication,
        private_key,
        private_key_passphrase,
        private_session,
        rows,
        columns,
    )?))
}
