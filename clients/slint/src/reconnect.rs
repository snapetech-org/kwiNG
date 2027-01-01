// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

/// Non-secret route details that let a user reconnect a lost SSH session.
/// Authentication material and one-shot startup commands are deliberately
/// excluded and must be supplied or reviewed again for every new connection.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ReconnectDetails {
    pub gateway_url: Option<String>,
    pub host: String,
    pub port: u16,
    pub username: String,
    pub expected_fingerprint: String,
    pub private_session: bool,
}

impl ReconnectDetails {
    pub(crate) fn remote_preview_identity(&self) -> String {
        format!(
            "{}@{}:{} · {}",
            self.username, self.host, self.port, self.expected_fingerprint
        )
    }
}
