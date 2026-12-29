<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# kwiNG full-scope engineering plan

**Mandate.** Build one comprehensive terminal and operations workspace. Keep every existing capability, finish incomplete implementations, qualify them on real systems, match the strongest relevant alternatives and demonstrate a measurable advantage. The sequence manages dependencies. No deadline, staffing assumption, revenue test or feature count cuts the scope.

**Release target.** KwiNG 1.0 requires the capabilities and release gates in this plan. Keep each unresolved behavior, platform qualification and measurement visible in the implementation ledger, and promote the version only after its evidence-backed release handoff is complete.

## Contents

- [1. Start here](#1-start-here)
  - [Execution snapshot through 2087689](#execution-snapshot-through-2087689)
  - [First three changes](#first-three-changes)
- [2. Delivery sequence and owners](#2-delivery-sequence-and-owners)
  - [Architecture that can carry the whole product](#architecture-that-can-carry-the-whole-product)
- [3. How to establish parity and then outperform](#3-how-to-establish-parity-and-then-outperform)
- [4. Non-negotiable acceptance tests](#4-non-negotiable-acceptance-tests)
  - [Menu and interaction contract](#menu-and-interaction-contract)
  - [Performance and scale](#performance-and-scale)
  - [Cross-feature journeys](#cross-feature-journeys)
- [5. Verification and delivery](#5-verification-and-delivery)
  - [Environment matrix](#environment-matrix)
  - [Reproducible entry points](#reproducible-entry-points)
  - [Shipping rules](#shipping-rules)
  - [What each handoff must contain](#what-each-handoff-must-contain)

## 1. Start here

1. Record the checked-out SHA, upstream default, latest public tag, installed builds, open work, CI results, compiler and SDK versions. Coordinate concurrent edits, especially in Main.qml and windowmanagertest.cpp. Use isolated worktrees or branches as appropriate. Preserve existing work and never rewrite published history.
2. Read the current residual scope, [platform gates](platform-qualification.md), [native evidence](native-qualification.md), [automation](automation.md), [user workflows](workspace-tools.md) and [distribution](distribution.md). Inspect the code and test each claim. Mark individual behaviors implemented, failed, missing, blocked or unverified. A missing test is a task even where the code works.
3. Run the first three changes below. Start hardware, signing, account and accessibility arrangements immediately. Continue all independent work while a dependency is unavailable.
4. Deliver small, reviewable changes with tests, docs and evidence. Keep the application usable between changes. Every cycle should retire defects and advance capabilities. End a cycle with exact remaining work and the next executable task.

### Execution snapshot through 2087689

- The current main includes indexed full-history search, bounded command ranges, shortcut-route diagnostics, printing and rotated logs, native tmux copy search/selection and mouse protocols, reviewed executable runbooks with dependency graphs and compensation, hidden-view memory release, renderer batching, signed extensions, advanced static terminal graphics, and native PTY integration. The [implementation ledger](competitor-parity-progress.md) records exact boundaries and hosted results; none of these rows imply complete competitor parity.
- `c4aa03e` expanded accessible names, roles, keyboard guidance, and help discoverability across the main window, terminal controls, settings, sharing, and workflow dialogs. The merged `ce73081` revision passed hosted Linux, Fedora RPM, Flatpak, and comparative benchmark runs. Native display/GPU, physical screen-reader, hardware, signing, and release-credential qualification remain open.
- Commit `b5f4494` defers the first-run hint in ineligible command windows and keeps the loaded item alive after the tour is marked seen. Its full 49-test suite and Linux, Fedora RPM, Flatpak, and comparative benchmark hosted jobs passed. The focused dialog workflow passes under private Weston Wayland. The earlier Weston run could not send real pointer input because QTest had no Wayland input serial and that Weston build advertised no virtual input protocol. A later isolated KWin Wayland session with KWin EIS input opened the application menu and Tabs submenu by pointer, exposed the traditional menu items through AT-SPI, and returned terminal focus after Escape. Physical-display, real IME, and human screen-reader qualification remain open.
- Commit `b5f4494` is installed on both `kspld0` and `kspls0`; each reports `kwing 0.3.81`, resolves all shared libraries, and reaches first frame in an isolated Xvfb smoke run without QML load errors. The staged install archive hash matches on both machines. Synthetic D-Bus startup can still report that `/run/user/1000/doc` is already mounted by another document-portal instance, so this is not physical-display interaction qualification.
- The December 24 action-palette follow-up adds reverse last-used-tab and four line/page scrollback actions that were implemented but absent from search. It gives the reverse-tab command a one-tab explanation and scrollback commands context-specific unavailable reasons. The focused picker/menu cases and all 49 CTest cases pass; the same release build is installed on both Linux machines. This is a targeted discovery fix, not completion of the action-route inventory or native Wayland qualification.
- The Qt 6.12.1 QML profile found a 26.33 ms creation range for the hidden layout-save error prompt. The prompt is now lazy-loaded and its normal-absent/error-open behavior is covered by the window-manager suite. A matching post-change trace has no prompt creation range, but its debug-profiler first-frame time is not comparable to the Release baseline. A separate 30-pair Release comparison of command-window first-frame time found no statistically supported end-to-end shift from the lazy welcome hint; K01 still needs a measurable gain.
- Commit `7047596` lazy-loads the desktop integration error message and tests its absent, shown, and cleared lifecycle. The local suite passed 51/51, hosted Linux passed, and a 120-pair hosted comparison found -0.54% launch-to-child change (95% interval [-1.28%, +0.08%]) and -0.82% trace-enabled first-frame change ([-1.59%, -0.24%]); both are below the 10% improvement bar. K01 remains open.
- Commit `613f1ac` defers pane-action wrapper creation until shared definitions are ready, makes the route inventory recognize optional-chained QML menu actions, and saves the Getting Started tour state on rejection. All 53 Release CTests passed headlessly; hosted Linux, Flatpak and Fedora RPM checks passed. The hosted 120-pair comparison (`8148bc5` to `613f1ac`) found -0.02% launch-to-child change (95% CI [-0.90%, +0.67%]) and -0.46% trace-enabled first-frame change ([-1.52%, +0.59%]); neither meets the 10% improvement bar. K01 remains open.
- On 28 December, the `6bded42` PR head passed hosted Flatpak bundle and Fedora Rawhide RPM build/smoke qualification on x86_64 and aarch64. Native PTY and credential lifecycle checks passed on hosted Ubuntu and Windows. GitHub canceled the macOS lane after 24m55s without acquiring a hosted arm64 runner due to capacity; no macOS result was collected. Desktop UI and native Wayland qualification remain open.
- The initial K03 fixtures passed hosted Linux on `ab8ed69` in [run 52349449964](https://github.com/snapetech-org/kwiNG/actions/runs/52349449964). The expanded fixtures check fragmented DECRQSS SGR, cursor-style and scroll-region status replies; recovery after a canceled partial DCS; and a 256-step grid/cell resize storm. The Release `terminaltest` binary passes 54/54 locally, and hosted Linux passed that fixture set on `a17d059` in [run 52353987512](https://github.com/snapetech-org/kwiNG/actions/runs/52353987512). A 256 KiB unknown OSC stream followed by DSR and a real shell PTY burst-and-handshake passed hosted Linux on `55fd80e` in [run 52355514881](https://github.com/snapetech-org/kwiNG/actions/runs/52355514881). An overlong private CSI followed by DSR and both CAN/SUB DCS cancellation paths passed hosted Linux on `59b1483` in [run 52357338502](https://github.com/snapetech-org/kwiNG/actions/runs/52357338502). Native PTY on `59b1483` passed Ubuntu and Windows in [run 52357373846](https://github.com/snapetech-org/kwiNG/actions/runs/52357373846); its macOS job was canceled while queued after 15 minutes without starting any step. Unknown-OSC CAN/SUB/BEL recovery passed hosted Linux on `7f7a8f6` in [run 52358974258](https://github.com/snapetech-org/kwiNG/actions/runs/52358974258). The final overlong-DCS recovery fixture brings the local Release `terminaltest` and `sessiontest` binaries to 58/58 and 18/18 cases, and all expanded K03 fixtures passed hosted Linux on `5b1b0a8` in [run 52360506032](https://github.com/snapetech-org/kwiNG/actions/runs/52360506032). Full protocol recovery and OSC/DCS compatibility remain open.
- The PTY burst-and-handshake fixture now drives 30,000 output lines, checks both end markers, and confirms the shell still accepts and answers input. The local `sessiontest` suite passes 18/18, and hosted Linux passed this extension on `58a3c40` in [run 52368516758](https://github.com/snapetech-org/kwiNG/actions/runs/52368516758).
- An isolated KWin Wayland session on `kspld0` used the installed `6398af3` app with software rendering and the KWin EIS input backend. Pointer input opened the application menu and its Tabs submenu. `Shift+F10` exposed the traditional menu bar; AT-SPI identified `New Tab` and `Quit` as menu items. The action picker exposed its Search control and results, and Escape restored terminal focus after each tested route. The then-current `windowPopups` regression checked Escape focus restoration; the local window-manager suite passed 33/33 under Xvfb/XCB. This is controlled compositor evidence, not physical-display or screen-reader sign-off. The KWin MCP AT-SPI query did not enumerate the visible hamburger-popup rows in that build; the updated result is recorded below. No real IME session was tested.
- A Qt accessibility regression now traverses the application popup’s accessibility tree and checks named menu items in both the top-level menu and its File submenu. The focused `windowPopups` and `applicationMenuStaysVisible` tests pass locally. This verifies Qt’s exported tree; it does not replace the still-open Orca observation.
- The initial `Popup.Item` probe still omitted the hamburger rows from KWin's AT-SPI tree, so it was first backed out. The follow-up retained `Popup.Item` and assigned the popup `ListView` an explicit `Accessible.PopupMenu` role and `Application Menu` name when it opens. KWin AT-SPI then exposed all 11 top-level entries and the File submenu; pressing Return on its focused `New Tab` entry created a second tab. The full local `windowmanagertest` passed 33/33 on Qt 6.12.1. This fixes the exported tree; human Orca announcement and real IME checks remain open.
- Five local Release ten-tab runs on `kspld0` measured a median 142.09 MiB idle RSS and 154.14 MiB after nine background writers settled. Writer times varied from 0.98 to 5.56 seconds, so this is a process/RSS baseline only, not a throughput or presentation result. K01 remains open.
- The corrected 29 December hosted first-input comparison (`613f1ac` to `0a9fae2`) passed all 30 paired trials after both isolated builds and installs succeeded. Median QTest event-to-PTY echo changed from 47.455 ms to 45.753 ms, a paired estimate of -7.04% (95% bootstrap interval [-20.76%, -1.71%]). The measured probe improved, but its point estimate is below the 10% K01 bar. Launch-to-child changed +0.84% (95% interval [+0.25%, +1.84%]); app-internal first-frame changed +0.15% ([-0.45%, +1.01%]). K01 remains open; compositor presentation, first usable prompt, multi-pane, idle and native hardware qualification still need evidence. Full paired records are retained under task scratch and summarized in the [implementation ledger](competitor-parity-progress.md).
- The hosted native PTY run on `902f205` passed Ubuntu and Windows. The later [run 52498066144](https://github.com/snapetech-org/kwiNG/actions/runs/52498066144) completed successfully on Ubuntu, Windows, and macOS, including the native PTY and credential lifecycle test on all three hosts.
- Commit `6805d65` uses `Kirigami.AbstractApplicationWindow` for the single permanent terminal page and opens the settings window directly, preserving explicit startup terminal focus. Release CTest passed **58/58**, benchmark tests passed **24/24**, and hosted Linux, Fedora RPM, Flatpak and comparative runs passed. The paired comparison (`cb7a77e` to `6805d65`) completed 120 pairs: launch-to-child improved **2.85%** (95% CI **[-3.74%, -2.04%]**) and app `frameSwapped` improved **3.51%** (**[-3.97%, -2.50%]**). Input and shortcut probes were neutral; the improvement is below the 10% K01 bar. K01 remains open.
- Headless Weston with a fake seat passed 24 app and Wayland-compatible window-manager CTests, including settings, keyboard focus, IME composition, action picker and first-input. Five multi-window activation checks in the monolithic window-manager executable still fail under that compositor; they passed in the full offscreen 58/58 suite. A single ten-tab Wayland run reached its first shell in 350 ms and settled at 161 MiB RSS; this is a platform baseline, not a paired performance result. Evidence and limits are recorded in the [implementation ledger](competitor-parity-progress.md).
- A local Release/Xvfb ten-visible-pane run sent 45 MB through nine concurrent writers and measured 326 ms to first pane, 138–170 ms for added panes, 140 MiB ten-pane idle RSS and 201 MiB sampled write peak. RSS uses samples with 45–280 ms median sampling time; this is a single-process baseline, not a paired K01 improvement or presentation fence. Hosted comparative run [52503230107](https://github.com/snapetech-org/kwiNG/actions/runs/52503230107) passed the text-only ten-pane workload: 642 ms to first pane, 152–153 ms per added pane, 254 MiB ten-pane idle RSS, 292 MiB sampled write peak, and 280 MiB settled RSS. The expanded workload in [run 52509397892](https://github.com/snapetech-org/kwiNG/actions/runs/52509397892) passed with eight generated Kitty PNG frames per writing pane. In ten visible panes, first-pane setup measured 768.7 ms, later panes 152–182 ms, ten-pane idle RSS 253.2 MiB, sampled write peak 287.5 MiB, and settled RSS 285.9 MiB. All 72 images were followed by nine cursor reports. This confirms parser progress but has no compositor presentation or frame-completion fence. The local headless Debug smoke validates terminal parsing, not performance or displayed-frame timing. Both hosted runs are single-run baselines rather than paired K01 improvements.
- On `8a89ea0`, hosted Linux provider, terminal protocol, accessibility, SSH/SFTP and package qualification passed in [run 52509397975](https://github.com/snapetech-org/kwiNG/actions/runs/52509397975); Fedora RPM qualification passed in [run 52509398037](https://github.com/snapetech-org/kwiNG/actions/runs/52509398037), and both Flatpak architectures passed in [run 52509397937](https://github.com/snapetech-org/kwiNG/actions/runs/52509397937). These results qualify the tested Linux workflows and formats, not the full KwiNG 1.0 release matrix.
- A 10-launch Release/Xvfb sample at the `8a89ea0` app source measured median process-to-child of 266.9 ms and app `frameSwapped` time of 199.0 ms. The new phase records place medians of 58.8 ms in loading `Main.qml`, 66.8 ms in creating the main QML tree, and 16.9 ms in adopting the first tab. The sample is not a paired comparison; K01 remains open. Full records are retained under task scratch and summarized in the [implementation ledger](competitor-parity-progress.md).
- The retained GhosttyQt moved-row snapshot optimization improved its isolated 30-pair snapshot workload by 13.64% (95% interval [-13.82%, -12.87%]); the corresponding 120-pair startup comparison regressed launch-to-child by 0.96%, so this is a component result, not end-to-end K01 completion. The later shell change's startup and frame gains also remain below the 10% target.
- Slint client workflow `52487385528` passed all 10 platform jobs. Native PTY workflow `52498066144` passed all three Ubuntu, Windows, and macOS jobs. An earlier macOS attempt was canceled while queued and produced no result.
- The public v0.3.81 release predates this work. Track source, built, installed, and publicly downloadable capability separately. Native screen-reader and display qualification, real provider/platform matrices, signing, and release installation still need their own evidence.
- Commit `2087689` defers window actions until shared definitions are ready and creates pane headers and status messages only when a split or session state needs them. The headless Release suite passed **58/58**, and benchmark analysis passed **33/33**. A local 120-pair Release comparison against `5b92abb` found **-5.41%** launch-to-child (95% CI **[-7.52%, -3.70%]**) and **-7.48%** app `frameSwapped` time (**[-9.13%, -5.21%]**). Both are below the 10% improvement bar. First input changed by **+0.24 ms** and first shortcut was neutral. K01 remains open; compositor presentation, first usable prompt, cold/warm, multi-pane, idle, and native hardware measurements remain outstanding.
- The paired-startup harness now also measures second-window launch to the new window's first `QQuickWindow::frameSwapped` after the first window and shared manager are ready. The focused Release/offscreen probe measured **118.074 ms** once; the registered headless Release CTest suite passed **59/59**, and benchmark tests passed **37/37**. The first-shortcut probe now records picker-open and action-loader-ready intervals separately. A combined smoke measured **235.861 ms** to picker open and **235.933 ms** to loader readiness, plus **63.451 ms** to the second window's first frame. These are local probes, not paired performance or compositor-present results. Hosted run `52529561217` predates both additions; a new hosted paired comparison is required.

### First three changes

| Change | Work and location | Deliverable and exit check |
|---|---|---|
| A. Establish the truth | Inventory actions, settings, CLI, session types, providers and packages. Reconcile the 49 areas with later commits. Capture all skips and failures, including the wallpaper preferences QML warnings. | Versioned comparison rows, a reproducible baseline, a failing regression per reproduced bug and the exact set of unavailable environments. No silent exclusion of failures. |
| B. Make the whole UI dependable | In src/declarative/Main.qml, ActionDefinitions.qml, components/NativeMenu*.qml and autotests/windowmanagertest.cpp, inventory all action IDs and placements before extracting shared definitions. Reproduce clipping, disabled commands, scroll reset, delayed wheel motion and picker timing on the relevant old revisions or fixtures. | A generated action coverage report and the menu contract below. Exercise a real submenu outcome, state denial and restoration on each surface. Fix warnings at source or isolate a minimal upstream reproducer. |
| C. Recover performance headroom | Instrument main.cpp, WindowManager.cpp, Qt Quick creation, settings, font discovery, PTY handoff and first present. Attribute cold work and memory to owners before changing loading behavior. | A trace and one independently measured improvement. Compare before and after on the same machine, including the first opening of deferred tools and second-window cost. Reject moving the stall to first input. |

## 2. Delivery sequence and owners

A lead implementer can own multiple rows. These roles identify accountability and allow work to proceed concurrently without forcing a particular team size. Each wave starts as soon as its own prerequisites pass. K49 and accessibility recur in every wave.

| Wave | Accountable function | Inputs and work | Exit demonstration |
|---|---|---|---|
| 0 | QA and release engineering | A, comparison register, native SDKs, isolated fixtures, fault injection, reproducible packages and baseline hardware | Another engineer reproduces the measured baseline and can explain every skip. |
| 1 | Terminal, design systems and platform | B and C, K01-05, K08, K15, K49, X07. Establish session identity, privacy and accessibility contracts. | Cold launch, IME, reader, menu, clipboard, modal focus and basic upgrade work end to end. |
| 2 | Desktop, shell and integration | K07, K09-14, K16, K18, K40, X04. Consume the action, identity and configuration contracts. | Import a profile, summon and organize a mixed workspace by keyboard, touch, automation and embedded host. |
| 3 | History, output and workflows | K06, K17, K19-29. Require stable session identity, text ranges, bounded workers and storage migrations. | Find a failure across windows, inspect its context, replay, annotate, export and recover after restart. |
| 4 | Connectivity and data movement | K30-39, K42, X01. Require target generations, transport lifecycle, credential and durable storage contracts. | Reattach live sessions, recover transfers through failure, handle physical devices and manage mixed targets safely. |
| 5 | Automation, developer tools and assistance | K41, K43-44, K47-48, X02-03. Depend on K05, K15, K27, K40 and per-provider authorization. | A signed tool, an IDE and optional assistance all produce reviewable proposals against the intended target. |
| 6 | Collaboration and operations | K45-46, X05-06. Start connectivity prototypes early. Require K05, K15, K20, K31, K40 and tested revocation before sharing real data. | Independent users sync, conflict, recover, share, pause and revoke across networks and devices without scope leakage. |
| 7 | Release engineering and documentation | X08 and all waves, platform and distribution matrices, competitive rerun, migration and support | A clean-room user installs the actual artifact, reproduces the published workflows, upgrades and rolls back. Report every unresolved comparison. |

### Architecture that can carry the whole product

- **One application with a complete distribution.** Keep a coherent default UI and ship a full installation route with every supported capability discoverable. Lazy-load heavy runtimes and services. Supply tested dependency manifests, SDK setup, provider diagnostics, repair and offline install paths. Where a provider must be installed separately, guide setup and verify it. A launcher alone cannot satisfy a native workflow requirement.
- **One action definition per command.** Own stable ID, labels and aliases, icon, placement, shortcut, availability with reason, target, help, confirmation and outcome together. Use lightweight surface adapters for Qt, native roles, picker, shortcuts and embedding. Keep platform conventions. Introduce one category at a time with a before/after inventory. Keep settings searchable, previewable and reversible.
- **Session and operation boundaries.** Keep WindowManager concerned with windows and TabModel with layout. Extract independently tested services when modifying those areas. Pass explicit window, tab, pane, session, connection generation and reviewed revision to operations. Invalidate on change. Never infer authority from a title, prompt or selected row.
- **Bound the cost of breadth.** Keep I/O, provider discovery, indexing and large decoding off the input path. Use cancelable workers, explicit ownership, memory limits, backpressure, timeouts and progress. Close workers on last consumer. Measure startup with tools installed but unopened, then after opening all of them.
- **Protect state.** Version every persisted format. Test migration, interrupted write, corruption, rollback and recovery on copies of old fixtures. Retain unknown fields where possible and preserve damaged originals. Use platform credential stores and established libraries. Keep secrets, terminal text and private pane content out of telemetry, reports and public artifacts.
- **Own the implementation.** Maintain build recipes, provider adapters, compatibility suites and failure handling in project-controlled code. Reuse maintained libraries and documented provider interfaces. Record upstream dependencies, licenses, versions and fallback behavior. Track provider outages and platform restrictions as explicit gaps. Never bypass authentication, disable isolation or imitate a successful connection.

## 3. How to establish parity and then outperform

The [ledger](competitor-parity-progress.md) reports 141 competitor profiles. Its 49 categories are an index, not a complete feature inventory. The original profile-by-profile matrix was not present in the reviewed tree. Recover it with provenance. If unavailable, rebuild the roster from primary sources and tested products, preserve uncertainty and reconcile identities when the original surfaces. Never fill a quota with duplicate versions. Keep a count of verified profiles, unmatched references, new additions and untested product editions.

The first dated, primary-source behavior inventory is in the [competitor feature register](competitor-feature-register.md). Treat its product rows as research leads until each exact edition, platform, workflow, limitation, failure mode, and kwiNG counterpart has been checked. Add behavior-level IDs as the research expands; the initial register does not close the 141-profile inventory.

For each product, capture version, platform, edition, source URL and date, then break its workflows into independently reproducible behaviors. Include defaults, discoverability, shortcuts, setup overhead, limitations, failure handling, scale and accessibility. Compare both default and equivalently configured installations. Add a new ID for every uncovered requirement. Do not discard outliers. Review adjacent workflows such as RDP, VNC, X11 applications, mobile clients, collaborative runbooks and agent-assisted development even where no original row names them.

Start with [kitty graphics](https://sw.kovidgoyal.net/kitty/graphics-protocol/), [WezTerm domains](https://wezterm.org/multiplexing.html), [iTerm2 shells](https://iterm2.com/documentation-shell-integration.html), [Windows Terminal actions](https://learn.microsoft.com/en-us/windows/terminal/command-palette), [MobaXterm connections](https://mobaxterm.mobatek.net/features.html), [Atuin runbooks](https://man.atuin.sh/) and [Teleport session roles](https://goteleport.com/docs/zero-trust-access/authentication/joining-sessions/). These are research leads. Product names in the backlog are proposed comparators, not claims about support or superiority.

**Use one comparison record per behavior, OS and edition.** Keep the following data together in a versioned register. Link large sanitized artifacts by immutable revision and checksum. Preserve failed and superseded results.

```text
ID and parent K-ID / owner / dependency / platform and build variant
product + edition + version / source + observed date / exact user task
preconditions + fixture / steps / expected outcome / negative and recovery cases
competitor result / kwiNG result / metric, tolerance and why it matters
status / test ID / candidate SHA + package hash / evidence link / reviewer
blocker + owner + unblock test / next task / last verified date
```

**Three distinct decisions**

1. **Implemented** requires a functioning reachable workflow and automated tests. Track public distribution separately.
2. **Matched** requires the same end result, fidelity and recovery as the strongest relevant alternative in that test. Capture the best competitor per dimension. If the leader differs for latency, fidelity and usability, retain all three comparisons. Do not average away a loss. If behavior is unsafe, provide a safer way to achieve the legitimate outcome and document any remaining difference.
3. **Better** requires a predeclared improvement on the same task with no material regression in the other dimensions. For timings, target at least 10 percent improvement beyond measurement noise with repeated paired trials and a confidence interval excluding zero. For a unique outcome, demonstrate the same fixture, a documented competitor limit, successful completion and repetition by another tester. An untested competitor or missing license stays unverified.

Publish counts per area and platform for missing, implemented, failed, blocked, matched and better. Denominator includes blocked work. Mark genuinely inapplicable cases with an explanation and review. A category reaches the goal only with all applicable behaviors matched and a demonstrated advantage in that category. Refresh comparisons at each major release and whenever a relevant competitor ships a material change.

## 4. Non-negotiable acceptance tests

### Menu and interaction contract

Use a clean profile and a migrated one. Start with one tab and repeat with many, hidden bars, every supported tab orientation, a tiny window, high scaling and a second monitor. Include keyboard-only, pointer, trackpad, touch and assistive technology.

- Keep the application menu compact with Find an Action, task categories and Quit. Test File, Edit, View, Tabs, Panes, Output, Tools, Settings and Help against their full inventory. Compare Alt menu, native bar, context actions, palette and shortcut routes. Preserve settings and platform-specific roles.
- Open the real popup. It may extend beyond the host window. Require all rows reachable within the usable screen, including nested menus and both screen edges. A short menu may fit inside the host. Test natural sizes and a separately constrained viewport after layout settles.
- Scroll to the end and back. A notch moves immediately, pixel deltas are preserved up to the boundary, momentum adds no drift and hover never resets the position. Verify keyboard reveal, focus after Escape, reopen and screen migration. Run Basic, Fusion, KDE Desktop, Breeze and Union where supported.
- Verify the popup never blocks its own actions. A true modal must block conflicting commands. Test one tab, many tabs, selection, missing selection, private, read-only, disconnected and exited states. Check the reason a command is unavailable and restoration when state changes.
- Observe the result. File > New Tab changes the session count and activates a live shell. Find an Action > New Tab does the same. Settings opens the correct page. About shows the installed version. Save Selected Text writes exactly the reviewed bytes. Use disposable fixtures for destructive outcomes. Fail on new uncaught QML errors, hangs or orphaned processes.
- Cap root-menu growth through an explicit design review and a coverage diff. Adding tools must also update search, contextual help, translations, accessibility and shortcuts. The full functionality remains accessible even on small screens.

### Performance and scale

These are initial engineering targets, subject to measured improvement and the stronger comparative bar. A relaxed target needs documented hardware evidence and review. Record failures and worst cases as well as medians.

| Measure | Initial target | How to test |
|---|---|---|
| Launch | Median cold process-to-child under 250 ms and warm under 150 ms on a named reference machine | At least 30 cold and 30 warm launches in randomized order. Report p50 and p95 for child, first usable prompt, first rendered frame and first tool separately. |
| Interaction | p95 local key-to-present under 50 ms at 60 Hz, wheel response on next presented frame, no repeatable UI stall over 100 ms | Use compositor or physical instrumentation on idle, heavy Unicode, image and remote workloads. Report network delay separately. |
| History | First visible result within 250 ms for a known near-tail hit and cancellation acknowledged within 100 ms | Fixed million-line fixture, ten panes, live updates, no hits, worst-case patterns, reflow and repeated close. Measure full completion separately. |
| CPU and memory | Settled idle below 1 percent of one core. No sustained growth after warm-up. Investigate any reproducible 5 percent regression | Measure process tree and shared pages consistently, baseline plus incremental cost of 1/10/100 shells. Run 1,000 open/close cycles, a 24-hour soak and a 72-hour candidate soak. Track handles, timers and GPU memory. |
| Reliability | Zero lost, reordered or duplicated input, unauthorized actions, silent data loss or cross-user disclosure. At least 99.9 percent crash-free sessions across 10,000 labeled sessions | Separate automated, consenting pilot and actual release populations. Publish counts, duration and exception causes. One reproducible serious corruption or trust bug blocks release regardless of percentage. |
| Usability | At least 9 of 10 unfamiliar users finish each core task unaided. Improve time and mistakes against the best alternative | Counterbalance order. Include clean install, SSH, search, recovery and sharing. Record abandonments, errors, assistance and successful completion. Report accessibility separately. |

### Cross-feature journeys

Each journey is a release test, in addition to the per-area checks. Record the initial state, inject the fault, observe the result and confirm the next successful operation. Use synthetic data and controlled endpoints.

| ID | Journey and injected failure | Required outcome |
|---|---|---|
| J01 | Upgrade from prior public release with pinned tabs, custom keys, private panes and saved layouts. Interrupt migration and roll back. | Originals remain readable, conflicts are explicit, no unexpected launch or disclosure. |
| J02 | Open a small window on a scaled display. Search, switch menu routes, launch a nested command, move across screens and dismiss a dialog. | All actions retain consistent target, enabled state and outcome. Scroll and focus recover. |
| J03 | Flood a ten-pane workspace with multilingual text and graphics while composing with IME, searching and recording. Close the matching window. | No UI freeze, stale hit, corrupt selection or cross-pane input. Memory returns to budget. |
| J04 | Start upload and edit through a forwarded remote session. Interrupt, change destination, reconnect, restart the app and resume. | Only verified partial data is reused. Remote edits survive. No command or conflicting write is replayed. |
| J05 | Switch tmux layouts and remote identity after previewing group input, a snippet and a suggested command. | Every stale operation is refused. Review can be repeated on the new target. |
| J06 | Share a pane, start an approved recording, queue a draft, then pause, switch privacy, revoke and disconnect. | No later pixels, accessible text, history, drafts or exported content outside consent. Document irretrievable prior disclosures. |
| J07 | Edit profiles on three offline devices, revoke one, rotate credentials and restore the relay backup. | Independent edits converge, conflicts require review, revoked access stays denied and device-local secrets remain local. |
| J08 | Change account, cluster and container between cloud discovery, IDE launch and extension or assistant proposal. | All consumers revalidate identity, scope and grants. Nothing leaves the device or executes without applicable consent. |
| J09 | Use keyboard and a screen reader to pair a serial adapter, unplug it, attach another under the old path and inspect a saved log. | Replacement requires explicit selection. Recovery is announced and operable without a pointer. |
| J10 | Open all tools, revoke provider permissions, suspend, resume on another network and quit with work in flight. | No orphan workers or leaked grants. Recoverable jobs are resumable, sensitive tasks stop and closures are explained. |

## 5. Verification and delivery

### Environment matrix

- **Linux:** supported minimum and current distributions, KDE and GNOME Wayland, X11, Flatpak sandbox, distro packages and portable builds, x86-64 and arm64 where offered. Test real compositor input, portal denial, IMEs, Orca and mixed-DPI displays. Include KPart enabled and disabled.
- **Windows:** documented Windows 10 floor and current Windows 11. Validate dependency feasibility on the lowest target. Include native ConPTY, CMD, PowerShell, WSL, OpenSSH, COM adapters, Credential Manager, NVDA, keyboard conventions, trusted installer and portable delivery.
- **macOS:** Apple silicon and supported Intel builds, Finder and CLI, native menus, shortcuts, Keychain denial, shell startup, VoiceOver, signing, notarization, Gatekeeper and update. Verify a clean machine without a developer SDK on PATH.
- **Mobile and remote:** Android and iOS feasibility and implementation, touch workflows, reconnect, secret store, background limits, supported distribution and device tests. Where local process or service support differs, record the exact gap and provide the best authorized native or remote workflow. Keep the unmet comparison open.
- **Lab:** integrated and discrete GPUs, software rendering, battery and low-memory devices, slow or offline networks, real serial adapters, disposable service accounts, multiple SSH servers, physical accessibility and provider-specific hardware. Pin versions and record availability. Exercise pairwise combinations routinely and the full applicable risk matrix for a release claim.

### Reproducible entry points

Use a fresh external build directory. Confirm host, path and space first. This Linux example assumes the dependencies in [README](../README.md). It runs Qt on its offscreen platform with a private runtime directory, so GUI tests do not connect to the user's desktop. Limit jobs to available resources.

The build also runs [`action-route-inventory`](action-route-inventory.csv), generated by [`scripts/action-route-audit.py`](../scripts/action-route-audit.py). Update the CSV with `--write` when an action route or shortcut changes. The check covers named actions, dynamic numbered-tab and preset actions, menu routes, action-palette/help exposure, and missing action definitions.

```bash
set -eu
work=$(mktemp -d "${TMPDIR:-/tmp}/kwing-qa.XXXXXXXX")
printf 'QA workspace %s\n' "$work"
cmake -S . -B "$work/build" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=ON -DBUILD_KPART=OFF
cmake --build "$work/build" --parallel 4
mkdir -m 700 "$work/runtime"
env XDG_RUNTIME_DIR="$work/runtime" QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  dbus-run-session -- ctest --test-dir "$work/build" --output-on-failure --stop-on-failure -j4
```

Inspect LastTest.log for skipped Qt cases and warnings. Run the [live fixture steps](../.github/workflows/linux.yml) only in their intended disposable environments, including keychains, relay, shells, project providers, tmux, WASI and SSH/SFTP. Never run fixture account or system changes on a personal host. Use [native presets](../CMakePresets.json) on the corresponding SDK hosts and inspect the filtered test list. Add full GUI and clean-install tests separately. Reuse the [benchmark harness](../benchmarks/terminal-qualification.py) with pinned executable paths and verify which binary ran. Retain logs, then clean only the task's scratch after consumers exit.

### Shipping rules

- Every change has a named owner, acceptance case, baseline failure or gap, test, implementation, negative and recovery proof, documentation and rollback step. Include a migration fixture when state changes. Cover the actual installed artifact and all affected action surfaces.
- Use compatible public GitHub-hosted OS and architecture runners by default. Reserve private resources for a genuinely unavailable capability. Keep public PRs secret-free. Inspect active runs and side effects before starting anything. Capture the first required failure and stop the affected task-owned run once success is impossible. Fix it, add regression coverage and validate a new immutable revision. Preserve unrelated work.
- **Block release** for data loss, wrong-target input, unexpected execution or disclosure, broken install or migration, repeatable crashes or hangs, core tasks unreachable by supported input methods, or failed required tests. Isolate blocked evidence by platform and keep other development moving. Do not turn a skip into a pass or remove a required workflow to ship.
- Reproduce all shipped formats on clean systems. Check dependencies, signatures, checksums, component inventory, licensing, update, downgrade, uninstall and saved data. Exercise sandbox and offline builds. Use the [distribution runbook](distribution.md) for actual release delivery. No release or announcement is part of this planning change.
- Refresh the README, screenshots, demo, migration guide and in-app help against the exact downloadable release. Start with real workflows, link the full capability catalog and distinguish stable, experimental and blocked paths. Include private reporting, support diagnostics and maintenance ownership. Track adoption through voluntary task trials and repeat use, without recording commands. Use findings to improve delivery order and quality while preserving the entire scope.

### What each handoff must contain

Report the commit and artifacts, changed behavior, K-IDs and journeys tested, versions and hardware, measured deltas, failures and skips, unresolved dependencies, cleanup, and the next runnable task. Preserve evidence links in the ledger. Reopen regressions. A polished demo, a passing unit suite or an elapsed calendar milestone cannot close a whole capability.
