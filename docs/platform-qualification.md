# Native platform and advanced workflow qualification

This is an engineering ledger, not a release certification.

## Contents

- [Native transport and crypto](#native-transport-and-crypto)
- [Linux integrated tests](#linux-integrated-tests)
- [Required release-lab matrix](#required-release-lab-matrix)
  - [Native desktop dependency-prefix build](#native-desktop-dependency-prefix-build)
  - [Late December advanced workflow release gates](#late-december-advanced-workflow-release-gates)
  - [Phase-resolved terminal memory](#phase-resolved-terminal-memory)

## Native transport and crypto

Independent of Qt/KDE, build the actual OS transport and optional OpenSSL envelope:

```sh
cmake -S platform -B native-build -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
cmake --build native-build --config Release --parallel 2
ctest --test-dir native-build -C Release --output-on-failure
```

The workflow runs on Ubuntu, macOS and Windows. Windows uses ConPTY, a child job and separate input/output/cleanup threads; shutdown needs an actual console drain. macOS uses forkpty and the POSIX lifecycle. The shared Qt adapter feeds the existing terminal session; Linux defaults to the original KDE PTY. Portable PTY disables KPart external-master attachment by default. Native transport qualification does not prove a complete desktop package; KDE/Qt/Ghostty dependencies, native shell/environment behavior, process metadata, integrated SFTP provider, app launch/IPC and desktop packaging must all be exercised on native runners. No foreground-process information is guessed when unavailable.

OpenSSL 3 is optional for standalone transport, but encrypted team packages are unavailable without it. Linux DEB, RPM and Arch builds declare crypto dependencies. The crypto test covers authenticated round trip, randomized envelopes, wrong key, tampering and truncation.

## Linux integrated tests

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DBUILD_KPART=OFF
cmake --build build --parallel 4
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ctest --test-dir build --output-on-failure
dbus-run-session -- env KWI_RELAY_CLIENT_BINARY="$PWD/build/bin/sessionmodeltest" PYTHONDONTWRITEBYTECODE=1 python -m unittest discover -s services/team-sync -v
bash autotests/fixtures/remote-workflows.sh build
```

Run GUI tests under a real display as well. Qualification expects:
- terminal grid/escape protocol, malformed stream, history, graphics and selection; IME, input, links, clipboard and accessibility tree tests;
- mixed UTF-8/SGR feed performance with reported startup, throughput, chunk p95 and bounded recent history latency; record hardware and revision;
- GUI dialogs through real application actions, keyboard focus, readable labels and dismiss/review behavior;
- disposable SSH server/agent: local/SOCKS/reverse forwards, remote system query, SFTP review, text copy, nested uploads/downloads, collision rejection;
- session grant loopback, one-time authentication, view-only default, suggestion rejection, private-pane revocation;
- crypto and portable workflows: conflict revision and refusal, no auto-launch or secret export; real Qt HTTPS client trust, role, cross-team denial, ciphertext round trip and no-overwrite.

## Required release-lab matrix

| Area | Required evidence beyond CI |
| --- | --- |
| Windows | Windows 10 1809+ / Windows 11; native app builds, CMD, PowerShell, OpenSSH, WSL, high-DPI, terminal key input and native Credential Manager consent. MSIX/installer and signing. |
| macOS | arm64 and supported Intel macOS; interactive zsh/bash, launch from Finder and CLI, keychain dialogs/denial, native menu/key conventions, drag/drop, VoiceOver, notarized DMG. |
| Linux | KDE/Wayland, GNOME/Wayland, X11, sandboxed Flatpak and installed Secret Service; Orca and real IME. |
| Remote | Actual OpenSSH/KIO versions, provider rename behavior and concurrent modifications, disconnect/reconnect with server restart, remote POSIX path handling, unsupported provider messages. |
| Collaboration | Host/guest over verified SSH forward, viewer slow/disconnect, expiration and one-use grants, app close/privacy, concurrent shared-folder package changes. No public unencrypted relay. |
| Cloud and IDE | Installed providers, authenticated test accounts/contexts and actual permission denial, explicit CLI and website launch; tmux focus/attach with several active clients. |
| Performance | Cold-start and idle RSS/CPU, sustained output up to multi-hour sessions, interactive key-to-render latency, GPU/CPU renderer and image memory budgets on representative Windows/macOS/Linux hardware. |

The current benchmark is a regression/hang fence and records measured latency/throughput; it is not a hardware comparison or a claim of beating competitors. Manual screen-reader and native install tests remain release gates. Avoid calling any unrun test, pending CI job or platform fallback qualified.

### Native desktop dependency-prefix build

With a host-native Qt 6.11, KF 6.29, Kirigami addons/app components and Ghostty VT 1.1 SDK on `CMAKE_PREFIX_PATH`, configure/build/test with:

```sh
cmake --preset native-desktop
cmake --build --preset native-desktop
ctest --preset native-desktop
```

The preset keeps the existing GUI, session renderer and tools, selects the native PTY, and adds the renderer-backed subprocess round-trip test. Windows/macOS launch forwarding uses a user-scoped local IPC server guarded by a single-instance lock instead of desktop D-Bus (macOS checks the kernel peer UID). The separate activation test forwards exact argv and cwd, including spaces, quotes and an empty argument. Linux continues to use its existing D-Bus activation. The full desktop build still requires the SDK, a real native display and package/signing qualification; this preset does not install or provision dependencies.

### Late December advanced workflow release gates
- [Native installation and signing automation](../packaging/native/README.md)
  selects approved existing SDK runners, stages native installers, and has
  a fail-closed trusted signing/notarization path. Organization credentials
  and clean-machine runs must be provided by the local release operator.
- [Native accessibility and comparative qualification](native-qualification.md)
  includes a reproducible shared PTY workload, explicit instrumentation
  limits and a per-reader manual matrix. The comparative workflow runs actual
  Linux terminal applications under Xvfb; it is not a GPU benchmark.
- The native credential transport tests use the real Windows and macOS vault
  APIs, and the Linux fixture exercises actual Secret Service operations.
- SFTP resume verifies private partial bytes of both upload and download
  before resuming offset; final destination is not overwritten. The endpoint-keyed owner-only journal now restores unfinished queue items
  automatically on reconnect; an explicit start and current revision/path review
  remain required. A narrow crash interval before a stage identity is recorded
  may require manual inspection; final files are never overwritten.
- Continuous encrypted profile sync merges independent launch field groups in
  an approved shared folder, preserves local environment/credential data, and
  presents divergent changes for explicit selection. The application-owned account workflow now pulls and pushes immutable encrypted
  profile revisions through HTTPS, merges independent groups across profiles,
  offers reviewed device recovery and optionally remembers credentials through
  the native keychain. Each device requires its own grant.
- Graphical sharing sends bounded styled raster frames and accessible text to
  up to eight independently authenticated/revocable peers over reviewed SSH
  transport; no remote keyboard control.
- [Sandbox SDK](../integrations/extension-sdk/README.md) and
  [IDE bridge](../integrations/vscode/README.md) provide opt-in, capability-
  limited computations and local project launch; verify runtime availability,
  filesystem/env denial and fuel limits before certifying a platform.
- [Production relay handoff](../services/team-sync/deploy/README.md) covers
  systemd isolation, TLS proxy, health, SQLite backup/restore and monitoring.
  The public service is not installed until the local operator provisions it.

### Phase-resolved terminal memory

For a targeted, reproducible memory investigation, use the ordinary comparable
PTY writer benchmark with its optional phase sampler on the actual desktop:

```sh
python benchmarks/terminal-qualification.py --apps kwing kitty alacritty konsole xterm \
  --workloads plain unicode --profile-phases --repeats 5 --lines 100000 \
  --out evidence/phase-memory.json
```

This mode observes a controlled pre-output pause, the write interval, and a
settled interval starting 1.5 seconds after observing worker completion. It
reports sample counts and median/peak attributed process-tree RSS separately
for each phase. A fast write may produce no writing samples; those values are
null, not zero. A terminal whose launcher cannot be reliably attributed gets
no RSS claim. The settle period is not a renderer or GPU fence. Compare these
results only with runs using the same options, history limits, fonts, geometry,
display stack and machine.
