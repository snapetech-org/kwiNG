// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
use anyhow::Result;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum TransportState {
    Connecting,
    Running,
    Closed,
    Failed(String),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AuthenticationMethod {
    Password,
    Agent,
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

#[cfg(not(target_arch = "wasm32"))]
mod ssh {
    use super::{AuthenticationMethod, SessionTransport, TransportState};
    use anyhow::{Context, Result, bail};
    use russh::client::{self, AuthResult, Handler};
    use russh::keys::agent::{AgentIdentity, client::AgentClient};
    use russh::keys::{PublicKeyOrCertificate, ssh_key::HashAlg};
    use russh::{ChannelMsg, Disconnect};
    use std::sync::{Arc, Mutex};
    use std::time::Duration;
    use tokio::sync::{mpsc, watch};

    const CONNECT_TIMEOUT: Duration = Duration::from_secs(20);
    const AUTH_TIMEOUT: Duration = Duration::from_secs(30);
    const INPUT_QUEUE_CAPACITY: usize = 128;
    const OUTPUT_QUEUE_CAPACITY: usize = 256;

    enum Command {
        Input(Vec<u8>),
        Resize(u16, u16),
        Close,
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
        state: Arc<Mutex<TransportState>>,
        cancelled: watch::Sender<bool>,
        closed: bool,
    }

    impl SshSessionTransport {
        pub(super) fn spawn(
            host: String,
            port: u16,
            username: String,
            expected_fingerprint: String,
            password: String,
            authentication: AuthenticationMethod,
            rows: u16,
            columns: u16,
        ) -> Result<Self> {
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
            if authentication == AuthenticationMethod::Password
                && (password.is_empty() || password.len() > 4096 || password.contains('\0'))
            {
                bail!("enter a valid SSH password");
            }
            if rows == 0 || columns == 0 {
                bail!("terminal size must be nonzero");
            }

            let (command_tx, command_rx) = mpsc::channel(INPUT_QUEUE_CAPACITY);
            let (output_tx, output_rx) = mpsc::channel(OUTPUT_QUEUE_CAPACITY);
            let (cancel_tx, cancel_rx) = watch::channel(false);
            let state = Arc::new(Mutex::new(TransportState::Connecting));
            let worker_state = Arc::clone(&state);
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
                            rows,
                            columns,
                            command_rx,
                            output_tx,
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
                state,
                cancelled: cancel_tx,
                closed: false,
            })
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
        rows: u16,
        columns: u16,
        mut commands: mpsc::Receiver<Command>,
        output: mpsc::Sender<Vec<u8>>,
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

        if authentication == AuthenticationMethod::Agent {
            tokio::select! {
                result = tokio::time::timeout(AUTH_TIMEOUT, async {
                    let mut agent = connect_ssh_agent().await?;
                    authenticate_with_agent(&mut session, &username, &mut agent).await
                }) => result.context("SSH agent authentication timed out")??,
                _ = cancelled.changed() => bail!("SSH connection cancelled"),
            }
        } else {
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

        loop {
            tokio::select! {
                command = commands.recv() => {
                    match command {
                        Some(Command::Input(bytes)) => channel.data_bytes(bytes).await?,
                        Some(Command::Resize(rows, columns)) => {
                            channel.window_change(u32::from(columns), u32::from(rows), 0, 0).await?;
                        }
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
    ) -> Result<()>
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
                AuthResult::Success => return Ok(()),
                AuthResult::Failure {
                    partial_success: true,
                    ..
                } => bail!(
                    "The server accepted the SSH agent key but requires another authentication step."
                ),
                AuthResult::Failure { .. } => {}
            }
        }

        if let Some(error) = last_error {
            bail!("SSH agent signing failed for all identities: {error}");
        }
        bail!("The SSH server rejected all identities from the SSH agent.");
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
        rows,
        columns,
    )?))
}
