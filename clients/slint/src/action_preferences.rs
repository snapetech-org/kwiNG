// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

use serde::{Deserialize, Serialize};

const STORE_KEY: &str = "action-palette-v1";
const DOCUMENT_VERSION: u8 = 1;
const MAX_DOCUMENT_BYTES: usize = 4096;
pub(crate) const MAX_PINNED_ACTIONS: usize = 32;
pub(crate) const MAX_RECENT_ACTIONS: usize = 12;
const MAX_ACTION_ID_BYTES: usize = 96;

#[derive(Clone, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct ActionPreferences {
    pub(crate) version: u8,
    pub(crate) pinned: Vec<String>,
    pub(crate) recent: Vec<String>,
}

impl Default for ActionPreferences {
    fn default() -> Self {
        Self {
            version: DOCUMENT_VERSION,
            pinned: Vec::new(),
            recent: Vec::new(),
        }
    }
}

pub(crate) fn load() -> ActionPreferences {
    crate::appearance::store::read(STORE_KEY)
        .as_deref()
        .and_then(parse)
        .unwrap_or_default()
}

pub(crate) fn toggle_pin(id: &str) -> Result<bool, &'static str> {
    let mut preferences = load();
    let pinned = toggle_pin_in(&mut preferences, id)?;
    write(&preferences)?;
    Ok(pinned)
}

pub(crate) fn record_used(id: &str) -> bool {
    let mut preferences = load();
    if !record_used_in(&mut preferences, id) {
        return false;
    }
    write(&preferences).is_ok()
}

fn toggle_pin_in(preferences: &mut ActionPreferences, id: &str) -> Result<bool, &'static str> {
    if !valid_action_id(id) {
        return Err("The selected action cannot be pinned.");
    }
    if let Some(index) = preferences.pinned.iter().position(|item| item == id) {
        preferences.pinned.remove(index);
        return Ok(false);
    }
    if preferences.pinned.len() >= MAX_PINNED_ACTIONS {
        return Err("The action pin limit has been reached.");
    }
    preferences.pinned.insert(0, id.to_owned());
    Ok(true)
}

fn record_used_in(preferences: &mut ActionPreferences, id: &str) -> bool {
    if !valid_action_id(id) {
        return false;
    }
    preferences.recent.retain(|item| item != id);
    preferences.recent.insert(0, id.to_owned());
    preferences.recent.truncate(MAX_RECENT_ACTIONS);
    true
}

fn valid_action_id(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= MAX_ACTION_ID_BYTES
        && id
            .bytes()
            .all(|byte| byte.is_ascii_lowercase() || byte.is_ascii_digit() || b".-".contains(&byte))
}

fn parse(json: &str) -> Option<ActionPreferences> {
    if json.len() > MAX_DOCUMENT_BYTES {
        return None;
    }
    let preferences: ActionPreferences = serde_json::from_str(json).ok()?;
    if preferences.version != DOCUMENT_VERSION
        || preferences.pinned.len() > MAX_PINNED_ACTIONS
        || preferences.recent.len() > MAX_RECENT_ACTIONS
        || preferences.pinned.iter().any(|id| !valid_action_id(id))
        || preferences.recent.iter().any(|id| !valid_action_id(id))
        || has_duplicates(&preferences.pinned)
        || has_duplicates(&preferences.recent)
    {
        return None;
    }
    Some(preferences)
}

fn has_duplicates(values: &[String]) -> bool {
    values
        .iter()
        .enumerate()
        .any(|(index, value)| values[..index].iter().any(|previous| previous == value))
}

fn write(preferences: &ActionPreferences) -> Result<(), &'static str> {
    let json = serde_json::to_string(preferences)
        .map_err(|_| "Could not save action palette preferences.")?;
    if json.len() > MAX_DOCUMENT_BYTES || !crate::appearance::store::write(STORE_KEY, &json) {
        return Err("Could not save action palette preferences.");
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::{
        ActionPreferences, MAX_ACTION_ID_BYTES, MAX_PINNED_ACTIONS, MAX_RECENT_ACTIONS,
        has_duplicates, parse, record_used_in, toggle_pin_in, valid_action_id,
    };

    #[test]
    fn action_ids_are_bounded_and_use_stable_ascii_tokens() {
        assert!(valid_action_id("workspace.pane.split-right"));
        let oversized = "x".repeat(MAX_ACTION_ID_BYTES + 1);
        for invalid in [
            "",
            "UPPERCASE",
            "has space",
            "control\n",
            "x/y",
            oversized.as_str(),
        ] {
            assert!(!valid_action_id(invalid), "{invalid:?}");
        }
    }

    #[test]
    fn stored_action_preferences_are_versioned_strict_and_bounded() {
        let parsed =
            parse(r#"{"version":1,"pinned":["session.local"],"recent":["terminal.find"]}"#)
                .expect("valid preferences");
        assert_eq!(parsed.pinned, ["session.local"]);
        assert_eq!(parsed.recent, ["terminal.find"]);

        for invalid in [
            r#"{"version":2,"pinned":[],"recent":[]}"#,
            r#"{"version":1,"pinned":["bad/id"],"recent":[]}"#,
            r#"{"version":1,"pinned":["session.local","session.local"],"recent":[]}"#,
            r#"{"version":1,"pinned":[],"recent":[],"other":true}"#,
        ] {
            assert!(parse(invalid).is_none(), "{invalid}");
        }

        let too_many_pinned = serde_json::json!({
            "version": 1,
            "pinned": (0..=MAX_PINNED_ACTIONS).map(|index| format!("action.{index}")).collect::<Vec<_>>(),
            "recent": [],
        });
        assert!(parse(&too_many_pinned.to_string()).is_none());

        let too_many_recent = serde_json::json!({
            "version": 1,
            "pinned": [],
            "recent": (0..=MAX_RECENT_ACTIONS).map(|index| format!("action.{index}")).collect::<Vec<_>>(),
        });
        assert!(parse(&too_many_recent.to_string()).is_none());
        assert!(parse(&" ".repeat(4097)).is_none());
    }

    #[test]
    fn duplicate_check_covers_each_ordered_list() {
        let values = vec!["a.b".to_owned(), "c.d".to_owned(), "a.b".to_owned()];
        assert!(has_duplicates(&values));
        assert!(!has_duplicates(&ActionPreferences::default().pinned));
    }

    #[test]
    fn pin_and_recent_updates_are_bounded_and_keep_most_recent_first() {
        let mut preferences = ActionPreferences::default();
        assert_eq!(toggle_pin_in(&mut preferences, "session.local"), Ok(true));
        assert_eq!(
            toggle_pin_in(&mut preferences, "appearance.settings"),
            Ok(true)
        );
        assert_eq!(preferences.pinned, ["appearance.settings", "session.local"]);
        assert_eq!(toggle_pin_in(&mut preferences, "session.local"), Ok(false));
        assert_eq!(preferences.pinned, ["appearance.settings"]);

        assert!(record_used_in(&mut preferences, "terminal.find"));
        assert!(record_used_in(&mut preferences, "session.local"));
        assert!(record_used_in(&mut preferences, "terminal.find"));
        assert_eq!(preferences.recent, ["terminal.find", "session.local"]);
        for index in 0..MAX_RECENT_ACTIONS {
            assert!(record_used_in(
                &mut preferences,
                &format!("recent.action-{index}")
            ));
        }
        assert_eq!(preferences.recent.len(), MAX_RECENT_ACTIONS);
        assert_eq!(preferences.recent.first().unwrap(), "recent.action-11");

        let mut full = ActionPreferences::default();
        full.pinned = (0..MAX_PINNED_ACTIONS)
            .map(|index| format!("action.{index}"))
            .collect();
        assert_eq!(
            toggle_pin_in(&mut full, "action.extra"),
            Err("The action pin limit has been reached.")
        );
        assert!(!record_used_in(&mut preferences, "invalid/action"));
    }
}
