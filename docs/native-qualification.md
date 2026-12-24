# Native release qualification matrix
This is the executable acceptance gate, not a claim of manual test results.
Run with a freshly installed build on each OS, record build SHA, artifact
hash, OS/architecture, GPU/driver, accessibility settings, test tool version,
result, reproduction steps, and evidence. Pass, fail, blocked, not run are
distinct. Do not mark a screen-reader test passed from a Qt accessibility
unit test.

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
