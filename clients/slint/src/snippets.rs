// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};

const VERSION: u8 = 1;
const TEMPLATE_VERSION: u8 = 1;
const MAX_FILE_BYTES: usize = 1024 * 1024;
const MAX_SNIPPETS: usize = 256;
const MAX_TEXT_UNITS: usize = 16_384;
const MAX_PARAMETERS: usize = 16;

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Snippet {
    pub name: String,
    pub text: String,
    pub group: String,
    pub tags: Vec<String>,
}

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
struct Document {
    version: u8,
    #[serde(default = "default_template_version")]
    template_version: u8,
    snippets: Vec<Snippet>,
}

fn default_template_version() -> u8 {
    TEMPLATE_VERSION
}

#[derive(Clone, Debug, PartialEq)]
pub struct Parameter {
    pub name: String,
    pub kind: String,
    pub choices: Vec<String>,
    pub value: String,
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

fn valid_label(value: &str, maximum: usize, empty_allowed: bool) -> bool {
    (empty_allowed && value.is_empty())
        || (!value.is_empty()
            && text_units(value) <= maximum
            && value.trim() == value
            && valid_text(value)
            && !value.contains(['\n', '\t']))
}

fn valid_snippet(snippet: &Snippet) -> bool {
    valid_name(&snippet.name)
        && valid_text(&snippet.text)
        && !snippet.text.trim().is_empty()
        && valid_label(&snippet.group, 64, true)
        && snippet.tags.len() <= 8
        && snippet.tags.iter().all(|tag| valid_label(tag, 32, false))
        && snippet.tags.iter().enumerate().all(|(index, tag)| {
            !snippet.tags[..index]
                .iter()
                .any(|previous| previous.eq_ignore_ascii_case(tag))
        })
}

fn parse(contents: &str) -> Option<BTreeMap<String, Snippet>> {
    if contents.len() > MAX_FILE_BYTES {
        return None;
    }
    let document = serde_json::from_str::<Document>(contents).ok()?;
    if document.version != VERSION
        || document.template_version != TEMPLATE_VERSION
        || document.snippets.len() > MAX_SNIPPETS
    {
        return None;
    }
    let mut snippets = BTreeMap::new();
    for snippet in document.snippets {
        if !valid_snippet(&snippet) || snippets.contains_key(&snippet.name) {
            return None;
        }
        snippets.insert(snippet.name.clone(), snippet);
    }
    Some(snippets)
}

fn encode(snippets: &BTreeMap<String, Snippet>) -> Option<String> {
    let document = Document {
        version: VERSION,
        template_version: TEMPLATE_VERSION,
        snippets: snippets.values().cloned().collect(),
    };
    let encoded = serde_json::to_string(&document).ok()?;
    (encoded.len() <= MAX_FILE_BYTES && snippets.len() <= MAX_SNIPPETS).then_some(encoded)
}

pub fn export_json() -> Result<String, &'static str> {
    let snippets = load()?;
    encode(&snippets).ok_or("The saved snippet file would be too large.")
}

pub fn review_import(contents: &str, replace_matching: bool) -> Result<usize, &'static str> {
    let incoming =
        parse(contents).ok_or("The snippet file is invalid, unsupported, or too large.")?;
    let current = load()?;
    validate_import(&current, &incoming, replace_matching)
}

pub fn import_json(contents: &str, replace_matching: bool) -> Result<usize, &'static str> {
    let incoming =
        parse(contents).ok_or("The snippet file is invalid, unsupported, or too large.")?;
    let mut current = load()?;
    let imported = validate_import(&current, &incoming, replace_matching)?;
    current.extend(incoming);
    let encoded = encode(&current).ok_or("The saved snippet file would be too large.")?;
    if storage::write(&encoded) {
        Ok(imported)
    } else {
        Err("Could not save the imported snippets.")
    }
}

fn validate_import(
    current: &BTreeMap<String, Snippet>,
    incoming: &BTreeMap<String, Snippet>,
    replace_matching: bool,
) -> Result<usize, &'static str> {
    if incoming.is_empty() {
        return Err("The import file contains no snippets.");
    }
    let conflicts = incoming
        .keys()
        .filter(|name| current.contains_key(*name))
        .count();
    if conflicts > 0 && !replace_matching {
        return Err(
            "The import contains matching snippet names. Select Replace matching snippets to continue.",
        );
    }
    let total = current.len()
        + incoming
            .keys()
            .filter(|name| !current.contains_key(*name))
            .count();
    if total > MAX_SNIPPETS {
        return Err("The saved snippet limit would be exceeded by this import.");
    }
    Ok(incoming.len())
}

fn load() -> Result<BTreeMap<String, Snippet>, &'static str> {
    match storage::read().map_err(|()| "Could not read saved snippets.")? {
        Some(contents) => parse(&contents).ok_or("The saved snippet file is invalid or too large."),
        None => Ok(BTreeMap::new()),
    }
}

pub fn list() -> Result<Vec<Snippet>, &'static str> {
    load().map(|snippets| snippets.into_values().collect())
}

pub fn save(snippet: Snippet, replace: bool) -> Result<(), &'static str> {
    if !valid_snippet(&snippet) {
        return Err("Check the snippet name, text, group and tags.");
    }
    let mut snippets = load()?;
    if snippets.contains_key(&snippet.name) && !replace {
        return Err("A snippet with this name already exists. Select Replace first.");
    }
    if !snippets.contains_key(&snippet.name) && snippets.len() >= MAX_SNIPPETS {
        return Err("The saved snippet limit has been reached.");
    }
    snippets.insert(snippet.name.clone(), snippet);
    let contents = encode(&snippets).ok_or("The saved snippets would exceed the storage limit.")?;
    if storage::write(&contents) {
        Ok(())
    } else {
        Err("Could not save snippets on this device.")
    }
}

pub fn remove(name: &str) -> Result<Option<Snippet>, &'static str> {
    let mut snippets = load()?;
    let Some(removed) = snippets.remove(name) else {
        return Ok(None);
    };
    let contents = encode(&snippets).ok_or("The saved snippets would exceed the storage limit.")?;
    if storage::write(&contents) {
        Ok(Some(removed))
    } else {
        Err("Could not remove the saved snippet.")
    }
}

pub fn inspect(text: &str) -> Result<Vec<Parameter>, &'static str> {
    if !valid_text(text) {
        return Err("The template contains unsupported control characters or exceeds 16 KiB.");
    }
    let mut parameters: Vec<Parameter> = Vec::new();
    let mut cursor = 0;
    while let Some(relative_open) = text[cursor..].find("{{") {
        let open = cursor + relative_open;
        if text[cursor..open].contains("}}") {
            return Err("The template has unmatched placeholder braces.");
        }
        let body_start = open + 2;
        let relative_close = text[body_start..]
            .find("}}")
            .ok_or("The template has an unfinished placeholder.")?;
        let close = body_start + relative_close;
        let body = &text[body_start..close];
        if body.contains("{{") || body.contains(['{', '}']) {
            return Err("Placeholder declarations cannot contain braces.");
        }
        let (name, declaration) = body
            .split_once(':')
            .map_or((body, "arg"), |(name, kind)| (name, kind));
        if name.is_empty()
            || name.len() > 32
            || !name.bytes().enumerate().all(|(index, byte)| {
                byte.is_ascii_alphanumeric() || byte == b'_' && index < name.len()
            })
            || !name
                .bytes()
                .next()
                .is_some_and(|byte| byte.is_ascii_alphabetic() || byte == b'_')
        {
            return Err(
                "Placeholder names must start with a letter or underscore and use at most 32 letters, digits or underscores.",
            );
        }
        let (kind, choices) = if let Some(choice_text) = declaration.strip_prefix("choice:") {
            let choices = choice_text
                .split('|')
                .map(str::to_string)
                .collect::<Vec<_>>();
            if !(2..=16).contains(&choices.len())
                || choices.iter().any(|choice| {
                    choice.is_empty()
                        || text_units(choice) > 128
                        || choice.trim() != choice
                        || !valid_text(choice)
                        || choice.contains(['\n', '\t', '{', '}'])
                })
                || choices.iter().enumerate().any(|(index, choice)| {
                    choices[..index]
                        .iter()
                        .any(|previous| previous.eq_ignore_ascii_case(choice))
                })
            {
                return Err("Choice placeholders need 2 to 16 unique, short values.");
            }
            ("choice", choices)
        } else if [
            "arg",
            "host",
            "int",
            "path",
            "port",
            "powershell",
            "secret",
            "raw",
        ]
        .contains(&declaration)
        {
            (declaration, Vec::new())
        } else {
            return Err("This placeholder type is not supported.");
        };
        if let Some(existing) = parameters.iter().find(|parameter| parameter.name == name) {
            if existing.kind != kind || existing.choices != choices {
                return Err("Repeated placeholder names must use the same type and choices.");
            }
        } else {
            if parameters.len() >= MAX_PARAMETERS {
                return Err("A template can contain at most 16 unique placeholders.");
            }
            parameters.push(Parameter {
                name: name.to_string(),
                kind: kind.to_string(),
                value: choices.first().cloned().unwrap_or_default(),
                choices,
            });
        }
        cursor = close + 2;
    }
    if text[cursor..].contains("{{") || text[cursor..].contains("}}") {
        return Err("The template has unmatched placeholder braces.");
    }
    Ok(parameters)
}

fn valid_host(value: &str) -> bool {
    !value.is_empty()
        && value.len() <= 255
        && !value.starts_with('-')
        && !value.contains('@')
        && !value.contains(":::")
        && value
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || b"._-:".contains(&byte))
}

fn quote_posix(value: &str) -> String {
    format!("'{}'", value.replace('\'', "'\\''"))
}

pub fn expand(
    text: &str,
    parameters: &[Parameter],
    raw_accepted: bool,
) -> Result<String, &'static str> {
    let definitions = inspect(text)?;
    if definitions.len() != parameters.len()
        || definitions
            .iter()
            .zip(parameters)
            .any(|(expected, actual)| {
                expected.name != actual.name
                    || expected.kind != actual.kind
                    || expected.choices != actual.choices
            })
    {
        return Err("Review the template placeholders again before pasting.");
    }
    let mut replacements = BTreeMap::new();
    for parameter in parameters {
        let value = parameter.value.as_str();
        if value.is_empty()
            || text_units(value) > 4096
            || !valid_text(value)
            || value.contains(['\n', '\t'])
        {
            return Err(
                "Fill every parameter with a single-line value before reviewing the command.",
            );
        }
        let expanded = match parameter.kind.as_str() {
            "int" => {
                let digits = value.strip_prefix('-').unwrap_or(value);
                if digits.is_empty()
                    || digits.len() > 19
                    || !digits.bytes().all(|byte| byte.is_ascii_digit())
                {
                    return Err("Integer parameters must be a signed decimal number.");
                }
                value.to_string()
            }
            "port" => {
                let port = value.parse::<u16>().ok();
                if !port.is_some_and(|port| port > 0 && port.to_string() == value) {
                    return Err("Port parameters must be a canonical number from 1 to 65535.");
                }
                value.to_string()
            }
            "host" => {
                if !valid_host(value) {
                    return Err("Host parameters accept a host or IP address without a username.");
                }
                quote_posix(value)
            }
            "choice" => {
                if !parameter.choices.iter().any(|choice| choice == value) {
                    return Err("Choose one of the declared values for this parameter.");
                }
                quote_posix(value)
            }
            "powershell" => format!("'{}'", value.replace('\'', "''")),
            "raw" => {
                if !raw_accepted {
                    return Err("Enable the explicit raw-value option before using this template.");
                }
                value.to_string()
            }
            "arg" | "path" | "secret" => quote_posix(value),
            _ => return Err("This placeholder type is not supported."),
        };
        replacements.insert(parameter.name.as_str(), expanded);
    }
    let mut result = String::new();
    let mut cursor = 0;
    while let Some(relative_open) = text[cursor..].find("{{") {
        let open = cursor + relative_open;
        result.push_str(&text[cursor..open]);
        let close = text[open + 2..]
            .find("}}")
            .map(|relative| open + 2 + relative)
            .ok_or("The template has an unfinished placeholder.")?;
        let body = &text[open + 2..close];
        let name = body.split_once(':').map_or(body, |(name, _)| name);
        result.push_str(
            replacements
                .get(name)
                .ok_or("The template parameter was not reviewed.")?,
        );
        if text_units(&result) > MAX_TEXT_UNITS {
            return Err("The expanded command exceeds the 16 KiB limit.");
        }
        cursor = close + 2;
    }
    result.push_str(&text[cursor..]);
    if !valid_text(&result) {
        return Err("The expanded command contains unsupported control characters.");
    }
    Ok(result)
}

#[cfg(not(target_arch = "wasm32"))]
mod storage {
    use std::{fs, path::PathBuf};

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
            .then(|| base.join("kwing-slint/command-snippets.json"))
    }

    pub fn read() -> Result<Option<String>, ()> {
        let path = file().ok_or(())?;
        let metadata = match fs::metadata(&path) {
            Ok(metadata) => metadata,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
            Err(_) => return Err(()),
        };
        if !metadata.is_file() || metadata.len() > super::MAX_FILE_BYTES as u64 {
            return Err(());
        }
        fs::read_to_string(path).map(Some).map_err(|_| ())
    }

    pub fn write(contents: &str) -> bool {
        if contents.len() > super::MAX_FILE_BYTES {
            return false;
        }
        let Some(path) = file() else { return false };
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
            try { return localStorage.getItem("kwing-slint.command-snippets"); }
            catch { return null; }
        }
        export function write(value) {
            try { localStorage.setItem("kwing-slint.command-snippets", value); return true; }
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
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_and_expands_typed_parameters_without_running_commands() {
        let text = "find {{path}} -maxdepth {{depth:int}} -port {{port:port}}";
        let mut parameters = inspect(text).expect("valid template");
        parameters[0].value = "/tmp/a b".into();
        parameters[1].value = "3".into();
        parameters[2].value = "22".into();
        assert_eq!(
            expand(text, &parameters, false).expect("valid expansion"),
            "find '/tmp/a b' -maxdepth 3 -port 22"
        );
    }

    #[test]
    fn requires_consent_for_raw_values_and_quotes_secret_values() {
        let raw = "echo {{value:raw}}";
        let mut raw_parameters = inspect(raw).expect("raw template");
        raw_parameters[0].value = "x; whoami".into();
        assert!(expand(raw, &raw_parameters, false).is_err());
        assert_eq!(
            expand(raw, &raw_parameters, true).expect("accepted raw value"),
            "echo x; whoami"
        );

        let secret = "login --password {{password:secret}}";
        let mut secret_parameters = inspect(secret).expect("secret template");
        secret_parameters[0].value = "a'b".into();
        assert_eq!(
            expand(secret, &secret_parameters, false).expect("quoted secret"),
            "login --password 'a'\\''b'"
        );
    }

    #[test]
    fn rejects_conflicting_declarations_and_unmatched_braces() {
        assert!(inspect("{{x:int}} {{x:port}}").is_err());
        assert!(inspect("echo {{unfinished").is_err());
        assert!(inspect("echo }}").is_err());
        assert!(inspect("{{mode:choice:one|one}}").is_err());
    }

    #[test]
    fn rejects_unsafe_typed_values() {
        let text = "ssh -p {{port:port}} {{host:host}} {{count:int}}";
        let mut parameters = inspect(text).expect("valid template");
        parameters[0].value = "0".into();
        parameters[1].value = "server".into();
        parameters[2].value = "1".into();
        assert!(expand(text, &parameters, false).is_err());
        parameters[0].value = "22".into();
        parameters[1].value = "-oProxyCommand=x".into();
        assert!(expand(text, &parameters, false).is_err());
    }

    #[test]
    fn validates_bounded_snippet_documents() {
        let snippet = Snippet {
            name: "Inspect files".into(),
            text: "find {{path}}".into(),
            group: "Files".into(),
            tags: vec!["audit".into()],
        };
        let contents = encode(&BTreeMap::from([(snippet.name.clone(), snippet.clone())]))
            .expect("encode snippet");
        let parsed = parse(&contents).expect("parse snippet");
        assert_eq!(parsed.get(&snippet.name), Some(&snippet));
        assert!(parse(&contents.replace("\"version\":1", "\"version\":2")).is_none());
    }

    #[test]
    fn exports_versioned_templates_and_reads_existing_documents() {
        let snippet = Snippet {
            name: "Deploy".into(),
            text: "deploy --token {{token:secret}}".into(),
            group: "Release".into(),
            tags: vec!["production".into()],
        };
        let contents = encode(&BTreeMap::from([(snippet.name.clone(), snippet.clone())]))
            .expect("encode versioned snippet");
        assert!(contents.contains("\"template_version\":1"));
        assert!(!contents.contains("sample-secret"));

        let parsed = parse(&contents).expect("parse current template version");
        assert_eq!(parsed.get(&snippet.name), Some(&snippet));
        let legacy = contents.replace(",\"template_version\":1", "");
        assert_eq!(
            parse(&legacy).expect("read existing version-one snippets"),
            parsed
        );
        assert!(
            parse(&contents.replace("\"template_version\":1", "\"template_version\":2")).is_none()
        );
    }

    #[test]
    fn import_review_requires_an_explicit_matching_name_choice() {
        let existing = Snippet {
            name: "Deploy".into(),
            text: "deploy --dry-run".into(),
            group: "Release".into(),
            tags: vec![],
        };
        let incoming = Snippet {
            name: "Deploy".into(),
            text: "deploy --apply".into(),
            group: "Release".into(),
            tags: vec![],
        };
        let current = BTreeMap::from([(existing.name.clone(), existing)]);
        let imported = BTreeMap::from([(incoming.name.clone(), incoming.clone())]);
        assert!(validate_import(&current, &imported, false).is_err());
        assert_eq!(validate_import(&current, &imported, true), Ok(1));
        assert_eq!(current.get("Deploy").unwrap().text, "deploy --dry-run");
        assert_eq!(imported.get("Deploy").unwrap().text, "deploy --apply");
        assert!(validate_import(&current, &BTreeMap::new(), true).is_err());
    }
}
