# Optional command timeline shell integration

kwiNG interprets OSC 133 A (prompt), C (command output starts) and D (shell-reported
result). If the shell already emits these marks, use its existing integration
instead. In Command Timeline → Shell setup help choose Bash, Zsh or Fish, review
the exact temporary hook and copy it. Paste and execute it yourself in the
selected interactive shell. Source the equivalent file from this directory if
you prefer. These hooks do not read or transmit command text, modify startup
files, install providers, or run additional commands. They are session-local and
idempotent. They retain existing unrelated prompt hooks, but custom prompt
frameworks should be tested for conflicts.

The PTY fixture `python test_hooks.py` launches each shell with isolated HOME
and no user startup configuration, sources its exact distributed hook twice,
and verifies actual success/failure marker streams and idempotence. Run with
`--shell bash`, `--shell zsh` or `--shell fish` for one installed runtime.
Other shells can emit the same supported OSC 133 marks using their own integration.
