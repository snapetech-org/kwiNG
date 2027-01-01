// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::collections::{BTreeMap, BTreeSet};

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

const VERSION: u8 = 1;
const MAX_FILE_BYTES: usize = 1024 * 1024;
const MAX_RUNBOOKS: usize = 256;
const MAX_STEPS: usize = 16;
const MAX_TEXT_UNITS: usize = 16_384;
const MAX_STEP_TEXT_UNITS: usize = 4096;

#[cfg(all(
    not(target_arch = "wasm32"),
    not(target_os = "android"),
    not(target_os = "ios")
))]
pub mod execution;

pub mod terminal_execution;

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Runbook {
    pub name: String,
    pub steps: Vec<Step>,
}

#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum StepKind {
    Draft,
    Copy,
    Note,
    Command,
    Wait,
}

pub fn kind_index(kind: StepKind) -> i32 {
    match kind {
        StepKind::Draft => 0,
        StepKind::Copy => 1,
        StepKind::Note => 2,
        StepKind::Command => 3,
        StepKind::Wait => 4,
    }
}

#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum InputKind {
    Text,
    Integer,
    Boolean,
    Path,
}

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
pub struct Step {
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub id: Option<String>,
    pub label: String,
    pub kind: StepKind,
    pub text: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub requires: Option<Vec<String>>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub rollback: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub timeout_seconds: Option<u16>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub rollback_timeout_seconds: Option<u16>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub inputs: Option<BTreeMap<String, InputKind>>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub success_exit_codes: Option<Vec<u8>>,
}

#[derive(Clone, Debug, Default, Deserialize, Serialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct StepAdvanced {
    #[serde(default, skip_serializing_if = "Option::is_none")]
    id: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    requires: Option<Vec<String>>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    rollback: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    timeout_seconds: Option<u16>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    rollback_timeout_seconds: Option<u16>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    inputs: Option<BTreeMap<String, InputKind>>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    success_exit_codes: Option<Vec<u8>>,
}

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct Document {
    version: u8,
    entries: BTreeMap<String, String>,
}

#[derive(Clone, Debug, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
struct PortableDocument {
    format: String,
    version: u8,
    kind: String,
    entries: BTreeMap<String, String>,
}

#[derive(Serialize)]
struct RecipeRef<'a> {
    steps: &'a [Step],
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Recipe {
    steps: Vec<Step>,
}

#[derive(Clone, Debug, PartialEq)]
pub struct ImportReview {
    pub count: usize,
    pub conflicts: Vec<String>,
    pub token: String,
}

fn text_units(text: &str) -> usize {
    text.encode_utf16().count()
}

fn valid_text(text: &str) -> bool {
    text_units(text) <= MAX_TEXT_UNITS
        && !text.chars().any(|character| {
            let code = character as u32;
            (code < 0x20 && character != '\n' && character != '\t')
                || (0x7f..=0x9f).contains(&code)
                || code == 0x061c
                || code == 0x200e
                || code == 0x200f
                || (0x202a..=0x202e).contains(&code)
                || (0x2066..=0x2069).contains(&code)
        })
}

fn valid_name(name: &str) -> bool {
    !name.is_empty()
        && text_units(name) <= 100
        && name.trim() == name
        && valid_text(name)
        && !name.contains(['\n', '\t'])
}

fn valid_id(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= 40
        && id
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'_' | b'-'))
}

fn valid_input_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= 32
        && name.as_bytes()[0].is_ascii_uppercase()
        && name
            .bytes()
            .all(|byte| byte.is_ascii_uppercase() || byte.is_ascii_digit() || byte == b'_')
}

fn valid_timeout(value: Option<u16>) -> bool {
    value.is_none_or(|seconds| (1..=3600).contains(&seconds))
}

fn validate(runbook: &Runbook) -> Result<(), &'static str> {
    if !valid_name(&runbook.name) || runbook.steps.is_empty() || runbook.steps.len() > MAX_STEPS {
        return Err("Check the runbook name and step count.");
    }

    let has_graph = runbook
        .steps
        .iter()
        .any(|step| step.id.is_some() || step.requires.is_some());
    let mut ids = BTreeSet::new();
    let mut input_schema = BTreeMap::new();
    let mut text_size = 0;

    for step in &runbook.steps {
        text_size += text_units(&step.text);
        if !valid_name(&step.label)
            || !valid_text(&step.text)
            || step.text.trim().is_empty()
            || text_units(&step.text) > MAX_STEP_TEXT_UNITS
        {
            return Err("Check each runbook step label and text.");
        }
        if has_graph {
            let Some(id) = step.id.as_deref().filter(|id| valid_id(id)) else {
                return Err("Every dependency step needs a unique valid ID.");
            };
            if !ids.insert(id.to_owned()) || step.requires.is_none() {
                return Err("Every dependency step needs a unique valid ID and dependency list.");
            }
        }
        if step.kind == StepKind::Wait {
            let Ok(seconds) = step.text.parse::<u16>() else {
                return Err("Wait steps need a whole number of seconds from 1 to 3600.");
            };
            if !(1..=3600).contains(&seconds) || seconds.to_string() != step.text {
                return Err("Wait steps need a whole number of seconds from 1 to 3600.");
            }
        }
        if !valid_timeout(step.timeout_seconds)
            || !valid_timeout(step.rollback_timeout_seconds)
            || (step.timeout_seconds.is_some() && step.kind != StepKind::Command)
            || (step.rollback_timeout_seconds.is_some() && step.rollback.is_none())
        {
            return Err("Check the step timeout values.");
        }
        if let Some(rollback) = &step.rollback {
            text_size += text_units(rollback);
            if step.kind != StepKind::Command
                || !valid_text(rollback)
                || rollback.trim().is_empty()
                || text_units(rollback) > MAX_STEP_TEXT_UNITS
            {
                return Err("Rollback text is valid only for command steps.");
            }
        }
        if let Some(codes) = &step.success_exit_codes {
            let unique = codes.iter().copied().collect::<BTreeSet<_>>();
            if step.kind != StepKind::Command
                || codes.is_empty()
                || codes.len() > 8
                || unique.len() != codes.len()
            {
                return Err("Check the command step's accepted exit codes.");
            }
        }
        if let Some(inputs) = &step.inputs {
            if step.kind != StepKind::Command || inputs.is_empty() {
                return Err("Typed inputs are allowed only on command steps.");
            }
            for (name, kind) in inputs {
                if !valid_input_name(name)
                    || input_schema
                        .get(name)
                        .is_some_and(|previous| *previous != kind)
                {
                    return Err("Runbook input names must be valid and use one consistent type.");
                }
                input_schema.insert(name, kind);
                if input_schema.len() > 8 {
                    return Err("A runbook can declare at most eight typed inputs.");
                }
            }
        }
    }

    if text_size > MAX_TEXT_UNITS {
        return Err("Runbook step text exceeds the 16 KiB limit.");
    }
    if has_graph {
        for step in &runbook.steps {
            let id = step.id.as_deref().expect("validated graph step ID");
            let mut dependencies = BTreeSet::new();
            for dependency in step.requires.as_deref().unwrap_or_default() {
                if !valid_id(dependency)
                    || dependency == id
                    || !ids.contains(dependency)
                    || !dependencies.insert(dependency)
                {
                    return Err("Runbook dependencies must refer to unique, different step IDs.");
                }
            }
        }
        if ordered_steps(&runbook.steps).is_none() {
            return Err("Runbook dependencies contain a cycle.");
        }
    }
    Ok(())
}

pub fn ordered_steps(steps: &[Step]) -> Option<Vec<usize>> {
    let has_graph = steps
        .iter()
        .any(|step| step.id.is_some() || step.requires.is_some());
    if !has_graph {
        return Some((0..steps.len()).collect());
    }
    let mut ids = BTreeSet::new();
    for step in steps {
        let id = step.id.as_deref()?;
        if !valid_id(id) || !ids.insert(id) || step.requires.is_none() {
            return None;
        }
    }
    for step in steps {
        let id = step.id.as_deref()?;
        let mut dependencies = BTreeSet::new();
        for dependency in step.requires.as_deref().unwrap_or_default() {
            if !valid_id(dependency)
                || dependency == id
                || !ids.contains(dependency.as_str())
                || !dependencies.insert(dependency)
            {
                return None;
            }
        }
    }
    let mut emitted = BTreeSet::new();
    let mut ordered = Vec::with_capacity(steps.len());
    while ordered.len() < steps.len() {
        let next = steps.iter().enumerate().find_map(|(index, step)| {
            let id = step.id.as_deref()?;
            if emitted.contains(id) {
                return None;
            }
            let ready = step
                .requires
                .as_deref()
                .unwrap_or_default()
                .iter()
                .all(|dependency| emitted.contains(dependency));
            ready.then_some((index, id))
        });
        let (index, id) = next?;
        emitted.insert(id.to_owned());
        ordered.push(index);
    }
    Some(ordered)
}

fn parse_entries(
    entries: BTreeMap<String, String>,
) -> Result<BTreeMap<String, Runbook>, &'static str> {
    if entries.len() > MAX_RUNBOOKS {
        return Err("The runbook file is invalid or unsupported.");
    }
    let mut runbooks = BTreeMap::new();
    for (name, value) in entries {
        let recipe = serde_json::from_str::<Recipe>(&value)
            .map_err(|_| "A runbook recipe is invalid or unsupported.")?;
        let runbook = Runbook {
            name: name.clone(),
            steps: recipe.steps,
        };
        validate(&runbook)?;
        runbooks.insert(name, runbook);
    }
    Ok(runbooks)
}

fn parse(contents: &str) -> Result<BTreeMap<String, Runbook>, &'static str> {
    if contents.len() > MAX_FILE_BYTES {
        return Err("The runbook file is too large.");
    }
    let document = serde_json::from_str::<Document>(contents)
        .map_err(|_| "The runbook file is invalid or unsupported.")?;
    if document.version != VERSION {
        return Err("The runbook file is invalid or unsupported.");
    }
    parse_entries(document.entries)
}

fn parse_portable(contents: &str) -> Result<BTreeMap<String, Runbook>, &'static str> {
    if contents.len() > MAX_FILE_BYTES {
        return Err("The runbook file is too large.");
    }
    let document = serde_json::from_str::<PortableDocument>(contents)
        .map_err(|_| "The runbook import is invalid or unsupported.")?;
    if document.format != "kwing-workflow"
        || document.version != VERSION
        || document.kind != "macro-recipes"
    {
        return Err("The import is not a supported kwiNG runbook document.");
    }
    parse_entries(document.entries)
}

fn encode(runbooks: &BTreeMap<String, Runbook>) -> Result<String, &'static str> {
    if runbooks.len() > MAX_RUNBOOKS {
        return Err("The saved runbook limit has been reached.");
    }
    let mut entries = BTreeMap::new();
    for runbook in runbooks.values() {
        let value = serde_json::to_string(&RecipeRef {
            steps: &runbook.steps,
        })
        .map_err(|_| "Could not encode runbooks.")?;
        entries.insert(runbook.name.clone(), value);
    }
    let document = Document {
        version: VERSION,
        entries,
    };
    let encoded = serde_json::to_string(&document).map_err(|_| "Could not encode runbooks.")?;
    (encoded.len() <= MAX_FILE_BYTES)
        .then_some(encoded)
        .ok_or("The saved runbook file would be too large.")
}

fn digest(bytes: &[u8]) -> String {
    format!("{:x}", Sha256::digest(bytes))
}

pub fn revision(runbook: &Runbook) -> Option<String> {
    let encoded = serde_json::to_vec(runbook).ok()?;
    Some(digest(&encoded))
}

pub fn list() -> Result<Vec<Runbook>, &'static str> {
    load().map(|runbooks| runbooks.into_values().collect())
}

fn portable_json(runbooks: &BTreeMap<String, Runbook>) -> Result<String, &'static str> {
    let mut entries = BTreeMap::new();
    for runbook in runbooks.values() {
        let value = serde_json::to_string(&RecipeRef {
            steps: &runbook.steps,
        })
        .map_err(|_| "Could not encode runbooks.")?;
        entries.insert(runbook.name.clone(), value);
    }
    let document = PortableDocument {
        format: "kwing-workflow".to_owned(),
        version: VERSION,
        kind: "macro-recipes".to_owned(),
        entries,
    };
    let encoded = serde_json::to_string(&document).map_err(|_| "Could not encode runbooks.")?;
    (encoded.len() <= MAX_FILE_BYTES)
        .then_some(encoded)
        .ok_or("The saved runbook file would be too large.")
}

pub fn export_json() -> Result<String, &'static str> {
    portable_json(&load()?)
}

pub fn portable_entry(name: &str) -> Result<Option<String>, &'static str> {
    let runbooks = load()?;
    let Some(runbook) = runbooks.get(name) else {
        return Ok(None);
    };
    let single = BTreeMap::from([(runbook.name.clone(), runbook.clone())]);
    portable_json(&single).map(Some)
}

pub fn steps(contents: &str, name: &str) -> Result<Vec<Step>, &'static str> {
    if contents.trim().is_empty() {
        return Ok(Vec::new());
    }
    let runbooks = parse_portable(contents)?;
    Ok(runbooks
        .get(name)
        .map(|runbook| runbook.steps.clone())
        .unwrap_or_default())
}

pub fn step_advanced_json(
    contents: &str,
    name: &str,
    index: usize,
) -> Result<String, &'static str> {
    let runbooks = parse_portable(contents)?;
    let step = runbooks
        .get(name)
        .and_then(|runbook| runbook.steps.get(index))
        .ok_or("The selected runbook step no longer exists.")?;
    serde_json::to_string(&StepAdvanced {
        id: step.id.clone(),
        requires: step.requires.clone(),
        rollback: step.rollback.clone(),
        timeout_seconds: step.timeout_seconds,
        rollback_timeout_seconds: step.rollback_timeout_seconds,
        inputs: step.inputs.clone(),
        success_exit_codes: step.success_exit_codes.clone(),
    })
    .map_err(|_| "Could not encode the selected step options.")
}

pub fn enable_dependency_graph(contents: &str, name: &str) -> Result<String, &'static str> {
    let mut runbooks = parse_portable(contents)?;
    let runbook = runbooks
        .get_mut(name)
        .ok_or("Choose a runbook before enabling dependencies.")?;
    if runbook
        .steps
        .iter()
        .any(|step| step.id.is_some() || step.requires.is_some())
    {
        return Err("This runbook already has a dependency graph.");
    }
    for (index, step) in runbook.steps.iter_mut().enumerate() {
        step.id = Some(format!("slint-step-{}", index + 1));
        step.requires = Some(Vec::new());
    }
    validate(runbook)?;
    portable_json(&runbooks)
}

fn parse_step_advanced(contents: &str) -> Result<StepAdvanced, &'static str> {
    if contents.len() > MAX_STEP_TEXT_UNITS {
        return Err("Advanced step options exceed the 4096-byte limit.");
    }
    if contents.trim().is_empty() {
        return Ok(StepAdvanced::default());
    }
    serde_json::from_str(contents)
        .map_err(|_| "Advanced options must be a JSON object with supported step fields.")
}

fn apply_step_advanced(step: &mut Step, advanced: StepAdvanced) {
    step.id = advanced.id;
    step.requires = advanced.requires;
    step.rollback = advanced.rollback;
    step.timeout_seconds = advanced.timeout_seconds;
    step.rollback_timeout_seconds = advanced.rollback_timeout_seconds;
    step.inputs = advanced.inputs;
    step.success_exit_codes = advanced.success_exit_codes;
}

fn merge_new_step_advanced(step: &mut Step, advanced: StepAdvanced) {
    if advanced.id.is_some() {
        step.id = advanced.id;
    }
    if advanced.requires.is_some() {
        step.requires = advanced.requires;
    }
    if advanced.rollback.is_some() {
        step.rollback = advanced.rollback;
    }
    if advanced.timeout_seconds.is_some() {
        step.timeout_seconds = advanced.timeout_seconds;
    }
    if advanced.rollback_timeout_seconds.is_some() {
        step.rollback_timeout_seconds = advanced.rollback_timeout_seconds;
    }
    if advanced.inputs.is_some() {
        step.inputs = advanced.inputs;
    }
    if advanced.success_exit_codes.is_some() {
        step.success_exit_codes = advanced.success_exit_codes;
    }
}

pub fn append_step(
    contents: &str,
    name: &str,
    label: &str,
    kind: StepKind,
    text: &str,
    advanced_json: &str,
) -> Result<String, &'static str> {
    let mut runbooks = if contents.trim().is_empty() {
        BTreeMap::new()
    } else {
        parse_portable(contents)?
    };
    let runbook = runbooks.entry(name.to_owned()).or_insert_with(|| Runbook {
        name: name.to_owned(),
        steps: Vec::new(),
    });
    if runbook.steps.len() >= MAX_STEPS {
        return Err("A runbook can contain at most sixteen steps.");
    }
    let graph = runbook
        .steps
        .iter()
        .any(|step| step.id.is_some() || step.requires.is_some());
    let (id, requires) = if graph {
        let terminal_steps = runbook
            .steps
            .iter()
            .filter_map(|step| step.id.as_deref())
            .filter(|candidate| {
                !runbook.steps.iter().any(|step| {
                    step.requires
                        .as_deref()
                        .unwrap_or_default()
                        .iter()
                        .any(|dependency| dependency.as_str() == *candidate)
                })
            })
            .map(str::to_owned)
            .collect::<Vec<_>>();
        if terminal_steps.is_empty() {
            return Err("The existing dependency graph is invalid.");
        }
        let mut suffix = runbook.steps.len() + 1;
        let new_id = loop {
            let candidate = format!("slint-step-{suffix}");
            if runbook
                .steps
                .iter()
                .all(|step| step.id.as_deref() != Some(candidate.as_str()))
            {
                break candidate;
            }
            suffix += 1;
        };
        (Some(new_id), Some(terminal_steps))
    } else {
        (None, None)
    };
    let mut step = Step {
        id,
        label: label.to_owned(),
        kind,
        text: text.to_owned(),
        requires,
        rollback: None,
        timeout_seconds: None,
        rollback_timeout_seconds: None,
        inputs: None,
        success_exit_codes: None,
    };
    merge_new_step_advanced(&mut step, parse_step_advanced(advanced_json)?);
    runbook.steps.push(step);
    validate(runbook)?;
    portable_json(&runbooks)
}

pub fn replace_step(
    contents: &str,
    name: &str,
    index: usize,
    label: &str,
    kind: StepKind,
    text: &str,
    advanced_json: &str,
) -> Result<String, &'static str> {
    let mut runbooks = parse_portable(contents)?;
    let runbook = runbooks
        .get_mut(name)
        .ok_or("The runbook is missing from the draft.")?;
    let step = runbook
        .steps
        .get_mut(index)
        .ok_or("The selected runbook step no longer exists.")?;
    step.label = label.to_owned();
    step.kind = kind;
    step.text = text.to_owned();
    if kind != StepKind::Command {
        step.rollback = None;
        step.timeout_seconds = None;
        step.rollback_timeout_seconds = None;
        step.inputs = None;
        step.success_exit_codes = None;
    }
    let advanced = parse_step_advanced(advanced_json)?;
    if kind == StepKind::Command {
        apply_step_advanced(step, advanced);
    } else {
        step.id = advanced.id;
        step.requires = advanced.requires;
    }
    validate(runbook)?;
    portable_json(&runbooks)
}

pub fn remove_step(contents: &str, name: &str, index: usize) -> Result<String, &'static str> {
    let mut runbooks = parse_portable(contents)?;
    let runbook = runbooks
        .get_mut(name)
        .ok_or("The runbook is missing from the draft.")?;
    if runbook.steps.len() <= 1 {
        return Err("A runbook needs at least one step. Remove the saved runbook instead.");
    }
    let step = runbook
        .steps
        .get(index)
        .ok_or("The selected runbook step no longer exists.")?;
    if let Some(id) = step.id.as_deref()
        && runbook.steps.iter().any(|other| {
            other
                .requires
                .as_deref()
                .unwrap_or_default()
                .iter()
                .any(|dependency| dependency == id)
        })
    {
        return Err(
            "Other steps depend on this step. Update their dependencies before removing it.",
        );
    }
    runbook.steps.remove(index);
    validate(runbook)?;
    portable_json(&runbooks)
}

pub fn move_step(
    contents: &str,
    name: &str,
    from: usize,
    to: usize,
) -> Result<String, &'static str> {
    let mut runbooks = parse_portable(contents)?;
    let runbook = runbooks
        .get_mut(name)
        .ok_or("The runbook is missing from the draft.")?;
    if from >= runbook.steps.len() || to >= runbook.steps.len() {
        return Err("The selected runbook step no longer exists.");
    }
    let step = runbook.steps.remove(from);
    runbook.steps.insert(to, step);
    validate(runbook)?;
    portable_json(&runbooks)
}

pub fn save(runbook: Runbook, expected_revision: Option<&str>) -> Result<String, &'static str> {
    validate(&runbook)?;
    let _lock =
        storage::acquire_lock().map_err(|()| "Saved runbooks are busy in another window.")?;
    let mut runbooks = load()?;
    let actual = runbooks.get(&runbook.name).and_then(revision);
    if actual.as_deref() != expected_revision {
        return Err(if actual.is_some() {
            "The runbook changed. Review the current revision before replacing it."
        } else {
            "The runbook was removed or already exists. Refresh and review the list."
        });
    }
    if actual.is_none() && runbooks.len() >= MAX_RUNBOOKS {
        return Err("The saved runbook limit has been reached.");
    }
    let next_revision = revision(&runbook).ok_or("Could not calculate the runbook revision.")?;
    runbooks.insert(runbook.name.clone(), runbook);
    storage::write(&encode(&runbooks)?)
        .then_some(next_revision)
        .ok_or("Could not save runbooks on this device.")
}

pub fn remove(name: &str, expected_revision: &str) -> Result<Option<Runbook>, &'static str> {
    let _lock =
        storage::acquire_lock().map_err(|()| "Saved runbooks are busy in another window.")?;
    let mut runbooks = load()?;
    let Some(current) = runbooks.get(name) else {
        return Ok(None);
    };
    if revision(current).as_deref() != Some(expected_revision) {
        return Err("The runbook changed. Review the current revision before removing it.");
    }
    let removed = runbooks.remove(name);
    if storage::write(&encode(&runbooks)?) {
        Ok(removed)
    } else {
        Err("Could not remove the saved runbook.")
    }
}

pub fn review_import(contents: &str, replace_matching: bool) -> Result<ImportReview, &'static str> {
    let incoming = parse_portable(contents)?;
    if incoming.is_empty() {
        return Err("The import file contains no runbooks.");
    }
    let current = load()?;
    import_review(contents, replace_matching, incoming, current)
}

fn import_review(
    contents: &str,
    replace_matching: bool,
    incoming: BTreeMap<String, Runbook>,
    current: BTreeMap<String, Runbook>,
) -> Result<ImportReview, &'static str> {
    let conflicts = incoming
        .keys()
        .filter(|name| current.contains_key(*name))
        .cloned()
        .collect::<Vec<_>>();
    if !conflicts.is_empty() && !replace_matching {
        return Err("The import contains matching runbook names. Review replacement first.");
    }
    if current.len()
        + incoming
            .keys()
            .filter(|name| !current.contains_key(*name))
            .count()
        > MAX_RUNBOOKS
    {
        return Err("The saved runbook limit would be exceeded by this import.");
    }
    let local_snapshot = encode(&current)?;
    let mut token_input = Vec::with_capacity(contents.len() + local_snapshot.len() + 1);
    token_input.extend_from_slice(contents.as_bytes());
    token_input.push(u8::from(replace_matching));
    token_input.extend_from_slice(local_snapshot.as_bytes());
    Ok(ImportReview {
        count: incoming.len(),
        conflicts,
        token: digest(&token_input),
    })
}

pub fn apply_import(
    contents: &str,
    replace_matching: bool,
    reviewed_token: &str,
) -> Result<usize, &'static str> {
    let _lock =
        storage::acquire_lock().map_err(|()| "Saved runbooks are busy in another window.")?;
    let incoming = parse_portable(contents)?;
    let mut current = load()?;
    if incoming.is_empty() {
        return Err("The import file contains no runbooks.");
    }
    let review = import_review(
        contents,
        replace_matching,
        incoming.clone(),
        current.clone(),
    )?;
    if review.token != reviewed_token {
        return Err("The runbook import or saved runbooks changed. Review the import again.");
    }
    let count = incoming.len();
    current.extend(incoming);
    storage::write(&encode(&current)?)
        .then_some(count)
        .ok_or("Could not save the imported runbooks.")
}

fn load() -> Result<BTreeMap<String, Runbook>, &'static str> {
    match storage::read().map_err(|()| "Could not read saved runbooks.")? {
        Some(contents) => parse(&contents),
        None => Ok(BTreeMap::new()),
    }
}

#[cfg(not(target_arch = "wasm32"))]
mod storage {
    use std::{fs, fs::File, fs::OpenOptions, path::PathBuf};

    fn file() -> Option<PathBuf> {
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
        base.is_absolute()
            .then(|| base.join("kwing-slint/macro-recipes-v1.json"))
    }

    pub fn read() -> Result<Option<String>, ()> {
        let path = file().ok_or(())?;
        let metadata = match fs::symlink_metadata(&path) {
            Ok(metadata) if metadata.file_type().is_symlink() => return Err(()),
            Ok(metadata) => metadata,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
            Err(_) => return Err(()),
        };
        if !metadata.is_file() || metadata.len() > super::MAX_FILE_BYTES as u64 {
            return Err(());
        }
        fs::read_to_string(path).map(Some).map_err(|_| ())
    }

    pub fn acquire_lock() -> Result<File, ()> {
        let mut path = file().ok_or(())?;
        path.set_extension("json.lock");
        let Some(parent) = path.parent() else {
            return Err(());
        };
        fs::create_dir_all(parent).map_err(|_| ())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            fs::set_permissions(parent, fs::Permissions::from_mode(0o700)).map_err(|_| ())?;
        }
        if let Ok(metadata) = fs::symlink_metadata(&path)
            && (!metadata.is_file() || metadata.file_type().is_symlink())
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
        let lock = options.open(path).map_err(|_| ())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            lock.set_permissions(fs::Permissions::from_mode(0o600))
                .map_err(|_| ())?;
        }
        lock.try_lock().map_err(|_| ())?;
        Ok(lock)
    }

    pub fn write(contents: &str) -> bool {
        if contents.len() > super::MAX_FILE_BYTES {
            return false;
        }
        let Some(path) = file() else { return false };
        if fs::symlink_metadata(&path).is_ok_and(|metadata| metadata.file_type().is_symlink()) {
            return false;
        }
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
        let pending = path.with_extension(format!("{}.tmp", std::process::id()));
        if fs::write(&pending, contents).is_err() {
            return false;
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            if fs::set_permissions(&pending, fs::Permissions::from_mode(0o600)).is_err() {
                let _ = fs::remove_file(pending);
                return false;
            }
        }
        if fs::rename(&pending, path).is_err() {
            let _ = fs::remove_file(pending);
            return false;
        }
        true
    }
}

#[cfg(target_arch = "wasm32")]
mod storage {
    use wasm_bindgen::prelude::*;

    #[wasm_bindgen(inline_js = r#"
        export function read() {
            try { return localStorage.getItem("kwing-slint.runbooks"); }
            catch { return null; }
        }
        export function write(value) {
            try { localStorage.setItem("kwing-slint.runbooks", value); return true; }
            catch { return false; }
        }
    "#)]
    extern "C" {
        #[wasm_bindgen(js_name = read)]
        fn read_raw() -> Option<String>;
        pub fn write(value: &str) -> bool;
    }

    pub fn read() -> Result<Option<String>, ()> {
        let value = read_raw();
        if value
            .as_ref()
            .is_some_and(|contents| contents.len() > super::MAX_FILE_BYTES)
        {
            return Err(());
        }
        Ok(value)
    }

    pub fn acquire_lock() -> Result<(), ()> {
        Ok(())
    }
}
