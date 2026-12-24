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
