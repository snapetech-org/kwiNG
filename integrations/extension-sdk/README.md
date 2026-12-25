# kwiNG WASI action SDK v1
Build a standard WASI Preview 1 WebAssembly command (Rust, C, Zig, etc.). It
receives one UTF-8 JSON object on stdin through EOF, e.g.
`{"version":1,"context":"user-entered text"}`. Return a single JSON object
on stdout, e.g. `{"version":1,"message":"Reviewed advice","draft":"git status"}`.
Message is optional plain text (8,192 characters); draft is optional single-line
plain text (4,096 characters). At least one must be nonempty. Other interfaces
are intentionally unavailable: no auto-execution, clipboard read, files,
network, inherited environment, credentials, terminal screen/input or background
jobs. The host always requires review of the module SHA-256 and explicit
invocation, and drafts require a separate copy action. Do not enter secrets.

Install a security-supported Wasmtime CLI on PATH. The host runs the reviewed
bytes in a private temporary directory with no WASI preopens, network or env
inheritance, 32 MiB linear-memory limit, fuel, bounded output and five-second
host deadline. Native runtime security updates are a requirement. Invalid
modules, traps, malformed results and timeouts fail closed.

Compile the provided example:
```sh
rustup target add wasm32-wasip1
rustc --target wasm32-wasip1 -O example.rs -o example.wasm
```
Open Projects, Consoles & Extensions → Sandbox, review example.wasm, enter
optional context, consent, run. It returns a message and a harmless draft.
For raw WAT smoke test: `wat2wasm fixture.wat -o fixture.wasm`.
The earlier declarative extension API remains supported separately.

## Signed distribution

Use an organization-approved Ed25519 extension-publisher key. This is separate
from operating-system installer signing. Keep the key out of source control.
The packaging tool uses OpenSSL 3 and emits a single self-contained file:
```sh
python3 package.py pack --module example.wasm --private-key /secure/publisher.pem \
  --id org.example.action --name "Example action" --release 1.0.0 --output example.kwiext
python3 package.py verify --package example.kwiext --fingerprint APPROVED_FINGERPRINT
```
Distribute the generated publisher fingerprint (SHA-256 of the 32-byte raw
Ed25519 public key) via a **separate trusted channel**, not just the package
download. In kwiNG, review the signed package, match that fingerprint, and
explicitly authorize the bounded run. A self-contained signature without
an out-of-band identity check never authorizes execution. Package metadata,
capability/ABI, public key and exact module digest are covered by the signature.
Raw unsigned modules remain supported for development and are labelled as such.
No automatic publisher trust, updates, network fetches, or command execution.

## Signed action packages (protocol v2)

Select the signed capability `--capability explicit-context-actions-v2` when
packing an extension. Stdin is now `{"version":2,"context":"reviewed text"}`.
The optional **Preview recent output** button copies a bounded, complete
normal-screen excerpt into an editable review field, never directly to the
extension. Private panes are excluded. Every invocation is independent.

The result is a single strict JSON object. For example:

```json
{
  "version": 2,
  "message": "Review complete",
  "facts": [{"label": "Result", "value": "Passed"}],
  "actions": [
    {"id": "report", "kind": "copy-text", "label": "Copy report", "value": "Passed"},
    {"id": "draft", "kind": "paste-draft", "label": "Paste command draft", "value": "git status"},
    {"id": "docs", "kind": "open-https", "label": "Read documentation", "value": "https://example.org/docs"}
  ]
}
```

All fields except version are optional; at least one message, fact or action is
required. Facts are limited to 24, actions to eight, with unique conservative IDs.
Kinds are copy-text, paste-draft (single line, no Enter, pinned non-private pane),
open-https (no URL credentials) and open-folder (existing canonical directory).
Before a v2 run, select allowed proposal types. No types selected means
information only; ungranted proposals are filtered and counted, not applied.
Grants are ephemeral and do not give WASM direct access to host APIs.
Every action has a separate exact-value review, tied to the run's unique revision;
accepted proposals cannot be replayed. No host action is executed by the module.
No guest network, shell, credential, filesystem or automatic terminal context API.
Raw modules and signed v1 packages cannot request v2 capabilities.

`wat2wasm actions.wat -o actions.wasm` builds the runnable v2 fixture. Package it
with the new capability and an independently trusted publisher fingerprint.

The Sandbox tab supports explicitly installing reviewed signed revisions, loading
them across restarts, reviewed same-publisher updates, and removal. The local
registry is bounded, atomic, signature/digest-checked at every load, and has no
automatic execution or update/download path. Damaged entries can be explicitly
removed without granting them trust.

### Installed revision lifecycle

The local registry keeps the current signed package and at most one previous
same-publisher signed package. The earlier single-revision record remains
readable. Installing a distinct reviewed revision atomically replaces the
record, retains its previous verified bytes, and preserves disabled state.
The UI shows current and candidate digests, changed proposal capability,
and the exact previous digest before rollback. Rollback swaps the two
verified revisions and does not execute them or re-enable a disabled entry.

Disable/re-enable, install/update, rollback and removal change the registry
authorization generation. A previously reviewed window cannot start another
run or accept a stale result/action after that change. Results returned after
revocation are discarded. A newly reviewed file of a disabled installed ID
cannot bypass that disable. Removal deletes both retained revisions; an
explicit fresh file review is necessary to install again. Raw unsigned
development modules are not installed or publisher-revocable. A disabled
extension is not a global OS execution ban: this policy concerns the kwiNG
extension runner. Context and grants are per invocation, not persisted.

## Workflow proposals (protocol v3)

Use `--capability explicit-context-actions-v3` for signed workflow extensions.
The request adds the sorted per-run proposal grants, for example
`{"version":3,"context":"reviewed text","grants":["save-runbook","save-watch"]}`.
Return version 3 with the same message/facts/actions structure and v2 kinds.
Three additional create-only proposals are supported:

- `save-snippet`: label is the exact saved name, value is the snippet text.
- `save-runbook`: label is the exact saved name, value is a JSON **string**
  containing a single object with a `steps` array, using the existing validated
  runbook recipe schema (including dependencies, inputs and recovery).
- `save-watch`: label is the exact saved name, value is a single literal
  output phrase. The saved watch is initially unarmed and non-repeating.

Each proposal requires its own grant and exact-value review. The host checks
the pinned current non-private pane and creates the definition atomically only
if the name does not already exist. A guest cannot replace a saved definition,
run a recipe, arm a watch, or paste/run a snippet by importing it. Users can
review and operate the new items from the existing workflow interfaces.
All previous runtime restrictions still apply and no grants are persisted.
`actions-v3.wat` is a runnable signed-protocol fixture.

### Discover and inspect packages

Choose **Browse local extension catalog…** in Sandbox to discover signed
packages in a user-selected local folder. The asynchronous non-recursive scan
examines at most 512 entries, 64 package candidates and 24 MiB of package data.
Symlinks, malformed files and invalid signatures are rejected. The list
shows signature-checked metadata and exact digests, not trusted identities.
Review a discovered package before verifying its fingerprint and installing
or running it. If bytes changed since discovery, the host refuses the stale
review. No code executes, no system-wide paths are scanned, and no network
catalog, automatic installation or publisher trust is implied.

CLI authors can perform the same signature-checked metadata inspection:
```sh
python3 package.py inspect --package example.kwiext
python3 package.py inspect --package example.kwiext --fingerprint APPROVED_FINGERPRINT
```
The output distinguishes an unverified publisher from a supplied matching
fingerprint, and includes the exact package and module SHA-256 digests.

## Pane-scoped actions and reviewed metadata (protocol v4)

Sign with `--capability explicit-context-actions-v4`. All v1–v3 packages
continue to use their respective protocols. V4 uses the v3 result shape
with version 4 and adds a request target:

```json
{"version":4,"context":"reviewed text","grants":["save-host"],"target":{"scope":"reviewed-pane","metadata":{"columns":80,"rows":24,"alternateScreen":false,"sshMetadataAvailable":false}}}
```

Metadata is optional, explicitly previewed, and checked again at invocation.
It contains only grid dimensions and two booleans, never output, identifiers,
addresses, paths, passwords or credentials. Choose information-only grants
without a pane to receive `"target":{"scope":"none"}`. Pane-targeted grants
require a current non-private pane; their results are tied to that exact
in-app model and pane even when the user changes tabs. A closed or private
target, stale result, revoked package or missing grant causes refusal.

Additional proposal kinds:

| Kind | Exact value | Host action after separate approval |
| --- | --- | --- |
| `save-host` | One literal SSH destination, e.g. `user@example.invalid` | Save a new connection bookmark without connecting |
| `save-composed-watch` | JSON string containing `{"terms":["READY","DONE"],"mode":"ordered","repeat":false}` | Create an unarmed watch; 2–4 distinct phrases, any/all/ordered |
| `save-serial-profile` | JSON string containing `{"baud":115200,"dataBits":8,"stopBits":1,"parity":"n","flow":"n"}` | Create framing profile; no device access |
| `open-local-shell` | Existing absolute canonical local directory | Open a terminal with the configured profile, no extension-supplied command |
| `connect-ssh` | One literal SSH destination | Open a new ordinary SSH session with local configuration and normal host-key verification |

Saved names use the proposal label and are create-only. No arbitrary shell
arguments or host commands, raw device access, credentials, network sockets,
filesystem preopens, or persistent grants are available to the guest.
The new session actions are deliberately not an execute-command API.
`actions-v4.wat` is a signed live fixture that checks the actual v4 request
metadata and emits all five new proposal types.

## Offline extension exercise tool

Run a signed package in the same restricted Wasmtime CLI configuration as
the desktop without applying any host actions or reading any live terminal.
The developer supplies the trusted fingerprint, optional reviewed context,
explicit proposal grants and (for v4) synthetic pane metadata.

```sh
printf '%s' '{"columns":80,"rows":24,"alternateScreen":false,"sshMetadataAvailable":false}' > metadata.json
python3 exercise.py --package example.kwiext --fingerprint APPROVED_FINGERPRINT \
  --pane --metadata-file metadata.json --grant save-host
```

The result identifies granted/withheld proposal IDs and returns the validated
wire response. The tool enforces an output cap and deadline, checks the signed
capability, and never calls desktop APIs, opens URLs, starts sessions, accesses
credentials, or saves workflows. It is a developer-side protocol and
structural policy check; the desktop's native validation remains authoritative
for runbook graph semantics, platform paths, and actual destination/revision
checks. The tool does not need a running kwiNG instance. Unit tests and actual
Wasmtime fixture tests are included in `test_package.py` (live tests require
Wasmtime and WABT).

The desktop rejects duplicate JSON object names including escape-equivalent
names, in package manifests, registry records, returned result objects and
nested workflow values. This avoids differing interpretations between an
author's tools and the actual installed extension. The native parser also
bounds object nesting and key counts.

### Protocol 5 — installed extension state

Sign with `--capability explicit-context-actions-v5`. It inherits v4's
request/target format, with an optional `"storage":{"text":"..."}` field.
The field is absent (not an empty string) unless the user explicitly previews
and includes local state. A guest can propose one `save-state` action with a
nonempty text value (maximum 4096 UTF-16 code units and 8192 UTF-8 bytes).
This independent grant is available only for the exact installed and
publisher-verified revision. A proposal does not write anything until separately
approved. Concurrent edits, authorization changes, or stale state reviews
are refused instead of silently overwritten. State is non-secret, stays on
the device in the owner-only installation record, survives same-publisher
updates/rollback, and can be explicitly cleared by the user or removed with
the extension. Guests have no filesystem, shell, vault, or synchronization
capability. Keep credentials and tokens out of state.

Offline exercise example (simulated input, never a real state write):

```sh
python3 exercise.py --package fixture.kwiext --fingerprint "$FINGERPRINT" \
  --review-state --state-file reviewed-state.txt --grant save-state
```

Omit `--state-file` to simulate a write-only grant, or omit `--grant save-state`
to simulate read-only state access. Neither mode dispatches or persists actions.

### Protocol 6 — isolated package key/value storage

Sign with `--capability explicit-context-actions-v6`. Protocol 6 retains the
v5 text field and adds an optional `values` object inside the reviewed
`storage` request:

```json
{"version":6,"context":"reviewed text","grants":["save-storage"],"target":{"scope":"none"},"storage":{"text":"legacy text state","values":{"theme":"dark","last-view":"summary"}}}
```

The entire storage field is absent unless the user explicitly reviews and
includes it. Text state remains bounded to 4,096 UTF-16 units and 8,192 UTF-8
bytes. The key/value map holds at most 16 nonempty text values; keys are 1–64
ASCII lowercase letters, digits, dots, underscores or hyphens, and values are
at most 2,048 UTF-16 units and 4,096 UTF-8 bytes each, with a 16 KiB combined
key/value UTF-8 limit. Keys and values stay in kwiNG's owner-only local install
record, scoped to the exact installed package ID and publisher. Same-publisher
updates and rollback preserve them. There is no guest file access, host path,
network, synchronization, credential API or automatic run.

The independent `save-storage` grant permits proposals with the key in `label`
and the replacement value in `value`. An empty value requests removal of that
key. Each proposal is reviewed separately, and a stale storage revision or
authorization change refuses the operation. A full-map review is required
before a run can read storage or receive the write grant; leave the read
checkbox off for write-only runs. The legacy `save-state` grant remains
available for v5 text state. Clearing reviewed storage removes both the legacy
text value and all key/value entries; uninstalling removes the package record.
Never put passwords, tokens or other secrets in extension storage.

For an offline exercise, `--storage-file` takes a JSON object of key/value
strings and `--review-state` simulates the user's explicit preview:

```sh
python3 exercise.py --package example-v6.kwiext --fingerprint APPROVED_FINGERPRINT \
  --review-state --storage-file reviewed-values.json --grant save-storage
```

Omit both `--state-file` and `--storage-file` to simulate a write-only grant.
The exercise tool never persists a proposal or reads the desktop's registry.
