// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use anyhow::{Context, Result};
#[cfg(any(target_os = "android", target_os = "ios"))]
use std::sync::OnceLock;
use zeroize::Zeroizing;

const SERVICE: &str = "io.github.snapetech_org.kwing.ssh-password";

#[cfg(not(any(target_os = "android", target_os = "ios")))]
type NativeEntry = keyring::Entry;
#[cfg(any(target_os = "android", target_os = "ios"))]
type NativeEntry = keyring_core::Entry;

#[cfg(not(any(target_os = "android", target_os = "ios")))]
type NativeError = keyring::Error;
#[cfg(any(target_os = "android", target_os = "ios"))]
type NativeError = keyring_core::Error;

#[cfg(any(target_os = "android", target_os = "ios"))]
static STORE: OnceLock<std::result::Result<(), String>> = OnceLock::new();

fn account(host: &str, port: u16, username: &str) -> Result<String> {
    if host.is_empty() || host.len() > 1024 || username.is_empty() || username.len() > 1024 {
        anyhow::bail!("SSH host and user must be between 1 and 1024 bytes");
    }
    serde_json::to_string(&(host, port, username)).context("encode SSH credential identity")
}

#[cfg(any(target_os = "android", target_os = "ios"))]
fn ensure_store() -> Result<()> {
    let result = STORE.get_or_init(|| {
        #[cfg(target_os = "android")]
        let store = android_native_keyring_store::Store::new();
        #[cfg(target_os = "ios")]
        let store = apple_native_keyring_store::protected::Store::new();

        store
            .map(|store| keyring_core::set_default_store(store))
            .map_err(|error| error.to_string())
    });
    result.clone().map_err(anyhow::Error::msg)
}

fn entry(host: &str, port: u16, username: &str) -> Result<NativeEntry> {
    #[cfg(any(target_os = "android", target_os = "ios"))]
    ensure_store()?;
    NativeEntry::new(SERVICE, &account(host, port, username)?).context("open native credential")
}

pub fn load(host: &str, port: u16, username: &str) -> Result<Option<Zeroizing<String>>> {
    match entry(host, port, username)?.get_password() {
        Ok(password) => Ok(Some(Zeroizing::new(password))),
        Err(NativeError::NoEntry) => Ok(None),
        Err(error) => Err(error).context("read native credential"),
    }
}

pub fn save(host: &str, port: u16, username: &str, password: &str) -> Result<()> {
    if password.is_empty() || password.len() > 64 * 1024 {
        anyhow::bail!("SSH password must be between 1 and 65536 bytes");
    }
    entry(host, port, username)?
        .set_password(password)
        .context("save SSH password in native credential storage")
}

pub fn forget(host: &str, port: u16, username: &str) -> Result<()> {
    match entry(host, port, username)?.delete_credential() {
        Ok(()) | Err(NativeError::NoEntry) => Ok(()),
        Err(error) => Err(error).context("remove native credential"),
    }
}

#[cfg(test)]
mod tests {
    use super::{account, forget, load, save};

    #[test]
    fn credential_identity_keeps_hosts_ports_and_users_distinct() {
        let first = account("example.test", 22, "alice").unwrap();
        assert_ne!(first, account("example.test", 2222, "alice").unwrap());
        assert_ne!(first, account("example.test", 22, "bob").unwrap());
        assert_ne!(first, account("other.test", 22, "alice").unwrap());
    }

    #[test]
    fn credential_identity_rejects_empty_or_unbounded_fields() {
        assert!(account("", 22, "alice").is_err());
        assert!(account("example.test", 22, "").is_err());
        assert!(account(&"x".repeat(1025), 22, "alice").is_err());
    }

    #[test]
    fn native_credential_store_round_trips_when_qualified() {
        if std::env::var("KWING_TEST_NATIVE_CREDENTIAL_STORE").as_deref() != Ok("1") {
            return;
        }

        struct Cleanup {
            host: String,
            port: u16,
            username: String,
        }
        impl Drop for Cleanup {
            fn drop(&mut self) {
                let _ = forget(&self.host, self.port, &self.username);
            }
        }

        let host = format!("kwing-slint-test-{}.invalid", std::process::id());
        let port = 22;
        let username = format!("credential-test-{}", std::process::id());
        let password = "temporary credential-store qualification value";
        let cleanup = Cleanup {
            host: host.clone(),
            port,
            username: username.clone(),
        };

        forget(&host, port, &username).expect("clear stale qualification credential");
        assert!(
            load(&host, port, &username)
                .expect("read empty qualification credential")
                .is_none()
        );
        save(&host, port, &username, password).expect("save qualification credential");
        let loaded = load(&host, port, &username)
            .expect("read qualification credential")
            .expect("saved credential is present");
        assert_eq!(loaded.as_str(), password);
        drop(loaded);
        forget(&host, port, &username).expect("remove qualification credential");
        assert!(
            load(&host, port, &username)
                .expect("read removed qualification credential")
                .is_none()
        );
        drop(cleanup);
    }
}
