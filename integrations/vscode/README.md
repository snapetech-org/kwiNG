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
WSL, dev containers and non-POSIX login shells are never silently mapped to an SSH alias. The
native CLI accepts `kwing --new-tab --ssh-project my-alias --remote-workdir /srv/project`.
For JetBrains IDEs, configure an External Tool with program the installed kwiNG
executable and arguments `--new-tab --workdir "$ProjectFileDir$"`. Kate and
other IDEs can use the same explicit CLI, with the chosen project directory.

### Reviewed Windows WSL and Dev Containers

The native Windows editor can use **Open Reviewed WSL Workspace**. The bridge
validates the literal distribution and POSIX directory, reviews both and passes
them as separate argv fields to the native desktop application.

**Open Reviewed Dev Container Workspace** supports Docker contexts and Podman
connections. Choose the runtime, explicitly enter the local/remote context or
connection and the running container's 12–64-character hexadecimal ID. kwiNG
never guesses this identity from the editor's opaque authority. On Linux, the
Podman connection name `local` means explicitly non-remote Podman; on Windows
and macOS use an actual Podman machine connection. Review the target and
directory before launching. The installed runtime performs authentication,
container selection and the interactive shell; no editor credentials are
forwarded. No host shell interprets these fields.

These command builders are policy-tested on Linux; live WSL, Docker and
Podman desktop installations require their respective provider runtime tests.
