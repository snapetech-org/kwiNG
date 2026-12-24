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
