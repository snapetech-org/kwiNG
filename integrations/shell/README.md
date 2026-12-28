# Optional command timeline shell integration

kwiNG interprets OSC 133 A (prompt), C (command output starts) and D (shell-reported
result). If the shell already emits these marks, use its existing integration
instead. In Command Timeline → Shell setup help choose Bash, Zsh, Fish or
PowerShell, review
the exact temporary hook and copy it. Paste and execute it yourself in the
selected interactive shell. Source the equivalent file from this directory if
you prefer. These hooks do not save or transmit command text, modify startup
files, install providers, or launch child processes. They are session-local and
idempotent. The PowerShell hook requires an interactive ConsoleHost with
PSReadLine loaded; it preserves the active prompt, reports native process exit
codes, and leaves PowerShell errors or interrupted/empty input without an
invented numeric status. It wraps PSReadLine only to identify an empty input
line; it does not retain the command. Existing prompt hooks are retained, but
custom prompt frameworks should be checked for conflicts.

The PTY fixture `python test_hooks.py` launches Bash, Zsh and Fish with isolated HOME
and no user startup configuration, sources its exact distributed hook twice,
and verifies actual success/failure marker streams and idempotence. Run with
`--shell bash`, `--shell zsh` or `--shell fish` for one installed runtime.
The PowerShell hook is provided separately for ConsoleHost with PSReadLine.
Other shells can emit the same supported OSC 133 marks using their own integration.

Protocol and shell references: [Microsoft Terminal OSC 133 integration](https://learn.microsoft.com/windows/terminal/tutorials/shell-integration), [PowerShell prompt functions](https://learn.microsoft.com/powershell/module/microsoft.powershell.core/about/about_prompts), and [PowerShell automatic variables](https://learn.microsoft.com/powershell/module/microsoft.powershell.core/about/about_automatic_variables).
