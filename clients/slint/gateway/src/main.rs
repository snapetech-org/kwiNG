// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
use axum::extract::ws::{Message, WebSocket, WebSocketUpgrade};
use axum::extract::{Query, State};
use axum::http::header::{AUTHORIZATION, CACHE_CONTROL, ORIGIN};
use axum::http::{HeaderMap, HeaderValue, Method, Request, StatusCode};
use axum::response::{IntoResponse, Response};
use axum::routing::{get, post};
use axum::{Json, Router};
use kwing_slint_client::session::{
    AuthenticationMethod, AuthenticationPrompt, SessionTransport, TransportState, spawn_ssh_session,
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
}

#[derive(Deserialize)]
struct ControlRequest {
    #[serde(rename = "type")]
    kind: String,
    rows: Option<u16>,
    columns: Option<u16>,
    response: Option<String>,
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
    use axum::body::{Body, to_bytes};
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
                    "columns": 96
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
                .expect("gateway did not send SSH startup output in time")
                .expect("gateway closed before SSH startup completed")
                .expect("gateway WebSocket failed during SSH startup");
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
