// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

//! Checkpointed, manually reviewed execution through an authenticated terminal.
//!
//! A journal stores only the runbook revision, a digest of the non-secret SSH
//! route, and progress states. Commands, terminal input, typed values, targets,
//! and output are never stored. Terminal sessions do not expose a reliable
//! command exit status, so a sent step remains awaiting manual resolution.

use super::{InputKind, Runbook, Step, StepKind, revision};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use slint::ComponentHandle;
use std::collections::BTreeMap;

const VERSION: u8 = 1;
const MAX_JOURNAL_BYTES: usize = 16 * 1024;
#[cfg(not(target_arch = "wasm32"))]
const MAX_JOURNALS: usize = 256;
const MAX_ATTEMPTS: u16 = 1000;
const MAX_INPUT_JSON_BYTES: usize = 64 * 1024;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ShellMode {
    Posix,
    PowerShell,
}

impl ShellMode {
    fn from_index(index: i32) -> Result<Self, &'static str> {
        match index {
            0 => Ok(Self::Posix),
            1 => Ok(Self::PowerShell),
            _ => Err("Choose POSIX sh or PowerShell for typed terminal inputs."),
        }
    }

    fn index(self) -> i32 {
        match self {
            Self::Posix => 0,
            Self::PowerShell => 1,
        }
    }
}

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

#[derive(Clone, Copy, Debug, Default, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum RollbackState {
    #[default]
    NotStarted,
    Running,
    Awaiting,
    Done,
    Failed,
    Uncertain,
    Skipped,
}

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Row {
    state: StepState,
    attempts: u16,
    #[serde(default)]
    rollback_state: RollbackState,
    #[serde(default)]
    rollback_attempts: u16,
}

impl Row {
    fn pending() -> Self {
        Self {
            state: StepState::Pending,
            attempts: 0,
            rollback_state: RollbackState::NotStarted,
            rollback_attempts: 0,
        }
    }
}

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Journal {
    version: u8,
    revision: String,
    binding: String,
    rows: Vec<Row>,
}

#[derive(Clone, Debug)]
pub struct StepProgress {
    pub index: usize,
    pub state: StepState,
    pub rollback_state: RollbackState,
    pub blocked_by: Vec<String>,
}

#[derive(Clone, Debug)]
pub struct CheckpointReview {
    pub token: String,
    pub exists: bool,
    pub valid: bool,
    pub summary: String,
}

pub struct Execution {
    runbook: Runbook,
    bindings: BTreeMap<String, String>,
    shell: ShellMode,
    revision: String,
    binding: String,
    rows: Vec<Row>,
    healthy: bool,
    lock: storage::Lock,
}

fn digest(bytes: impl AsRef<[u8]>) -> String {
    format!("{:x}", Sha256::digest(bytes))
}

fn binding_digest(binding: &str) -> Result<String, &'static str> {
    if binding.is_empty() || binding.len() > 4096 || binding.chars().any(char::is_control) {
        return Err("The authenticated terminal route is unavailable or invalid.");
    }
    Ok(digest(binding.as_bytes()))
}

fn journal_key(name: &str, binding: &str) -> Result<String, &'static str> {
    if name.is_empty() || name.len() > 256 || name.chars().any(char::is_control) {
        return Err("Choose a valid saved runbook.");
    }
    let mut bytes = name.as_bytes().to_vec();
    bytes.push(b'\n');
    bytes.extend_from_slice(binding.as_bytes());
    Ok(digest(bytes))
}

fn encode(journal: &Journal) -> Result<String, &'static str> {
    let encoded =
        serde_json::to_string(journal).map_err(|_| "Could not encode runbook progress.")?;
    if encoded.len() > MAX_JOURNAL_BYTES {
        return Err("The runbook progress checkpoint is too large.");
    }
    Ok(encoded)
}

fn decode(contents: &str) -> Result<Journal, &'static str> {
    if contents.len() > MAX_JOURNAL_BYTES {
        return Err("The runbook progress checkpoint is too large to review.");
    }
    let journal: Journal = serde_json::from_str(contents)
        .map_err(|_| "The runbook progress checkpoint is invalid.")?;
    if journal.version != VERSION
        || journal.rows.len() > 16
        || journal
            .rows
            .iter()
            .any(|row| row.attempts > MAX_ATTEMPTS || row.rollback_attempts > MAX_ATTEMPTS)
    {
        return Err("The runbook progress checkpoint is invalid.");
    }
    Ok(journal)
}

fn parse_bindings(encoded: &str) -> Result<BTreeMap<String, String>, &'static str> {
    if encoded.len() > MAX_INPUT_JSON_BYTES {
        return Err("Runbook input JSON exceeds 64 KiB.");
    }
    serde_json::from_str(encoded)
        .map_err(|_| "Runbook inputs must be a JSON object whose values are strings.")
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
            || value.chars().any(char::is_control)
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
            InputKind::Path => {
                let bytes = value.as_bytes();
                let absolute_windows = (bytes.len() >= 3
                    && bytes[0].is_ascii_alphabetic()
                    && bytes[1] == b':'
                    && matches!(bytes[2], b'\\' | b'/'))
                    || value.starts_with("\\\\");
                if !value.starts_with('/') && !absolute_windows {
                    return Err("Runbook path inputs must use an absolute POSIX or Windows path.");
                }
            }
        }
    }
    Ok(())
}

fn quote_posix(value: &str) -> String {
    format!("'{}'", value.replace('\'', "'\\''"))
}

fn quote_powershell(value: &str) -> String {
    format!("'{}'", value.replace('\'', "''"))
}

fn command_for(
    step: &Step,
    text: &str,
    bindings: &BTreeMap<String, String>,
    shell: ShellMode,
) -> Result<String, &'static str> {
    let Some(inputs) = &step.inputs else {
        return Ok(text.to_owned());
    };
    let command = match shell {
        ShellMode::Posix => {
            let assignments = inputs
                .keys()
                .map(|name| {
                    let value = bindings
                        .get(name)
                        .ok_or("A declared runbook input is missing.")?;
                    Ok(format!("KWI_INPUT_{name}={}", quote_posix(value)))
                })
                .collect::<Result<Vec<_>, &'static str>>()?
                .join(" ");
            let mut command = String::new();
            for name in bindings.keys().filter(|name| !inputs.contains_key(*name)) {
                command.push_str("unset KWI_INPUT_");
                command.push_str(name);
                command.push_str("; ");
            }
            command.push_str(text);
            format!("{assignments} sh -c {}", quote_posix(&command))
        }
        ShellMode::PowerShell => {
            let mut setup = Vec::new();
            let mut restore = Vec::new();
            for (index, name) in bindings.keys().enumerate() {
                let replacement = if inputs.contains_key(name) {
                    quote_powershell(
                        bindings
                            .get(name)
                            .ok_or("A declared runbook input is missing.")?,
                    )
                } else {
                    "$null".to_owned()
                };
                let env_name = format!("KWI_INPUT_{name}");
                let old_name = format!("$__kwi_runbook_old_{index}");
                setup.push(format!(
                    "{old_name} = [Environment]::GetEnvironmentVariable({}, [EnvironmentVariableTarget]::Process); [Environment]::SetEnvironmentVariable({}, {replacement}, [EnvironmentVariableTarget]::Process)",
                    quote_powershell(&env_name),
                    quote_powershell(&env_name),
                ));
                restore.push(format!(
                    "[Environment]::SetEnvironmentVariable({}, {old_name}, [EnvironmentVariableTarget]::Process)",
                    quote_powershell(&env_name),
                ));
            }
            format!(
                "& {{ {}; try {{ & ([ScriptBlock]::Create({})) }} finally {{ {} }} }}",
                setup.join("; "),
                quote_powershell(text),
                restore.join("; "),
            )
        }
    };
    if command.len() > crate::paste::MAX_PASTE_BYTES {
        return Err("The resolved runbook command exceeds the terminal paste limit.");
    }
    Ok(command)
}

pub fn review(
    runbook: &Runbook,
    route: &str,
    bindings: &BTreeMap<String, String>,
    shell: ShellMode,
) -> Result<CheckpointReview, &'static str> {
    super::validate(runbook)?;
    validate_bindings(runbook, bindings)?;
    let revision = revision(runbook).ok_or("Could not calculate the runbook revision.")?;
    let binding = binding_digest(route)?;
    let key = journal_key(&runbook.name, &binding)?;
    let contents = storage::read(&key).map_err(|_| "The runbook checkpoint could not be read.")?;
    let (exists, valid, summary, checkpoint_digest) = match contents {
        None => (false, true, String::new(), String::new()),
        Some(contents) => match decode(&contents) {
            Ok(journal) if journal.binding == binding => {
                let matches =
                    journal.revision == revision && journal.rows.len() == runbook.steps.len();
                let summary = if matches {
                    format!("Saved terminal progress · {} steps", journal.rows.len())
                } else {
                    "Saved progress belongs to a different runbook revision".to_owned()
                };
                (true, matches, summary, digest(contents.as_bytes()))
            }
            _ => (
                true,
                false,
                "Saved progress is unreadable".to_owned(),
                digest(contents.as_bytes()),
            ),
        },
    };
    let input_digest =
        digest(serde_json::to_vec(bindings).map_err(|_| "Runbook inputs could not be reviewed.")?);
    let token = digest(
        format!(
            "{revision}\n{binding}\n{checkpoint_digest}\n{}\n{input_digest}",
            shell.index()
        )
        .as_bytes(),
    );
    Ok(CheckpointReview {
        token,
        exists,
        valid,
        summary,
    })
}

impl Execution {
    fn ensure_saved_revision(&mut self) -> Result<(), &'static str> {
        if !storage::renew(&self.lock) {
            self.healthy = false;
            return Err(
                "Another window owns this runbook checkpoint. Reopen it after that session releases it.",
            );
        }
        let current = super::list()?
            .into_iter()
            .find(|runbook| runbook.name == self.runbook.name)
            .ok_or("The saved runbook was removed. No command was sent.")?;
        if revision(&current).as_deref() != Some(self.revision.as_str()) {
            return Err(
                "The saved runbook changed. Review and reopen the current revision before continuing.",
            );
        }
        Ok(())
    }

    pub fn open(
        runbook: Runbook,
        route: &str,
        bindings: BTreeMap<String, String>,
        shell: ShellMode,
        reviewed_token: &str,
    ) -> Result<Self, &'static str> {
        validate_bindings(&runbook, &bindings)?;
        let revision = revision(&runbook).ok_or("Could not calculate the runbook revision.")?;
        let binding = binding_digest(route)?;
        let key = journal_key(&runbook.name, &binding)?;
        let lock = storage::acquire(&key)
            .map_err(|_| "This runbook checkpoint is already open in another window.")?;
        let review = review(&runbook, route, &bindings, shell)?;
        if review.token != reviewed_token {
            return Err("The runbook or terminal route changed. Review the checkpoint again.");
        }
        if review.exists && !review.valid {
            return Err(
                "The checkpoint belongs to another revision or is unreadable. Review and discard it first.",
            );
        }
        let mut rows = match storage::read(&key)
            .map_err(|_| "The runbook checkpoint could not be read.")?
        {
            Some(contents) => {
                let journal = decode(&contents)?;
                if journal.revision != revision
                    || journal.binding != binding
                    || journal.rows.len() != runbook.steps.len()
                {
                    return Err("The checkpoint no longer matches the selected runbook and route.");
                }
                journal.rows
            }
            None => vec![Row::pending(); runbook.steps.len()],
        };
        let mut recovered = false;
        for row in &mut rows {
            if row.state == StepState::Running {
                row.state = StepState::Uncertain;
                recovered = true;
            }
            if row.rollback_state == RollbackState::Running {
                row.rollback_state = RollbackState::Uncertain;
                recovered = true;
            }
        }
        let mut execution = Self {
            runbook,
            bindings,
            shell,
            revision,
            binding,
            rows,
            healthy: true,
            lock,
        };
        if recovered || !review.exists {
            execution.persist()?;
        }
        Ok(execution)
    }

    pub fn runbook(&self) -> &Runbook {
        &self.runbook
    }

    pub fn matches_route(&self, route: &str) -> bool {
        binding_digest(route).is_ok_and(|binding| binding == self.binding)
    }

    pub fn renew_lock(&mut self) -> bool {
        let renewed = storage::renew(&self.lock);
        if !renewed {
            self.healthy = false;
        }
        renewed
    }

    pub fn progress(&self) -> Vec<StepProgress> {
        self.rows
            .iter()
            .enumerate()
            .map(|(index, row)| {
                let blocked_by = self.runbook.steps[index]
                    .requires
                    .as_deref()
                    .unwrap_or_default()
                    .iter()
                    .filter_map(|id| {
                        let dependency = self
                            .runbook
                            .steps
                            .iter()
                            .position(|step| step.id.as_deref() == Some(id.as_str()))?;
                        (self.rows[dependency].state != StepState::Done)
                            .then(|| self.runbook.steps[dependency].label.clone())
                    })
                    .collect();
                StepProgress {
                    index,
                    state: row.state,
                    rollback_state: row.rollback_state,
                    blocked_by,
                }
            })
            .collect()
    }

    pub fn begin_step(&mut self, index: usize) -> Result<String, &'static str> {
        self.ensure_saved_revision()?;
        let step = self
            .runbook
            .steps
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if step.kind != StepKind::Command {
            return Err("Only command steps can be sent to a terminal.");
        }
        let command = command_for(step, &step.text, &self.bindings, self.shell)?;
        let progress = self.progress();
        let row = self
            .rows
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if !self.healthy
            || row.state != StepState::Pending
            || !progress[index].blocked_by.is_empty()
        {
            return Err("Review the step state and dependencies before sending this command.");
        }
        if row.attempts >= MAX_ATTEMPTS {
            return Err("Runbook step attempt limit reached.");
        }
        let old = self.rows[index].clone();
        self.rows[index].state = StepState::Running;
        self.rows[index].attempts += 1;
        if let Err(error) = self.persist() {
            self.rows[index] = old;
            return Err(error);
        }
        Ok(command)
    }

    pub fn begin_manual_step(&mut self, index: usize) -> Result<String, &'static str> {
        self.ensure_saved_revision()?;
        let (kind, text) = self
            .runbook
            .steps
            .get(index)
            .map(|step| (step.kind, step.text.clone()))
            .ok_or("The selected runbook step no longer exists.")?;
        if kind == StepKind::Command {
            return Err("Select a command step to send to the terminal.");
        }
        let progress = self.progress();
        let row = self
            .rows
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if !self.healthy
            || row.state != StepState::Pending
            || !progress[index].blocked_by.is_empty()
        {
            return Err("Review the step state and dependencies before starting it.");
        }
        if row.attempts >= MAX_ATTEMPTS {
            return Err("Runbook step attempt limit reached.");
        }
        let old = self.rows[index].clone();
        self.rows[index].attempts += 1;
        self.rows[index].state = StepState::Awaiting;
        if let Err(error) = self.persist() {
            self.rows[index] = old;
            return Err(error);
        }
        Ok(text)
    }

    pub fn begin_rollback(&mut self, index: usize) -> Result<String, &'static str> {
        self.ensure_saved_revision()?;
        let step = self
            .runbook
            .steps
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if step.kind != StepKind::Command {
            return Err("Rollback is available only for command steps.");
        }
        let command = step
            .rollback
            .as_ref()
            .ok_or("The selected command step has no rollback command.")?
            .clone();
        let command = command_for(step, &command, &self.bindings, self.shell)?;
        let row = self
            .rows
            .get(index)
            .ok_or("The selected runbook step no longer exists.")?;
        if !self.healthy
            || !matches!(
                row.state,
                StepState::Done | StepState::Failed | StepState::Uncertain | StepState::Awaiting
            )
            || !matches!(
                row.rollback_state,
                RollbackState::NotStarted
                    | RollbackState::Failed
                    | RollbackState::Uncertain
                    | RollbackState::Awaiting
            )
        {
            return Err("Review the command and rollback state before starting compensation.");
        }
        if row.rollback_attempts >= MAX_ATTEMPTS {
            return Err("Runbook rollback attempt limit reached.");
        }
        let old = self.rows[index].clone();
        self.rows[index].rollback_state = RollbackState::Running;
        self.rows[index].rollback_attempts += 1;
        if let Err(error) = self.persist() {
            self.rows[index] = old;
            return Err(error);
        }
        Ok(command)
    }

    pub fn mark_sent(
        &mut self,
        index: usize,
        rollback: bool,
        sent: bool,
    ) -> Result<(), &'static str> {
        let row = self
            .rows
            .get_mut(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let old = row.clone();
        if rollback {
            if row.rollback_state != RollbackState::Running {
                return Err("The selected rollback is not waiting to be sent.");
            }
            row.rollback_state = if sent {
                RollbackState::Awaiting
            } else {
                RollbackState::Uncertain
            };
        } else {
            if row.state != StepState::Running {
                return Err("The selected step is not waiting to be sent.");
            }
            row.state = if sent {
                StepState::Awaiting
            } else {
                StepState::Uncertain
            };
        }
        if let Err(error) = self.persist() {
            self.rows[index] = old;
            return Err(error);
        }
        Ok(())
    }

    pub fn resolve(&mut self, index: usize, decision: &str) -> Result<(), &'static str> {
        self.ensure_saved_revision()?;
        let blocked = self
            .progress()
            .get(index)
            .is_none_or(|row| !row.blocked_by.is_empty());
        let row = self
            .rows
            .get_mut(index)
            .ok_or("The selected runbook step no longer exists.")?;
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
                if !blocked
                    && matches!(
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
        let old = row.clone();
        row.state = next;
        if let Err(error) = self.persist() {
            self.rows[index] = old;
            return Err(error);
        }
        Ok(())
    }

    pub fn resolve_rollback(&mut self, index: usize, decision: &str) -> Result<(), &'static str> {
        self.ensure_saved_revision()?;
        let row = self
            .rows
            .get_mut(index)
            .ok_or("The selected runbook step no longer exists.")?;
        let next = match decision {
            "retry"
                if matches!(
                    row.rollback_state,
                    RollbackState::Failed | RollbackState::Uncertain | RollbackState::Awaiting
                ) =>
            {
                RollbackState::NotStarted
            }
            "done"
                if matches!(
                    row.rollback_state,
                    RollbackState::Failed | RollbackState::Uncertain | RollbackState::Awaiting
                ) =>
            {
                RollbackState::Done
            }
            "skip"
                if matches!(
                    row.rollback_state,
                    RollbackState::Failed | RollbackState::Uncertain | RollbackState::Awaiting
                ) =>
            {
                RollbackState::Skipped
            }
            _ => return Err("Review the current rollback state before resolving it."),
        };
        let old = row.clone();
        row.rollback_state = next;
        if let Err(error) = self.persist() {
            self.rows[index] = old;
            return Err(error);
        }
        Ok(())
    }

    fn persist(&mut self) -> Result<(), &'static str> {
        let journal = Journal {
            version: VERSION,
            revision: self.revision.clone(),
            binding: self.binding.clone(),
            rows: self.rows.clone(),
        };
        let encoded = encode(&journal)?;
        let key = journal_key(&self.runbook.name, &self.binding)?;
        if storage::write(&key, &encoded, &self.lock) {
            Ok(())
        } else {
            self.healthy = false;
            Err("Runbook checkpoint storage failed. Further execution is blocked.")
        }
    }

    pub fn discard(
        name: &str,
        route: &str,
        bindings: &BTreeMap<String, String>,
        shell: ShellMode,
        reviewed_token: &str,
    ) -> Result<bool, &'static str> {
        let binding = binding_digest(route)?;
        let key = journal_key(name, &binding)?;
        let lock = storage::acquire(&key)
            .map_err(|_| "This checkpoint is open in another window and cannot be discarded.")?;
        let runbook = super::list()?
            .into_iter()
            .find(|runbook| runbook.name == name)
            .ok_or("The selected runbook no longer exists.")?;
        let review = review(&runbook, route, bindings, shell)?;
        if review.token != reviewed_token {
            return Err("The runbook or checkpoint changed. Review it again before discarding.");
        }
        if !review.exists {
            return Ok(false);
        }
        storage::remove(&key, &lock)
            .then_some(true)
            .ok_or("Could not discard the reviewed runbook checkpoint.")
    }
}

pub struct UiState {
    execution: Option<Execution>,
    selected: Option<usize>,
    session_binding: Option<String>,
    status: String,
    output: String,
    pending_send: Option<(usize, bool, String)>,
    lock_timer: Option<slint::Timer>,
}

impl Default for UiState {
    fn default() -> Self {
        Self {
            execution: None,
            selected: None,
            session_binding: None,
            status: "Connect to an authenticated SSH terminal, then review a saved runbook.".into(),
            output: String::new(),
            pending_send: None,
            lock_timer: None,
        }
    }
}

fn refresh_ui(window: &crate::MainWindow, state: &std::rc::Rc<std::cell::RefCell<UiState>>) {
    let state = state.borrow();
    window.set_runbook_execution_open(state.execution.is_some());
    window.set_runbook_execution_busy(state.pending_send.is_some());
    window.set_runbook_execution_sequence_active(false);
    window.set_runbook_execution_status(crate::translate_status(state.status.clone().into()));
    window.set_runbook_execution_output(state.output.clone().into());
    let Some(execution) = state.execution.as_ref() else {
        window.set_runbook_execution_step_rows(
            std::rc::Rc::new(slint::VecModel::from(
                Vec::<crate::RunbookExecutionStepRow>::new(),
            ))
            .into(),
        );
        window.set_runbook_execution_selected_step(-1);
        window.set_runbook_execution_selected_kind(-1);
        window.set_runbook_execution_has_rollback(false);
        window.set_runbook_execution_command("".into());
        return;
    };
    let progress = execution.progress();
    let rows = progress
        .iter()
        .map(|row| crate::RunbookExecutionStepRow {
            index: row.index.min(i32::MAX as usize) as i32,
            label: execution.runbook().steps[row.index].label.clone().into(),
            kind_index: super::kind_index(execution.runbook().steps[row.index].kind),
            state: format!("{:?}", row.state).to_lowercase().into(),
            exit_code: -1,
            blocked_by: row.blocked_by.join(", ").into(),
            has_rollback: execution.runbook().steps[row.index].rollback.is_some(),
            rollback_state: format!("{:?}", row.rollback_state).to_lowercase().into(),
        })
        .collect::<Vec<_>>();
    window.set_runbook_execution_step_rows(std::rc::Rc::new(slint::VecModel::from(rows)).into());
    let selected = state
        .selected
        .filter(|index| *index < progress.len())
        .or_else(|| {
            progress
                .iter()
                .position(|row| row.state == StepState::Pending)
        })
        .or_else(|| (!progress.is_empty()).then_some(0));
    let Some(index) = selected else { return };
    let step = &execution.runbook().steps[index];
    window.set_runbook_execution_selected_step(index.min(i32::MAX as usize) as i32);
    window.set_runbook_execution_selected_kind(super::kind_index(step.kind));
    window.set_runbook_execution_has_rollback(step.rollback.is_some());
    window.set_runbook_execution_command(step.text.clone().into());
}

/// Install terminal-assisted checkpoint callbacks for mobile and browser
/// workspaces. The context closure returns non-secret SSH route details plus
/// an in-memory connection-generation token.
pub fn install_callbacks(
    window: &crate::MainWindow,
    context: std::rc::Rc<dyn Fn() -> Option<(String, String)>>,
) -> std::rc::Rc<std::cell::RefCell<UiState>> {
    let state = std::rc::Rc::new(std::cell::RefCell::new(UiState::default()));
    window.set_runbook_execution_supported(true);
    window.set_runbook_terminal_mode(true);
    window.set_runbook_execution_directory("".into());

    let lock_timer = slint::Timer::default();
    let timer_state = std::rc::Rc::downgrade(&state);
    let timer_window = window.as_weak();
    lock_timer.start(
        slint::TimerMode::Repeated,
        std::time::Duration::from_secs(15),
        move || {
            let Some(state_rc) = timer_state.upgrade() else { return };
            let mut state = state_rc.borrow_mut();
            let lock_lost = state
                .execution
                .as_mut()
                .is_some_and(|execution| !execution.renew_lock());
            drop(state);
            if lock_lost {
                if let Some(window) = timer_window.upgrade() {
                    window.invoke_cancel_terminal_paste();
                }
                let mut state = state_rc.borrow_mut();
                state.execution.take();
                state.pending_send = None;
                state.session_binding = None;
                state.status = "The checkpoint lock expired in another window. No pending command was replayed; review and reopen the checkpoint.".into();
                drop(state);
            }
            if let Some(window) = timer_window.upgrade() { refresh_ui(&window, &state_rc); }
        },
    );
    state.borrow_mut().lock_timer = Some(lock_timer);

    let review_route = std::rc::Rc::clone(&context);
    let review_state = std::rc::Rc::clone(&state);
    let review_window = window.as_weak();
    window.on_review_runbook_execution(move |name, _directory, inputs| {
        let Some(window) = review_window.upgrade() else {
            return "".into();
        };
        let bindings = match parse_bindings(inputs.as_str()) {
            Ok(bindings) => bindings,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return "".into();
            }
        };
        let shell = match ShellMode::from_index(window.get_runbook_execution_shell_index()) {
            Ok(shell) => shell,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return "".into();
            }
        };
        let Some((route, _session)) = review_route() else {
            window.set_runbook_execution_status(crate::translate_status(
                "Connect an authenticated SSH terminal before reviewing a checkpoint.".into(),
            ));
            return "".into();
        };
        let runbook = match super::list()
            .ok()
            .and_then(|items| items.into_iter().find(|item| item.name == name.as_str()))
        {
            Some(runbook) => runbook,
            None => {
                window.set_runbook_execution_status(crate::translate_status(
                    "The selected runbook no longer exists.".into(),
                ));
                return "".into();
            }
        };
        match review(&runbook, &route, &bindings, shell) {
            Ok(checkpoint) => {
                window.set_runbook_execution_checkpoint_exists(checkpoint.exists);
                window.set_runbook_execution_checkpoint_valid(checkpoint.valid);
                window.set_runbook_execution_discard_ready(checkpoint.exists);
                window.set_runbook_execution_checkpoint_summary(checkpoint.summary.into());
                review_state.borrow_mut().status =
                    "Checkpoint reviewed. Opening it will never send a command.".into();
                window.set_runbook_execution_status(crate::translate_status(
                    review_state.borrow().status.clone().into(),
                ));
                checkpoint.token.into()
            }
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                "".into()
            }
        }
    });

    let open_route = std::rc::Rc::clone(&context);
    let open_state = std::rc::Rc::clone(&state);
    let open_window = window.as_weak();
    window.on_open_runbook_execution(move |name, _directory, inputs, token| {
        let Some(window) = open_window.upgrade() else { return false };
        let bindings = match parse_bindings(inputs.as_str()) {
            Ok(bindings) => bindings,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return false;
            }
        };
        let shell = match ShellMode::from_index(window.get_runbook_execution_shell_index()) {
            Ok(shell) => shell,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return false;
            }
        };
        if open_state.borrow().execution.is_some() {
            window.set_runbook_execution_status(crate::translate_status("Release the current checkpoint before opening another runbook.".into()));
            return false;
        }
        let Some((route, session)) = open_route() else {
            window.set_runbook_execution_status(crate::translate_status("The authenticated SSH terminal is no longer active.".into()));
            return false;
        };
        let runbook = match super::list().ok().and_then(|items| items.into_iter().find(|item| item.name == name.as_str())) {
            Some(runbook) => runbook,
            None => { window.set_runbook_execution_status(crate::translate_status("The selected runbook no longer exists.".into())); return false; }
        };
        match Execution::open(runbook, &route, bindings, shell, token.as_str()) {
            Ok(execution) => {
                let recovered = execution.progress().iter().any(|row| row.state == StepState::Uncertain || row.rollback_state == RollbackState::Uncertain);
                let mut state = open_state.borrow_mut();
                state.selected = execution.progress().iter().position(|row| row.state == StepState::Pending)
                    .or_else(|| (!execution.runbook().steps.is_empty()).then_some(0));
                state.session_binding = Some(session);
                state.status = if recovered { "Interrupted terminal work is marked uncertain. Inspect it before retrying, marking done, or skipping.".into() }
                    else { "Checkpoint opened. Commands are sent only after a selected step action and terminal paste review.".into() };
                state.output.clear();
                state.execution = Some(execution);
                drop(state);
                window.set_runbook_author_name(name);
                window.set_runbook_execution_input_json("{}".into());
                window.set_runbook_execution_review_token("".into());
                window.set_runbook_execution_checkpoint_summary("".into());
                window.set_runbook_execution_checkpoint_exists(false);
                window.set_runbook_execution_discard_ready(false);
                refresh_ui(&window, &open_state);
                true
            }
            Err(error) => { window.set_runbook_execution_status(crate::translate_status(error.into())); false }
        }
    });

    let refresh_route = std::rc::Rc::clone(&context);
    let refresh_state = std::rc::Rc::clone(&state);
    let refresh_window = window.as_weak();
    window.on_refresh_runbook_execution(move |name| {
        let Some(window) = refresh_window.upgrade() else { return };
        if refresh_state.borrow().execution.as_ref().is_some_and(|execution| execution.runbook().name == name.as_str()) {
            refresh_ui(&window, &refresh_state);
            return;
        }
        let Some((route, _session)) = refresh_route() else {
            window.set_runbook_execution_checkpoint_exists(false);
            window.set_runbook_execution_checkpoint_summary("".into());
            window.set_runbook_execution_status(crate::translate_status("Connect an authenticated SSH terminal before reviewing a checkpoint.".into()));
            return;
        };
        let Some(runbook) = super::list().ok().and_then(|items| items.into_iter().find(|item| item.name == name.as_str())) else { return };
        let bindings = match parse_bindings(window.get_runbook_execution_input_json().as_str()) {
            Ok(bindings) => bindings,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return;
            }
        };
        let shell = match ShellMode::from_index(window.get_runbook_execution_shell_index()) {
            Ok(shell) => shell,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return;
            }
        };
        match review(&runbook, &route, &bindings, shell) {
            Ok(checkpoint) => {
                window.set_runbook_execution_checkpoint_exists(checkpoint.exists);
                window.set_runbook_execution_checkpoint_valid(checkpoint.valid);
                window.set_runbook_execution_discard_ready(checkpoint.exists);
                window.set_runbook_execution_checkpoint_summary(checkpoint.summary.into());
                window.set_runbook_execution_status(crate::translate_status("Review the exact runbook, revision and authenticated terminal route before opening.".into()));
            }
            Err(error) => window.set_runbook_execution_status(crate::translate_status(error.into())),
        }
    });

    let select_state = std::rc::Rc::clone(&state);
    let select_window = window.as_weak();
    window.on_select_runbook_execution_step(move |index| {
        let Some(window) = select_window.upgrade() else {
            return;
        };
        let mut state = select_state.borrow_mut();
        state.selected = usize::try_from(index).ok().filter(|index| {
            state
                .execution
                .as_ref()
                .is_some_and(|execution| *index < execution.runbook().steps.len())
        });
        state.output.clear();
        drop(state);
        refresh_ui(&window, &select_state);
    });

    let run_state = std::rc::Rc::clone(&state);
    let run_context = std::rc::Rc::clone(&context);
    let run_window = window.as_weak();
    window.on_run_runbook_step(move |index| {
        let Some(window) = run_window.upgrade() else { return };
        if !window.get_input_ready() {
            window.set_runbook_execution_status(crate::translate_status("Connect the reviewed SSH terminal before starting a step.".into()));
            return;
        }
        if window.get_terminal_paste_review_visible() {
            window.set_runbook_execution_status(crate::translate_status("Finish the current terminal paste review before starting another step.".into()));
            return;
        }
        let Some((route, session)) = run_context() else { window.set_runbook_execution_status(crate::translate_status("Reconnect to the reviewed SSH route before continuing. No command was sent.".into())); return; };
        let Some(index) = usize::try_from(index).ok() else { return };
        let command = {
            let mut state = run_state.borrow_mut();
            if state.pending_send.is_some() { return; }
            if state.session_binding.as_deref() != Some(session.as_str()) { state.status = "The terminal session changed. Reopen the reviewed checkpoint before continuing.".into(); None }
            else {
            let Some(execution) = state.execution.as_mut() else { return };
            if !execution.matches_route(&route) { state.status = "The SSH route changed. Review and open the checkpoint for the current terminal.".into(); None }
            else {
            let Some(kind) = execution.runbook().steps.get(index).map(|step| step.kind) else { return };
            if kind == StepKind::Command {
                match execution.begin_step(index) {
                    Ok(command) => { state.pending_send = Some((index, false, session)); state.status = "Review the command in the terminal paste dialog. Confirmation also sends the terminal Enter key.".into(); Some(command) }
                    Err(error) => { state.status = error.into(); None }
                }
            } else {
                match execution.begin_manual_step(index) {
                    Ok(text) => { state.output = if matches!(kind, StepKind::Draft | StepKind::Copy) { text } else { String::new() }; state.status = "Manual step is awaiting your review and completion.".into(); None }
                    Err(error) => { state.status = error.into(); None }
                }
            }
            }
            }
        };
        if let Some(command) = command { window.invoke_request_terminal_paste(command.into()); }
        refresh_ui(&window, &run_state);
    });

    let rollback_review_state = std::rc::Rc::clone(&state);
    window.on_review_runbook_rollback(move |index| {
        let state = rollback_review_state.borrow();
        let Some(execution) = state.execution.as_ref() else {
            return "".into();
        };
        let Some(step) = usize::try_from(index)
            .ok()
            .and_then(|index| execution.runbook().steps.get(index))
        else {
            return "".into();
        };
        step.rollback.clone().unwrap_or_default().into()
    });

    let rollback_state = std::rc::Rc::clone(&state);
    let rollback_context = std::rc::Rc::clone(&context);
    let rollback_window = window.as_weak();
    window.on_run_runbook_rollback(move |index, reviewed_text| {
        let Some(window) = rollback_window.upgrade() else { return };
        if !window.get_input_ready() {
            window.set_runbook_execution_status(crate::translate_status("Connect the reviewed SSH terminal before starting a rollback.".into()));
            return;
        }
        if window.get_terminal_paste_review_visible() {
            window.set_runbook_execution_status(crate::translate_status("Finish the current terminal paste review before starting a rollback.".into()));
            return;
        }
        let Some((route, session)) = rollback_context() else { window.set_runbook_execution_status(crate::translate_status("Reconnect to the reviewed SSH route before continuing. No rollback was sent.".into())); return; };
        let Some(index) = usize::try_from(index).ok() else { return };
        let command = {
            let mut state = rollback_state.borrow_mut();
            if state.pending_send.is_some() { return; }
            if state.session_binding.as_deref() != Some(session.as_str()) { state.status = "The terminal session changed. Reopen the reviewed checkpoint before continuing.".into(); None }
            else {
            let Some(execution) = state.execution.as_mut() else { return };
            if !execution.matches_route(&route) { state.status = "The SSH route changed. Review and open the checkpoint for the current terminal.".into(); None }
            else {
            if execution.runbook().steps.get(index).and_then(|step| step.rollback.as_deref()) != Some(reviewed_text.as_str()) {
                state.status = "The rollback text changed. Review it again before sending.".into();
                None
            } else {
                match execution.begin_rollback(index) {
                    Ok(command) => { state.pending_send = Some((index, true, session)); state.status = "Review the rollback command in the terminal paste dialog. Confirmation also sends the terminal Enter key.".into(); Some(command) }
                    Err(error) => { state.status = error.into(); None }
                }
            }
            }
            }
        };
        if let Some(command) = command { window.invoke_request_terminal_paste(command.into()); }
        refresh_ui(&window, &rollback_state);
    });

    let resolve_state = std::rc::Rc::clone(&state);
    let resolve_window = window.as_weak();
    window.on_resolve_runbook_step(move |index, decision| {
        let Some(window) = resolve_window.upgrade() else {
            return;
        };
        let mut state = resolve_state.borrow_mut();
        state.status = match state
            .execution
            .as_mut()
            .ok_or("Open a reviewed checkpoint first.")
            .and_then(|execution| {
                usize::try_from(index)
                    .map_err(|_| "Select a valid runbook step.")
                    .and_then(|index| execution.resolve(index, decision.as_str()))
            }) {
            Ok(()) => "Runbook step progress was updated.".into(),
            Err(error) => error.into(),
        };
        drop(state);
        refresh_ui(&window, &resolve_state);
    });

    let resolve_rollback_state = std::rc::Rc::clone(&state);
    let resolve_rollback_window = window.as_weak();
    window.on_resolve_runbook_rollback(move |index, decision| {
        let Some(window) = resolve_rollback_window.upgrade() else {
            return;
        };
        let mut state = resolve_rollback_state.borrow_mut();
        state.status = match state
            .execution
            .as_mut()
            .ok_or("Open a reviewed checkpoint first.")
            .and_then(|execution| {
                usize::try_from(index)
                    .map_err(|_| "Select a valid runbook step.")
                    .and_then(|index| execution.resolve_rollback(index, decision.as_str()))
            }) {
            Ok(()) => "Runbook rollback progress was updated.".into(),
            Err(error) => error.into(),
        };
        drop(state);
        refresh_ui(&window, &resolve_rollback_state);
    });

    let release_state = std::rc::Rc::clone(&state);
    let release_window = window.as_weak();
    window.on_release_runbook_execution(move || {
        let Some(window) = release_window.upgrade() else {
            return;
        };
        let mut state = release_state.borrow_mut();
        if state.pending_send.is_some() {
            state.status = "Finish or cancel the pending terminal paste review first.".into();
        } else {
            state.execution.take();
            state.selected = None;
            state.output.clear();
            state.status = "Checkpoint released. Saved progress remains on this device.".into();
        }
        drop(state);
        refresh_ui(&window, &release_state);
    });

    let discard_route = std::rc::Rc::clone(&context);
    let discard_window = window.as_weak();
    window.on_discard_runbook_checkpoint(move |name, token| {
        let Some(window) = discard_window.upgrade() else {
            return;
        };
        let Some((route, _session)) = discard_route() else {
            window.set_runbook_execution_status(crate::translate_status(
                "Reconnect to the reviewed SSH route before discarding progress.".into(),
            ));
            return;
        };
        let bindings = match parse_bindings(window.get_runbook_execution_input_json().as_str()) {
            Ok(bindings) => bindings,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return;
            }
        };
        let shell = match ShellMode::from_index(window.get_runbook_execution_shell_index()) {
            Ok(shell) => shell,
            Err(error) => {
                window.set_runbook_execution_status(crate::translate_status(error.into()));
                return;
            }
        };
        window.set_runbook_execution_status(crate::translate_status(
            match Execution::discard(name.as_str(), &route, &bindings, shell, token.as_str()) {
                Ok(true) => "Reviewed terminal checkpoint discarded.".into(),
                Ok(false) => "No terminal checkpoint exists.".into(),
                Err(error) => error.into(),
            },
        ));
        window.set_runbook_execution_review_token("".into());
        window.invoke_refresh_runbook_execution(name);
    });

    let close_state = std::rc::Rc::clone(&state);
    let close_window = window.as_weak();
    window.on_close_runbooks(move || {
        let Some(window) = close_window.upgrade() else {
            return;
        };
        if has_pending_send(&close_state) {
            window.invoke_cancel_terminal_paste();
        }
        let mut state = close_state.borrow_mut();
        state.execution.take();
        state.pending_send = None;
        state.session_binding = None;
        state.selected = None;
        state.output.clear();
        state.status = "Checkpoint released. Saved progress remains on this device.".into();
        drop(state);
        window.set_runbook_visible(false);
        window.set_runbook_import_ready(false);
        window.set_runbook_review_token("".into());
        window.set_runbook_remove_name("".into());
        window.set_runbook_remove_token("".into());
        window.set_runbook_execution_input_json("{}".into());
        window.set_runbook_execution_review_token("".into());
        refresh_ui(&window, &close_state);
    });

    state
}

pub fn finish_pending_send(
    window: &crate::MainWindow,
    state: &std::rc::Rc<std::cell::RefCell<UiState>>,
    sent: bool,
    current_route: Option<&str>,
    current_session: Option<&str>,
) {
    let mut current = state.borrow_mut();
    if let Some((index, rollback, session)) = current.pending_send.take() {
        if let Some(execution) = current.execution.as_mut() {
            let sent = sent
                && current_session == Some(session.as_str())
                && current_route.is_some_and(|route| execution.matches_route(route));
            current.status = match execution.mark_sent(index, rollback, sent) {
                Ok(()) if sent => "Command was sent to the reviewed SSH terminal. Mark its result manually after inspection.".into(),
                Ok(()) => "The terminal session changed or did not confirm the send. This step is uncertain and will not be replayed.".into(),
                Err(error) => error.into(),
            };
        }
    }
    drop(current);
    refresh_ui(window, state);
}

pub fn pending_send_matches_context(
    state: &std::rc::Rc<std::cell::RefCell<UiState>>,
    current_route: Option<&str>,
    current_session: Option<&str>,
) -> bool {
    let mut state = state.borrow_mut();
    let Some(session) = state
        .pending_send
        .as_ref()
        .map(|(_, _, session)| session.clone())
    else {
        return true;
    };
    current_session == Some(session.as_str())
        && current_route.is_some_and(|route| {
            state.execution.as_mut().is_some_and(|execution| {
                execution.matches_route(route) && execution.ensure_saved_revision().is_ok()
            })
        })
}

pub fn has_pending_send(state: &std::rc::Rc<std::cell::RefCell<UiState>>) -> bool {
    state.borrow().pending_send.is_some()
}

pub fn cancel_pending_send(
    window: &crate::MainWindow,
    state: &std::rc::Rc<std::cell::RefCell<UiState>>,
) {
    let mut current = state.borrow_mut();
    if let Some((index, rollback, _session)) = current.pending_send.take() {
        if let Some(execution) = current.execution.as_mut() {
            let result = if rollback {
                execution.mark_sent(index, true, false)
            } else {
                execution.mark_sent(index, false, false)
            };
            current.status = match result { Ok(()) => "Terminal paste review was canceled. The step is uncertain and will not be replayed.".into(), Err(error) => error.into() };
        }
    }
    drop(current);
    refresh_ui(window, state);
}

#[cfg(not(target_arch = "wasm32"))]
mod storage {
    use std::sync::atomic::{AtomicU64, Ordering};
    use std::{fs, fs::OpenOptions, path::PathBuf};

    static WRITE_COUNTER: AtomicU64 = AtomicU64::new(0);

    pub(super) struct Lock {
        _file: fs::File,
    }

    fn path(key: &str) -> Option<PathBuf> {
        #[cfg(target_os = "android")]
        let base = crate::appearance::DATA_DIR.get()?.clone();
        #[cfg(target_os = "windows")]
        let base = PathBuf::from(std::env::var_os("APPDATA")?);
        #[cfg(target_vendor = "apple")]
        let base = PathBuf::from(std::env::var_os("HOME")?).join("Library/Application Support");
        #[cfg(not(any(target_os = "android", target_os = "windows", target_vendor = "apple")))]
        let base = std::env::var_os("XDG_CONFIG_HOME")
            .map(PathBuf::from)
            .filter(|path| path.is_absolute())
            .or_else(|| std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))?;
        base.is_absolute().then(|| {
            base.join("kwing-slint/runbook-terminal")
                .join(format!("{key}.json"))
        })
    }

    pub(super) fn acquire(key: &str) -> Result<Lock, ()> {
        let data_path = path(key).ok_or(())?;
        let parent = data_path.parent().ok_or(())?;
        fs::create_dir_all(parent).map_err(|_| ())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            fs::set_permissions(parent, fs::Permissions::from_mode(0o700)).map_err(|_| ())?;
        }
        let lock_path = data_path.with_extension("lock");
        if fs::symlink_metadata(&lock_path).is_ok_and(|metadata| metadata.file_type().is_symlink())
        {
            return Err(());
        }
        let mut options = OpenOptions::new();
        options.read(true).write(true).create(true);
        #[cfg(unix)]
        {
            use std::os::unix::fs::OpenOptionsExt;
            options.mode(0o600);
        }
        let file = options.open(lock_path).map_err(|_| ())?;
        file.try_lock().map_err(|_| ())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            file.set_permissions(fs::Permissions::from_mode(0o600))
                .map_err(|_| ())?;
        }
        Ok(Lock { _file: file })
    }

    pub(super) fn renew(_lock: &Lock) -> bool {
        true
    }

    pub fn read(key: &str) -> Result<Option<String>, ()> {
        let path = path(key).ok_or(())?;
        match fs::symlink_metadata(&path) {
            Ok(meta)
                if meta.file_type().is_symlink()
                    || !meta.is_file()
                    || meta.len() as usize > super::MAX_JOURNAL_BYTES =>
            {
                Err(())
            }
            Ok(_) => fs::read_to_string(path).map(Some).map_err(|_| ()),
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(None),
            Err(_) => Err(()),
        }
    }

    pub fn write(key: &str, contents: &str, _lock: &Lock) -> bool {
        if contents.len() > super::MAX_JOURNAL_BYTES {
            return false;
        }
        let Some(path) = path(key) else { return false };
        let Some(parent) = path.parent() else {
            return false;
        };
        if fs::create_dir_all(parent).is_err() {
            return false;
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            if fs::set_permissions(parent, fs::Permissions::from_mode(0o700)).is_err() {
                return false;
            }
        }
        if let Ok(metadata) = fs::symlink_metadata(&path)
            && (metadata.file_type().is_symlink() || !metadata.is_file())
        {
            return false;
        }
        if !path.exists() {
            let Ok(entries) = fs::read_dir(parent) else {
                return false;
            };
            let mut count = 0usize;
            for entry in entries {
                let Ok(entry) = entry else { return false };
                if entry
                    .path()
                    .extension()
                    .is_some_and(|extension| extension == "json")
                {
                    count += 1;
                    if count >= super::MAX_JOURNALS {
                        return false;
                    }
                }
            }
        }
        let nonce = WRITE_COUNTER.fetch_add(1, Ordering::Relaxed);
        let pending = path.with_extension(format!("{}-{nonce}.tmp", std::process::id()));
        let mut pending_options = OpenOptions::new();
        pending_options.write(true).create_new(true);
        #[cfg(unix)]
        {
            use std::os::unix::fs::OpenOptionsExt;
            pending_options.mode(0o600);
        }
        let result = pending_options.open(&pending).is_ok_and(|mut file| {
            use std::io::Write;
            file.write_all(contents.as_bytes()).is_ok() && file.sync_all().is_ok()
        }) && fs::rename(&pending, &path).is_ok();
        #[cfg(unix)]
        let result =
            result && fs::File::open(parent).is_ok_and(|directory| directory.sync_all().is_ok());
        if !result {
            let _ = fs::remove_file(pending);
        }
        result
    }

    pub fn remove(key: &str, _lock: &Lock) -> bool {
        let Some(path) = path(key) else { return false };
        match fs::remove_file(path) {
            Ok(()) => true,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => true,
            Err(_) => false,
        }
    }
}

#[cfg(target_arch = "wasm32")]
mod storage {
    use wasm_bindgen::prelude::*;
    #[wasm_bindgen(inline_js = r#"
        export function read(key) { try { return localStorage.getItem("kwing-slint.runbook-terminal." + key); } catch { return null; } }
        const lockName = key => "kwing-slint.runbook-terminal-lock." + key;
        export function acquire_lock(key, owner) {
            try {
                const name = lockName(key);
                const now = Date.now();
                const current = JSON.parse(localStorage.getItem(name) || "null");
                if (current && current.expires > now && current.owner !== owner) return false;
                localStorage.setItem(name, JSON.stringify({ owner, expires: now + 45000 }));
                const saved = JSON.parse(localStorage.getItem(name) || "null");
                return saved && saved.owner === owner;
            } catch { return false; }
        }
        export function renew_lock(key, owner) {
            try {
                const name = lockName(key);
                const now = Date.now();
                const current = JSON.parse(localStorage.getItem(name) || "null");
                if (!current || current.owner !== owner || current.expires <= now) return false;
                localStorage.setItem(name, JSON.stringify({ owner, expires: now + 45000 }));
                return true;
            } catch { return false; }
        }
        export function release_lock(key, owner) {
            try {
                const name = lockName(key);
                const current = JSON.parse(localStorage.getItem(name) || "null");
                if (current && current.owner === owner) localStorage.removeItem(name);
            } catch {}
        }
        export function write(key, value) {
            try {
                const prefix = "kwing-slint.runbook-terminal.";
                const name = prefix + key;
                let count = 0;
                let total = 0;
                for (let index = 0; index < localStorage.length; index++) {
                    const itemKey = localStorage.key(index);
                    if (!itemKey || !itemKey.startsWith(prefix)) continue;
                    count++;
                    if (itemKey !== name) total += (localStorage.getItem(itemKey) || "").length * 2;
                }
                if (localStorage.getItem(name) === null && count >= 256) return false;
                if (total + value.length * 2 > 4 * 1024 * 1024) return false;
                localStorage.setItem(name, value);
                return true;
            } catch { return false; }
        }
        export function remove(key) { try { localStorage.removeItem("kwing-slint.runbook-terminal." + key); return true; } catch { return false; } }
    "#)]
    extern "C" {
        #[wasm_bindgen(js_name = read)]
        fn read_raw(key: &str) -> Option<String>;
        #[wasm_bindgen(js_name = acquire_lock)]
        fn acquire_lock_raw(key: &str, owner: &str) -> bool;
        #[wasm_bindgen(js_name = renew_lock)]
        fn renew_lock_raw(key: &str, owner: &str) -> bool;
        #[wasm_bindgen(js_name = release_lock)]
        fn release_lock_raw(key: &str, owner: &str);
        #[wasm_bindgen(js_name = write)]
        fn write_raw(key: &str, value: &str) -> bool;
        #[wasm_bindgen(js_name = remove)]
        fn remove_raw(key: &str) -> bool;
    }
    pub(super) struct Lock {
        key: String,
        owner: String,
    }

    impl Drop for Lock {
        fn drop(&mut self) {
            release_lock_raw(&self.key, &self.owner);
        }
    }

    pub(super) fn acquire(key: &str) -> Result<Lock, ()> {
        let owner = format!(
            "{:x}-{:x}",
            js_sys::Date::now() as u64,
            (js_sys::Math::random() * u64::MAX as f64) as u64
        );
        if acquire_lock_raw(key, &owner) {
            Ok(Lock {
                key: key.to_owned(),
                owner,
            })
        } else {
            Err(())
        }
    }

    pub(super) fn renew(lock: &Lock) -> bool {
        renew_lock_raw(&lock.key, &lock.owner)
    }
    pub fn read(key: &str) -> Result<Option<String>, ()> {
        let value = read_raw(key);
        if value
            .as_ref()
            .is_some_and(|contents| contents.len() > super::MAX_JOURNAL_BYTES)
        {
            return Err(());
        }
        Ok(value)
    }

    pub fn write(key: &str, value: &str, lock: &Lock) -> bool {
        renew(lock) && write_raw(key, value)
    }

    pub fn remove(key: &str, lock: &Lock) -> bool {
        renew(lock) && remove_raw(key)
    }
}
