// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::PathBuf;

fn main() {
    let manifest = PathBuf::from(std::env::var_os("CARGO_MANIFEST_DIR").unwrap());
    let catalog_root = manifest.join("../../po");
    let bundled_root =
        PathBuf::from(std::env::var_os("OUT_DIR").unwrap()).join("slint-translations");

    let mut catalogs = Vec::new();
    for locale in fs::read_dir(&catalog_root)
        .expect("could not read kwiNG translation catalogs")
        .filter_map(Result::ok)
    {
        if !locale.file_type().is_ok_and(|kind| kind.is_dir()) {
            continue;
        }
        let locale_name = locale.file_name().to_string_lossy().into_owned();
        let sources = [
            locale.path().join("kwi.po"),
            locale.path().join("kwi-terminal.po"),
        ];
        let present = sources
            .iter()
            .filter(|path| path.is_file())
            .collect::<Vec<_>>();
        if present.is_empty() {
            continue;
        }
        for source in &present {
            println!("cargo:rerun-if-changed={}", source.display());
        }

        let mut messages = BTreeMap::<String, BTreeSet<String>>::new();
        for source in present {
            let contents = fs::read_to_string(source)
                .unwrap_or_else(|error| panic!("could not read {}: {error}", source.display()));
            for (message, translation) in parse_catalog(&contents) {
                messages.entry(message).or_default().insert(translation);
            }
        }

        let unambiguous = messages
            .into_iter()
            .filter_map(|(message, translations)| {
                (translations.len() == 1)
                    .then(|| (message, translations.into_iter().next().unwrap()))
            })
            .collect::<Vec<_>>();
        if unambiguous.is_empty() {
            continue;
        }

        let destination = bundled_root
            .join(&locale_name)
            .join("LC_MESSAGES/kwing-slint-client.po");
        fs::create_dir_all(destination.parent().unwrap()).expect("could not create PO directory");
        fs::write(&destination, emit_catalog(&locale_name, &unambiguous))
            .unwrap_or_else(|error| panic!("could not write {}: {error}", destination.display()));
        catalogs.push((locale_name, unambiguous.len()));
    }

    assert!(
        !catalogs.is_empty(),
        "no usable kwiNG translation catalogs found"
    );
    println!(
        "cargo:rerun-if-changed={}",
        manifest.join("ui/app.slint").display()
    );
    println!("cargo:rerun-if-env-changed=SLINT_EMIT_DEBUG_INFO");
    let emit_debug_info =
        std::env::var("SLINT_EMIT_DEBUG_INFO").is_ok_and(|enabled| enabled == "1");
    let configuration = slint_build::CompilerConfiguration::new()
        .with_bundled_translations(&bundled_root)
        .with_default_translation_context(slint_build::DefaultTranslationContext::None)
        .with_debug_info(emit_debug_info);
    slint_build::compile_with_config("ui/app.slint", configuration)
        .expect("Slint UI compilation failed");
}

#[derive(Default)]
struct PoEntry {
    id: Option<String>,
    translation: Option<String>,
    plural: bool,
    fuzzy: bool,
    active: Option<PoField>,
}

#[derive(Clone, Copy)]
enum PoField {
    Context,
    Id,
    Translation,
}

fn parse_catalog(contents: &str) -> Vec<(String, String)> {
    let mut entries = Vec::new();
    let mut current = PoEntry::default();

    for line in contents.lines() {
        let line = line.trim();
        if line.is_empty() {
            finish_entry(&mut entries, &mut current);
        } else if line.starts_with("#, ") && line.contains("fuzzy") {
            current.fuzzy = true;
        } else if line.starts_with("msgctxt ") {
            if current.id.is_some() {
                finish_entry(&mut entries, &mut current);
            }
            let _ = unquote(line.split_once(' ').unwrap().1);
            current.active = Some(PoField::Context);
        } else if line.starts_with("msgid_plural ") {
            current.plural = true;
            current.active = None;
        } else if line.starts_with("msgid ") {
            if current.id.is_some() {
                finish_entry(&mut entries, &mut current);
            }
            current.id = Some(unquote(line.split_once(' ').unwrap().1).expect("invalid PO msgid"));
            current.active = Some(PoField::Id);
        } else if line.starts_with("msgstr ") {
            current.translation =
                Some(unquote(line.split_once(' ').unwrap().1).expect("invalid PO msgstr"));
            current.active = Some(PoField::Translation);
        } else if line.starts_with("msgstr[") {
            current.plural = true;
            current.active = None;
        } else if line.starts_with('"') {
            let value = unquote(line).expect("invalid quoted string in PO catalog");
            match current.active {
                Some(PoField::Context) => {}
                Some(PoField::Id) => current.id.get_or_insert_with(String::new).push_str(&value),
                Some(PoField::Translation) => current
                    .translation
                    .get_or_insert_with(String::new)
                    .push_str(&value),
                None => {}
            }
        }
    }
    finish_entry(&mut entries, &mut current);
    entries
}

fn finish_entry(entries: &mut Vec<(String, String)>, current: &mut PoEntry) {
    if !current.fuzzy && !current.plural {
        if let (Some(message), Some(translation)) =
            (current.id.as_ref(), current.translation.as_ref())
            && !message.is_empty()
            && !translation.is_empty()
        {
            entries.push((message.clone(), translation.clone()));
        }
    }
    *current = PoEntry::default();
}

fn unquote(line: &str) -> Option<String> {
    let literal = line.strip_prefix('"')?.strip_suffix('"')?;
    let mut decoded = String::new();
    let mut chars = literal.chars();
    while let Some(character) = chars.next() {
        if character != '\\' {
            decoded.push(character);
            continue;
        }
        decoded.push(match chars.next()? {
            'n' => '\n',
            'r' => '\r',
            't' => '\t',
            '"' => '"',
            '\\' => '\\',
            other => other,
        });
    }
    Some(decoded)
}

fn emit_catalog(locale: &str, messages: &[(String, String)]) -> String {
    let mut output = format!(
        "msgid \"\"\nmsgstr \"\"\n\"Project-Id-Version: kwing-slint-client\\n\"\n\"PO-Revision-Date: 2026-12-30 00:00+0000\\n\"\n\"Last-Translator: kwiNG contributors\\n\"\n\"Language-Team: {locale}\\n\"\n\"Language: {locale}\\n\"\n\"MIME-Version: 1.0\\n\"\n\"Content-Type: text/plain; charset=UTF-8\\n\"\n\"Content-Transfer-Encoding: 8bit\\n\"\n\n"
    );
    for (message, translation) in messages {
        output.push_str(&format!(
            "msgid {}\nmsgstr {}\n\n",
            quote(message),
            quote(translation)
        ));
    }
    output
}

fn quote(value: &str) -> String {
    let mut output = String::from("\"");
    for character in value.chars() {
        match character {
            '\\' => output.push_str("\\\\"),
            '"' => output.push_str("\\\""),
            '\n' => output.push_str("\\n"),
            '\r' => output.push_str("\\r"),
            '\t' => output.push_str("\\t"),
            other => output.push(other),
        }
    }
    output.push('"');
    output
}
