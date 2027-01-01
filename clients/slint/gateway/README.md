<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG browser SSH gateway

This small server lets the Slint WebAssembly client open SSH sessions from a
browser. It is a separate, operator-managed service: the gateway connects to
SSH targets and therefore sees the password entered in the browser. Run only a
gateway you operate and trust. The service does not write passwords or access
tokens to its logs or persistent storage.

## Build and configure

Build the Linux server binary with Rust 1.96 or newer and Zig 0.17.x. Cargo
uses the vendored Ghostty terminal core, which builds from source on Linux:

```sh
cargo build --locked --release --manifest-path clients/slint/gateway/Cargo.toml
```

Run the gateway request and WebSocket flow tests with:

```sh
cargo test --locked --manifest-path clients/slint/gateway/Cargo.toml
```

These tests cover token and origin rejection, bounded ticket issuance, the
no-store ticket response, ticket expiry and single-use behavior, SSH target
allowlisting, protocol-v2 capability negotiation, bounded remote paths and
names, private upload staging permissions and cleanup, and complete password
and keyboard-interactive SSH sessions through the WebSocket gateway. The
session tests use in-process SSH servers and verify terminal output, input
forwarding, and an MFA challenge response without external services. An
in-process SSH/SFTP fixture also exercises browser-protocol directory listing,
upload, download, bounded text preview, and atomic text replacement through
the gateway and checks the exact transferred and saved bytes.

Set a strong token, the exact origins allowed to request tickets, and the
exact SSH `host:port` targets the gateway may contact:

```sh
export KWING_GATEWAY_LISTEN='127.0.0.1:8787'
export KWING_GATEWAY_TOKEN="$(openssl rand -hex 32)"
export KWING_GATEWAY_ORIGINS='https://client.example'
export KWING_GATEWAY_TARGETS='server.example:22,lab.example:22'
./clients/slint/gateway/target/release/kwing-ws-gateway
```

`KWING_GATEWAY_LISTEN` defaults to loopback. Keep the process bound to
loopback and put it behind an operator-managed TLS reverse proxy. The proxy
must forward `/api/ticket` and `/ws`, preserve the `Origin` header, and permit
WebSocket upgrades. Only the exact browser origins listed in
`KWING_GATEWAY_ORIGINS` and exact SSH targets listed in
`KWING_GATEWAY_TARGETS` are accepted. Each gateway token must contain at least
32 characters.

In the browser client, enter the HTTPS origin (for example
`https://gateway.example`) and the same gateway token. The user also enters
the SSH host, port, username, and SHA256 host-key fingerprint. The gateway
opens SSH only after the server presents that exact fingerprint. The browser
uses a 45-second, one-use WebSocket ticket and the gateway allows up to eight
active SSH sessions.

Configure proxy access logs to redact or omit the `/ws?ticket=...` query
string. Tickets expire quickly and are single-use, but they still grant the
holder a socket until consumed or expired. Restrict access to the token and
rotate it by restarting the gateway with a new value. Use proxy-side request
rate limits and operational monitoring appropriate to the deployment; the
gateway itself does not provide user accounts or a persistent identity store.

## Remote files

Protocol-v2 browser sessions can list remote directories, create folders,
delete reviewed empty folders, and upload or download one file at a time. File
transfers use 32 KiB WebSocket chunks, show byte progress in the browser, and
are capped at 64 MiB per file. Uploads are staged in gateway-owned temporary
directories with private Unix permissions;
the staging files are removed when the operation finishes or the session exits.
Existing SSH transport checks still apply, including host-key pinning and
remote symlink restrictions. Protocol-v1 clients continue to get terminal
access without the remote-file capability.

## Current scope

This gateway supports the browser client's independent terminal tabs, with one
gateway session per tab. Browser clients can use password authentication with
server-requested MFA, or keyboard-interactive authentication; MFA responses
remain in memory and are not logged or stored. The gateway does not provide
key-based SSH authentication, account management, durable host-key records,
audit storage, or multi-user policy. SFTP behavior still needs qualification
against deployed SSH/SFTP servers, and a browser deployment needs its own CSP,
accessible interaction surface, reconnect behavior, and real-browser
qualification. Do not expose the service without TLS.
