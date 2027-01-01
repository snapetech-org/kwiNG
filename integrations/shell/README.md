# Optional command timeline shell integration

kwiNG interprets OSC 133 and OSC 633 prompt, command-start and command-finished
marks. It accepts shell-reported command text through OSC 633 E. If a shell
already emits these sequences, use its integration instead. Command Timeline
offers reviewed temporary setup for Bash 4.4+, Zsh, Fish, PowerShell, Nushell,
Elvish, tcsh and Xonsh. Paste the selected setup into the matching interactive
shell; none of these instructions edits a startup file. Nushell emits OSC 133 and OSC 633
by default, plus OSC 7 on non-Windows. Elvish hooks append to its existing
editor hooks. PowerShell requires ConsoleHost with PSReadLine and reports native process exit codes;
PowerShell errors and interrupted or empty input keep an unknown status.
Xonsh hooks use its interactive precommand, postcommand and pre-prompt events;
the command text and status remain shell-reported. tcsh emits start, status and
prompt marks but not command text. Its snippet replaces the session's special
`precmd` and `postcmd` aliases, so review and merge it by hand when those hooks
already contain custom commands.

For semantic OSC 133, the timeline accepts `A`, `N` and `P` markers with prompt
kinds (`k=i`, `k=s`, `k=c`, or `k=r`) and `aid=<shell-id>`. It retains the
bounded set of prompt kinds seen for each result and its bounded shell ID.
Only the initial kind starts a command result; secondary, continuation and
right-hand kinds are metadata. Command start and finish IDs must match when
both sides provide one.
This keeps nested-shell markers from closing or completing a different shell's
command. The built-in snippets continue to emit the portable basic markers and
do not invent shell IDs.

Command text capture and output capture are separate opt-ins. Captured text is
limited to 4 KiB per result, output to 32 KiB, and the timeline to 32 results.
Timeline copies remain in memory and are cleared by the timeline clear/reset or
private mode. Command text can include secrets, and other active terminal
recordings can preserve shell integration data. The terminal-supplied markers
are not verified process results. Existing custom prompt frameworks should be
reviewed for conflicts; the Elvish setup is intended to be pasted once per shell
session.

The PTY fixture `python test_hooks.py` qualifies Bash, Zsh and Fish with an
isolated HOME and no user startup configuration. It also qualifies PowerShell,
tcsh, Xonsh, Nushell and Elvish when installed; use
`python test_hooks.py --shell SHELL` to require a specific optional lane. The
Linux private runner installs all of these shells for its qualification run.

Protocol and shell references: [VS Code shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [Nushell terminal integration](https://www.nushell.sh/book/line_editor.html#terminal-integration), [Elvish editor hooks](https://elv.sh/ref/edit.html#hooks), [PowerShell prompt functions](https://learn.microsoft.com/powershell/module/microsoft.powershell.core/about/about_prompts), [Xonsh events](https://xon.sh/events.html), and [tcsh special aliases](https://manpages.debian.org/trixie/tcsh/tcsh.1.en.html).
