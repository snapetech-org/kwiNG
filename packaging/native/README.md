# Native desktop release qualification and local-agent handoff
The native desktop preset builds the actual Qt/Kirigami app with ConPTY on
Windows and POSIX PTYs on macOS, not a CLI surrogate. The standalone
`native-pty.yml` CI workflow independently tests native transport and the OS
credential provider. The native installer workflow requests private one-job
JIT runners on `main`. Workflow or native packaging changes build and qualify
unsigned installers; a main-branch dispatch can request signed output.

## SDK and runner preflight
Prepare native Qt 6.11+, KF6 6.29+, Kirigami Addons 1.11+,
Kirigami App Components 1.1+, Ghostty VT 1.1+, OpenSSL 3, CMake 3.28+,
Ninja and a C++23 compiler from audited/redistributable packages (e.g. an
organization-managed KDE Craft SDK). Use a consistent architecture and
compiler ABI, including Ghostty and all Qt/KDE dependencies; populate the
specified SDK prefix with their CMake files, libraries, QML modules and
runtime plugins. Make the approved SDK available to the private JIT guest and
set `KWI_NATIVE_SDK_PREFIX` in that guest's environment. Keep the Windows x64
route in the `packer-windows` group and the macOS ARM64 route in
`private-apple-builds`; do not register a persistent runner for this workflow.
The Windows runner needs an activated Visual Studio x64
developer environment, Inno Setup (`KWI_ISCC` absolute compiler path), ECM native icon tool (png2ico), SDK
SignTool (`KWI_SIGNTOOL` absolute path). macOS needs Xcode command line tools
and matching architecture SDK.
Use the [KDE Craft Windows setup guide](https://develop.kde.org/docs/getting-started/building/craft/craft-windows/)
and [Craft project](https://github.com/KDE/craft) as the dependency manager
where supported. Confirm actual Qt/KF/Kirigami versions against the project's
CMake minima rather than relying on an older binary cache. Install the
[official Ghostty VT release](https://lib.ghostty.org/vt/installing.html) in
the same prefix or specify its CMake package location; use an ABI-compatible
signed/checksummed Windows SDK release or build source against the selected
compiler, never copy a mismatched MSVC/GNU import library. macOS uses the
source-built library or compatible CMake package; record architecture and
resolved CMake versions. The macOS bundle identifier is
`io.github.snapetech-org.kwing` (Apple forbids underscores); the existing
Linux/QML ID remains unchanged. Native package metadata and the original
project icon are compiled into the respective application bundles.

Register approved runners under `kwing-native-sdk` (Windows X64 and macOS).
Do not expose these signing runners to untrusted PRs; workflow runs only on
main and only by manual dispatch.

Run the workflow unsigned first or locally:
```powershell
./packaging/native/windows.ps1 -Sdk C:/approved/sdk -Output C:/staging/kwing
```
```sh
bash packaging/native/macos.sh /approved/sdk /absolute/staging/kwing unsigned
```
Qt's generated deployment script gathers runtime QML/Qt libraries. On
Windows the import walker checks external dependencies and the installer
ships the staged tree. macOS audit rejects absolute non-system references.
Resolve missing KDE plugins/worker bundles or Mach-O rpaths in the SDK
before shipping. Record the SDK manifest and license notices in the final
artifact and validate on a clean machine **without** the SDK/PATH present.

## Create organization-managed signing inputs

The preferred **runner** credential source uses the existing organization's
enrolled macOS Developer ID signing keychain and a notarization profile already
stored locally under the authorized runner account. The script never exports,
unlocks, modifies or deletes these keychains. Set these local runner variables:

| Runner variable | Required value |
|---|---|
| KWI_MACOS_KEYCHAIN | Absolute path to existing signing keychain |
| KWI_MACOS_NOTARY_PROFILE | Existing notarytool keychain profile name |
| KWI_MACOS_NOTARY_KEYCHAIN | Optional absolute path to the separate notarization profile keychain; defaults to signing keychain |
| KWI_LOCAL_MACOS_SIGNING_IDENTITY | Exact enrolled Developer ID Application identity (fallback for the configured GitHub identity) |
| KWI_LOCAL_APPLE_TEAM_ID | Ten-character enrolled team ID (fallback for the configured GitHub team) |
| KWI_LOCAL_WINDOWS_SIGNING_THUMBPRINT | Thumbprint of existing approved Windows signer (fallback for configured GitHub secret) |

An authorized organization operator enrolls the real certificates and
provisions the notarytool profile (using the organization's approved Apple
authentication method). Do not send its password or private key to GitHub in
runner mode. The signed script preflights the exact identity, pins every final
artifact to the expected Apple team, requires explicit Accepted notarization
results, staples the app and DMG, and fails closed if anything is missing.
Run `KWI_MACOS_SIGNING_SOURCE=runner bash packaging/native/macos.sh /approved/sdk /absolute/staging/kwing signed`
or manually dispatch the native workflow with signed enabled and macos_credentials
set to runner (the default). The approved runner account must already have
permission to use the signing identity and notarytool profile.

For organizations with an explicit authorized export policy, select the
**secrets** credential source instead. Create the following organization
secret names in GitHub, granting access specifically to this private
repository. The values are not generated fake certificates:
the Windows private key must be issued by a trusted code-signing CA/provider;
the Apple certificate must come from the organization's Developer ID account.
Use the organization's approved credential store and never paste passwords
or private keys into chat, commits, or runner logs.

| Secret | Required real value |
|---|---|
| KWI_WINDOWS_SIGNING_THUMBPRINT | Thumbprint of trusted code-signing cert with an available hardware/cloud/private key in runner user's Personal store |
| KWI_MACOS_P12_BASE64 | Base64 Developer ID Application PKCS#12 export |
| KWI_MACOS_P12_PASSWORD | PKCS#12 export password |
| KWI_MACOS_SIGNING_IDENTITY | Developer ID Application: legal organization (TEAMID) |
| KWI_APPLE_ID | Authorized Apple developer account |
| KWI_APPLE_APP_PASSWORD | App-specific Apple password for notarization |
| KWI_APPLE_TEAM_ID | Developer team ID |

Using GitHub CLI from the authorized administrator's local machine:
`gh secret set KWI_WINDOWS_SIGNING_THUMBPRINT --org snapetech-org --repos kwiNG`
(and repeat for each secret above; prompt or pipe from protected secret store).
For macOS in the optional secrets mode, use an approved Developer ID
certificate export from the organization's keychain; the workflow imports
it into a disposable keychain and removes it on exit. The workflow does not
inject the export or Apple password into runner-mode jobs. For nonexportable Windows certificates install the approved provider
on the runner; the certificate thumbprint selects the provider key without a
password in the command line. Signed mode fails on missing secrets or invalid
signature/notarization. On main, dispatch **Native desktop installers and
signing** with signed enabled. Do not use an ad-hoc/self-signed certificate as
release trust. Scripts sign and verify the Windows executable, signed setup
and uninstaller; macOS signs nested code, notarizes/staples the app and DMG.
Artifacts are distinct from unsigned staging builds. They are not published
automatically.

## Release gate
- Install Windows setup as a standard user, start from Start menu, check
  uninstaller, tab/split/shell/ConPTY, keyboard/clipboard, SSH/SFTP, keychain,
  DPI 100–200%, UIA/NVDA; repeat on fresh Windows machine without SDK.
- Mount DMG, drag app to Applications, launch under Gatekeeper from an
  internet-quarantined download, check Apple notarization and stapled ticket;
  repeat on clean macOS without SDK. Test Intel and Apple Silicon separately
  if distributed for both. Test native shell/PTY, SSH/SFTP, Keychain,
  keyboard/IME, accessibility/VoiceOver and all graphical features.
- Confirm dependency/license inventory, signatures, hashes, update/uninstall
  paths, and record evidence per OS/architecture. Run the manual screen-reader
  and performance qualification in docs/native-qualification.md.

This handoff configures builds and installer automation; actual SDK runners,
credential enrollment, signed artifacts and clean-machine testing are
external acceptance gates, not claimed completed just by committing it.


### Organization-managed enrollment and physical lab handoff
The user selected organization-managed enrollment on the existing local agent.
Do not generate self-signed release certificates. An authorized administrator
must enroll/verify the trusted Windows CA/provider and the organization's
Apple Developer ID identity, configure the approved runner-local identity and keychain profile (or the seven
scoped organization secrets for authorized export mode), and attach the approved runners. Run a genuinely signed test
installer, then perform the clean-machine verification. Record artifact SHA
and use the executable physical-device record workflow in
docs/native-qualification.md. Only the local agent/organization can provide
these approvals, actual signing secrets and physical hardware.
