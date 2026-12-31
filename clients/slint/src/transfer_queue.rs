// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
//! Private, endpoint-scoped native desktop transfer journals.

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs::{self, File, OpenOptions};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

const MAX_JOURNAL_BYTES: u64 = 64 * 1024;
const MAX_QUEUE_ITEMS: usize = 128;
const MAX_PATH_BYTES: usize = 4096;
const FORMAT_VERSION: u8 = 1;

#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub(crate) enum Direction {
    Upload,
    Download,
}

#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub(crate) enum State {
    Queued,
    Transferring,
    Interrupted,
    Failed,
}

#[derive(Clone, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct Entry {
    pub id: String,
    pub direction: Direction,
    pub remote_path: String,
    pub local_path: PathBuf,
    pub overwrite: bool,
    pub size_bytes: u64,
    pub modified_unix_nanos: Option<u128>,
    pub state: State,
    pub error: Option<String>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Journal {
    version: u8,
    queue: Vec<Entry>,
}

/// Holds an OS advisory lock for the lifetime of the open endpoint queue.
pub(crate) struct TransferQueue {
    path: PathBuf,
    _lock: File,
    entries: Vec<Entry>,
}

impl TransferQueue {
    pub fn open(host: &str, port: u16, username: &str, fingerprint: &str) -> Result<Self, String> {
        let base = config_dir()
            .ok_or_else(|| "Private transfer queue storage is unavailable.".to_owned())?;
        Self::open_at(
            &base.join("kwing-slint/sftp-queues-v1"),
            host,
            port,
            username,
            fingerprint,
        )
    }

    fn open_at(
        directory: &Path,
        host: &str,
        port: u16,
        username: &str,
        fingerprint: &str,
    ) -> Result<Self, String> {
        fs::create_dir_all(directory)
            .map_err(|_| "Could not create private transfer queue storage.".to_owned())?;
        if fs::symlink_metadata(directory)
            .map_err(|_| "Could not inspect private transfer queue storage.".to_owned())?
            .file_type()
            .is_symlink()
        {
            return Err("Private transfer queue storage cannot be a symbolic link.".to_owned());
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            fs::set_permissions(directory, fs::Permissions::from_mode(0o700))
                .map_err(|_| "Could not protect private transfer queue storage.".to_owned())?;
        }

        let endpoint = endpoint_key(host, port, username, fingerprint);
        let path = directory.join(format!("{endpoint}.json"));
        let lock_path = directory.join(format!("{endpoint}.lock"));
        if fs::symlink_metadata(&lock_path).is_ok_and(|metadata| metadata.file_type().is_symlink())
        {
            return Err("The endpoint transfer queue lock is unsafe.".to_owned());
        }
        let lock = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .open(lock_path)
            .map_err(|_| "Could not open the endpoint transfer queue lock.".to_owned())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            lock.set_permissions(fs::Permissions::from_mode(0o600))
                .map_err(|_| "Could not protect the endpoint transfer queue lock.".to_owned())?;
        }
        lock.try_lock().map_err(|_| {
            "Another window already owns this endpoint's transfer queue.".to_owned()
        })?;

        let mut queue = Self {
            path,
            _lock: lock,
            entries: Vec::new(),
        };
        queue.read()?;
        let mut recovered = false;
        for entry in &mut queue.entries {
            if entry.state == State::Transferring {
                entry.state = State::Interrupted;
                entry.error = Some("The app closed while this transfer was running.".to_owned());
                recovered = true;
            }
        }
        if recovered {
            queue.write()?;
        }
        Ok(queue)
    }

    pub fn discard_saved(
        host: &str,
        port: u16,
        username: &str,
        fingerprint: &str,
    ) -> Result<bool, String> {
        let base = config_dir()
            .ok_or_else(|| "Private transfer queue storage is unavailable.".to_owned())?;
        Self::discard_at(
            &base.join("kwing-slint/sftp-queues-v1"),
            host,
            port,
            username,
            fingerprint,
        )
    }

    fn discard_at(
        directory: &Path,
        host: &str,
        port: u16,
        username: &str,
        fingerprint: &str,
    ) -> Result<bool, String> {
        fs::create_dir_all(directory)
            .map_err(|_| "Could not create private transfer queue storage.".to_owned())?;
        let metadata = fs::symlink_metadata(directory)
            .map_err(|_| "Could not inspect private transfer queue storage.".to_owned())?;
        if metadata.file_type().is_symlink() || !metadata.is_dir() {
            return Err("Private transfer queue storage is unsafe.".to_owned());
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            fs::set_permissions(directory, fs::Permissions::from_mode(0o700))
                .map_err(|_| "Could not protect private transfer queue storage.".to_owned())?;
        }

        let endpoint = endpoint_key(host, port, username, fingerprint);
        let path = directory.join(format!("{endpoint}.json"));
        let lock_path = directory.join(format!("{endpoint}.lock"));
        if fs::symlink_metadata(&lock_path).is_ok_and(|metadata| metadata.file_type().is_symlink())
        {
            return Err("The endpoint transfer queue lock is unsafe.".to_owned());
        }
        let lock = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .open(lock_path)
            .map_err(|_| "Could not open the endpoint transfer queue lock.".to_owned())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            lock.set_permissions(fs::Permissions::from_mode(0o600))
                .map_err(|_| "Could not protect the endpoint transfer queue lock.".to_owned())?;
        }
        lock.try_lock().map_err(|_| {
            "Another window already owns this endpoint's transfer queue.".to_owned()
        })?;

        let metadata = match fs::symlink_metadata(&path) {
            Ok(metadata) => metadata,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(false),
            Err(_) => return Err("Could not inspect the saved transfer queue.".to_owned()),
        };
        if metadata.file_type().is_symlink() || !metadata.is_file() {
            return Err("The saved transfer queue is not a regular file.".to_owned());
        }
        fs::remove_file(&path)
            .map_err(|_| "Could not remove the saved transfer queue.".to_owned())?;
        Ok(true)
    }

    pub fn entries(&self) -> &[Entry] {
        &self.entries
    }

    pub fn add(&mut self, entry: Entry) -> Result<(), String> {
        if self.entries.len() >= MAX_QUEUE_ITEMS {
            return Err("The transfer queue is limited to 128 items.".to_owned());
        }
        validate_entry(&entry)?;
        if self
            .entries
            .iter()
            .any(|current| current.id == entry.id || same_destination(current, &entry))
        {
            return Err("A transfer for this destination is already queued.".to_owned());
        }
        self.entries.push(entry);
        if let Err(error) = self.write() {
            self.entries.pop();
            return Err(error);
        }
        Ok(())
    }

    pub fn update(&mut self, id: &str, state: State, error: Option<String>) -> Result<(), String> {
        let index = self
            .entries
            .iter()
            .position(|entry| entry.id == id)
            .ok_or_else(|| "The queued transfer no longer exists.".to_owned())?;
        let previous = self.entries[index].clone();
        self.entries[index].state = state;
        self.entries[index].error = error.map(|value| {
            value
                .chars()
                .filter(|character| !character.is_control())
                .take(1024)
                .collect()
        });
        if let Err(error) = self.write() {
            self.entries[index] = previous;
            return Err(error);
        }
        Ok(())
    }

    pub fn remove(&mut self, id: &str) -> Result<bool, String> {
        let Some(index) = self.entries.iter().position(|entry| entry.id == id) else {
            return Ok(false);
        };
        if self.entries[index].state == State::Transferring {
            return Err("An active transfer cannot be removed.".to_owned());
        }
        let previous = self.entries.remove(index);
        if let Err(error) = self.write() {
            self.entries.insert(index, previous);
            return Err(error);
        }
        Ok(true)
    }

    fn read(&mut self) -> Result<(), String> {
        let metadata = match fs::symlink_metadata(&self.path) {
            Ok(metadata) => metadata,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(()),
            Err(_) => return Err("Could not inspect the saved transfer queue.".to_owned()),
        };
        if metadata.file_type().is_symlink()
            || !metadata.is_file()
            || metadata.len() > MAX_JOURNAL_BYTES
        {
            return Err("The saved transfer queue is unsafe or too large.".to_owned());
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            if metadata.permissions().mode() & 0o077 != 0 {
                return Err("The saved transfer queue has unsafe permissions.".to_owned());
            }
        }
        let file = File::open(&self.path)
            .map_err(|_| "Could not read the saved transfer queue.".to_owned())?;
        let mut raw = Vec::with_capacity(metadata.len() as usize);
        file.take(MAX_JOURNAL_BYTES + 1)
            .read_to_end(&mut raw)
            .map_err(|_| "Could not read the saved transfer queue.".to_owned())?;
        if raw.len() as u64 > MAX_JOURNAL_BYTES {
            return Err("The saved transfer queue is too large.".to_owned());
        }
        let journal: Journal = serde_json::from_slice(&raw)
            .map_err(|_| "The saved transfer queue is damaged or unsupported.".to_owned())?;
        if journal.version != FORMAT_VERSION || journal.queue.len() > MAX_QUEUE_ITEMS {
            return Err("The saved transfer queue is damaged or unsupported.".to_owned());
        }
        let mut ids = std::collections::HashSet::new();
        let mut destinations = std::collections::HashSet::new();
        for entry in &journal.queue {
            validate_entry(entry)?;
            let destination = destination_key(entry);
            if !ids.insert(entry.id.as_str()) || !destinations.insert(destination) {
                return Err("The saved transfer queue contains duplicate entries.".to_owned());
            }
        }
        self.entries = journal.queue;
        Ok(())
    }

    fn write(&self) -> Result<(), String> {
        let journal = Journal {
            version: FORMAT_VERSION,
            queue: self.entries.clone(),
        };
        let raw = serde_json::to_vec(&journal)
            .map_err(|_| "Could not encode the transfer queue.".to_owned())?;
        if raw.len() as u64 > MAX_JOURNAL_BYTES {
            return Err("The saved transfer queue would exceed its size limit.".to_owned());
        }
        let temporary = self.path.with_extension(format!("{}.tmp", next_suffix()));
        let mut options = OpenOptions::new();
        options.write(true).create_new(true);
        let mut file = options
            .open(&temporary)
            .map_err(|_| "Could not create a private transfer queue update.".to_owned())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            if file
                .set_permissions(fs::Permissions::from_mode(0o600))
                .is_err()
            {
                let _ = fs::remove_file(&temporary);
                return Err("Could not protect the transfer queue update.".to_owned());
            }
        }
        if file.write_all(&raw).is_err() || file.sync_all().is_err() {
            let _ = fs::remove_file(&temporary);
            return Err("Could not save the private transfer queue.".to_owned());
        }
        drop(file);
        if fs::symlink_metadata(&self.path).is_ok_and(|metadata| metadata.file_type().is_symlink())
            || fs::rename(&temporary, &self.path).is_err()
        {
            let _ = fs::remove_file(&temporary);
            return Err("Could not atomically update the private transfer queue.".to_owned());
        }
        Ok(())
    }
}

fn validate_entry(entry: &Entry) -> Result<(), String> {
    if entry.id.is_empty()
        || entry.id.len() > 96
        || entry.id.chars().any(char::is_control)
        || entry.remote_path.is_empty()
        || entry.remote_path.len() > MAX_PATH_BYTES
        || entry.remote_path.chars().any(char::is_control)
        || !entry.local_path.is_absolute()
        || entry.local_path.as_os_str().len() > MAX_PATH_BYTES
        || entry.size_bytes > crate::remote_files::MAX_REMOTE_TRANSFER_BYTES
        || entry
            .error
            .as_ref()
            .is_some_and(|error| error.len() > 1024 || error.chars().any(char::is_control))
    {
        return Err("The transfer queue entry is invalid.".to_owned());
    }
    Ok(())
}

fn endpoint_key(host: &str, port: u16, username: &str, fingerprint: &str) -> String {
    let identity = format!("{host}\0{port}\0{username}\0{fingerprint}");
    let digest = Sha256::digest(identity.as_bytes());
    let mut output = String::with_capacity(64);
    for byte in digest {
        use std::fmt::Write as _;
        let _ = write!(&mut output, "{byte:02x}");
    }
    output
}

pub(crate) fn new_id() -> String {
    format!("transfer-{}", next_suffix())
}

fn destination_key(entry: &Entry) -> String {
    match entry.direction {
        Direction::Upload => format!("upload:{}", entry.remote_path),
        Direction::Download => format!("download:{}", entry.local_path.display()),
    }
}

fn same_destination(left: &Entry, right: &Entry) -> bool {
    left.id == right.id || destination_key(left) == destination_key(right)
}

fn next_suffix() -> String {
    static SEQUENCE: AtomicU64 = AtomicU64::new(1);
    let timestamp = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    format!(
        "{}-{timestamp}-{}",
        std::process::id(),
        SEQUENCE.fetch_add(1, Ordering::Relaxed)
    )
}

fn config_dir() -> Option<PathBuf> {
    #[cfg(target_os = "windows")]
    let base = std::env::var_os("APPDATA").map(PathBuf::from)?;
    #[cfg(target_vendor = "apple")]
    let base = PathBuf::from(std::env::var_os("HOME")?).join("Library/Application Support");
    #[cfg(not(any(target_os = "windows", target_vendor = "apple")))]
    let base = std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .filter(|path| path.is_absolute())
        .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))?;
    base.is_absolute().then_some(base)
}

#[cfg(test)]
mod tests {
    use super::{Direction, Entry, State, TransferQueue, endpoint_key};
    use std::path::PathBuf;
    use std::sync::atomic::{AtomicU64, Ordering};

    fn temporary_directory() -> PathBuf {
        static SEQUENCE: AtomicU64 = AtomicU64::new(1);
        let path = std::env::temp_dir().join(format!(
            "kwing-slint-transfer-queue-{}-{}",
            std::process::id(),
            SEQUENCE.fetch_add(1, Ordering::Relaxed)
        ));
        std::fs::create_dir(&path).expect("create task-owned test directory");
        path
    }

    fn entry() -> Entry {
        Entry {
            id: "entry-1".to_owned(),
            direction: Direction::Upload,
            remote_path: "/srv/release.tar".to_owned(),
            local_path: std::env::temp_dir().join("release.tar"),
            overwrite: false,
            size_bytes: 42,
            modified_unix_nanos: Some(1),
            state: State::Queued,
            error: None,
        }
    }

    #[test]
    fn endpoint_keys_are_stable_scoped_and_do_not_expose_identity() {
        let key = endpoint_key("build.example", 22, "builder", "SHA256:pin");
        assert_eq!(
            key,
            endpoint_key("build.example", 22, "builder", "SHA256:pin")
        );
        assert_ne!(
            key,
            endpoint_key("build.example", 23, "builder", "SHA256:pin")
        );
        assert!(!key.contains("build"));
        assert_eq!(key.len(), 64);
    }

    #[test]
    fn queue_recovers_interrupted_entries_without_starting_them() {
        let directory = temporary_directory();
        let mut queue =
            TransferQueue::open_at(&directory, "host", 22, "user", "pin").expect("open queue");
        let mut queued = entry();
        queued.state = State::Transferring;
        queue.add(queued).expect("persist active entry");
        drop(queue);

        let recovered =
            TransferQueue::open_at(&directory, "host", 22, "user", "pin").expect("recover queue");
        assert_eq!(recovered.entries().len(), 1);
        assert_eq!(recovered.entries()[0].state, State::Interrupted);
        assert!(recovered.entries()[0].error.is_some());
        drop(recovered);
        std::fs::remove_dir_all(directory).expect("remove task-owned test directory");
    }

    #[test]
    fn queue_rejects_duplicate_destinations_and_persists_removal() {
        let directory = temporary_directory();
        let mut queue =
            TransferQueue::open_at(&directory, "host", 22, "user", "pin").expect("open queue");
        queue.add(entry()).expect("add entry");
        let mut duplicate = entry();
        duplicate.id = "entry-2".to_owned();
        assert!(queue.add(duplicate).is_err());
        assert!(queue.remove("entry-1").expect("remove entry"));
        drop(queue);
        let recovered =
            TransferQueue::open_at(&directory, "host", 22, "user", "pin").expect("reopen queue");
        assert!(recovered.entries().is_empty());
        drop(recovered);
        std::fs::remove_dir_all(directory).expect("remove task-owned test directory");
    }

    #[test]
    fn endpoint_lock_excludes_a_second_window_until_the_owner_closes() {
        let directory = temporary_directory();
        let queue = TransferQueue::open_at(&directory, "host", 22, "user", "pin")
            .expect("open first endpoint queue");
        assert!(TransferQueue::open_at(&directory, "host", 22, "user", "pin").is_err());
        drop(queue);
        let reopened = TransferQueue::open_at(&directory, "host", 22, "user", "pin")
            .expect("open endpoint queue after the owner closes");
        drop(reopened);
        std::fs::remove_dir_all(directory).expect("remove task-owned test directory");
    }

    #[test]
    fn reviewed_discard_removes_only_the_saved_journal() {
        let directory = temporary_directory();
        let stage = directory.join("release.tar.stage");
        let journal = directory.join(format!("{}.json", endpoint_key("host", 22, "user", "pin")));
        std::fs::write(&stage, b"partial transfer").expect("create transfer stage");
        std::fs::write(&journal, b"damaged journal").expect("create damaged journal");

        assert!(
            TransferQueue::discard_at(&directory, "host", 22, "user", "pin")
                .expect("discard reviewed journal")
        );
        assert!(!journal.exists());
        assert_eq!(
            std::fs::read(&stage).expect("transfer stage remains"),
            b"partial transfer"
        );
        assert!(
            !TransferQueue::discard_at(&directory, "host", 22, "user", "pin")
                .expect("empty journal is already discarded")
        );
        std::fs::remove_dir_all(directory).expect("remove task-owned test directory");
    }

    #[cfg(unix)]
    #[test]
    fn reviewed_discard_refuses_a_symlinked_journal() {
        let directory = temporary_directory();
        let target = directory.join("preserve.json");
        let journal = directory.join(format!("{}.json", endpoint_key("host", 22, "user", "pin")));
        std::fs::write(&target, b"preserve linked data").expect("create preserved target");
        std::os::unix::fs::symlink(&target, &journal).expect("create journal symlink");

        assert!(TransferQueue::discard_at(&directory, "host", 22, "user", "pin").is_err());
        assert_eq!(
            std::fs::read(&target).expect("target remains"),
            b"preserve linked data"
        );
        assert!(
            std::fs::symlink_metadata(&journal)
                .expect("symlink remains")
                .file_type()
                .is_symlink()
        );
        std::fs::remove_dir_all(directory).expect("remove task-owned test directory");
    }
}
