// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use anyhow::{Context, Result};
use sha2::{Digest, Sha256};
#[cfg(any(target_os = "android", target_os = "ios"))]
use std::sync::OnceLock;
use zeroize::Zeroizing;

const SERVICE: &str = "io.github.snapetech_org.kwing.ssh-password";
const SNIPPET_SECRET_SERVICE: &str = "io.github.snapetech_org.kwing.command-snippet-secret";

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

fn snippet_secret_account(snippet: &str, parameter: &str) -> Result<String> {
    if snippet.is_empty() || snippet.len() > 512 || parameter.is_empty() || parameter.len() > 64 {
        anyhow::bail!("Snippet and parameter names exceed the credential identity limits");
    }
    let identity =
        serde_json::to_string(&(snippet, parameter)).context("encode snippet secret identity")?;
    let digest = Sha256::digest(identity.as_bytes());
    let account = digest
        .iter()
        .map(|byte| format!("{byte:02x}"))
        .collect::<String>();
    Ok(format!("sha256:{account}"))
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

fn snippet_secret_entry(snippet: &str, parameter: &str) -> Result<NativeEntry> {
    #[cfg(any(target_os = "android", target_os = "ios"))]
    ensure_store()?;
    NativeEntry::new(
        SNIPPET_SECRET_SERVICE,
        &snippet_secret_account(snippet, parameter)?,
    )
    .context("open native snippet secret")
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

pub fn load_snippet_secret(snippet: &str, parameter: &str) -> Result<Option<Zeroizing<String>>> {
    match snippet_secret_entry(snippet, parameter)?.get_password() {
        Ok(secret) => Ok(Some(Zeroizing::new(secret))),
        Err(NativeError::NoEntry) => Ok(None),
        Err(error) => Err(error).context("read native snippet secret"),
    }
}

pub fn save_snippet_secret(snippet: &str, parameter: &str, secret: &str) -> Result<()> {
    if secret.is_empty() || secret.len() > 64 * 1024 {
        anyhow::bail!("Saved snippet secrets must be between 1 and 65536 bytes");
    }
    snippet_secret_entry(snippet, parameter)?
        .set_password(secret)
        .context("save snippet secret in native credential storage")
}

pub fn forget_snippet_secret(snippet: &str, parameter: &str) -> Result<()> {
    match snippet_secret_entry(snippet, parameter)?.delete_credential() {
        Ok(()) | Err(NativeError::NoEntry) => Ok(()),
        Err(error) => Err(error).context("remove native snippet secret"),
    }
}

#[cfg(test)]
mod tests {
    use super::{
        account, forget, forget_snippet_secret, load, load_snippet_secret, save,
        save_snippet_secret, snippet_secret_account,
    };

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
    fn snippet_secret_identity_keeps_names_distinct_and_bounded() {
        let first = snippet_secret_account("Deploy", "token").unwrap();
        assert_ne!(first, snippet_secret_account("Deploy", "password").unwrap());
        assert_ne!(first, snippet_secret_account("Backup", "token").unwrap());
        assert!(!first.contains("Deploy"));
        assert!(snippet_secret_account("", "token").is_err());
        assert!(snippet_secret_account("Deploy", "").is_err());
        assert!(snippet_secret_account(&"x".repeat(513), "token").is_err());
        assert!(snippet_secret_account("Deploy", &"x".repeat(65)).is_err());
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

    #[test]
    fn native_snippet_secret_store_round_trips_when_qualified() {
        if std::env::var("KWING_TEST_NATIVE_CREDENTIAL_STORE").as_deref() != Ok("1") {
            return;
        }

        let snippet = format!("credential-test-{}", std::process::id());
        let parameter = "token";
        let secret = "temporary snippet credential-store qualification value";

        struct Cleanup(String);
        impl Drop for Cleanup {
            fn drop(&mut self) {
                let _ = forget_snippet_secret(&self.0, "token");
            }
        }

        let cleanup = Cleanup(snippet.clone());
        forget_snippet_secret(&snippet, parameter).expect("clear stale snippet credential");
        assert!(
            load_snippet_secret(&snippet, parameter)
                .expect("read empty snippet credential")
                .is_none()
        );
        save_snippet_secret(&snippet, parameter, secret).expect("save snippet credential");
        let loaded = load_snippet_secret(&snippet, parameter)
            .expect("read snippet credential")
            .expect("saved snippet credential is present");
        assert_eq!(loaded.as_str(), secret);
        drop(loaded);
        forget_snippet_secret(&snippet, parameter).expect("remove snippet credential");
        assert!(
            load_snippet_secret(&snippet, parameter)
                .expect("read removed snippet credential")
                .is_none()
        );
        drop(cleanup);
    }
}
