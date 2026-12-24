# VS Code & VSCodium integration
Install the VSIX locally after reviewing the source: run `npm test`, then
`npm run package` using the approved vsce version on the build host. Choose
**Install from VSIX…** in the editor. The extension opens the selected *local*
project directory as a new kwiNG tab or standalone window from the command
palette and Explorer context menu. Configure `kwing.executable` in user settings
if not on PATH; on macOS select the bundle's Contents/MacOS executable.
No shell evaluation, no terminal contents or credentials sent, no workspace-
supplied executable override. Remote SSH/containers require their own reviewed
connection; no remote directory is automatically mapped to a local path.
For JetBrains IDEs, configure an External Tool with program the installed kwiNG
executable and arguments `--new-tab --workdir "$ProjectFileDir$"`. Kate and
other IDEs can use the same explicit CLI, with the chosen project directory.
