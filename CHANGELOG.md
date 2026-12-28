# Changelog

## Unreleased

### Added

- Translate the interface into 18 more languages, including Persian, Hebrew, Hindi, Japanese, Korean, Polish and Thai, and fill the untranslated messages in the others. The new translations are machine-drafted.

## [0.3.81](https://github.com/snapetech-org/kwiNG/releases/tag/v0.3.81) - 2026-12-24

### Fixed

- Keep the hamburger menu available when the traditional menu is enabled and when a single tab is hidden.

### Added

- Add searchable actions and pane navigation, session details, reviewed command drafts and local snippets.
- Add named workspace previews, private panes, cross-pane recent-output search and one-shot activity/silence watches.
- Add one-time reviewed group input with explicit recipients and no implicit Enter.
- Add local connection bookmarks and optional OpenSSH, SFTP, Mosh, tmux, SSH tunnel/SOCKS and picocom console launch modes.
- Advertise XDG terminal launch arguments and expose a local D-Bus API to list and focus panes by session ID.

### Changed

- Use compact tabs that fit their titles and preserve the trailing program name when space is tight.

### Packaging

- Add native Debian and Ubuntu packaging for kwiNG and its Ghostty and Kirigami dependencies.
- Generate tagged GitHub release notes from the changelog and post verified releases to both Discord channels.

## [0.3.80](https://github.com/snapetech-org/kwiNG/releases/tag/v0.3.80) - 2026-12-23

### Added

- Add a left tab sidebar with horizontal labels and a configurable Screen-aware title format.
- Add a traditional menu bar that appears when Alt is tapped. Keep the application menu available as an alternative.
- Save and restore tab and pane layouts, launching fresh shells.
- Add Chocula as the default window theme and use a terminal palette that follows it.
- Add preset-based Toolbox, Distrobox, and Kapsule contexts and OSC 7501 program status badges.

### Packaging

- Publish the first preview with Arch packages, Fedora Rawhide RPMs, and direct Flatpak bundles.
- Publish amd64 packages for Debian forky and Ubuntu 26.10, alongside an x86_64 AppImage for glibc 2.43 or newer.
