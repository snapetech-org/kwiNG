// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

//! Native desktop runbook checkpoint and command execution primitives.
//!
//! A checkpoint contains recipe identity, execution binding, and step or
//! rollback progress. It never stores commands, entered input values, or output.

use super::{InputKind, Runbook, Step, StepKind, ordered_steps, revision};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::{BTreeMap, BTreeSet};
use std::fs::{self, File, OpenOptions};
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

const FORMAT: &str = "kwing-runbook-progress";
const VERSION: u8 = 2;
const MAX_JOURNAL_BYTES: usize = 64 * 1024;
const MAX_OUTPUT_BYTES: usize = 64 * 1024;
static RUN_COUNTER: AtomicU64 = AtomicU64::new(0);

#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum StepState {
    Pending,
    Running,
    Awaiting,
    Done,
    Failed,
    Uncertain,
    Skipped,
}

impl StepState {
    fn terminal(self) -> bool {
        matches!(self, Self::Done | Self::Skipped)
    }
}

#[derive(Clone, Copy, Debug, Default, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum RollbackState {
    #[default]
    NotStarted,
    Pending,
    Running,
    Done,
    Failed,
    Uncertain,
    Skipped,
}

impl RollbackState {
    pub fn label(self) -> &'static str {
        match self {
            Self::NotStarted => "not started",
            Self::Pending => "pending",
            Self::Running => "running",
            Self::Done => "done",
            Self::Failed => "failed",
            Self::Uncertain => "uncertain",
            Self::Skipped => "skipped",
        }
    }
}

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct ProgressRow {
    state: StepState,
    attempts: u16,
    exit_code: i32,
    #[serde(default)]
    rollback_state: RollbackState,
    #[serde(default)]
    rollback_attempts: u16,
    #[serde(default = "no_exit_code")]
    rollback_exit_code: i32,
}

fn no_exit_code() -> i32 {
    -1
}

impl ProgressRow {
    fn pending() -> Self {
        Self {
            state: StepState::Pending,
            attempts: 0,
            exit_code: -1,
            rollback_state: RollbackState::NotStarted,
            rollback_attempts: 0,
            rollback_exit_code: -1,
        }
    }
}

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Journal {
    format: String,
    version: u8,
    name: String,
    revision: String,
    directory: String,
    shell: String,
    run_id: String,
    updated_unix_seconds: u64,
    input_digest: String,
    states: Vec<ProgressRow>,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct StepProgress {
    pub index: usize,
    pub label: String,
    pub kind: StepKind,
    pub state: StepState,
    pub attempts: u16,
    pub exit_code: i32,
    pub blocked_by: Vec<String>,
    pub has_rollback: bool,
    pub rollback_state: RollbackState,
    pub rollback_attempts: u16,
    pub rollback_exit_code: i32,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct CheckpointPreview {
    pub exists: bool,
    pub valid: bool,
    pub name: String,
    pub revision: String,
    pub directory: String,
    pub shell: String,
    pub states: Vec<StepState>,
    pub rollback_states: Vec<RollbackState>,
    /// Hash of the exact saved bytes. A discard must present this value again.
    pub token: String,
}

#[derive(Debug)]
pub struct CommandOutcome {
    pub exit_code: i32,
    pub timed_out: bool,
    pub cancelled: bool,
    /// A descendant kept a pipe open after the owned process group ended.
    /// The output reader was detached after a bounded drain period.
    pub output_incomplete: bool,
    /// Bounded, transient output for the active UI only. Never persisted.
    pub stdout: String,
    pub stderr: String,
}

pub struct Execution {
    runbook: Runbook,
    revision: String,
    directory: PathBuf,
    shell: PathBuf,
    run_id: String,
    bindings: BTreeMap<String, String>,
    journal_path: PathBuf,
    _lock: File,
    states: Vec<ProgressRow>,
    healthy: bool,
}

pub fn default_shell() -> Result<PathBuf, &'static str> {
    #[cfg(windows)]
    let candidates = ["pwsh.exe", "powershell.exe"];
    #[cfg(not(windows))]
    let candidates = ["sh"];
    for candidate in candidates {
        if let Some(path) = find_executable(candidate)
            && let Ok(canonical) = fs::canonicalize(path)
        {
            return Ok(canonical);
        }
    }
    Err("A supported local command shell was not found.")
}

fn find_executable(name: &str) -> Option<PathBuf> {
    std::env::split_paths(&std::env::var_os("PATH")?)
        .map(|directory| directory.join(name))
        .find(|path| path.is_file())
}

fn data_directory() -> Option<PathBuf> {
    #[cfg(windows)]
    let root = std::env::var_os("LOCALAPPDATA").map(PathBuf::from);
    #[cfg(target_vendor = "apple")]
    let root = std::env::var_os("HOME")
        .map(PathBuf::from)
        .map(|path| path.join("Library/Application Support"));
    #[cfg(all(not(windows), not(target_vendor = "apple")))]
    let root = std::env::var_os("XDG_DATA_HOME")
        .map(PathBuf::from)
        .filter(|path| path.is_absolute())
        .or_else(|| {
            std::env::var_os("HOME")
                .map(PathBuf::from)
                .map(|path| path.join(".local/share"))
        });
    root.filter(|path| path.is_absolute())
        .map(|path| path.join("kwing-slint/runbook-progress"))
}

fn digest(bytes: &[u8]) -> String {
    format!("{:x}", Sha256::digest(bytes))
}

fn name_hash(name: &str) -> String {
    digest(name.as_bytes())
}

fn journal_path(name: &str) -> Result<PathBuf, &'static str> {
    if name.is_empty() || name.len() > 256 || name.chars().any(char::is_control) {
        return Err("Choose a valid saved runbook.");
    }
    Ok(data_directory()
        .ok_or("Could not locate private app data for runbook progress.")?
        .join(format!("{}.json", name_hash(name))))
}

fn canonical_directory(path: &Path) -> Result<PathBuf, &'static str> {
    if !path.is_absolute() {
        return Err("Choose an absolute local directory.");
    }
    let canonical = fs::canonicalize(path).map_err(|_| "Choose an existing local directory.")?;
    if !canonical.is_dir() {
        return Err("Choose an existing local directory.");
    }
    Ok(canonical)
}

fn validate_bindings(
    runbook: &Runbook,
    values: &BTreeMap<String, String>,
) -> Result<(), &'static str> {
    let mut schema = BTreeMap::<String, InputKind>::new();
    for step in &runbook.steps {
        if let Some(inputs) = &step.inputs {
            schema.extend(inputs.iter().map(|(name, kind)| (name.clone(), *kind)));
        }
    }
    if schema.keys().ne(values.keys()) {
        return Err("Enter every declared runbook input before opening its checkpoint.");
    }
    for (name, kind) in schema {
        let value = values.get(&name).ok_or("A runbook input is missing.")?;
        if value.is_empty()
            || value.encode_utf16().count() > 1024
            || value.chars().any(|character| character.is_control())
        {
            return Err(
                "Runbook inputs must be non-empty, bounded text without control characters.",
            );
        }
        match kind {
            InputKind::Text => {}
            InputKind::Integer => {
                let parsed = value
                    .parse::<i64>()
                    .map_err(|_| "A runbook integer input is invalid.")?;
                if parsed.to_string() != *value {
                    return Err("A runbook integer input is invalid.");
                }
            }
            InputKind::Boolean if value != "true" && value != "false" => {
                return Err("A runbook boolean input must be true or false.");
            }
            InputKind::Boolean => {}
            InputKind::Path if !Path::new(value).is_absolute() => {
                return Err("Runbook path inputs must be absolute paths.");
            }
            InputKind::Path => {}
        }
    }
    Ok(())
}

fn input_digest(run_id: &str, values: &BTreeMap<String, String>) -> String {
    if values.is_empty() {
        return String::new();
    }
    let mut bytes = run_id.as_bytes().to_vec();
    if let Ok(encoded) = serde_json::to_vec(values) {
        bytes.extend_from_slice(&encoded);
    }
    digest(&bytes)
}

pub fn review_token(
    runbook: &Runbook,
    directory: &Path,
    bindings: &BTreeMap<String, String>,
) -> Result<String, &'static str> {
    super::validate(runbook)?;
    validate_bindings(runbook, bindings)?;
    let revision = revision(runbook).ok_or("Could not calculate the runbook revision.")?;
    let directory = canonical_directory(directory)?;
    let shell = default_shell()?;
    let path = journal_path(&runbook.name)?;
    let checkpoint = match fs::symlink_metadata(&path) {
        Ok(metadata) if metadata.file_type().is_symlink() || !metadata.is_file() => {
            return Err("The runbook checkpoint is not a regular file.");
        }
        Ok(metadata) if metadata.len() as usize > MAX_JOURNAL_BYTES => {
            return Err("The runbook checkpoint is too large to review.");
        }
        Ok(_) => digest(&fs::read(&path).map_err(|_| "The runbook checkpoint could not be read.")?),
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => String::new(),
        Err(_) => return Err("The runbook checkpoint could not be read."),
    };
    review_token_for_checkpoint(&revision, &directory, &shell, &checkpoint, bindings)
}

fn review_token_for_checkpoint(
    revision: &str,
    directory: &Path,
    shell: &Path,
    checkpoint: &str,
    bindings: &BTreeMap<String, String>,
) -> Result<String, &'static str> {
    let bindings_digest =
        digest(&serde_json::to_vec(bindings).map_err(|_| "Runbook inputs could not be reviewed.")?);
    Ok(digest(
        format!(
            "{revision}\n{}\n{}\n{checkpoint}\n{bindings_digest}",
            directory.display(),
            shell.display()
        )
        .as_bytes(),
    ))
}

fn fresh_run_id() -> String {
    let counter = RUN_COUNTER.fetch_add(1, Ordering::Relaxed);
    let now = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    digest(format!("{}:{now}:{counter}", std::process::id()).as_bytes())
}

fn read_journal(path: &Path, name: &str) -> Result<(Journal, Vec<u8>), &'static str> {
    let metadata =
        fs::symlink_metadata(path).map_err(|_| "The runbook checkpoint could not be read.")?;
    if !metadata.is_file()
        || metadata.file_type().is_symlink()
        || metadata.len() as usize > MAX_JOURNAL_BYTES
    {
        return Err("The runbook checkpoint is invalid or too large.");
    }
    let bytes = fs::read(path).map_err(|_| "The runbook checkpoint could not be read.")?;
    if bytes.len() > MAX_JOURNAL_BYTES {
        return Err("The runbook checkpoint is invalid or too large.");
    }
    let journal: Journal = serde_json::from_slice(&bytes)
        .map_err(|_| "The runbook checkpoint is invalid or unsupported.")?;
    if journal.format != FORMAT
        || !matches!(journal.version, 1 | VERSION)
        || journal.name != name
        || journal.revision.len() != 64
        || !journal
            .revision
            .bytes()
            .all(|byte| byte.is_ascii_hexdigit())
        || journal.run_id.len() != 64
        || !journal.run_id.bytes().all(|byte| byte.is_ascii_hexdigit())
        || journal.directory.is_empty()
        || !Path::new(&journal.directory).is_absolute()
        || journal.shell.is_empty()
        || !Path::new(&journal.shell).is_absolute()
        || journal.states.is_empty()
        || journal.states.len() > super::MAX_STEPS
        || journal.states.iter().any(|state| {
            state.attempts > 1000
                || state.exit_code < -1
                || state.rollback_attempts > 1000
                || state.rollback_exit_code < -1
        })
        || (!journal.input_digest.is_empty()
            && (journal.input_digest.len() != 64
                || !journal
                    .input_digest
                    .bytes()
                    .all(|byte| byte.is_ascii_hexdigit())))
    {
        return Err("The runbook checkpoint is invalid or unsupported.");
    }
    Ok((journal, bytes))
}

fn ensure_private_directory(directory: &Path) -> Result<(), &'static str> {
    fs::create_dir_all(directory)
        .map_err(|_| "Could not create the private runbook progress directory.")?;
    let metadata = fs::symlink_metadata(directory)
        .map_err(|_| "Could not inspect the runbook progress directory.")?;
    if !metadata.is_dir() || metadata.file_type().is_symlink() {
        return Err("The runbook progress directory is not a private regular directory.");
    }
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(directory, fs::Permissions::from_mode(0o700))
            .map_err(|_| "Could not protect the runbook progress directory.")?;
    }
    Ok(())
}

fn acquire_lock(path: &Path) -> Result<File, &'static str> {
    let mut lock_path = path.to_path_buf();
    lock_path.set_extension("json.lock");
    if fs::symlink_metadata(&lock_path)
        .is_ok_and(|metadata| metadata.file_type().is_symlink() || !metadata.is_file())
    {
        return Err("The runbook progress lock is invalid.");
    }
    let mut options = OpenOptions::new();
    options.read(true).write(true).create(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.mode(0o600);
    }
    let lock = options
        .open(lock_path)
        .map_err(|_| "Could not open the runbook progress lock.")?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        lock.set_permissions(fs::Permissions::from_mode(0o600))
            .map_err(|_| "Could not protect the runbook progress lock.")?;
    }
    lock.try_lock()
        .map_err(|_| "This runbook checkpoint is already open in another window or process.")?;
    Ok(lock)
}

fn save_journal(path: &Path, journal: &Journal) -> Result<(), &'static str> {
    let bytes =
        serde_json::to_vec(journal).map_err(|_| "Could not encode the runbook checkpoint.")?;
    if bytes.len() > MAX_JOURNAL_BYTES
        || fs::symlink_metadata(path).is_ok_and(|metadata| metadata.file_type().is_symlink())
    {
        return Err("The runbook checkpoint cannot be safely updated.");
    }
    let pending = path.with_extension(format!(
        "{}-{}.tmp",
        std::process::id(),
        RUN_COUNTER.fetch_add(1, Ordering::Relaxed)
    ));
    let mut options = OpenOptions::new();
    options.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.mode(0o600);
    }
    let mut file = options
        .open(&pending)
        .map_err(|_| "Could not create a private runbook checkpoint update.")?;
    use std::io::Write;
    if file.write_all(&bytes).is_err() || file.sync_all().is_err() {
        let _ = fs::remove_file(&pending);
        return Err("Could not write the runbook checkpoint.");
    }
    drop(file);
    if fs::rename(&pending, path).is_err() {
        let _ = fs::remove_file(&pending);
        return Err("Could not publish the runbook checkpoint.");
    }
    Ok(())
}

fn shell_args(shell: &Path, text: &str) -> Vec<String> {
    #[cfg(windows)]
    {
        let _ = shell;
        vec![
            "-NoLogo".into(),
            "-NoProfile".into(),
            "-Command".into(),
            text.into(),
        ]
    }
    #[cfg(not(windows))]
    {
        let _ = shell;
        vec!["-c".into(), text.into()]
    }
}

impl Execution {
    /// Open a checkpoint only after an explicit user action. Existing progress
    /// is bound to the exact definition revision, directory, shell and inputs.
    pub fn open(
        runbook: Runbook,
        directory: &Path,
        bindings: BTreeMap<String, String>,
        reviewed_token: &str,
    ) -> Result<(Self, bool), &'static str> {
        if reviewed_token.is_empty() {
            return Err("Review this exact runbook checkpoint before opening it.");
        }
        super::validate(&runbook)?;
        validate_bindings(&runbook, &bindings)?;
        let revision = revision(&runbook).ok_or("Could not calculate the runbook revision.")?;
        let order = ordered_steps(&runbook.steps)
            .ok_or("Runbook dependencies contain a cycle or invalid reference.")?;
        let mut runbook = runbook;
        runbook.steps = order
            .into_iter()
            .map(|index| runbook.steps[index].clone())
            .collect();
        let directory = canonical_directory(directory)?;
        let shell = default_shell()?;
        let path = journal_path(&runbook.name)?;
        let parent = path
            .parent()
            .ok_or("Could not locate the progress directory.")?;
        ensure_private_directory(parent)?;
        let lock = acquire_lock(&path)?;

        let mut recovered = false;
        let mut needs_migration = false;
        let mut checkpoint_digest = String::new();
        let (run_id, states, saved_input_digest) = if path.exists() || path.is_symlink() {
            let (journal, bytes) = read_journal(&path, &runbook.name)?;
            checkpoint_digest = digest(&bytes);
            needs_migration = journal.version < VERSION;
            if journal.revision != revision
                || journal.directory != directory.to_string_lossy()
                || journal.shell != shell.to_string_lossy()
            {
                return Err(
                    "The checkpoint belongs to a different recipe revision, directory or shell. Review and discard it first.",
                );
            }
            if journal.states.len() != runbook.steps.len() {
                return Err("The checkpoint step count does not match the saved runbook.");
            }
            let expected = input_digest(&journal.run_id, &bindings);
            if expected != journal.input_digest {
                return Err(
                    "The checkpoint requires the original input values. Enter them again or review and discard the checkpoint.",
                );
            }
            let mut states = journal.states;
            for row in &mut states {
                if matches!(row.state, StepState::Running | StepState::Awaiting) {
                    row.state = StepState::Uncertain;
                    recovered = true;
                }
                if row.rollback_state == RollbackState::Running {
                    row.rollback_state = RollbackState::Uncertain;
                    recovered = true;
                }
            }
            (journal.run_id, states, journal.input_digest)
        } else {
            let run_id = fresh_run_id();
            let input_digest = input_digest(&run_id, &bindings);
            (
                run_id,
                vec![ProgressRow::pending(); runbook.steps.len()],
                input_digest,
            )
        };
        let current_token = review_token_for_checkpoint(
            &revision,
            &directory,
            &shell,
            &checkpoint_digest,
            &bindings,
        )?;
        if current_token != reviewed_token {
            return Err("The checkpoint changed after review. Review it again before opening.");
        }

        let mut execution = Self {
            runbook,
            revision,
            directory,
            shell,
            run_id,
            bindings,
            journal_path: path,
            _lock: lock,
            states,
            healthy: true,
        };
        // Saving on open durably records recovery as uncertain before any UI
        // action can offer retry or completion.
        if recovered || needs_migration || !execution.journal_path.exists() {
            execution.persist_with_input_digest(&saved_input_digest)?;
        }
        Ok((execution, recovered))
    }

    fn journal(&self, input_digest: &str) -> Journal {
        Journal {
            format: FORMAT.into(),
            version: VERSION,
            name: self.runbook.name.clone(),
            revision: self.revision.clone(),
            directory: self.directory.to_string_lossy().into_owned(),
            shell: self.shell.to_string_lossy().into_owned(),
            run_id: self.run_id.clone(),
            updated_unix_seconds: SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .unwrap_or_default()
                .as_secs(),
            input_digest: input_digest.into(),
            states: self.states.clone(),
        }
    }

    fn persist_with_input_digest(&mut self, input_digest: &str) -> Result<(), &'static str> {
        if !self.healthy {
            return Err("Checkpoint storage failed. Further execution is blocked.");
        }
        if let Err(error) = save_journal(&self.journal_path, &self.journal(input_digest)) {
            self.healthy = false;
            return Err(error);
        }
        Ok(())
    }

    fn persist(&mut self) -> Result<(), &'static str> {
        let digest = input_digest(&self.run_id, &self.bindings);
        self.persist_with_input_digest(&digest)
    }

    pub fn runbook(&self) -> &Runbook {
        &self.runbook
    }

    pub fn revision(&self) -> &str {
        &self.revision
    }

    pub fn healthy(&self) -> bool {
        self.healthy
    }

    pub fn directory(&self) -> &Path {
        &self.directory
    }

    pub fn shell(&self) -> &Path {
        &self.shell
    }

    pub fn next_index(&self) -> Option<usize> {
        self.states.iter().position(|row| !row.state.terminal())
    }

    pub fn progress(&self) -> Vec<StepProgress> {
        self.states
            .iter()
            .enumerate()
            .map(|(index, row)| {
                let step = &self.runbook.steps[index];
                let mut blocked_by = Vec::new();
                for dependency in step.requires.as_deref().unwrap_or_default() {
                    if let Some((dependency_index, dependency_step)) = self
                        .runbook
                        .steps
                        .iter()
                        .enumerate()
                        .find(|(_, candidate)| candidate.id.as_deref() == Some(dependency))
                        && self.states[dependency_index].state != StepState::Done
                    {
                        blocked_by.push(dependency_step.label.clone());
                    }
                }
                StepProgress {
                    index,
                    label: step.label.clone(),
                    kind: step.kind,
                    state: row.state,
                    attempts: row.attempts,
                    exit_code: row.exit_code,
                    blocked_by,
                    has_rollback: step.rollback.is_some(),
                    rollback_state: row.rollback_state,
                    rollback_attempts: row.rollback_attempts,
                    rollback_exit_code: row.rollback_exit_code,
                }
            })
            .collect()
    }

    /// Save a running intent before any command or other side effect begins.
    pub fn begin_step(&mut self, index: usize) -> Result<Step, &'static str> {
        let Some(row) = self.states.get(index) else {
            return Err("The selected runbook step no longer exists.");
        };
        if !self.healthy || row.state != StepState::Pending {
            return Err("Resolve the failed, interrupted or reviewed step first.");
        }
        if row.attempts >= 1000 {
            return Err("Runbook step attempt limit reached.");
        }
        if self.progress()[index].blocked_by.len() > 0 {
            return Err("A prerequisite was skipped or did not complete.");
        }
        let old = self.states[index].clone();
        self.states[index].state = StepState::Running;
        self.states[index].attempts += 1;
        self.states[index].exit_code = -1;
        if let Err(error) = self.persist() {
            self.states[index] = old;
            return Err(error);
        }
        Ok(self.runbook.steps[index].clone())
    }

    pub fn mark_awaiting_review(&mut self, index: usize) -> Result<(), &'static str> {
        if self
            .states
            .get(index)
            .is_none_or(|row| row.state != StepState::Running)
        {
            return Err("The selected step is not waiting for review.");
        }
        self.set_state(index, StepState::Awaiting, -1)
    }

    pub fn finish_step(&mut self, index: usize, exit_code: i32) -> Result<(), &'static str> {
        if self
            .states
            .get(index)
            .is_none_or(|row| row.state != StepState::Running)
        {
            return Err("The selected step is not running.");
        }
        let step = self
            .runbook
            .steps
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let accepted = exit_code >= 0
            && step
                .success_exit_codes
                .as_deref()
                .unwrap_or(&[0])
                .iter()
                .any(|code| i32::from(*code) == exit_code);
        self.set_state(
            index,
            if accepted {
                StepState::Done
            } else {
                StepState::Failed
            },
            exit_code.max(-1),
        )
    }

    pub fn fail_step(&mut self, index: usize) -> Result<(), &'static str> {
        if self
            .states
            .get(index)
            .is_none_or(|row| row.state != StepState::Running)
        {
            return Err("The selected step is not running.");
        }
        self.set_state(index, StepState::Failed, -1)
    }

    pub fn mark_uncertain(&mut self, index: usize) -> Result<(), &'static str> {
        if self
            .states
            .get(index)
            .is_none_or(|row| row.state != StepState::Running)
        {
            return Err("The selected step is not running.");
        }
        self.set_state(index, StepState::Uncertain, -1)
    }

    /// Save a rollback intent before launching its command.
    pub fn begin_rollback(&mut self, index: usize) -> Result<(), &'static str> {
        let step = self
            .runbook
            .steps
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if step.kind != StepKind::Command || step.rollback.is_none() {
            return Err("The selected command step has no rollback command.");
        }
        let row = self
            .states
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if !self.healthy
            || !matches!(
                row.state,
                StepState::Done | StepState::Failed | StepState::Uncertain | StepState::Awaiting
            )
            || !matches!(
                row.rollback_state,
                RollbackState::NotStarted | RollbackState::Pending
            )
        {
            return Err("Review the command and rollback state before starting compensation.");
        }
        if row.rollback_attempts >= 1000 {
            return Err("Runbook rollback attempt limit reached.");
        }
        let old = self.states[index].clone();
        self.states[index].rollback_state = RollbackState::Running;
        self.states[index].rollback_attempts += 1;
        self.states[index].rollback_exit_code = -1;
        if let Err(error) = self.persist() {
            self.states[index] = old;
            return Err(error);
        }
        Ok(())
    }

    pub fn finish_rollback(&mut self, index: usize, exit_code: i32) -> Result<(), &'static str> {
        if self
            .states
            .get(index)
            .is_none_or(|row| row.rollback_state != RollbackState::Running)
        {
            return Err("The selected rollback is not running.");
        }
        self.set_rollback_state(
            index,
            if exit_code == 0 {
                RollbackState::Done
            } else {
                RollbackState::Failed
            },
            exit_code.max(-1),
        )
    }

    pub fn fail_rollback(&mut self, index: usize) -> Result<(), &'static str> {
        if self
            .states
            .get(index)
            .is_none_or(|row| row.rollback_state != RollbackState::Running)
        {
            return Err("The selected rollback is not running.");
        }
        self.set_rollback_state(index, RollbackState::Failed, -1)
    }

    pub fn mark_rollback_uncertain(&mut self, index: usize) -> Result<(), &'static str> {
        if self
            .states
            .get(index)
            .is_none_or(|row| row.rollback_state != RollbackState::Running)
        {
            return Err("The selected rollback is not running.");
        }
        self.set_rollback_state(index, RollbackState::Uncertain, -1)
    }

    pub fn resolve_rollback(&mut self, index: usize, decision: &str) -> Result<(), &'static str> {
        let row = self
            .states
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let next = match decision {
            "retry"
                if matches!(
                    row.rollback_state,
                    RollbackState::Failed | RollbackState::Uncertain
                ) =>
            {
                RollbackState::Pending
            }
            "done"
                if matches!(
                    row.rollback_state,
                    RollbackState::Failed | RollbackState::Uncertain
                ) =>
            {
                RollbackState::Done
            }
            "skip"
                if matches!(
                    row.rollback_state,
                    RollbackState::Failed | RollbackState::Uncertain
                ) =>
            {
                RollbackState::Skipped
            }
            _ => return Err("Review the current rollback state before resolving it."),
        };
        self.set_rollback_state(index, next, row.rollback_exit_code)
    }

    fn set_rollback_state(
        &mut self,
        index: usize,
        state: RollbackState,
        exit_code: i32,
    ) -> Result<(), &'static str> {
        let row = self
            .states
            .get_mut(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let old = row.clone();
        row.rollback_state = state;
        row.rollback_exit_code = exit_code;
        if let Err(error) = self.persist() {
            self.states[index] = old;
            return Err(error);
        }
        Ok(())
    }

    pub fn resolve(&mut self, index: usize, decision: &str) -> Result<(), &'static str> {
        let row = self
            .states
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let blocked = self.progress()[index].blocked_by.len() > 0;
        let next = match decision {
            "retry"
                if !blocked
                    && matches!(
                        row.state,
                        StepState::Failed | StepState::Uncertain | StepState::Awaiting
                    ) =>
            {
                StepState::Pending
            }
            "done"
                if matches!(
                    row.state,
                    StepState::Failed | StepState::Uncertain | StepState::Awaiting
                ) =>
            {
                StepState::Done
            }
            "skip"
                if blocked
                    || matches!(
                        row.state,
                        StepState::Failed | StepState::Uncertain | StepState::Awaiting
                    ) =>
            {
                StepState::Skipped
            }
            _ => return Err("Review the current step state before resolving it."),
        };
        self.set_state(
            index,
            next,
            if next == StepState::Done {
                -1
            } else {
                row.exit_code
            },
        )
    }

    fn set_state(
        &mut self,
        index: usize,
        state: StepState,
        exit_code: i32,
    ) -> Result<(), &'static str> {
        let row = self
            .states
            .get_mut(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let old = row.clone();
        row.state = state;
        row.exit_code = exit_code;
        if let Err(error) = self.persist() {
            self.states[index] = old;
            return Err(error);
        }
        Ok(())
    }

    pub fn command_invocation(
        &self,
        index: usize,
        step: &Step,
    ) -> Result<CommandInvocation, &'static str> {
        if step.kind != StepKind::Command || index >= self.states.len() {
            return Err("Select a command step to execute.");
        }
        self.invocation_for_text(step, &step.text, step.timeout_seconds)
    }

    pub fn rollback_command(&self, index: usize) -> Result<&str, &'static str> {
        let step = self
            .runbook
            .steps
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if step.kind != StepKind::Command {
            return Err("Rollback is available only for command steps.");
        }
        step.rollback
            .as_deref()
            .ok_or("The selected command step has no rollback command.")
    }

    pub fn rollback_invocation(&self, index: usize) -> Result<CommandInvocation, &'static str> {
        let step = self
            .runbook
            .steps
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let rollback = self.rollback_command(index)?;
        self.invocation_for_text(step, rollback, step.rollback_timeout_seconds)
    }

    fn invocation_for_text(
        &self,
        step: &Step,
        text: &str,
        timeout_seconds: Option<u16>,
    ) -> Result<CommandInvocation, &'static str> {
        if canonical_directory(&self.directory)? != self.directory
            || fs::canonicalize(&self.shell)
                .map_err(|_| "The reviewed shell is no longer available.")?
                != self.shell
        {
            return Err("The reviewed local directory or shell changed. No command was launched.");
        }
        let declared = step.inputs.as_ref();
        let mut env = BTreeMap::new();
        for name in self.bindings.keys() {
            let environment_name = format!("KWI_INPUT_{name}");
            if declared.is_some_and(|inputs| inputs.contains_key(name)) {
                env.insert(environment_name, Some(self.bindings[name].clone()));
            } else {
                env.insert(environment_name, None);
            }
        }
        Ok(CommandInvocation {
            program: self.shell.clone(),
            args: shell_args(&self.shell, text),
            directory: self.directory.clone(),
            environment: env,
            timeout: timeout_seconds.map(|seconds| Duration::from_secs(seconds as u64)),
        })
    }

    pub fn checkpoint_preview(name: &str) -> Result<Option<CheckpointPreview>, &'static str> {
        let path = journal_path(name)?;
        let metadata = match fs::symlink_metadata(&path) {
            Ok(metadata) => metadata,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
            Err(_) => return Err("The runbook checkpoint could not be inspected."),
        };
        if !metadata.is_file() || metadata.file_type().is_symlink() {
            return Err("The runbook checkpoint is not a regular file.");
        }
        if metadata.len() as usize > MAX_JOURNAL_BYTES {
            return Ok(Some(CheckpointPreview {
                exists: true,
                valid: false,
                name: name.into(),
                revision: String::new(),
                directory: String::new(),
                shell: String::new(),
                states: Vec::new(),
                rollback_states: Vec::new(),
                token: String::new(),
            }));
        }
        let bytes = fs::read(&path).map_err(|_| "The runbook checkpoint could not be read.")?;
        if bytes.len() > MAX_JOURNAL_BYTES {
            return Ok(Some(CheckpointPreview {
                exists: true,
                valid: false,
                name: name.into(),
                revision: String::new(),
                directory: String::new(),
                shell: String::new(),
                states: Vec::new(),
                rollback_states: Vec::new(),
                token: digest(&bytes),
            }));
        }
        match read_journal(&path, name) {
            Ok((journal, _)) => Ok(Some(CheckpointPreview {
                exists: true,
                valid: true,
                name: journal.name,
                revision: journal.revision,
                directory: journal.directory,
                shell: journal.shell,
                states: journal.states.iter().map(|row| row.state).collect(),
                rollback_states: journal
                    .states
                    .into_iter()
                    .map(|row| row.rollback_state)
                    .collect(),
                token: digest(&bytes),
            })),
            Err(_) => Ok(Some(CheckpointPreview {
                exists: true,
                valid: false,
                name: name.into(),
                revision: String::new(),
                directory: String::new(),
                shell: String::new(),
                states: Vec::new(),
                rollback_states: Vec::new(),
                token: digest(&bytes),
            })),
        }
    }

    /// Discard is bound to the bytes the user just reviewed. Invalid evidence
    /// is archived instead of deleted.
    pub fn discard(name: &str, reviewed_token: &str) -> Result<bool, &'static str> {
        if reviewed_token.is_empty() {
            return Err("Review the current checkpoint before discarding it.");
        }
        let path = journal_path(name)?;
        let parent = path
            .parent()
            .ok_or("Could not locate the progress directory.")?;
        ensure_private_directory(parent)?;
        let _lock = acquire_lock(&path)?;
        let bytes = fs::read(&path).map_err(|_| "The checkpoint changed or could not be read.")?;
        if digest(&bytes) != reviewed_token {
            return Err("The checkpoint changed. Review it again before discarding.");
        }
        if read_journal(&path, name).is_err() {
            let archive = path.with_extension(format!(
                "unreadable-{}-{}.json",
                std::process::id(),
                RUN_COUNTER.fetch_add(1, Ordering::Relaxed)
            ));
            fs::rename(&path, archive)
                .map_err(|_| "Unreadable checkpoint could not be archived.")?;
            return Ok(true);
        }
        fs::remove_file(&path).map_err(|_| "Checkpoint could not be discarded.")?;
        Ok(false)
    }
}

pub struct CommandInvocation {
    program: PathBuf,
    args: Vec<String>,
    directory: PathBuf,
    environment: BTreeMap<String, Option<String>>,
    timeout: Option<Duration>,
}

impl CommandInvocation {
    /// Run in a worker thread. Output remains transient and is capped while
    /// both pipes continue draining, so a noisy command cannot block on pipes.
    pub fn run(self, cancel: &AtomicBool) -> Result<CommandOutcome, &'static str> {
        #[cfg(windows)]
        let process_job = ProcessJob::create()?;
        let mut command = Command::new(&self.program);
        command
            .args(&self.args)
            .current_dir(&self.directory)
            .stdin(Stdio::null())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped());
        for (name, _value) in std::env::vars_os() {
            let name = name.to_string_lossy();
            #[cfg(windows)]
            let matches = name.to_ascii_uppercase().starts_with("KWI_INPUT_");
            #[cfg(not(windows))]
            let matches = name.starts_with("KWI_INPUT_");
            if matches {
                command.env_remove(name.as_ref());
            }
        }
        for (name, value) in self.environment {
            if let Some(value) = value {
                command.env(name, value);
            } else {
                command.env_remove(name);
            }
        }
        #[cfg(unix)]
        {
            use std::os::unix::process::CommandExt;
            command.process_group(0);
        }
        let mut child = command
            .spawn()
            .map_err(|_| "The local command could not be started.")?;
        #[cfg(windows)]
        if process_job.assign(&child).is_err() {
            let _ = child.kill();
            let _ = child.wait();
            return Err("The local command process tree could not be isolated.");
        }
        let Some(mut stdout) = child.stdout.take() else {
            #[cfg(unix)]
            kill_process(&mut child);
            #[cfg(windows)]
            kill_process(&mut child, &process_job);
            let _ = child.wait();
            return Err("Command output could not be read.");
        };
        let Some(mut stderr) = child.stderr.take() else {
            #[cfg(unix)]
            kill_process(&mut child);
            #[cfg(windows)]
            kill_process(&mut child, &process_job);
            let _ = child.wait();
            return Err("Command output could not be read.");
        };
        #[cfg(unix)]
        if set_nonblocking(&stdout).is_err() || set_nonblocking(&stderr).is_err() {
            kill_process(&mut child);
            let _ = child.wait();
            return Err("Command output pipes could not be monitored safely.");
        }
        let out_stop = std::sync::Arc::new(AtomicBool::new(false));
        let err_stop = std::sync::Arc::new(AtomicBool::new(false));
        let out_worker_stop = std::sync::Arc::clone(&out_stop);
        let err_worker_stop = std::sync::Arc::clone(&err_stop);
        let out_reader = match std::thread::Builder::new()
            .name("kwing-runbook-stdout".into())
            .spawn(move || read_bounded(&mut stdout, &out_worker_stop))
        {
            Ok(reader) => reader,
            Err(_) => {
                #[cfg(unix)]
                kill_process(&mut child);
                #[cfg(windows)]
                kill_process(&mut child, &process_job);
                let _ = child.wait();
                return Err("Could not start the command output reader.");
            }
        };
        let err_reader = match std::thread::Builder::new()
            .name("kwing-runbook-stderr".into())
            .spawn(move || read_bounded(&mut stderr, &err_worker_stop))
        {
            Ok(reader) => reader,
            Err(_) => {
                #[cfg(unix)]
                kill_process(&mut child);
                #[cfg(windows)]
                kill_process(&mut child, &process_job);
                let _ = child.wait();
                out_stop.store(true, Ordering::Release);
                drop(out_reader);
                return Err("Could not start the command error reader.");
            }
        };
        let start = Instant::now();
        let mut timed_out = false;
        let mut cancelled = false;
        #[cfg(unix)]
        let process_id = child.id();
        let mut exit_status = None;
        let status = loop {
            if exit_status.is_none() {
                match child.try_wait() {
                    Ok(status) => exit_status = status,
                    Err(_) => {
                        #[cfg(unix)]
                        kill_process(&mut child);
                        #[cfg(windows)]
                        kill_process(&mut child, &process_job);
                        let _ = child.wait();
                        out_stop.store(true, Ordering::Release);
                        err_stop.store(true, Ordering::Release);
                        drop(out_reader);
                        drop(err_reader);
                        return Err("Could not inspect the command process.");
                    }
                }
            }
            if let Some(status) = exit_status {
                #[cfg(unix)]
                if !process_group_exists(process_id) {
                    break status;
                }
                #[cfg(windows)]
                match process_job.active_processes() {
                    Ok(0) => break status,
                    Ok(_) => {}
                    Err(_) => {
                        kill_process(&mut child, &process_job);
                        break status;
                    }
                }
            }
            if cancel.load(Ordering::Acquire) {
                cancelled = true;
                #[cfg(unix)]
                kill_process(&mut child);
                #[cfg(windows)]
                kill_process(&mut child, &process_job);
                exit_status = Some(
                    child
                        .wait()
                        .map_err(|_| "Could not stop the command process.")?,
                );
                continue;
            }
            if self
                .timeout
                .is_some_and(|timeout| start.elapsed() >= timeout)
            {
                timed_out = true;
                #[cfg(unix)]
                kill_process(&mut child);
                #[cfg(windows)]
                kill_process(&mut child, &process_job);
                exit_status = Some(
                    child
                        .wait()
                        .map_err(|_| "Could not stop the timed out command.")?,
                );
                continue;
            }
            std::thread::sleep(Duration::from_millis(20));
        };
        let drain_deadline = Instant::now() + Duration::from_millis(500);
        while (!out_reader.is_finished() || !err_reader.is_finished())
            && Instant::now() < drain_deadline
        {
            std::thread::sleep(Duration::from_millis(10));
        }
        let mut output_incomplete = !out_reader.is_finished() || !err_reader.is_finished();
        if output_incomplete {
            out_stop.store(true, Ordering::Release);
            err_stop.store(true, Ordering::Release);
            let stop_deadline = Instant::now() + Duration::from_millis(100);
            while (!out_reader.is_finished() || !err_reader.is_finished())
                && Instant::now() < stop_deadline
            {
                std::thread::sleep(Duration::from_millis(5));
            }
        }
        let stdout = if out_reader.is_finished() {
            match out_reader.join() {
                Ok(Ok(bytes)) => bytes,
                _ => {
                    output_incomplete = true;
                    Vec::new()
                }
            }
        } else {
            drop(out_reader);
            Vec::new()
        };
        let stderr = if err_reader.is_finished() {
            match err_reader.join() {
                Ok(Ok(bytes)) => bytes,
                _ => {
                    output_incomplete = true;
                    Vec::new()
                }
            }
        } else {
            drop(err_reader);
            Vec::new()
        };
        Ok(CommandOutcome {
            exit_code: status.code().unwrap_or(-1),
            timed_out,
            cancelled,
            output_incomplete,
            stdout: String::from_utf8_lossy(&stdout).into_owned(),
            stderr: String::from_utf8_lossy(&stderr).into_owned(),
        })
    }
}

#[cfg(windows)]
struct ProcessJob(windows_sys::Win32::Foundation::HANDLE);

#[cfg(windows)]
impl ProcessJob {
    fn create() -> Result<Self, &'static str> {
        use windows_sys::Win32::System::JobObjects::{
            CreateJobObjectW, JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE,
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION, JobObjectExtendedLimitInformation,
            SetInformationJobObject,
        };
        let handle = unsafe { CreateJobObjectW(std::ptr::null(), std::ptr::null()) };
        if handle.is_null() {
            return Err("Could not create a private command process job.");
        }
        let mut limits = JOBOBJECT_EXTENDED_LIMIT_INFORMATION::default();
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        let configured = unsafe {
            SetInformationJobObject(
                handle,
                JobObjectExtendedLimitInformation,
                &limits as *const _ as *const std::ffi::c_void,
                std::mem::size_of_val(&limits) as u32,
            )
        };
        if configured == 0 {
            unsafe {
                windows_sys::Win32::Foundation::CloseHandle(handle);
            }
            return Err("Could not configure the private command process job.");
        }
        Ok(Self(handle))
    }

    fn assign(&self, child: &std::process::Child) -> Result<(), ()> {
        use std::os::windows::io::AsRawHandle;
        let assigned = unsafe {
            windows_sys::Win32::System::JobObjects::AssignProcessToJobObject(
                self.0,
                child.as_raw_handle() as windows_sys::Win32::Foundation::HANDLE,
            )
        };
        if assigned == 0 { Err(()) } else { Ok(()) }
    }

    fn active_processes(&self) -> Result<u32, ()> {
        use windows_sys::Win32::System::JobObjects::{
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION, JobObjectBasicAccountingInformation,
            QueryInformationJobObject,
        };
        let mut accounting = JOBOBJECT_BASIC_ACCOUNTING_INFORMATION::default();
        let queried = unsafe {
            QueryInformationJobObject(
                self.0,
                JobObjectBasicAccountingInformation,
                &mut accounting as *mut _ as *mut std::ffi::c_void,
                std::mem::size_of_val(&accounting) as u32,
                std::ptr::null_mut(),
            )
        };
        if queried == 0 {
            Err(())
        } else {
            Ok(accounting.ActiveProcesses)
        }
    }

    fn terminate(&self) {
        unsafe {
            windows_sys::Win32::System::JobObjects::TerminateJobObject(self.0, 1);
        }
    }
}

#[cfg(windows)]
impl Drop for ProcessJob {
    fn drop(&mut self) {
        unsafe {
            windows_sys::Win32::Foundation::CloseHandle(self.0);
        }
    }
}

#[cfg(unix)]
fn process_group_exists(process_id: u32) -> bool {
    // SAFETY: signal zero only checks whether this runner-created process group
    // still has members; it does not deliver a signal.
    let result = unsafe { libc::kill(-(process_id as i32), 0) };
    result == 0 || std::io::Error::last_os_error().raw_os_error() != Some(libc::ESRCH)
}

#[cfg(unix)]
fn set_nonblocking(reader: &impl std::os::fd::AsRawFd) -> std::io::Result<()> {
    let descriptor = reader.as_raw_fd();
    // SAFETY: `descriptor` is a live pipe owned by this invocation.
    let flags = unsafe { libc::fcntl(descriptor, libc::F_GETFL) };
    if flags < 0 {
        return Err(std::io::Error::last_os_error());
    }
    // SAFETY: this changes only the read end's nonblocking flag.
    if unsafe { libc::fcntl(descriptor, libc::F_SETFL, flags | libc::O_NONBLOCK) } < 0 {
        return Err(std::io::Error::last_os_error());
    }
    Ok(())
}

fn read_bounded(reader: &mut impl Read, stop: &AtomicBool) -> std::io::Result<Vec<u8>> {
    let mut output = Vec::new();
    let mut buffer = [0u8; 8192];
    loop {
        if stop.load(Ordering::Acquire) {
            break;
        }
        let size = match reader.read(&mut buffer) {
            Ok(size) => size,
            Err(error) if error.kind() == std::io::ErrorKind::WouldBlock => {
                std::thread::sleep(Duration::from_millis(10));
                continue;
            }
            Err(error) => return Err(error),
        };
        if size == 0 {
            break;
        }
        let remaining = MAX_OUTPUT_BYTES.saturating_sub(output.len());
        output.extend_from_slice(&buffer[..size.min(remaining)]);
    }
    Ok(output)
}

#[cfg(unix)]
fn kill_process(child: &mut std::process::Child) {
    let process_group = -(child.id() as i32);
    // SAFETY: `process_group(0)` assigned this child a private process group.
    unsafe {
        libc::kill(process_group, libc::SIGTERM);
    }
    std::thread::sleep(Duration::from_millis(100));
    unsafe {
        libc::kill(process_group, libc::SIGKILL);
    }
}

#[cfg(windows)]
fn kill_process(child: &mut std::process::Child, job: &ProcessJob) {
    job.terminate();
    let _ = child.kill();
}

pub fn ordered_runbook_steps(runbook: &Runbook) -> Result<Vec<usize>, &'static str> {
    ordered_steps(&runbook.steps)
        .ok_or("Runbook dependencies contain a cycle or invalid reference.")
}

pub fn declared_input_names(runbook: &Runbook) -> BTreeSet<String> {
    runbook
        .steps
        .iter()
        .filter_map(|step| step.inputs.as_ref())
        .flat_map(|inputs| inputs.keys().cloned())
        .collect()
}
