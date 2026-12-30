// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
use axum::extract::ws::{Message, WebSocket, WebSocketUpgrade};
use axum::extract::{Query, State};
use axum::http::header::{AUTHORIZATION, CACHE_CONTROL, ORIGIN};
use axum::http::{HeaderMap, HeaderValue, Method, StatusCode};
use axum::response::{IntoResponse, Response};
use axum::routing::{get, post};
use axum::{Json, Router};
use kwing_slint_client::session::{
    AuthenticationMethod, SessionTransport, TransportState, spawn_ssh_session,
};
use serde::{Deserialize, Serialize};
use std::collections::{HashMap, HashSet};
use std::env;
use std::net::SocketAddr;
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

#[derive(Clone)]
struct GatewayState {
    token: Arc<Zeroizing<String>>,
    origins: Arc<HashSet<String>>,
    targets: Arc<HashSet<String>>,
    tickets: Arc<Mutex<HashMap<String, Instant>>>,
    active: Arc<Semaphore>,
}

#[derive(Serialize)]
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
    rows: u16,
    columns: u16,
}

#[derive(Deserialize)]
struct ControlRequest {
    #[serde(rename = "type")]
    kind: String,
    rows: Option<u16>,
    columns: Option<u16>,
}

#[derive(Serialize)]
struct StatusMessage<'a> {
    #[serde(rename = "type")]
    kind: &'static str,
    state: &'a str,
    message: &'a str,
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
    let cors = CorsLayer::new()
        .allow_origin(AllowOrigin::list(allowed_origins))
        .allow_methods([Method::POST])
        .allow_headers([AUTHORIZATION]);
    let app = Router::new()
        .route("/health", get(health))
        .route("/api/ticket", post(issue_ticket))
        .route("/ws", get(upgrade_socket))
        .layer(cors)
        .with_state(state);

    info!(%bind_address, "starting kwiNG secure WebSocket gateway");
    let listener = tokio::net::TcpListener::bind(bind_address).await?;
    axum::serve(listener, app).await?;
    Ok(())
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

    let mut transport: Box<dyn SessionTransport> = match spawn_ssh_session(
        request.host,
        request.port,
        request.username,
        request.expected_fingerprint,
        request.password,
        AuthenticationMethod::PasswordOnly,
        None,
        None,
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
                        }
                        TransportState::Closed => {
                            let _ = send_status(&mut socket, "closed", "SSH session closed").await;
                            break 'session;
                        }
                        TransportState::Failed(_) => {
                            let _ = send_status(&mut socket, "failed", "SSH connection or authentication failed").await;
                            break 'session;
                        }
                        TransportState::AwaitingAuthentication(_) => {
                            let _ = send_status(&mut socket, "failed", "keyboard-interactive authentication is not supported by the browser gateway").await;
                            break 'session;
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
    })
    .unwrap_or_else(|_| {
        "{\"type\":\"status\",\"state\":\"failed\",\"message\":\"status encoding failed\"}"
            .to_owned()
    });
    socket.send(Message::Text(payload.into())).await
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
}
