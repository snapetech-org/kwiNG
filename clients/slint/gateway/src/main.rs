// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
use axum::extract::ws::{Message, WebSocket, WebSocketUpgrade};
use axum::extract::{Query, State};
use axum::http::header::{AUTHORIZATION, CACHE_CONTROL, ORIGIN};
use axum::http::{HeaderMap, HeaderValue, Method, StatusCode};
use axum::response::{IntoResponse, Response};
use axum::routing::{get, post};
use axum::{Json, Router};
use base64::Engine;
use base64::engine::general_purpose::STANDARD as BASE64;
use kwing_slint_client::session::{
    AuthenticationMethod, AuthenticationPrompt, RemoteDirectoryListing, RemoteTransferDirection,
    RemoteTransferProgress, SessionTransport, TransportState, spawn_ssh_session,
};
use serde::{Deserialize, Serialize};
use std::collections::{HashMap, HashSet};
use std::env;
use std::fs::{self, File, OpenOptions};
use std::io::{Read, Write};
use std::net::SocketAddr;
use std::path::{Path, PathBuf};
use std::sync::Arc;
use std::time::{Duration, Instant};
use tokio::sync::{Mutex, OwnedSemaphorePermit, Semaphore};
use tower_http::cors::{AllowOrigin, CorsLayer};
use tracing::{info, warn};
use zeroize::Zeroizing;

const MAX_TICKETS: usize = 128;
const MAX_ACTIVE_SESSIONS: usize = 8;
const TICKET_LIFETIME: Duration = Duration::from_secs(45);
const MAX_OUTPUT_PER_TICK: usize = 256 * 1024;
const MAX_REMOTE_TRANSFER_BYTES: u64 = 64 * 1024 * 1024;
const MAX_REMOTE_TRANSFER_CHUNK_BYTES: usize = 32 * 1024;
const MAX_REMOTE_CONTROL_BATCH_BYTES: usize = 48 * 1024;

#[derive(Clone)]
struct GatewayState {
    token: Arc<Zeroizing<String>>,
    origins: Arc<HashSet<String>>,
    targets: Arc<HashSet<String>>,
    tickets: Arc<Mutex<HashMap<String, Instant>>>,
    active: Arc<Semaphore>,
}

#[derive(Deserialize, Serialize)]
struct TicketResponse {
    ticket: String,
}

#[derive(Deserialize)]
struct TicketQuery {
    ticket: String,
}

#[derive(Deserialize)]
struct ConnectRequest {
    host: String,
    port: u16,
    username: String,
    expected_fingerprint: String,
    password: String,
    #[serde(default)]
    authentication: Option<String>,
    rows: u16,
    columns: u16,
    #[serde(default)]
    protocol_version: u16,
}

#[derive(Deserialize)]
struct ControlRequest {
    #[serde(rename = "type")]
    kind: String,
    rows: Option<u16>,
    columns: Option<u16>,
    response: Option<String>,
    id: Option<u64>,
    path: Option<String>,
    parent: Option<String>,
    name: Option<String>,
    is_directory: Option<bool>,
    overwrite: Option<bool>,
    data: Option<String>,
    text: Option<String>,
}

#[derive(Serialize)]
struct StatusMessage<'a> {
    #[serde(rename = "type")]
    kind: &'static str,
    state: &'a str,
    message: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    name: Option<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    instructions: Option<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    prompt: Option<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    echo: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")]
    remote_files: Option<bool>,
}

#[derive(Serialize)]
struct RemoteFileEntryMessage<'a> {
    name: &'a str,
    path: &'a str,
    is_directory: bool,
    size_bytes: i32,
    detail: &'a str,
}

struct PendingRemoteRequest {
    id: u64,
    kind: PendingRemoteKind,
    temporary: Option<GatewayTempFile>,
}

enum PendingRemoteKind {
    Listing,
    Upload,
    Download { name: String },
    TextPreview,
    TextSave,
}

struct ActiveUpload {
    id: u64,
    parent: String,
    name: String,
    overwrite: bool,
    temporary: GatewayTempFile,
    file: File,
    total: u64,
}

struct GatewayTempFile {
    directory: PathBuf,
    path: PathBuf,
}

impl GatewayTempFile {
    fn create(
        prefix: &str,
        filename: &str,
        create_file: bool,
    ) -> std::io::Result<(Self, Option<File>)> {
        let directory = std::env::temp_dir().join(format!(
            "kwing-gateway-{prefix}-{}",
            uuid::Uuid::new_v4().simple()
        ));
        fs::create_dir(&directory)?;
        let result = (|| {
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                fs::set_permissions(&directory, fs::Permissions::from_mode(0o700))?;
            }
            let path = directory.join(filename);
            let file = if create_file {
                let mut options = OpenOptions::new();
                options.write(true).create_new(true);
                #[cfg(unix)]
                {
                    use std::os::unix::fs::OpenOptionsExt;
                    options.mode(0o600);
                }
                Some(options.open(&path)?)
            } else {
                None
            };
            Ok((
                Self {
                    directory: directory.clone(),
                    path,
                },
                file,
            ))
        })();
        if result.is_err() {
            let _ = fs::remove_dir_all(&directory);
        }
        result
    }
}

impl Drop for GatewayTempFile {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.path);
        let _ = fs::remove_dir(&self.directory);
    }
}

#[tokio::main]
async fn main() -> anyhow::Result<()> {
    tracing_subscriber::fmt()
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env()
                .unwrap_or_else(|_| tracing_subscriber::EnvFilter::new("info")),
        )
        .init();

    let token = env::var("KWING_GATEWAY_TOKEN")
        .map_err(|_| anyhow::anyhow!("KWING_GATEWAY_TOKEN must be set"))?;
    if token.len() < 32 {
        anyhow::bail!("KWING_GATEWAY_TOKEN must contain at least 32 characters");
    }
    let origins: HashSet<String> = env::var("KWING_GATEWAY_ORIGINS")
        .map_err(|_| anyhow::anyhow!("KWING_GATEWAY_ORIGINS must list trusted browser origins"))?
        .split(',')
        .map(str::trim)
        .filter(|value| !value.is_empty())
        .map(str::to_owned)
        .collect();
    if origins.is_empty() || origins.iter().any(|origin| origin == "*") {
        anyhow::bail!("KWING_GATEWAY_ORIGINS must contain explicit origins and cannot use '*'");
    }
    let targets: HashSet<String> = env::var("KWING_GATEWAY_TARGETS")
        .map_err(|_| {
            anyhow::anyhow!("KWING_GATEWAY_TARGETS must list allowed SSH host:port targets")
        })?
        .split(',')
        .map(str::trim)
        .filter(|value| !value.is_empty())
        .map(|value| value.to_ascii_lowercase())
        .collect();
    if targets.is_empty() {
        anyhow::bail!("KWING_GATEWAY_TARGETS must list at least one SSH host:port target");
    }

    let bind_address: SocketAddr = env::var("KWING_GATEWAY_LISTEN")
        .unwrap_or_else(|_| "127.0.0.1:8787".to_owned())
        .parse()
        .map_err(|error| anyhow::anyhow!("invalid KWING_GATEWAY_LISTEN address: {error}"))?;
    let allowed_origins: Vec<HeaderValue> = origins
        .iter()
        .map(|origin| {
            HeaderValue::from_str(origin)
                .map_err(|error| anyhow::anyhow!("invalid gateway origin {origin}: {error}"))
        })
        .collect::<anyhow::Result<_>>()?;

    let state = GatewayState {
        token: Arc::new(Zeroizing::new(token)),
        origins: Arc::new(origins),
        targets: Arc::new(targets),
        tickets: Arc::new(Mutex::new(HashMap::new())),
        active: Arc::new(Semaphore::new(MAX_ACTIVE_SESSIONS)),
    };
    let app = build_app(state, allowed_origins);

    info!(%bind_address, "starting kwiNG secure WebSocket gateway");
    let listener = tokio::net::TcpListener::bind(bind_address).await?;
    axum::serve(listener, app).await?;
    Ok(())
}

fn build_app(state: GatewayState, allowed_origins: Vec<HeaderValue>) -> Router {
    let cors = CorsLayer::new()
        .allow_origin(AllowOrigin::list(allowed_origins))
        .allow_methods([Method::POST])
        .allow_headers([AUTHORIZATION]);
    Router::new()
        .route("/health", get(health))
        .route("/api/ticket", post(issue_ticket))
        .route("/ws", get(upgrade_socket))
        .layer(cors)
        .with_state(state)
}

async fn health() -> &'static str {
    "ok"
}

async fn issue_ticket(
    State(state): State<GatewayState>,
    headers: HeaderMap,
) -> Result<Response, StatusCode> {
    if !origin_is_allowed(&headers, &state.origins) {
        return Err(StatusCode::FORBIDDEN);
    }
    let Some(authorization) = headers
        .get(AUTHORIZATION)
        .and_then(|value| value.to_str().ok())
    else {
        return Err(StatusCode::UNAUTHORIZED);
    };
    let Some(provided_token) = authorization.strip_prefix("Bearer ") else {
        return Err(StatusCode::UNAUTHORIZED);
    };
    if !constant_time_equal(provided_token.as_bytes(), state.token.as_bytes()) {
        return Err(StatusCode::UNAUTHORIZED);
    }

    let ticket = uuid::Uuid::new_v4().simple().to_string();
    let mut tickets = state.tickets.lock().await;
    let now = Instant::now();
    tickets.retain(|_, expires| *expires > now);
    if tickets.len() >= MAX_TICKETS {
        return Err(StatusCode::TOO_MANY_REQUESTS);
    }
    tickets.insert(ticket.clone(), now + TICKET_LIFETIME);
    Ok((
        [(CACHE_CONTROL, "no-store")],
        Json(TicketResponse { ticket }),
    )
        .into_response())
}

async fn upgrade_socket(
    State(state): State<GatewayState>,
    Query(query): Query<TicketQuery>,
    headers: HeaderMap,
    websocket: WebSocketUpgrade,
) -> Response {
    if !origin_is_allowed(&headers, &state.origins) {
        return StatusCode::FORBIDDEN.into_response();
    }
    let valid_ticket = {
        let mut tickets = state.tickets.lock().await;
        tickets
            .remove(&query.ticket)
            .is_some_and(|expires| expires > Instant::now())
    };
    if !valid_ticket {
        return StatusCode::UNAUTHORIZED.into_response();
    }
    let permit = match Arc::clone(&state.active).try_acquire_owned() {
        Ok(permit) => permit,
        Err(_) => return StatusCode::SERVICE_UNAVAILABLE.into_response(),
    };
    websocket
        .max_message_size(64 * 1024)
        .max_frame_size(64 * 1024)
        .on_upgrade(move |socket| handle_socket(socket, state, permit))
}

async fn handle_socket(mut socket: WebSocket, state: GatewayState, _permit: OwnedSemaphorePermit) {
    let connect_message = tokio::time::timeout(Duration::from_secs(15), socket.recv()).await;
    let request = match connect_message {
        Ok(Some(Ok(Message::Text(text)))) => serde_json::from_str::<ConnectRequest>(text.as_str()),
        _ => {
            let _ = send_status(&mut socket, "failed", "expected an SSH connection request").await;
            return;
        }
    };
    let request = match request {
        Ok(request) => request,
        Err(_) => {
            let _ = send_status(&mut socket, "failed", "invalid SSH connection request").await;
            return;
        }
    };
    let remote_files_supported = request.protocol_version >= 2;
    if !state.targets.contains(&format!(
        "{}:{}",
        request.host.to_ascii_lowercase(),
        request.port
    )) {
        let _ = send_status(
            &mut socket,
            "failed",
            "SSH target is not allowed by this gateway",
        )
        .await;
        return;
    }

    let authentication = match request.authentication.as_deref() {
        None => AuthenticationMethod::PasswordOnly,
        Some("password") => AuthenticationMethod::Password,
        Some("keyboard-interactive") => AuthenticationMethod::KeyboardInteractive,
        Some(_) => {
            let _ = send_status(
                &mut socket,
                "failed",
                "unsupported SSH authentication method",
            )
            .await;
            return;
        }
    };
    if authentication == AuthenticationMethod::KeyboardInteractive && !request.password.is_empty() {
        let _ = send_status(
            &mut socket,
            "failed",
            "keyboard-interactive requests cannot include a password",
        )
        .await;
        return;
    }

    let mut transport: Box<dyn SessionTransport> = match spawn_ssh_session(
        request.host,
        request.port,
        request.username,
        request.expected_fingerprint,
        request.password,
        authentication,
        None,
        None,
        true,
        request.rows.clamp(1, 100),
        request.columns.clamp(2, 240),
    ) {
        Ok(transport) => transport,
        Err(error) => {
            warn!(error = %error, "rejected SSH connection request");
            let _ = send_status(&mut socket, "failed", "SSH connection request was invalid").await;
            return;
        }
    };
    let _ = send_status(
        &mut socket,
        "connecting",
        "verifying SSH host key and authenticating",
    )
    .await;
    let mut interval = tokio::time::interval(Duration::from_millis(20));
    let mut previous_state = TransportState::Connecting;
    let mut pending_remote: Option<PendingRemoteRequest> = None;
    let mut active_upload: Option<ActiveUpload> = None;

    'session: loop {
        tokio::select! {
            incoming = socket.recv() => {
                match incoming {
                    Some(Ok(Message::Binary(bytes))) => {
                        if let Err(error) = transport.write_input(&bytes) {
                            warn!(error = %error, "SSH input queue rejected data");
                            let _ = send_status(&mut socket, "failed", "SSH input queue is unavailable").await;
                            break 'session;
                        }
                    }
                    Some(Ok(Message::Text(text))) => {
                        match serde_json::from_str::<ControlRequest>(text.as_str()) {
                            Ok(control) if control.kind == "resize" => {
                                let rows = control.rows.unwrap_or(28).clamp(1, 100);
                                let columns = control.columns.unwrap_or(96).clamp(2, 240);
                                if let Err(error) = transport.resize(rows, columns) {
                                    warn!(error = %error, "SSH resize queue rejected request");
                                }
                            }
                            Ok(control) if control.kind == "close" => break 'session,
                            Ok(control) if control.kind == "auth-response" => {
                                let Some(response) = control.response else {
                                    let _ = send_status(&mut socket, "failed", "SSH authentication response is missing").await;
                                    break 'session;
                                };
                                if transport.respond_to_authentication(response).is_err() {
                                    let _ = send_status(&mut socket, "failed", "SSH authentication response was rejected").await;
                                    break 'session;
                                }
                            }
                            Ok(control) if control.kind.starts_with("remote-") => {
                                if !remote_files_supported {
                                    if send_remote_error(&mut socket, control.id.unwrap_or(0), "This gateway connection does not support remote files.").await.is_err() {
                                        break 'session;
                                    }
                                } else if handle_remote_control(
                                    &mut socket,
                                    transport.as_mut(),
                                    control,
                                    &mut pending_remote,
                                    &mut active_upload,
                                ).await.is_err() {
                                    break 'session;
                                }
                            }
                            _ => {
                                let _ = send_status(&mut socket, "failed", "unsupported gateway control message").await;
                                break 'session;
                            }
                        }
                    }
                    Some(Ok(Message::Close(_))) | None | Some(Err(_)) => break 'session,
                    Some(Ok(Message::Ping(_))) | Some(Ok(Message::Pong(_))) => {}
                }
            }
            _ = interval.tick() => {
                let current_state = transport.state();
                if current_state != previous_state {
                    match &current_state {
                        TransportState::Running => {
                            if send_status(&mut socket, "running", "SSH host key matched and authentication succeeded").await.is_err() {
                                break 'session;
                            }
                            if send_capabilities(&mut socket, remote_files_supported).await.is_err() {
                                break 'session;
                            }
                        }
                        TransportState::Closed => {
                            let _ = send_status(&mut socket, "closed", "SSH session closed").await;
                            break 'session;
                        }
                        TransportState::Failed(_) => {
                            let _ = send_status(&mut socket, "failed", "SSH connection or authentication failed").await;
                            break 'session;
                        }
                        TransportState::AwaitingAuthentication(prompt) => {
                            if send_authentication_prompt(&mut socket, &prompt).await.is_err() {
                                break 'session;
                            }
                        }
                        TransportState::Connecting => {}
                    }
                    previous_state = current_state;
                }
                for chunk in transport.drain_output(MAX_OUTPUT_PER_TICK) {
                    if socket.send(Message::Binary(chunk.into())).await.is_err() {
                        break 'session;
                    }
                }
                for progress in transport.drain_remote_transfer_progress() {
                    if let Some(request) = &pending_remote
                        && send_remote_transfer_progress(&mut socket, request.id, progress).await.is_err()
                    {
                        break 'session;
                    }
                }
                for update in transport.drain_remote_directory_updates() {
                    let Some(request) = pending_remote.take() else { continue };
                    match (request.kind, update) {
                        (PendingRemoteKind::Download { name }, Ok(listing)) => {
                            let result = send_remote_download(&mut socket, request.id, &name, &listing, request.temporary.as_ref()).await;
                            if result.is_err() {
                                break 'session;
                            }
                        }
                        (PendingRemoteKind::Listing | PendingRemoteKind::Upload, Ok(listing)) => {
                            if send_remote_listing(&mut socket, request.id, &listing).await.is_err() {
                                break 'session;
                            }
                        }
                        (PendingRemoteKind::TextPreview, Ok(listing)) => {
                            if send_remote_text_preview(&mut socket, request.id, &listing).await.is_err() {
                                break 'session;
                            }
                        }
                        (PendingRemoteKind::TextSave, Ok(listing)) => {
                            if send_remote_text_preview(&mut socket, request.id, &listing).await.is_err() {
                                break 'session;
                            }
                        }
                        (_, Err(error)) => {
                            if send_remote_error(&mut socket, request.id, &error).await.is_err() {
                                break 'session;
                            }
                        }
                    }
                }
            }
        }
    }
    transport.close();
}

async fn send_status(
    socket: &mut WebSocket,
    state: &str,
    message: &str,
) -> Result<(), axum::Error> {
    let payload = serde_json::to_string(&StatusMessage {
        kind: "status",
        state,
        message,
        name: None,
        instructions: None,
        prompt: None,
        echo: None,
        remote_files: None,
    })
    .unwrap_or_else(|_| {
        "{\"type\":\"status\",\"state\":\"failed\",\"message\":\"status encoding failed\"}"
            .to_owned()
    });
    socket.send(Message::Text(payload.into())).await
}

async fn send_authentication_prompt(
    socket: &mut WebSocket,
    prompt: &AuthenticationPrompt,
) -> Result<(), axum::Error> {
    let payload = serde_json::to_string(&StatusMessage {
        kind: "status",
        state: "authentication",
        message: "SSH requires an additional authentication response",
        name: Some(&prompt.name),
        instructions: Some(&prompt.instructions),
        prompt: Some(&prompt.prompt),
        echo: Some(prompt.echo),
        remote_files: None,
    })
    .unwrap_or_else(|_| {
        "{\"type\":\"status\",\"state\":\"failed\",\"message\":\"status encoding failed\"}"
            .to_owned()
    });
    socket.send(Message::Text(payload.into())).await
}

async fn send_capabilities(socket: &mut WebSocket, remote_files: bool) -> Result<(), axum::Error> {
    let payload = serde_json::json!({
        "type": "status",
        "state": "capabilities",
        "message": "Gateway capabilities are ready",
        "remote_files": remote_files,
    });
    socket.send(Message::Text(payload.to_string().into())).await
}

async fn handle_remote_control(
    socket: &mut WebSocket,
    transport: &mut dyn SessionTransport,
    control: ControlRequest,
    pending: &mut Option<PendingRemoteRequest>,
    active_upload: &mut Option<ActiveUpload>,
) -> Result<(), axum::Error> {
    let id = control.id.unwrap_or(0);
    if id == 0 {
        return send_remote_error(socket, id, "Remote file request is missing its id.").await;
    }
    match control.kind.as_str() {
        "remote-upload-chunk" => {
            let Some(upload) = active_upload.as_mut().filter(|upload| upload.id == id) else {
                return send_remote_error(socket, id, "The upload request is no longer active.")
                    .await;
            };
            let Some(data) = control.data.as_deref() else {
                active_upload.take();
                return send_remote_error(socket, id, "The upload chunk is missing its data.")
                    .await;
            };
            let bytes = match BASE64.decode(data) {
                Ok(bytes)
                    if !bytes.is_empty() && bytes.len() <= MAX_REMOTE_TRANSFER_CHUNK_BYTES =>
                {
                    bytes
                }
                _ => {
                    active_upload.take();
                    return send_remote_error(
                        socket,
                        id,
                        "The upload chunk is invalid or too large.",
                    )
                    .await;
                }
            };
            upload.total = upload.total.saturating_add(bytes.len() as u64);
            if upload.total > MAX_REMOTE_TRANSFER_BYTES {
                active_upload.take();
                return send_remote_error(
                    socket,
                    id,
                    "Remote file transfers are limited to 64 MiB per file.",
                )
                .await;
            }
            if upload.file.write_all(&bytes).is_err() {
                active_upload.take();
                return send_remote_error(
                    socket,
                    id,
                    "Could not stage the browser upload on the gateway.",
                )
                .await;
            }
            return Ok(());
        }
        "remote-upload-finish" => {
            if !active_upload.as_ref().is_some_and(|upload| upload.id == id) {
                return send_remote_error(socket, id, "The upload request is no longer active.")
                    .await;
            }
            let Some(upload) = active_upload.take() else {
                return Ok(());
            };
            let ActiveUpload {
                parent,
                name,
                overwrite,
                temporary,
                mut file,
                ..
            } = upload;
            if file.flush().and_then(|()| file.sync_all()).is_err() {
                return send_remote_error(
                    socket,
                    id,
                    "Could not finish staging the browser upload.",
                )
                .await;
            }
            drop(file);
            if let Err(error) =
                transport.upload_remote_file(parent, name, temporary.path.clone(), overwrite, false)
            {
                return send_remote_error(socket, id, &error.to_string()).await;
            }
            *pending = Some(PendingRemoteRequest {
                id,
                kind: PendingRemoteKind::Upload,
                temporary: Some(temporary),
            });
            return Ok(());
        }
        "remote-upload-cancel" => {
            if active_upload.as_ref().is_some_and(|upload| upload.id == id) {
                active_upload.take();
                return send_remote_event(
                    socket,
                    serde_json::json!({
                        "type": "remote-files", "id": id, "state": "cancelled"
                    }),
                )
                .await;
            }
            return send_remote_error(socket, id, "The upload can no longer be cancelled.").await;
        }
        "remote-upload-start" => {
            if pending.is_some() || active_upload.is_some() {
                return send_remote_error(
                    socket,
                    id,
                    "Another remote file operation is in progress.",
                )
                .await;
            }
            let (Some(parent), Some(name)) = (control.parent.as_deref(), control.name.as_deref())
            else {
                return send_remote_error(
                    socket,
                    id,
                    "Choose a remote upload folder and file name.",
                )
                .await;
            };
            let parent = match validate_remote_path(parent) {
                Ok(parent) => parent.to_owned(),
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            let name = match validate_remote_name(name) {
                Ok(name) => name.to_owned(),
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            let (temporary, file) = match GatewayTempFile::create("upload", "upload.bin", true) {
                Ok((temporary, Some(file))) => (temporary, file),
                _ => {
                    return send_remote_error(
                        socket,
                        id,
                        "Could not stage the browser upload on the gateway.",
                    )
                    .await;
                }
            };
            *active_upload = Some(ActiveUpload {
                id,
                parent,
                name,
                overwrite: control.overwrite.unwrap_or(false),
                temporary,
                file,
                total: 0,
            });
            return send_remote_event(
                socket,
                serde_json::json!({
                    "type": "remote-files", "id": id, "state": "upload-ready"
                }),
            )
            .await;
        }
        _ => {}
    }

    if pending.is_some() || active_upload.is_some() {
        return send_remote_error(socket, id, "Another remote file operation is in progress.")
            .await;
    }
    let result = match control.kind.as_str() {
        "remote-list" => {
            let Some(path) = control.path.as_deref() else {
                return send_remote_error(socket, id, "Choose a remote directory path.").await;
            };
            let path = match validate_remote_path(path) {
                Ok(path) => path,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            transport
                .request_remote_directory(path.to_owned())
                .map(|()| PendingRemoteKind::Listing)
        }
        "remote-mkdir" => {
            let (Some(parent), Some(name)) = (control.parent.as_deref(), control.name.as_deref())
            else {
                return send_remote_error(socket, id, "Choose a remote folder name.").await;
            };
            let parent = match validate_remote_path(parent) {
                Ok(parent) => parent,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            let name = match validate_remote_name(name) {
                Ok(name) => name,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            transport
                .create_remote_directory(parent.to_owned(), name.to_owned())
                .map(|()| PendingRemoteKind::Listing)
        }
        "remote-rename" => {
            let (Some(path), Some(name), Some(is_directory)) = (
                control.path.as_deref(),
                control.name.as_deref(),
                control.is_directory,
            ) else {
                return send_remote_error(socket, id, "Choose one remote item and a new name.")
                    .await;
            };
            let path = match validate_remote_delete_path(path) {
                Ok(path) => path,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            let name = match validate_remote_name(name) {
                Ok(name) => name,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            transport
                .rename_remote_entry(path.to_owned(), name.to_owned(), is_directory)
                .map(|()| PendingRemoteKind::Listing)
        }
        "remote-delete" => {
            let (Some(path), Some(is_directory)) = (control.path.as_deref(), control.is_directory)
            else {
                return send_remote_error(socket, id, "Choose one remote item to delete.").await;
            };
            let path = match validate_remote_delete_path(path) {
                Ok(path) => path,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            transport
                .delete_remote_entry(path.to_owned(), is_directory)
                .map(|()| PendingRemoteKind::Listing)
        }
        "remote-download" => {
            let Some(path) = control.path.as_deref() else {
                return send_remote_error(socket, id, "Choose a remote file to download.").await;
            };
            let path = match validate_remote_delete_path(path) {
                Ok(path) => path,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            let Some(name) = Path::new(path).file_name().and_then(|name| name.to_str()) else {
                return send_remote_error(socket, id, "The remote file name is invalid.").await;
            };
            let (temporary, _) = match GatewayTempFile::create("download", "download.bin", false) {
                Ok(temporary) => temporary,
                Err(_) => {
                    return send_remote_error(socket, id, "Could not stage the gateway download.")
                        .await;
                }
            };
            match transport.download_remote_file(path.to_owned(), temporary.path.clone(), false) {
                Ok(()) => {
                    *pending = Some(PendingRemoteRequest {
                        id,
                        kind: PendingRemoteKind::Download {
                            name: name.to_owned(),
                        },
                        temporary: Some(temporary),
                    });
                    return Ok(());
                }
                Err(error) => Err(error),
            }
        }
        "remote-preview" => {
            let Some(path) = control.path.as_deref() else {
                return send_remote_error(socket, id, "Choose one remote text file to preview.")
                    .await;
            };
            let path = match validate_remote_delete_path(path) {
                Ok(path) => path,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            transport
                .preview_remote_text(path.to_owned())
                .map(|()| PendingRemoteKind::TextPreview)
        }
        "remote-text-save" => {
            let (Some(path), Some(text)) = (control.path.as_deref(), control.text.as_deref())
            else {
                return send_remote_error(
                    socket,
                    id,
                    "Choose one remote text file and its reviewed contents.",
                )
                .await;
            };
            let path = match validate_remote_delete_path(path) {
                Ok(path) => path,
                Err(error) => return send_remote_error(socket, id, error).await,
            };
            transport
                .save_remote_text_preview(path.to_owned(), text.to_owned())
                .map(|()| PendingRemoteKind::TextSave)
        }
        _ => return send_remote_error(socket, id, "Unsupported remote file operation.").await,
    };
    match result {
        Ok(kind) => {
            *pending = Some(PendingRemoteRequest {
                id,
                kind,
                temporary: None,
            });
            Ok(())
        }
        Err(error) => send_remote_error(socket, id, &error.to_string()).await,
    }
}

async fn send_remote_text_preview(
    socket: &mut WebSocket,
    id: u64,
    listing: &RemoteDirectoryListing,
) -> Result<(), axum::Error> {
    let Some(preview) = listing.completed_text_preview.as_ref() else {
        return send_remote_error(socket, id, "The gateway did not receive a text preview.").await;
    };
    send_remote_event(
        socket,
        serde_json::json!({
            "type": "remote-files",
            "id": id,
            "state": if preview.saved { "text-saved" } else { "text-preview" },
            "path": preview.path,
            "text": preview.text,
        }),
    )
    .await
}

fn validate_remote_path(value: &str) -> Result<&str, &'static str> {
    let path = value.trim();
    if path.len() > 4096 || path.chars().any(char::is_control) {
        return Err("The remote path is invalid or too long.");
    }
    Ok(if path.is_empty() { "." } else { path })
}

fn validate_remote_name(value: &str) -> Result<&str, &'static str> {
    let name = value.trim();
    if name.is_empty()
        || name == "."
        || name == ".."
        || name.len() > 255
        || name.chars().any(char::is_control)
        || name.contains('/')
        || name.contains('\\')
    {
        return Err("The remote file name is invalid.");
    }
    Ok(name)
}

fn validate_remote_delete_path(value: &str) -> Result<&str, &'static str> {
    let path = validate_remote_path(value)?;
    if path == "." || path == "/" || path.split('/').any(|part| part == "." || part == "..") {
        return Err("The remote root cannot be changed or deleted.");
    }
    Ok(path)
}

async fn send_remote_listing(
    socket: &mut WebSocket,
    id: u64,
    listing: &RemoteDirectoryListing,
) -> Result<(), axum::Error> {
    let mut batch = Vec::new();
    for entry in &listing.entries {
        batch.push(RemoteFileEntryMessage {
            name: entry.name.as_str(),
            path: entry.path.as_str(),
            is_directory: entry.is_directory,
            size_bytes: entry.size_bytes,
            detail: entry.detail.as_str(),
        });
        let payload = remote_listing_payload(id, listing, &batch, false);
        if payload.len() > MAX_REMOTE_CONTROL_BATCH_BYTES {
            let last = batch.pop().expect("the latest entry exists");
            if batch.is_empty() {
                return send_remote_error(
                    socket,
                    id,
                    "A remote directory entry is too large to display.",
                )
                .await;
            }
            let payload = remote_listing_payload(id, listing, &batch, false);
            socket
                .send(Message::Text(
                    String::from_utf8_lossy(&payload).into_owned().into(),
                ))
                .await?;
            batch.clear();
            batch.push(last);
        }
    }
    let payload = remote_listing_payload(id, listing, &batch, true);
    if payload.len() > MAX_REMOTE_CONTROL_BATCH_BYTES {
        return send_remote_error(
            socket,
            id,
            "A remote directory entry is too large to display.",
        )
        .await;
    }
    socket
        .send(Message::Text(
            String::from_utf8_lossy(&payload).into_owned().into(),
        ))
        .await
}

fn remote_listing_payload(
    id: u64,
    listing: &RemoteDirectoryListing,
    entries: &[RemoteFileEntryMessage<'_>],
    final_batch: bool,
) -> Vec<u8> {
    serde_json::to_vec(&serde_json::json!({
        "type": "remote-files",
        "id": id,
        "state": "listing",
        "path": listing.path,
        "truncated": listing.truncated,
        "notice": listing.notice,
        "entries": entries,
        "final": final_batch,
    }))
    .unwrap_or_default()
}

async fn send_remote_download(
    socket: &mut WebSocket,
    id: u64,
    name: &str,
    listing: &RemoteDirectoryListing,
    temporary: Option<&GatewayTempFile>,
) -> Result<(), axum::Error> {
    let Some(path) = listing.completed_download.as_ref() else {
        return send_remote_error(
            socket,
            id,
            "The gateway did not receive a completed download.",
        )
        .await;
    };
    if temporary.is_none_or(|temporary| temporary.path != *path) {
        return send_remote_error(socket, id, "The gateway download staging path is invalid.")
            .await;
    }
    let metadata = match fs::metadata(path) {
        Ok(metadata) if metadata.is_file() && metadata.len() <= MAX_REMOTE_TRANSFER_BYTES => {
            metadata
        }
        Ok(_) => {
            return send_remote_error(
                socket,
                id,
                "Remote file transfers are limited to 64 MiB per file.",
            )
            .await;
        }
        Err(_) => {
            return send_remote_error(
                socket,
                id,
                "The gateway could not read the completed download.",
            )
            .await;
        }
    };
    send_remote_event(
        socket,
        serde_json::json!({
            "type": "remote-files", "id": id, "state": "download-start", "name": name,
            "size": metadata.len()
        }),
    )
    .await?;
    let mut file = match File::open(path) {
        Ok(file) => file,
        Err(_) => {
            return send_remote_error(
                socket,
                id,
                "The gateway could not open the completed download.",
            )
            .await;
        }
    };
    let mut buffer = [0_u8; MAX_REMOTE_TRANSFER_CHUNK_BYTES];
    let mut index = 0_u32;
    loop {
        let count = match file.read(&mut buffer) {
            Ok(count) => count,
            Err(_) => {
                return send_remote_error(
                    socket,
                    id,
                    "The gateway could not read the completed download.",
                )
                .await;
            }
        };
        if count == 0 {
            break;
        }
        send_remote_event(
            socket,
            serde_json::json!({
                "type": "remote-files", "id": id, "state": "download-chunk", "index": index,
                "data": BASE64.encode(&buffer[..count])
            }),
        )
        .await?;
        index = index.saturating_add(1);
    }
    send_remote_event(
        socket,
        serde_json::json!({
            "type": "remote-files", "id": id, "state": "download-complete"
        }),
    )
    .await
}

async fn send_remote_error(
    socket: &mut WebSocket,
    id: u64,
    message: &str,
) -> Result<(), axum::Error> {
    send_remote_event(
        socket,
        serde_json::json!({
            "type": "remote-files", "id": id, "state": "error", "message": message
        }),
    )
    .await
}

async fn send_remote_transfer_progress(
    socket: &mut WebSocket,
    id: u64,
    progress: RemoteTransferProgress,
) -> Result<(), axum::Error> {
    let direction = match progress.direction {
        RemoteTransferDirection::Upload => "upload",
        RemoteTransferDirection::Download => "download",
    };
    send_remote_event(
        socket,
        serde_json::json!({
            "type": "remote-files",
            "id": id,
            "state": "transfer-progress",
            "direction": direction,
            "transferred": progress.transferred_bytes,
            "total": progress.total_bytes,
        }),
    )
    .await
}

async fn send_remote_event(
    socket: &mut WebSocket,
    payload: serde_json::Value,
) -> Result<(), axum::Error> {
    socket.send(Message::Text(payload.to_string().into())).await
}

fn origin_is_allowed(headers: &HeaderMap, origins: &HashSet<String>) -> bool {
    headers
        .get(ORIGIN)
        .and_then(|value| value.to_str().ok())
        .is_some_and(|origin| origins.contains(origin))
}

fn constant_time_equal(left: &[u8], right: &[u8]) -> bool {
    if left.len() != right.len() {
        return false;
    }
    left.iter()
        .zip(right)
        .fold(0_u8, |difference, (left, right)| {
            difference | (left ^ right)
        })
        == 0
}

#[cfg(test)]
mod tests {
    use super::*;
    use axum::body::{Body, to_bytes};
    use axum::http::Request;
    use futures_util::{SinkExt, StreamExt};
    use russh::keys::ssh_key::HashAlg;
    use russh::keys::{Algorithm, PrivateKey};
    use russh::server::{self, Msg, Server as _, Session};
    use russh::{Channel, ChannelId};
    use tokio_tungstenite::tungstenite::Message as WsMessage;
    use tokio_tungstenite::tungstenite::client::IntoClientRequest;
    use tokio_tungstenite::tungstenite::http::header::ORIGIN as WS_ORIGIN;
    use tower::ServiceExt;

    const TEST_ORIGIN: &str = "https://client.example";
    const TEST_TOKEN: &str = "test-gateway-token-with-at-least-32-characters";
    const TEST_SSH_USERNAME: &str = "kwing-gateway-test";
    const TEST_SSH_PASSWORD: &str = "gateway-test-password";
    const TEST_SSH_MFA_RESPONSE: &str = "843921";

    struct TestDirectory(PathBuf);

    impl TestDirectory {
        fn create(prefix: &str) -> Self {
            let path =
                std::env::temp_dir().join(format!("{prefix}-{}", uuid::Uuid::new_v4().simple()));
            fs::create_dir(&path).unwrap();
            Self(path)
        }
    }

    impl Drop for TestDirectory {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    #[derive(Clone, Default)]
    struct TestSshServer {
        password_requires_mfa: bool,
    }

    impl server::Server for TestSshServer {
        type Handler = Self;

        fn new_client(&mut self, _peer_addr: Option<SocketAddr>) -> Self::Handler {
            self.clone()
        }
    }

    impl server::Handler for TestSshServer {
        type Error = russh::Error;

        async fn auth_password(
            &mut self,
            username: &str,
            password: &str,
        ) -> Result<server::Auth, Self::Error> {
            if username != TEST_SSH_USERNAME || password != TEST_SSH_PASSWORD {
                return Ok(server::Auth::reject());
            }
            if self.password_requires_mfa {
                return Ok(server::Auth::Reject {
                    proceed_with_methods: Some(russh::MethodSet::from(
                        &[russh::MethodKind::KeyboardInteractive][..],
                    )),
                    partial_success: true,
                });
            }
            Ok(server::Auth::Accept)
        }

        async fn auth_keyboard_interactive(
            &mut self,
            username: &str,
            _submethods: &str,
            response: Option<server::Response<'_>>,
        ) -> Result<server::Auth, Self::Error> {
            if username != TEST_SSH_USERNAME {
                return Ok(server::Auth::reject());
            }
            let Some(mut response) = response else {
                return Ok(server::Auth::Partial {
                    name: "Multi-factor authentication".into(),
                    instructions: "Enter the one-time code from your authenticator.".into(),
                    prompts: vec![("Verification code:".into(), false)].into(),
                });
            };
            let accepted = response
                .next()
                .is_some_and(|answer| answer.as_ref() == TEST_SSH_MFA_RESPONSE.as_bytes())
                && response.next().is_none();
            Ok(if accepted {
                server::Auth::Accept
            } else {
                server::Auth::reject()
            })
        }

        async fn channel_open_session(
            &mut self,
            _channel: Channel<Msg>,
            reply: server::ChannelOpenHandle,
            _session: &mut Session,
        ) -> Result<(), Self::Error> {
            reply.accept().await;
            Ok(())
        }

        async fn pty_request(
            &mut self,
            channel: ChannelId,
            _term: &str,
            _col_width: u32,
            _row_height: u32,
            _pix_width: u32,
            _pix_height: u32,
            _modes: &[(russh::Pty, u32)],
            session: &mut Session,
        ) -> Result<(), Self::Error> {
            session.channel_success(channel)?;
            Ok(())
        }

        async fn shell_request(
            &mut self,
            channel: ChannelId,
            session: &mut Session,
        ) -> Result<(), Self::Error> {
            session.channel_success(channel)?;
            session.data(channel, b"gateway-e2e-ready\r\n".as_slice())?;
            Ok(())
        }

        async fn data(
            &mut self,
            channel: ChannelId,
            data: &[u8],
            session: &mut Session,
        ) -> Result<(), Self::Error> {
            session.data(channel, data.to_vec())?;
            Ok(())
        }
    }

    #[derive(Clone)]
    struct TestSftpServer {
        root: PathBuf,
    }

    struct TestSftpConnection {
        root: PathBuf,
        channels: HashMap<ChannelId, Channel<Msg>>,
    }

    impl server::Server for TestSftpServer {
        type Handler = TestSftpConnection;

        fn new_client(&mut self, _peer_addr: Option<SocketAddr>) -> Self::Handler {
            TestSftpConnection {
                root: self.root.clone(),
                channels: HashMap::new(),
            }
        }
    }

    impl server::Handler for TestSftpConnection {
        type Error = anyhow::Error;

        async fn auth_password(
            &mut self,
            username: &str,
            password: &str,
        ) -> Result<server::Auth, Self::Error> {
            Ok(
                if username == TEST_SSH_USERNAME && password == TEST_SSH_PASSWORD {
                    server::Auth::Accept
                } else {
                    server::Auth::reject()
                },
            )
        }

        async fn channel_open_session(
            &mut self,
            channel: Channel<Msg>,
            reply: server::ChannelOpenHandle,
            _session: &mut Session,
        ) -> Result<(), Self::Error> {
            self.channels.insert(channel.id(), channel);
            reply.accept().await;
            Ok(())
        }

        async fn pty_request(
            &mut self,
            channel: ChannelId,
            _term: &str,
            _col_width: u32,
            _row_height: u32,
            _pix_width: u32,
            _pix_height: u32,
            _modes: &[(russh::Pty, u32)],
            session: &mut Session,
        ) -> Result<(), Self::Error> {
            session.channel_success(channel)?;
            Ok(())
        }

        async fn shell_request(
            &mut self,
            channel: ChannelId,
            session: &mut Session,
        ) -> Result<(), Self::Error> {
            session.channel_success(channel)?;
            Ok(())
        }

        async fn subsystem_request(
            &mut self,
            channel_id: ChannelId,
            name: &str,
            session: &mut Session,
        ) -> Result<(), Self::Error> {
            if name != "sftp" {
                session.channel_failure(channel_id)?;
                return Ok(());
            }
            let Some(channel) = self.channels.remove(&channel_id) else {
                session.channel_failure(channel_id)?;
                return Ok(());
            };
            session.channel_success(channel_id)?;
            russh_sftp::server::run(
                channel.into_stream(),
                TestSftpFilesystem::new(self.root.clone()),
            )
            .await;
            Ok(())
        }

        async fn channel_eof(
            &mut self,
            channel: ChannelId,
            session: &mut Session,
        ) -> Result<(), Self::Error> {
            session.close(channel)?;
            Ok(())
        }
    }

    struct TestSftpFilesystem {
        root: PathBuf,
        files: HashMap<russh_sftp::protocol::SftpHandle, File>,
        directories: HashMap<russh_sftp::protocol::SftpHandle, (PathBuf, usize)>,
    }

    impl TestSftpFilesystem {
        fn new(root: PathBuf) -> Self {
            Self {
                root,
                files: HashMap::new(),
                directories: HashMap::new(),
            }
        }

        fn resolve(
            &self,
            path: &str,
        ) -> Result<(String, PathBuf), russh_sftp::protocol::StatusCode> {
            let mut parts = Vec::new();
            for part in path.split('/') {
                match part {
                    "" | "." => {}
                    ".." => return Err(russh_sftp::protocol::StatusCode::PermissionDenied),
                    part => parts.push(part),
                }
            }
            let remote = if parts.is_empty() {
                "/".to_owned()
            } else {
                format!("/{}", parts.join("/"))
            };
            Ok((remote, self.root.join(parts.join("/"))))
        }

        fn metadata(
            &self,
            path: &str,
            follow_symlinks: bool,
        ) -> Result<std::fs::Metadata, russh_sftp::protocol::StatusCode> {
            let (_, path) = self.resolve(path)?;
            if follow_symlinks {
                std::fs::metadata(path)
            } else {
                std::fs::symlink_metadata(path)
            }
            .map_err(|error| match error.kind() {
                std::io::ErrorKind::NotFound => russh_sftp::protocol::StatusCode::NoSuchFile,
                _ => russh_sftp::protocol::StatusCode::Failure,
            })
        }
    }

    impl russh_sftp::server::Handler for TestSftpFilesystem {
        type Error = russh_sftp::protocol::StatusCode;

        fn unimplemented(&self) -> Self::Error {
            russh_sftp::protocol::StatusCode::OpUnsupported
        }

        async fn init(
            &mut self,
            _version: u32,
            _extensions: HashMap<String, String>,
        ) -> Result<russh_sftp::protocol::Version, Self::Error> {
            let mut version = russh_sftp::protocol::Version::new();
            version
                .extensions
                .insert("posix-rename@openssh.com".to_owned(), "1".to_owned());
            Ok(version)
        }

        async fn extended(
            &mut self,
            id: u32,
            request: String,
            data: Vec<u8>,
        ) -> Result<russh_sftp::protocol::Packet, Self::Error> {
            if request != "posix-rename@openssh.com" {
                return Err(Self::Error::OpUnsupported);
            }
            let mut offset = 0;
            let oldpath = take_sftp_string(&data, &mut offset).ok_or(Self::Error::BadMessage)?;
            let newpath = take_sftp_string(&data, &mut offset).ok_or(Self::Error::BadMessage)?;
            if offset != data.len() {
                return Err(Self::Error::BadMessage);
            }
            let (_, oldpath) = self.resolve(&oldpath)?;
            let (_, newpath) = self.resolve(&newpath)?;
            std::fs::rename(oldpath, newpath).map_err(|_| Self::Error::Failure)?;
            Ok(russh_sftp::protocol::Packet::Status(test_sftp_status(id)))
        }

        async fn realpath(
            &mut self,
            id: u32,
            path: String,
        ) -> Result<russh_sftp::protocol::Name, Self::Error> {
            let (remote, _) = self.resolve(&path)?;
            self.metadata(&remote, false)?;
            Ok(russh_sftp::protocol::Name {
                id,
                files: vec![russh_sftp::protocol::File::dummy(remote)],
            })
        }

        async fn stat(
            &mut self,
            id: u32,
            path: String,
        ) -> Result<russh_sftp::protocol::Attrs, Self::Error> {
            Ok(russh_sftp::protocol::Attrs {
                id,
                attrs: russh_sftp::protocol::FileAttributes::from(&self.metadata(&path, true)?),
            })
        }

        async fn fstat(
            &mut self,
            id: u32,
            handle: russh_sftp::protocol::SftpHandle,
        ) -> Result<russh_sftp::protocol::Attrs, Self::Error> {
            let file = self.files.get(&handle).ok_or(Self::Error::Failure)?;
            let metadata = file.metadata().map_err(|_| Self::Error::Failure)?;
            Ok(russh_sftp::protocol::Attrs {
                id,
                attrs: russh_sftp::protocol::FileAttributes::from(&metadata),
            })
        }

        async fn fsetstat(
            &mut self,
            id: u32,
            handle: russh_sftp::protocol::SftpHandle,
            attrs: russh_sftp::protocol::FileAttributes,
        ) -> Result<russh_sftp::protocol::Status, Self::Error> {
            let file = self.files.get(&handle).ok_or(Self::Error::Failure)?;
            if let Some(permissions) = attrs.permissions {
                #[cfg(unix)]
                {
                    use std::os::unix::fs::PermissionsExt;
                    file.set_permissions(std::fs::Permissions::from_mode(permissions))
                        .map_err(|_| Self::Error::Failure)?;
                }
                #[cfg(not(unix))]
                {
                    let _ = permissions;
                }
            }
            Ok(test_sftp_status(id))
        }

        async fn lstat(
            &mut self,
            id: u32,
            path: String,
        ) -> Result<russh_sftp::protocol::Attrs, Self::Error> {
            Ok(russh_sftp::protocol::Attrs {
                id,
                attrs: russh_sftp::protocol::FileAttributes::from(&self.metadata(&path, false)?),
            })
        }

        async fn open(
            &mut self,
            id: u32,
            filename: String,
            pflags: russh_sftp::protocol::OpenFlags,
            _attrs: russh_sftp::protocol::FileAttributes,
        ) -> Result<russh_sftp::protocol::Handle, Self::Error> {
            let (_, path) = self.resolve(&filename)?;
            let options: std::fs::OpenOptions = pflags.into();
            let file = options.open(path).map_err(|_| Self::Error::Failure)?;
            let handle = russh_sftp::protocol::SftpHandle::from(format!("file-{id}"));
            self.files.insert(handle.clone(), file);
            Ok(russh_sftp::protocol::Handle { id, handle })
        }

        async fn close(
            &mut self,
            id: u32,
            handle: russh_sftp::protocol::SftpHandle,
        ) -> Result<russh_sftp::protocol::Status, Self::Error> {
            self.files.remove(&handle);
            self.directories.remove(&handle);
            Ok(test_sftp_status(id))
        }

        async fn read(
            &mut self,
            id: u32,
            handle: russh_sftp::protocol::SftpHandle,
            offset: u64,
            len: u32,
        ) -> Result<russh_sftp::protocol::Data, Self::Error> {
            use std::io::{Read as _, Seek as _, SeekFrom};
            let file = self.files.get_mut(&handle).ok_or(Self::Error::Failure)?;
            file.seek(SeekFrom::Start(offset))
                .map_err(|_| Self::Error::Failure)?;
            let mut data = vec![0; len.min(64 * 1024) as usize];
            let count = file.read(&mut data).map_err(|_| Self::Error::Failure)?;
            data.truncate(count);
            if data.is_empty() {
                return Err(Self::Error::Eof);
            }
            Ok(russh_sftp::protocol::Data { id, data })
        }

        async fn write(
            &mut self,
            id: u32,
            handle: russh_sftp::protocol::SftpHandle,
            offset: u64,
            data: Vec<u8>,
        ) -> Result<russh_sftp::protocol::Status, Self::Error> {
            use std::io::{Seek as _, SeekFrom, Write as _};
            let file = self.files.get_mut(&handle).ok_or(Self::Error::Failure)?;
            file.seek(SeekFrom::Start(offset))
                .map_err(|_| Self::Error::Failure)?;
            file.write_all(&data).map_err(|_| Self::Error::Failure)?;
            Ok(test_sftp_status(id))
        }

        async fn opendir(
            &mut self,
            id: u32,
            path: String,
        ) -> Result<russh_sftp::protocol::Handle, Self::Error> {
            let (_, path) = self.resolve(&path)?;
            if !std::fs::metadata(&path)
                .map_err(|_| Self::Error::NoSuchFile)?
                .is_dir()
            {
                return Err(Self::Error::Failure);
            }
            let handle = russh_sftp::protocol::SftpHandle::from(format!("directory-{id}"));
            self.directories.insert(handle.clone(), (path, 0));
            Ok(russh_sftp::protocol::Handle { id, handle })
        }

        async fn readdir(
            &mut self,
            id: u32,
            handle: russh_sftp::protocol::SftpHandle,
        ) -> Result<russh_sftp::protocol::Name, Self::Error> {
            let (path, index) = self
                .directories
                .get_mut(&handle)
                .ok_or(Self::Error::Failure)?;
            let mut entries = std::fs::read_dir(&*path)
                .map_err(|_| Self::Error::Failure)?
                .map(|entry| entry.map_err(|_| Self::Error::Failure))
                .collect::<Result<Vec<_>, _>>()?;
            entries.sort_by_key(|entry| entry.file_name());
            let Some(entry) = entries.get(*index) else {
                return Err(Self::Error::Eof);
            };
            *index += 1;
            let metadata =
                std::fs::symlink_metadata(entry.path()).map_err(|_| Self::Error::Failure)?;
            Ok(russh_sftp::protocol::Name {
                id,
                files: vec![russh_sftp::protocol::File::new(
                    entry.file_name().to_string_lossy().into_owned(),
                    russh_sftp::protocol::FileAttributes::from(&metadata),
                )],
            })
        }

        async fn mkdir(
            &mut self,
            id: u32,
            path: String,
            _attrs: russh_sftp::protocol::FileAttributes,
        ) -> Result<russh_sftp::protocol::Status, Self::Error> {
            let (_, path) = self.resolve(&path)?;
            std::fs::create_dir(path).map_err(|_| Self::Error::Failure)?;
            Ok(test_sftp_status(id))
        }

        async fn remove(
            &mut self,
            id: u32,
            filename: String,
        ) -> Result<russh_sftp::protocol::Status, Self::Error> {
            let (_, path) = self.resolve(&filename)?;
            std::fs::remove_file(path).map_err(|_| Self::Error::Failure)?;
            Ok(test_sftp_status(id))
        }

        async fn rmdir(
            &mut self,
            id: u32,
            path: String,
        ) -> Result<russh_sftp::protocol::Status, Self::Error> {
            let (_, path) = self.resolve(&path)?;
            std::fs::remove_dir(path).map_err(|_| Self::Error::Failure)?;
            Ok(test_sftp_status(id))
        }

        async fn rename(
            &mut self,
            id: u32,
            oldpath: String,
            newpath: String,
        ) -> Result<russh_sftp::protocol::Status, Self::Error> {
            let (_, oldpath) = self.resolve(&oldpath)?;
            let (_, newpath) = self.resolve(&newpath)?;
            std::fs::rename(oldpath, newpath).map_err(|_| Self::Error::Failure)?;
            Ok(test_sftp_status(id))
        }
    }

    fn take_sftp_string(data: &[u8], offset: &mut usize) -> Option<String> {
        let length_end = offset.checked_add(4)?;
        let length = u32::from_be_bytes(data.get(*offset..length_end)?.try_into().ok()?) as usize;
        *offset = length_end;
        let string_end = offset.checked_add(length)?;
        let value = std::str::from_utf8(data.get(*offset..string_end)?)
            .ok()?
            .to_owned();
        *offset = string_end;
        Some(value)
    }

    fn test_sftp_status(id: u32) -> russh_sftp::protocol::Status {
        russh_sftp::protocol::Status {
            id,
            status_code: russh_sftp::protocol::StatusCode::Ok,
            error_message: "OK".to_owned(),
            language_tag: "en-US".to_owned(),
        }
    }

    fn test_state() -> GatewayState {
        GatewayState {
            token: Arc::new(Zeroizing::new(TEST_TOKEN.to_owned())),
            origins: Arc::new(HashSet::from([TEST_ORIGIN.to_owned()])),
            targets: Arc::new(HashSet::from(["allowed.example:22".to_owned()])),
            tickets: Arc::new(Mutex::new(HashMap::new())),
            active: Arc::new(Semaphore::new(MAX_ACTIVE_SESSIONS)),
        }
    }

    fn test_app(state: GatewayState) -> Router {
        build_app(state, vec![HeaderValue::from_static(TEST_ORIGIN)])
    }

    fn ticket_request(origin: &str, token: Option<&str>) -> Request<Body> {
        let mut request = Request::builder()
            .method(Method::POST)
            .uri("/api/ticket")
            .header(ORIGIN, origin);
        if let Some(token) = token {
            request = request.header(AUTHORIZATION, format!("Bearer {token}"));
        }
        request.body(Body::empty()).unwrap()
    }

    async fn request_ticket(app: Router) -> (StatusCode, HeaderMap, Vec<u8>) {
        let response = app
            .oneshot(ticket_request(TEST_ORIGIN, Some(TEST_TOKEN)))
            .await
            .unwrap();
        let status = response.status();
        let headers = response.headers().clone();
        let body = to_bytes(response.into_body(), 1024).await.unwrap().to_vec();
        (status, headers, body)
    }

    async fn start_test_server(state: GatewayState) -> (SocketAddr, tokio::task::JoinHandle<()>) {
        let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let address = listener.local_addr().unwrap();
        let server = tokio::spawn(async move {
            axum::serve(listener, test_app(state)).await.unwrap();
        });
        (address, server)
    }

    async fn connect_with_ticket(
        address: SocketAddr,
        ticket: &str,
        origin: &str,
    ) -> Result<
        tokio_tungstenite::WebSocketStream<
            tokio_tungstenite::MaybeTlsStream<tokio::net::TcpStream>,
        >,
        tokio_tungstenite::tungstenite::Error,
    > {
        let mut request = format!("ws://{address}/ws?ticket={ticket}")
            .into_client_request()
            .unwrap();
        request
            .headers_mut()
            .insert(WS_ORIGIN, HeaderValue::from_str(origin).unwrap());
        tokio_tungstenite::connect_async(request)
            .await
            .map(|(socket, _)| socket)
    }

    async fn wait_for_remote_state(
        socket: &mut tokio_tungstenite::WebSocketStream<
            tokio_tungstenite::MaybeTlsStream<tokio::net::TcpStream>,
        >,
        id: u64,
        expected_state: &str,
    ) -> serde_json::Value {
        loop {
            let message = tokio::time::timeout(Duration::from_secs(5), socket.next())
                .await
                .expect("gateway remote-file operation timed out")
                .expect("gateway closed during remote-file operation")
                .expect("gateway WebSocket failed during remote-file operation");
            let WsMessage::Text(text) = message else {
                continue;
            };
            let Ok(value) = serde_json::from_str::<serde_json::Value>(&text) else {
                continue;
            };
            if value["type"] != "remote-files" || value["id"] != id {
                continue;
            }
            if value["state"] == "error" {
                panic!("gateway remote-file operation failed: {}", value["message"]);
            }
            if value["state"] == expected_state
                && (expected_state != "listing" || value["final"] == true)
            {
                return value;
            }
        }
    }

    async fn wait_for_remote_error(
        socket: &mut tokio_tungstenite::WebSocketStream<
            tokio_tungstenite::MaybeTlsStream<tokio::net::TcpStream>,
        >,
        id: u64,
    ) -> String {
        loop {
            let message = tokio::time::timeout(Duration::from_secs(5), socket.next())
                .await
                .expect("gateway remote-file operation timed out")
                .expect("gateway closed during remote-file operation")
                .expect("gateway WebSocket failed during remote-file operation");
            let WsMessage::Text(text) = message else {
                continue;
            };
            let Ok(value) = serde_json::from_str::<serde_json::Value>(&text) else {
                continue;
            };
            if value["type"] == "remote-files" && value["id"] == id && value["state"] == "error" {
                return value["message"].as_str().unwrap_or_default().to_owned();
            }
        }
    }

    async fn read_http_rejection(address: SocketAddr, ticket: &str, origin: &str) -> StatusCode {
        match connect_with_ticket(address, ticket, origin).await {
            Ok(_) => panic!("websocket handshake unexpectedly succeeded"),
            Err(tokio_tungstenite::tungstenite::Error::Http(response)) => response.status(),
            Err(error) => panic!("unexpected websocket handshake error: {error}"),
        }
    }

    #[test]
    fn browser_origin_requires_an_exact_configured_origin() {
        let origins = HashSet::from(["https://terminal.example".to_owned()]);
        let mut headers = HeaderMap::new();

        assert!(!origin_is_allowed(&headers, &origins));
        headers.insert(ORIGIN, HeaderValue::from_static("https://terminal.example"));
        assert!(origin_is_allowed(&headers, &origins));

        headers.insert(ORIGIN, HeaderValue::from_static("https://other.example"));
        assert!(!origin_is_allowed(&headers, &origins));
    }

    #[test]
    fn browser_origin_does_not_match_prefixes_or_wildcards() {
        let origins = HashSet::from(["https://terminal.example".to_owned()]);
        let mut headers = HeaderMap::new();
        headers.insert(
            ORIGIN,
            HeaderValue::from_static("https://terminal.example.attacker.invalid"),
        );
        assert!(!origin_is_allowed(&headers, &origins));

        let wildcard = HashSet::from(["*".to_owned()]);
        headers.insert(ORIGIN, HeaderValue::from_static("https://terminal.example"));
        assert!(!origin_is_allowed(&headers, &wildcard));
    }

    #[test]
    fn gateway_tokens_require_equal_length_and_content() {
        assert!(constant_time_equal(b"gateway-token", b"gateway-token"));
        assert!(!constant_time_equal(b"gateway-token", b"gateway-token!"));
        assert!(!constant_time_equal(b"gateway-token", b"gateway-t0ken"));
    }

    #[test]
    fn remote_paths_and_names_are_bounded_and_cannot_escape_their_parent() {
        assert_eq!(validate_remote_path(" /srv/logs "), Ok("/srv/logs"));
        assert_eq!(validate_remote_path(""), Ok("."));
        assert!(validate_remote_path(&"x".repeat(4097)).is_err());
        assert!(validate_remote_path("/srv/\u{1b}[2J").is_err());
        assert!(validate_remote_name("file.txt").is_ok());
        for invalid in ["", ".", "..", "nested/file", "nested\\file", "bad\nname"] {
            assert!(validate_remote_name(invalid).is_err());
        }
        for invalid in [".", "/", "..", "/srv/../outside", "/srv/."] {
            assert!(validate_remote_delete_path(invalid).is_err());
        }
    }

    #[test]
    fn gateway_temp_uploads_use_private_files_and_remove_their_staging_directory() {
        let (temporary, file) = GatewayTempFile::create("upload-test", "file.bin", true)
            .expect("gateway upload staging should be created");
        let mut file = file.expect("upload staging file should be created");
        file.write_all(b"sensitive test bytes").unwrap();
        let path = temporary.path.clone();
        let directory = temporary.directory.clone();
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(
                fs::metadata(&directory).unwrap().permissions().mode() & 0o777,
                0o700
            );
            assert_eq!(
                fs::metadata(&path).unwrap().permissions().mode() & 0o777,
                0o600
            );
        }
        drop(file);
        drop(temporary);
        assert!(!path.exists());
        assert!(!directory.exists());
    }

    #[tokio::test]
    async fn ticket_endpoint_rejects_untrusted_origins_and_tokens() {
        let state = test_state();
        let app = test_app(state.clone());

        let response = app
            .clone()
            .oneshot(ticket_request("https://attacker.example", Some(TEST_TOKEN)))
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::FORBIDDEN);

        let response = app
            .clone()
            .oneshot(ticket_request(TEST_ORIGIN, None))
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::UNAUTHORIZED);

        let response = app
            .oneshot(ticket_request(
                TEST_ORIGIN,
                Some("wrong-gateway-token-that-is-long-enough"),
            ))
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::UNAUTHORIZED);
        assert!(state.tickets.lock().await.is_empty());
    }

    #[tokio::test]
    async fn ticket_endpoint_caps_outstanding_tickets() {
        let state = test_state();
        {
            let mut tickets = state.tickets.lock().await;
            for index in 0..MAX_TICKETS {
                tickets.insert(format!("ticket-{index}"), Instant::now() + TICKET_LIFETIME);
            }
        }

        let response = test_app(state)
            .oneshot(ticket_request(TEST_ORIGIN, Some(TEST_TOKEN)))
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::TOO_MANY_REQUESTS);
    }

    #[tokio::test]
    async fn websocket_ticket_flow_enforces_origin_target_and_single_use() {
        let state = test_state();
        let (status, headers, body) = request_ticket(test_app(state.clone())).await;
        assert_eq!(status, StatusCode::OK);
        assert_eq!(headers.get(CACHE_CONTROL).unwrap(), "no-store");
        let ticket: TicketResponse = serde_json::from_slice(&body).unwrap();

        let (address, server) = start_test_server(state.clone()).await;
        assert_eq!(
            read_http_rejection(address, &ticket.ticket, "https://attacker.example").await,
            StatusCode::FORBIDDEN
        );

        let expired_ticket = uuid::Uuid::new_v4().simple().to_string();
        {
            let mut tickets = state.tickets.lock().await;
            tickets.insert(
                expired_ticket.clone(),
                Instant::now() - Duration::from_secs(1),
            );
        }
        assert_eq!(
            read_http_rejection(address, &expired_ticket, TEST_ORIGIN).await,
            StatusCode::UNAUTHORIZED
        );

        let mut socket = connect_with_ticket(address, &ticket.ticket, TEST_ORIGIN)
            .await
            .unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "host": "not-allowed.example",
                    "port": 22,
                    "username": "test",
                    "expected_fingerprint": "SHA256:test",
                    "password": "not-a-real-secret",
                    "rows": 28,
                    "columns": 96
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        let Some(Ok(WsMessage::Text(status))) = socket.next().await else {
            panic!("gateway did not return its target-denial status");
        };
        let status: serde_json::Value = serde_json::from_str(&status).unwrap();
        assert_eq!(status["state"], "failed");
        assert_eq!(
            status["message"],
            "SSH target is not allowed by this gateway"
        );

        assert_eq!(
            read_http_rejection(address, &ticket.ticket, TEST_ORIGIN).await,
            StatusCode::UNAUTHORIZED
        );
        server.abort();
    }

    #[tokio::test]
    async fn browser_gateway_completes_a_password_ssh_session() {
        let ssh_listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let ssh_address = ssh_listener.local_addr().unwrap();
        let host_key = PrivateKey::random(&mut rand::rng(), Algorithm::Ed25519).unwrap();
        let fingerprint = host_key
            .public_key()
            .fingerprint(HashAlg::Sha256)
            .to_string();
        let mut ssh_config = server::Config::default();
        ssh_config.keys.push(host_key);
        let ssh = tokio::spawn(async move {
            let mut server = TestSshServer::default();
            server
                .run_on_socket(Arc::new(ssh_config), &ssh_listener)
                .await
                .unwrap();
        });

        let mut state = test_state();
        state.targets = Arc::new(HashSet::from([format!("127.0.0.1:{}", ssh_address.port())]));
        let (gateway_address, gateway) = start_test_server(state.clone()).await;
        let (ticket_status, _, ticket_body) = request_ticket(test_app(state)).await;
        assert_eq!(ticket_status, StatusCode::OK);
        let ticket: TicketResponse = serde_json::from_slice(&ticket_body).unwrap();
        let mut socket = connect_with_ticket(gateway_address, &ticket.ticket, TEST_ORIGIN)
            .await
            .unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "host": "127.0.0.1",
                    "port": ssh_address.port(),
                    "username": TEST_SSH_USERNAME,
                    "expected_fingerprint": fingerprint,
                    "password": TEST_SSH_PASSWORD,
                    "rows": 28,
                    "columns": 96,
                    "protocol_version": 2
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();

        let mut initial_output = Vec::new();
        let mut reached_running = false;
        let mut remote_files_supported = false;
        while !reached_running
            || !remote_files_supported
            || !initial_output
                .windows(b"gateway-e2e-ready".len())
                .any(|part| part == b"gateway-e2e-ready")
        {
            let message = tokio::time::timeout(Duration::from_secs(5), socket.next())
                .await
                .expect("gateway did not send SSH startup output in time")
                .expect("gateway closed before SSH startup completed")
                .expect("gateway WebSocket failed during SSH startup");
            match message {
                WsMessage::Text(text) => {
                    let status: serde_json::Value = serde_json::from_str(&text).unwrap();
                    assert_ne!(status["state"], "failed", "{}", status["message"]);
                    reached_running |= status["state"] == "running";
                    remote_files_supported |=
                        status["state"] == "capabilities" && status["remote_files"] == true;
                }
                WsMessage::Binary(bytes) => initial_output.extend_from_slice(&bytes),
                _ => {}
            }
        }
        assert!(remote_files_supported);

        socket
            .send(WsMessage::Binary(b"browser-input".to_vec().into()))
            .await
            .unwrap();
        let echo = tokio::time::timeout(Duration::from_secs(5), socket.next())
            .await
            .expect("gateway did not echo browser terminal input in time")
            .expect("gateway closed before echoing terminal input")
            .expect("gateway WebSocket failed while echoing terminal input");
        assert!(matches!(echo, WsMessage::Binary(bytes) if bytes.as_ref() == b"browser-input"));

        socket
            .send(WsMessage::Text(r#"{"type":"close"}"#.into()))
            .await
            .unwrap();
        gateway.abort();
        ssh.abort();
    }

    #[tokio::test]
    async fn browser_gateway_streams_sftp_upload_and_download() {
        let test_directory = TestDirectory::create("kwing-gateway-sftp-test");
        let root = test_directory.0.clone();

        let ssh_listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let ssh_address = ssh_listener.local_addr().unwrap();
        let host_key = PrivateKey::random(&mut rand::rng(), Algorithm::Ed25519).unwrap();
        let fingerprint = host_key
            .public_key()
            .fingerprint(HashAlg::Sha256)
            .to_string();
        let mut ssh_config = server::Config::default();
        ssh_config.keys.push(host_key);
        let ssh_root = root.clone();
        let ssh = tokio::spawn(async move {
            let mut server = TestSftpServer { root: ssh_root };
            server
                .run_on_socket(Arc::new(ssh_config), &ssh_listener)
                .await
                .unwrap();
        });

        let mut state = test_state();
        state.targets = Arc::new(HashSet::from([format!("127.0.0.1:{}", ssh_address.port())]));
        let (gateway_address, gateway) = start_test_server(state.clone()).await;
        let (ticket_status, _, ticket_body) = request_ticket(test_app(state)).await;
        assert_eq!(ticket_status, StatusCode::OK);
        let ticket: TicketResponse = serde_json::from_slice(&ticket_body).unwrap();
        let mut socket = connect_with_ticket(gateway_address, &ticket.ticket, TEST_ORIGIN)
            .await
            .unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "host": "127.0.0.1",
                    "port": ssh_address.port(),
                    "username": TEST_SSH_USERNAME,
                    "expected_fingerprint": fingerprint,
                    "password": TEST_SSH_PASSWORD,
                    "rows": 28,
                    "columns": 96,
                    "protocol_version": 2
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        let mut running = false;
        let mut remote_files_supported = false;
        while !running || !remote_files_supported {
            let message = tokio::time::timeout(Duration::from_secs(5), socket.next())
                .await
                .expect("gateway did not finish the test SSH session startup")
                .expect("gateway closed during test SSH session startup")
                .expect("gateway WebSocket failed during test SSH session startup");
            let WsMessage::Text(text) = message else {
                continue;
            };
            let status: serde_json::Value = serde_json::from_str(&text).unwrap();
            assert_ne!(status["state"], "failed", "{}", status["message"]);
            running |= status["state"] == "running";
            remote_files_supported |=
                status["state"] == "capabilities" && status["remote_files"] == true;
        }

        socket
            .send(WsMessage::Text(
                serde_json::json!({ "type": "remote-list", "id": 1, "path": "." })
                    .to_string()
                    .into(),
            ))
            .await
            .unwrap();
        let listing = wait_for_remote_state(&mut socket, 1, "listing").await;
        assert_eq!(listing["path"], "/");
        assert!(listing["entries"].as_array().unwrap().is_empty());

        let upload_bytes = b"browser upload through the gateway";
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-upload-start",
                    "id": 2,
                    "parent": ".",
                    "name": "browser.txt",
                    "overwrite": false
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        wait_for_remote_state(&mut socket, 2, "upload-ready").await;
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-upload-chunk",
                    "id": 2,
                    "data": BASE64.encode(upload_bytes)
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({ "type": "remote-upload-finish", "id": 2 })
                    .to_string()
                    .into(),
            ))
            .await
            .unwrap();
        let progress = wait_for_remote_state(&mut socket, 2, "transfer-progress").await;
        assert_eq!(progress["direction"], "upload");
        assert_eq!(progress["transferred"], upload_bytes.len() as u64);
        assert_eq!(progress["total"], upload_bytes.len() as u64);
        let listing = wait_for_remote_state(&mut socket, 2, "listing").await;
        assert_eq!(listing["entries"][0]["name"], "browser.txt");
        assert_eq!(
            std::fs::read(root.join("browser.txt")).unwrap(),
            upload_bytes
        );

        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-preview",
                    "id": 4,
                    "path": "/browser.txt"
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        let preview = wait_for_remote_state(&mut socket, 4, "text-preview").await;
        assert_eq!(preview["path"], "/browser.txt");
        assert_eq!(preview["text"], std::str::from_utf8(upload_bytes).unwrap());

        let edited_text = "edited through the browser preview";
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-text-save",
                    "id": 5,
                    "path": "/browser.txt",
                    "text": edited_text
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        let saved = wait_for_remote_state(&mut socket, 5, "text-saved").await;
        assert_eq!(saved["path"], "/browser.txt");
        assert_eq!(saved["text"], edited_text);
        assert_eq!(
            std::fs::read_to_string(root.join("browser.txt")).unwrap(),
            edited_text
        );

        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-download",
                    "id": 3,
                    "path": "/browser.txt"
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        let progress = wait_for_remote_state(&mut socket, 3, "transfer-progress").await;
        assert_eq!(progress["direction"], "download");
        assert_eq!(progress["transferred"], edited_text.len() as u64);
        assert_eq!(progress["total"], edited_text.len() as u64);
        let download = wait_for_remote_state(&mut socket, 3, "download-start").await;
        assert_eq!(download["size"], edited_text.len() as u64);
        let chunk = wait_for_remote_state(&mut socket, 3, "download-chunk").await;
        assert_eq!(chunk["index"], 0);
        assert_eq!(
            BASE64.decode(chunk["data"].as_str().unwrap()).unwrap(),
            edited_text.as_bytes()
        );
        wait_for_remote_state(&mut socket, 3, "download-complete").await;

        std::fs::write(root.join("occupied.txt"), b"preserve this file").unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-rename",
                    "id": 6,
                    "path": "/browser.txt",
                    "name": "renamed.txt",
                    "is_directory": false
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        let renamed = wait_for_remote_state(&mut socket, 6, "listing").await;
        assert!(
            renamed["entries"]
                .as_array()
                .unwrap()
                .iter()
                .any(|entry| entry["name"] == "renamed.txt")
        );
        assert!(!root.join("browser.txt").exists());
        assert_eq!(
            std::fs::read_to_string(root.join("renamed.txt")).unwrap(),
            edited_text
        );

        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-rename",
                    "id": 7,
                    "path": "/renamed.txt",
                    "name": "occupied.txt",
                    "is_directory": false
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        assert!(
            wait_for_remote_error(&mut socket, 7)
                .await
                .contains("already uses that name")
        );
        assert_eq!(
            std::fs::read_to_string(root.join("occupied.txt")).unwrap(),
            "preserve this file"
        );
        assert_eq!(
            std::fs::read_to_string(root.join("renamed.txt")).unwrap(),
            edited_text
        );

        std::fs::create_dir_all(root.join("old-folder/nested")).unwrap();
        std::fs::write(root.join("old-folder/nested/keep.txt"), b"folder contents").unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-rename",
                    "id": 8,
                    "path": "/old-folder",
                    "name": "renamed-folder",
                    "is_directory": true
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        let renamed_folder = wait_for_remote_state(&mut socket, 8, "listing").await;
        assert!(
            renamed_folder["entries"]
                .as_array()
                .unwrap()
                .iter()
                .any(|entry| {
                    entry["name"] == "renamed-folder" && entry["is_directory"] == true
                })
        );
        assert!(!root.join("old-folder").exists());
        assert_eq!(
            std::fs::read(root.join("renamed-folder/nested/keep.txt")).unwrap(),
            b"folder contents"
        );

        std::fs::create_dir(root.join("occupied-folder")).unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "remote-rename",
                    "id": 9,
                    "path": "/renamed-folder",
                    "name": "occupied-folder",
                    "is_directory": true
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();
        assert!(
            wait_for_remote_error(&mut socket, 9)
                .await
                .contains("already uses that name")
        );
        assert!(root.join("renamed-folder/nested/keep.txt").exists());
        assert!(root.join("occupied-folder").is_dir());

        let _ = socket
            .send(WsMessage::Text(r#"{"type":"close"}"#.into()))
            .await;
        gateway.abort();
        ssh.abort();
    }

    #[tokio::test]
    async fn browser_gateway_completes_keyboard_interactive_ssh_authentication() {
        run_browser_gateway_mfa("keyboard-interactive", "", false).await;
    }

    #[tokio::test]
    async fn browser_gateway_completes_password_then_ssh_mfa() {
        run_browser_gateway_mfa("password", TEST_SSH_PASSWORD, true).await;
    }

    async fn run_browser_gateway_mfa(
        authentication: &str,
        password: &str,
        password_requires_mfa: bool,
    ) {
        let ssh_listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let ssh_address = ssh_listener.local_addr().unwrap();
        let host_key = PrivateKey::random(&mut rand::rng(), Algorithm::Ed25519).unwrap();
        let fingerprint = host_key
            .public_key()
            .fingerprint(HashAlg::Sha256)
            .to_string();
        let mut ssh_config = server::Config::default();
        ssh_config.keys.push(host_key);
        let ssh = tokio::spawn(async move {
            let mut server = TestSshServer {
                password_requires_mfa,
            };
            server
                .run_on_socket(Arc::new(ssh_config), &ssh_listener)
                .await
                .unwrap();
        });

        let mut state = test_state();
        state.targets = Arc::new(HashSet::from([format!("127.0.0.1:{}", ssh_address.port())]));
        let (gateway_address, gateway) = start_test_server(state.clone()).await;
        let (ticket_status, _, ticket_body) = request_ticket(test_app(state)).await;
        assert_eq!(ticket_status, StatusCode::OK);
        let ticket: TicketResponse = serde_json::from_slice(&ticket_body).unwrap();
        let mut socket = connect_with_ticket(gateway_address, &ticket.ticket, TEST_ORIGIN)
            .await
            .unwrap();
        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "host": "127.0.0.1",
                    "port": ssh_address.port(),
                    "username": TEST_SSH_USERNAME,
                    "expected_fingerprint": fingerprint,
                    "password": password,
                    "authentication": authentication,
                    "rows": 28,
                    "columns": 96
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();

        let prompt = tokio::time::timeout(Duration::from_secs(5), async {
            loop {
                let message = socket
                    .next()
                    .await
                    .expect("gateway closed before requesting MFA")
                    .expect("gateway WebSocket failed before requesting MFA");
                if let WsMessage::Text(text) = message {
                    let status: serde_json::Value = serde_json::from_str(&text).unwrap();
                    assert_ne!(status["state"], "failed", "{}", status["message"]);
                    if status["state"] == "authentication" {
                        break status;
                    }
                }
            }
        })
        .await
        .expect("gateway did not request keyboard-interactive MFA in time");
        assert_eq!(prompt["name"], "Multi-factor authentication");
        assert_eq!(
            prompt["instructions"],
            "Enter the one-time code from your authenticator."
        );
        assert_eq!(prompt["prompt"], "Verification code:");
        assert_eq!(prompt["echo"], false);

        socket
            .send(WsMessage::Text(
                serde_json::json!({
                    "type": "auth-response",
                    "response": TEST_SSH_MFA_RESPONSE
                })
                .to_string()
                .into(),
            ))
            .await
            .unwrap();

        let mut initial_output = Vec::new();
        let mut reached_running = false;
        while !reached_running
            || !initial_output
                .windows(b"gateway-e2e-ready".len())
                .any(|part| part == b"gateway-e2e-ready")
        {
            let message = tokio::time::timeout(Duration::from_secs(5), socket.next())
                .await
                .expect("gateway did not complete SSH MFA in time")
                .expect("gateway closed before SSH MFA completed")
                .expect("gateway WebSocket failed during SSH MFA");
            match message {
                WsMessage::Text(text) => {
                    let status: serde_json::Value = serde_json::from_str(&text).unwrap();
                    assert_ne!(status["state"], "failed", "{}", status["message"]);
                    reached_running |= status["state"] == "running";
                }
                WsMessage::Binary(bytes) => initial_output.extend_from_slice(&bytes),
                _ => {}
            }
        }

        socket
            .send(WsMessage::Binary(b"browser-input".to_vec().into()))
            .await
            .unwrap();
        let echo = tokio::time::timeout(Duration::from_secs(5), socket.next())
            .await
            .expect("gateway did not echo browser terminal input in time")
            .expect("gateway closed before echoing terminal input")
            .expect("gateway WebSocket failed while echoing terminal input");
        assert!(matches!(echo, WsMessage::Binary(bytes) if bytes.as_ref() == b"browser-input"));

        socket
            .send(WsMessage::Text(r#"{"type":"close"}"#.into()))
            .await
            .unwrap();
        gateway.abort();
        ssh.abort();
    }
}
