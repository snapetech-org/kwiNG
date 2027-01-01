// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only

const PROVIDERS: &[&str] = &["tmux", "zellij", "screen"];

pub(crate) fn attach_command(provider: &str, name: &str) -> Option<String> {
    if !PROVIDERS.contains(&provider) || !valid_session_name(name) {
        return None;
    }
    let command = match provider {
        "tmux" => format!("tmux attach-session -t {name}"),
        "zellij" => format!("zellij attach {name}"),
        "screen" => format!("screen -r {name}"),
        _ => return None,
    };
    Some(command)
}

#[cfg(all(unix, not(target_os = "android"), not(target_os = "ios")))]
pub(crate) fn local_argv(provider: &str, name: &str) -> Option<Vec<String>> {
    Some(
        attach_command(provider, name)?
            .split(' ')
            .map(str::to_owned)
            .collect(),
    )
}

pub(crate) fn is_reviewed_attach_command(command: &str) -> bool {
    let parts = command.split(' ').collect::<Vec<_>>();
    match parts.as_slice() {
        ["tmux", "attach-session", "-t", name]
        | ["zellij", "attach", name]
        | ["screen", "-r", name] => {
            valid_session_name(name)
                && PROVIDERS
                    .iter()
                    .any(|provider| attach_command(provider, name).as_deref() == Some(command))
        }
        _ => false,
    }
}

fn valid_session_name(name: &str) -> bool {
    let mut characters = name.chars();
    let Some(first) = characters.next() else {
        return false;
    };
    name.len() <= 128
        && first.is_ascii_alphanumeric()
        && characters.all(|character| {
            character.is_ascii_alphanumeric() || matches!(character, '.' | '_' | '-')
        })
}

#[cfg(test)]
mod tests {
    use super::{attach_command, is_reviewed_attach_command};

    #[test]
    fn reviewed_commands_are_provider_specific_and_use_validated_names() {
        assert_eq!(
            attach_command("tmux", "build-42.prod").as_deref(),
            Some("tmux attach-session -t build-42.prod")
        );
        assert_eq!(
            attach_command("zellij", "build-42.prod").as_deref(),
            Some("zellij attach build-42.prod")
        );
        assert_eq!(
            attach_command("screen", "1234.pts-2.host").as_deref(),
            Some("screen -r 1234.pts-2.host")
        );
        #[cfg(all(unix, not(target_os = "android"), not(target_os = "ios")))]
        assert_eq!(
            super::local_argv("tmux", "build-42.prod"),
            Some(vec![
                "tmux".into(),
                "attach-session".into(),
                "-t".into(),
                "build-42.prod".into()
            ])
        );
        for name in ["", "-option", "two words", "bad;name", "line\nbreak"] {
            assert_eq!(attach_command("tmux", name), None);
        }
        assert_eq!(attach_command("bash", "safe"), None);
        assert_eq!(attach_command("tmux", &"a".repeat(129)), None);
    }

    #[test]
    fn reviewed_command_parser_accepts_only_canonical_attach_commands() {
        for command in [
            "tmux attach-session -t build-42.prod",
            "zellij attach build-42.prod",
            "screen -r 1234.pts-2.host",
        ] {
            assert!(is_reviewed_attach_command(command));
        }
        for command in [
            "sh -c tmux attach-session -t safe",
            "tmux attach-session -t bad;name",
            "tmux attach-session -t safe; rm -rf /",
            "screen -d -r safe",
            "zellij attach -c safe",
        ] {
            assert!(!is_reviewed_attach_command(command));
        }
    }
}
