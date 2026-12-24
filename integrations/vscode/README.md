# VS Code & VSCodium integration
Install the VSIX locally after reviewing the source: run `npm test`, then
`npm run package` using the approved vsce version on the build host. Choose
**Install from VSIX…** in the editor. The extension opens the selected *local*
project directory as a new kwiNG tab or standalone window from the command
palette and Explorer context menu. Configure `kwing.executable` in user settings
if not on PATH; on macOS select the bundle's Contents/MacOS executable.
No shell evaluation, no terminal contents or credentials sent, no workspace-
supplied executable override. Use **kwiNG: Open Local Workspace Root** to open the containing workspace in a
multi-root editor. **kwiNG: Open Reviewed Remote SSH Workspace** supports a
literal Remote SSH alias and absolute POSIX workspace directory. It displays both
for explicit confirmation, asks the installed kwiNG/OpenSSH client to connect,
uses the locally configured authentication and host-key verification, and opens
an interactive shell only if the directory exists. Existing editor connections,
tokens and agent state are not copied. Embedded/encoded remote authorities,
WSL, dev containers and non-POSIX login shells are not silently mapped. The
native CLI accepts `kwing --new-tab --ssh-project my-alias --remote-workdir /srv/project`.
For JetBrains IDEs, configure an External Tool with program the installed kwiNG
executable and arguments `--new-tab --workdir "$ProjectFileDir$"`. Kate and
other IDEs can use the same explicit CLI, with the chosen project directory.
