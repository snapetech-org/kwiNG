# Native release qualification matrix
This is the executable acceptance gate, not a claim of manual test results.
Run with a freshly installed build on each OS, record build SHA, artifact
hash, OS/architecture, GPU/driver, accessibility settings, test tool version,
result, reproduction steps, and evidence. Pass, fail, blocked, not run are
distinct. Do not mark a screen-reader test passed from a Qt accessibility
unit test.

## Contents

- [Automated gates](#automated-gates)
- [Manual NVDA, VoiceOver, Orca](#manual-nvda-voiceover-orca)
- [Comparative performance](#comparative-performance)
- [Initial measured Linux comparison (December 23, 2026)](#initial-measured-linux-comparison-december-23-2026)
- [Native/runtime evidence](#nativeruntime-evidence)
- [Native transport measurement, December 24](#native-transport-measurement-december-24)
- [Physical-device acceptance evidence record](#physical-device-acceptance-evidence-record)
- [IDE extension evidence](#ide-extension-evidence)
- [Account and sandbox live acceptance](#account-and-sandbox-live-acceptance)
- [Repeat Linux comparison (December 24, 2026)](#repeat-linux-comparison-december-24-2026)
- [Independent-device editing and security fixtures](#independent-device-editing-and-security-fixtures)
- [Comparative measurement correction](#comparative-measurement-correction)
- [Deferred-dialog headless comparison (December 24, 2026)](#deferred-dialog-headless-comparison-december-24-2026)

## Automated gates
- Routine Linux protocol, history, terminal input, clipboard, IME, link,
  accessibility, pane/menu, workflow and live SSH/SFTP fixtures.
- Native OS transport and native keychain lifecycle workflow; use a temporary
  test entry and isolated test keychain, never production credentials.
- Run `cmake --preset native-desktop`, `cmake --build --preset native-desktop`,
  and `ctest --preset native-desktop --verbose` on the approved native SDK.
- Clean-machine installation, signing/notarization checks and live
  application smoke procedure in packaging/native/README.md.

## Manual NVDA, VoiceOver, Orca
Run the same scenarios on Windows 11 with NVDA, macOS with VoiceOver, and Linux
with Orca using the host's recommended speech/braille setup. Test both screen
reader default and terminal-specific application/focus modes where applicable.
Use a temporary dummy project and remote server, never real passwords in
recorded evidence. Repeat at 100%, 150%, 200% scaling and high contrast.

The source-level help catalog, documentation links, focused icon hints, and
keyboard access to tab-close and pane-header controls are described in the
[accessibility guide](accessibility.md). These changes do not satisfy the
manual matrix below: record each screen-reader and scaling run against the
installed build that was observed.

| ID | Scenario / keyboard actions | Required observable result |
|---|---|---|
| A01 | Start app, traverse menu/toolbar, open and close command palette | Window and controls have correct roles, names, enabled state and logical focus order; Escape restores previous focus |
| A02 | Open 3 tabs, split vertically and horizontally, cycle panes | Active tab/pane title and focused state are announced; no focus lost or trapped |
| A03 | Type an ordinary shell command, enter, read output and prompt | Input and output are reviewable with correct line boundaries and selection; cursor position and focus remain predictable |
| A04 | Output Unicode, emoji, combining text and bidirectional text | Text is readable, not duplicate/garbled; character and word navigation behaves correctly |
| A05 | Start full-screen text UI, alternate buffer; exit | Screen reader can review active buffer and return to normal history without stale text |
| A06 | Search terminal history, next/previous match, copy result | Query, match counts and controls named; search focus returns to terminal |
| A07 | Open settings; navigate themes, font, keyboard shortcut and preset controls | Labels, state, validation and Apply/Cancel announced; no inaccessible icon-only action |
| A08 | Open SSH/SFTP; select file, start upload, pause/resume in dummy server | Transfer state, error, progress, target and destructive confirmation are accessible |
| A09 | Open native credential vault with synthetic value | Label and masked value announce appropriately; no secret read into speech/logs; cancellation and target change prevent paste |
| A10 | Profile sync conflict, choose reviewed local or remote fields | Competing values, resolution and status understandable without relying on color; keyboard-only completion |
| A11 | Host two synthetic shared sessions; join/revoke as guest | Guest raster has meaningful text alternative, participants and read-only state announced; no secret/private pane exposure |
| A12 | Review sandbox module, invoke and copy draft; cancel | Permissions, SHA, result and copy affordance accessible, no auto-execute |
| A13 | Disconnect network and attach multiplexer; invalid provider | Clear status and recovery action; errors announced without focus trap |
| A14 | Change system scaling, contrast, reduce motion and keyboard layout | Focus indicators, content size, text contrast and input remain usable |
| A15 | Exit with foreground task; cancel then confirm | Dialog focus starts on safe choice, Esc cancels, restored focus valid |
| A16 | Open the tour at narrow width, use Back and Next, close and reopen, then Finish | Next and Back keep the tour open. Close and Finish hide the startup hint. Help reopens the tour. |
| A17 | Filter Help to one and zero matches, open F1 from a remote edit, close with Esc | Current topic matches the query, no stale launch, original draft and focus retained |
| A18 | Move through two local files, edit, discard and filter out the selection | Names and type spoken, original row focused after discard, hidden file cannot be targeted |
| A19 | Pick only the second shell, then test 17 eligible recipients and a busy shell | Count and exclusion reasons available, no paste on navigation or to a hidden target |
| A20 | Change remote original before saving, then simulate a failed rename and retry | Reviewed draft survives, stage path and recovery clear, closes only after server confirmation |
| A21 | Trigger privacy, clear and reset from each available route, switch panes during review | Cancel is safe and a different pane never receives the action |
| A22 | Focus tabs and toolbar, visit ten ringing tabs and nested splits, then escape from a divider | Correct source and state, no unrelated bell cleared, keyboard returns to the intended pane |
| A23 | Invalidate a selection with output, then test held Enter and Ctrl+C | Expiry spoken once, no unintended PTY bytes |
| A24 | Check vault eligibility, authentication cancellation, tmux release keys and direct input focus loss | Concrete reason, no secret in speech, release keystroke stays local |
| A25 | Remap primary and alternate bindings, search translated help, reduce motion | Both bindings find the action, progress remains visible, long labels fit |

For each row record: OS, reader version, build SHA, pass/fail/blocked, observed
spoken output, keyboard/mouse steps, and screenshot or scrubbed recording when
helpful. Accessibility issues are release blockers when a core action cannot be
performed with keyboard/screen reader, when a password is spoken or exposed,
or when focus is trapped. Do not upload secret-bearing recordings.

## Comparative performance
Run the shared harness with fresh app sessions on each OS using actual display
hardware. Keep geometry (120 columns × 40 rows or documented closest),
font/size, scrollback, scale, driver, color depth, render backend and workload
identical. Run once to warm caches, then at least seven randomized trials for
plain, Unicode, styled output and in-place rewrites. Retain raw JSON, hashes,
competitor version, setup and failed/unavailable runs, report medians and
range (p95 only from a sufficiently large sample). Example:
```sh
python3 benchmarks/terminal-qualification.py --apps kwing kitty alacritty wezterm konsole gnome-terminal xterm --repeats 7 --lines 100000 --out qualification/linux.json
```
Use Python with psutil for sampled process-tree CPU/RSS. The harness measures
startup-to-child and PTY writer throughput, not displayed frame latency.
Client/server launchers do not get misleading launcher memory metrics; use
OS performance tools with explicit daemon attribution instead.

On Windows compare Windows Terminal, Alacritty, WezTerm and kwiNG; include
ConHost if a separate compatible adapter is available. On macOS compare
kwiNG, Terminal.app, iTerm2, Kitty, Alacritty and WezTerm. Configure additional
per-host argument-array adapters using --adapters (exactly one {child}).
Server-based apps require separate system instrumentation. Native full
performance qualification also includes:
- cold/warm first visible window from OS tracing;
- keyboard-to-photon latency with high-frame-rate capture or instrumented
  input/display tracing (median/p95, at least 100 events);
- frame pacing/dropped frames under the same animated workload measured
  with compositor/GPU tooling, not inferred from writes;
- idle/active memory, per-process CPU, GPU utilization, peak private bytes,
  shell/application subtree attribution, 10-minute idle and 30-minute soak;
- startup with ten tabs/splits; search million-line scrollback; resizing,
  interactive SSH and SFTP while rendering; reconnect and shared-screen load;
- power and thermals on a controlled battery test with identical display
  brightness, dynamic refresh, power mode, and background services.

Capture logs from GPUView/PresentMon (Windows), Instruments (macOS), and
compositor/perf tools (Linux) using comparable measurement definitions.
Record missing instrumentation as not measured. The headless Linux workflow
is reproducible software-rendered evidence, not a cross-platform GPU ranking.


## Initial measured Linux comparison (December 23, 2026)

Run [51511124005](https://github.com/snapetech-org/kwiNG/actions/runs/51511124005)
at revision `d3c4f86b3921361aaa0e11097cdbfe9e3115ab52`.
All 100 randomized measured trials succeeded (5 applications × 4 workloads
× 5 repetitions). Raw JSON and configuration:
[linux-headless-comparative-evidence](https://github.com/snapetech-org/kwiNG/actions/runs/51511124005/artifacts/17737532315).

| Application | Startup to child (ms; median of 20) | Plain (MiB/s) | Unicode (MiB/s) | Styled (MiB/s) | Rewrite (MiB/s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| alacritty | 97.8 | 45.9 | 54.6 | 57.9 | 94.8 |
| kitty | 204.5 | 69.7 | 63.2 | 61.5 | 94.7 |
| konsole | 126.4 | 1.8 | 1.9 | 1.7 | 48.8 |
| kwiNG | 749.3 | 34.9 | 32.8 | 31.0 | 78.6 |
| xterm | 53.9 | 34.9 | 32.1 | 32.2 | 20.6 |

Median PTY writer throughput for each workload (five trials). The Xvfb
environment does not measure compositor presentation, GPU rendering,
input-to-photon latency, CPU efficiency, or whole-application memory.
These figures are not a ranking of real desktop performance. They do expose
kwiNG's startup-to-child deficit, roughly comparable sustained writer
throughput to xterm, and faster rewrite workload than xterm and Konsole.
Prioritize profiling startup and renderer/QML initialization; retain the
same harness/workload as a regression test. Native hardware measurements
and manual screen-reader acceptance remain outstanding.

## Native/runtime evidence
- Native transport, encrypted envelope, native credential-store lifecycle:
  [Windows/macOS native run](https://github.com/snapetech-org/kwiNG/actions/runs/51509233957),
  three tests passed on each operating system; two passed on Linux (native
  platform project, not the full application).
- [Linux integrated qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51511268927):
  focused build/UI tests, terminal checks, actual SFTP interruption and
  checkpoint restoration, real Wasmtime sandbox fixture, and HTTPS relay
  integration passed. The Linux Secret Service fixture failed because its
  file-capability launch prevented the daemon from connecting to D-Bus;
  the replacement ambient-capability launch passed in [51512632550](https://github.com/snapetech-org/kwiNG/actions/runs/51512632550). The complete Linux job, including real Secret Service, WASI and SSH/SFTP, passed again in [51593238217](https://github.com/snapetech-org/kwiNG/actions/runs/51593238217) with durable transfer queue recovery.


## Native transport measurement, December 24
The [native qualification matrix](https://github.com/snapetech-org/kwiNG/actions/runs/51595777458)
passed on Windows, macOS and Linux. Seven measured trials per platform after
one warmup; each child emitted 1,675,000 payload bytes. The ConPTY grid test
validates the actual child-side native grid size rather than assuming that the
console host's cursor-addressed repaint bytes form one uninterrupted string.

| Platform | Startup to ready (ms) | Input to ACK (ms) | Stream to done (ms) | Payload MiB/s | Parent CPU ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Linux | 18.644 | 1.086 | 113.212 | 14.11 | 105.322 |
| Windows | 15.469 | 18.596 | 1059.978 | 1.51 | 93.750 |
| macOS | 7.717 | 5.550 | 303.257 | 5.27 | 26.484 |

These are medians from hosted runners, not controlled identical physical
machines. The payload rate divides the fixed child payload by median stream
time; Windows ConPTY may transform bytes. CPU is the test process only.
Raw evidence artifacts: [Linux](https://github.com/snapetech-org/kwiNG/actions/runs/51595777458/artifacts/17771517502),
[Windows](https://github.com/snapetech-org/kwiNG/actions/runs/51595777458/artifacts/17771907568),
[macOS](https://github.com/snapetech-org/kwiNG/actions/runs/51595777458/artifacts/17772221675).
Do not infer GUI startup, GPU latency, physical energy, or compositor throughput.

## Physical-device acceptance evidence record
On each of the approved physical test machines, install and test the same
staged artifact (using NVDA/VoiceOver/Orca as appropriate). Generate a fresh
record tied to the artifact SHA-256 and exact source revision:
```sh
python3 benchmarks/native-qualification-evidence.py prepare --candidate /path/to/installer --build-sha "$BUILD_SHA" --record qualification.json
```
The record starts with every result NOT RUN. Set the actual screen reader
version, scale (normal/enlarged/maximum equivalents and high contrast), host
and operator observations; exercise all 60 reader/configuration cases and the
six hardware instrumentation cases described above. Also record actual
interactive vault consent/denial and clean-machine installer verification.
Use scrubbed capture references, not raw secret-bearing transcripts.
```sh
python3 benchmarks/native-qualification-evidence.py validate --candidate /path/to/installer --build-sha "$BUILD_SHA" --record qualification.json
```
Validation rejects missing/duplicate cases, non-pass outcomes, changed
artifacts and missing measurements. This checks record completeness, not
the truth of human observations; a responsible reviewer signs off. Do not
mark hosted runs as physical or substitute automated accessibility unit
results for screen-reader observations.

## IDE extension evidence
The [actual VS Code extension-host run](https://github.com/snapetech-org/kwiNG/actions/runs/51595777493)
passed both project-terminal launch commands using an isolated profile and a
stand-in argv recorder. The [VSIX](https://github.com/snapetech-org/kwiNG/actions/runs/51595777493/artifacts/17770989860)
was packaged and uploaded. This qualifies command registration and argument
handoff; native installed kwiNG launches, VSCodium and remote workspace UI
remain separate acceptance cases.


## Account and sandbox live acceptance
[Linux run 51595777570](https://github.com/snapetech-org/kwiNG/actions/runs/51595777570)
passed the actual Qt HTTPS account sync test in three separate fresh
processes/data directories: seed multiple profiles, restore both on a
second device and edit one, recover the updated profile on a third device.
The relay TLS/authorization tests and live Wasmtime environment/preopen,
fuel, memory and output bound tests passed. The actual SFTP fixture and 16
terminal tests passed. The overall run failed on real tmux discovery. The printable-delimiter
correction passed the complete [Linux run 51596944798](https://github.com/snapetech-org/kwiNG/actions/runs/51596944798),
including real tmux 3.8a, GNU Screen 5.0.3 and Zellij 0.46.2 discovery and
attachment, Git worktrees, actual Linux Secret Service, account relay,
Wasmtime, 14 integrated tests and 16 terminal tests, and interrupted SFTP.
The fixture deliberately uses isolated synthetic sessions. No real provider
accounts or private files are accessed.

## Repeat Linux comparison (December 24, 2026)

[Run 51596944978](https://github.com/snapetech-org/kwiNG/actions/runs/51596944978)
at revision `252835728c3b42420219977d5fab268aff9fd3d0` completed all 100
measured trials successfully. [Raw evidence](https://github.com/snapetech-org/kwiNG/actions/runs/51596944978/artifacts/17773940019).

| Application | Startup to child (ms) | Plain (MiB/s) | Unicode (MiB/s) | Styled (MiB/s) | Rewrite (MiB/s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Alacritty | 134.8 | 30.4 | 35.9 | 37.7 | 59.1 |
| Kitty | 285.2 | 37.1 | 47.7 | 42.9 | 63.6 |
| Konsole | 173.8 | 12.1 | 12.6 | 12.6 | 32.1 |
| kwiNG | 1096.8 | 17.4 | 15.6 | 14.2 | 38.5 |
| xterm | 73.4 | 22.8 | 20.6 | 21.0 | 14.4 |

Different hosted runners and changing system load prevent attributing the
absolute shift from the earlier run to code changes. Within this run, kwiNG
had the slowest startup to child, lower sustained writer throughput than
Kitty, Alacritty or xterm, and faster rewrite throughput than xterm and Konsole.
This is software-display writer evidence, not physical GPU/GUI qualification.

## Independent-device editing and security fixtures

[Linux run 51597756638](https://github.com/snapetech-org/kwiNG/actions/runs/51597756638)
at `ddfddc047fc20fa7155d690d82d92d83e1058119` passed the live relay and
sandbox/provider steps. Four isolated device processes exercise seeding,
independent recovery of an identical common base, edits of different
field groups on different devices, automatic merge, local-only environment
preservation and fresh-device recovery of both edits. Revision upload is
parent-before-descendant even when recovering from pending local writes.
The adversarial WASI limit modules now emit valid drafts if the limit were
bypassed, so passing the fixture is not explained by invalid JSON alone.


## Comparative measurement correction

The December 24 comparison harness now identifies the actual Python workload
by its complete argument vector (and excludes its descendants). The earlier
substring check also excluded terminal launchers whose argument vector
contained the child command, producing missing sampled CPU/RSS on several apps.
The correction leaves writer and startup timing unchanged. Do not use earlier
null RSS/CPU fields as measured zero consumption. New samples still describe
only attributable process trees, not server-daemon, display or GPU resources.


## Deferred-dialog headless comparison (December 24, 2026)

[Run 51610886280](https://github.com/snapetech-org/kwiNG/actions/runs/51610886280)
at revision `b52c21b0139e9d8674801629f66ca288cfef8e47` completed all 100
trials (five applications, four workloads, five repetitions). [Raw evidence
artifact](https://github.com/snapetech-org/kwiNG/actions/runs/51610886280/artifacts/17779241174).
All timings below are medians; each application's startup uses 20 trials.

| Application | Startup to child (ms) | Plain (MiB/s) | Unicode (MiB/s) | Styled (MiB/s) | Rewrite (MiB/s) |
| --- | ---: | ---: | ---: | ---: | ---: |
| alacritty | 93.8 | 53.8 | 58.5 | 60.6 | 93.9 |
| kitty | 197.3 | 60.0 | 65.7 | 60.8 | 99.4 |
| konsole | 123.2 | 1.8 | 1.9 | 1.8 | 51.5 |
| kwiNG | 439.7 | 35.3 | 33.6 | 34.7 | 79.4 |
| xterm | 54.0 | 34.3 | 32.2 | 32.4 | 20.6 |

The preceding [100-trial run](https://github.com/snapetech-org/kwiNG/actions/runs/51596944978)
measured kwiNG at 1,096.8 ms startup, 17.4 MiB/s plain and 38.5 MiB/s
rewrite. Other terminals also ran at different speeds between hosted runners,
so the observed startup reduction is encouraging, not a controlled A/B claim.
This run predates the CPU/RSS attribution correction. No physical or GPU
results are inferred.
