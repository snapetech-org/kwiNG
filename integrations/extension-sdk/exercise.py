#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise a reviewed signed extension offline, without any host-action dispatch."""
import argparse
import json
import os
from pathlib import Path, PurePosixPath, PureWindowsPath
import re
import shutil
import subprocess
import tempfile
import threading
from urllib.parse import urlsplit
import package

MAX_REPLY = 32 * 1024
MAX_REQUEST = 64 * 1024
KINDS = {
    1: frozenset(),
    2: frozenset(("copy-text", "paste-draft", "open-https", "open-folder")),
}
KINDS[3] = KINDS[2] | {"save-snippet", "save-runbook", "save-watch"}
KINDS[4] = KINDS[3] | {"save-host", "save-composed-watch", "save-serial-profile",
                      "open-local-shell", "connect-ssh"}
KINDS[5] = KINDS[4] | {"save-state"}
KINDS[6] = KINDS[5] | {"save-storage"}
VERSIONS = {
    package.CAPABILITY: 1, package.ACTION_CAPABILITY: 2,
    package.WORKFLOW_CAPABILITY: 3, package.PANE_CAPABILITY: 4, package.STATE_CAPABILITY: 5,
    package.STORAGE_CAPABILITY: 6,
}
ID = re.compile(r"[a-z0-9][a-z0-9.-]{0,63}")
STORAGE_KEY = re.compile(r"[a-z0-9][a-z0-9._-]{0,63}")
SSH = re.compile(r"(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,63}@)?(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]*|[a-fA-F0-9:]+)")
PANE_KINDS = (KINDS[4] - {"copy-text", "open-https", "open-folder"})


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def utf16_units(value):
    if not isinstance(value, str):
        return None
    try:
        return len(value.encode("utf-16-le")) // 2
    except UnicodeEncodeError:
        return None


def safe_text(value, limit, *, line=False, nonempty=False):
    size = utf16_units(value)
    if size is None:
        return False
    if size > limit or (nonempty and not size):
        return False
    for ch in value:
        n = ord(ch)
        if ((n < 32 and ch not in "\n\t") or 127 <= n <= 159
                or n in (0x061c, 0x200e, 0x200f)
                or 0x202a <= n <= 0x202e or 0x2066 <= n <= 0x2069
                or (line and ch in "\n\t")):
            return False
    return True


def valid_storage_text(value, *, nonempty):
    units = utf16_units(value)
    return (units is not None and units <= 2048
            and safe_text(value, 2048, nonempty=nonempty)
            and len(value.encode("utf-8")) <= 4096)


def valid_storage(values):
    if type(values) is not dict or len(values) > 16:
        return False
    total = 0
    for key, value in values.items():
        if (not isinstance(key, str) or not STORAGE_KEY.fullmatch(key)
                or not valid_storage_text(value, nonempty=True)):
            return False
        total += len(key.encode("ascii")) + len(value.encode("utf-8"))
        if total > 16384:
            return False
    return True


def build_request(version, context="", grants=(), *, pane=False, metadata=None, state=None,
                  storage_values=None, review_state=False):
    check(type(version) is int and version in KINDS, "Unsupported protocol.")
    check(safe_text(context, 8192), "Invalid context.")
    grants = list(grants)
    check(all(isinstance(x, str) and x in KINDS[version] for x in grants)
          and len(set(grants)) == len(grants), "Invalid or repeated grant.")
    check(version >= 4 or (not pane and metadata is None), "Target metadata requires protocol 4 or later.")
    check(version >= 5 or (state is None and storage_values is None and not review_state), "State requires protocol 5.")
    check(version >= 6 or storage_values is None, "Key/value storage requires protocol 6.")
    check(not ({"save-state", "save-storage"} & set(grants) or state is not None or storage_values is not None)
          or review_state, "State access requires simulated review.")
    check(state is None or (safe_text(state, 4096) and len(state.encode("utf-8")) <= 8192), "Invalid state.")
    check(storage_values is None or valid_storage(storage_values), "Invalid key/value storage.")
    if version >= 4:
        check(pane or (not set(grants) & PANE_KINDS and metadata is None),
              "Pane-targeted proposals require a simulated reviewed pane.")
    request = {"version": version, "context": context}
    if version >= 3:
        request["grants"] = sorted(grants)
    if version >= 4:
        target = {"scope": "reviewed-pane" if pane else "none"}
        if metadata is not None:
            check(type(metadata) is dict and set(metadata) == {"columns", "rows", "alternateScreen", "sshMetadataAvailable"}
                  and all(type(metadata[k]) is int and 0 <= metadata[k] <= 65535 for k in ("columns", "rows"))
                  and all(type(metadata[k]) is bool for k in ("alternateScreen", "sshMetadataAvailable")),
                  "Invalid simulated metadata.")
            target["metadata"] = metadata
        request["target"] = target
    if version >= 6 and (state is not None or storage_values is not None):
        request["storage"] = {"text": state if state is not None else "",
                               "values": storage_values if storage_values is not None else {}}
    elif state is not None:
        request["storage"] = {"text": state}
    raw = json.dumps(request, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    check(len(raw) <= MAX_REQUEST, "Request exceeds transport limit.")
    return raw


def literal_destination(value):
    return len(value) <= 255 and SSH.fullmatch(value) and ":::" not in value


def validate_result(raw, version, grants=()):
    """Strict wire-shape and grant check. The desktop remains the policy authority."""
    check(type(version) is int and version in KINDS, "Unsupported protocol.")
    check(0 < len(raw) <= MAX_REPLY, "Output exceeds the protocol limit or is empty.")
    # Strict UTF-8 and no duplicate JSON keys; package codec is shared.
    doc = package.decode_manifest(raw.decode("utf-8"))
    check(type(doc) is dict and type(doc.get("version")) is int and doc["version"] == version,
          "Incorrect result version.")
    check(safe_text(doc.get("message", ""), 8192), "Invalid message.")
    if version == 1:
        check(set(doc) <= {"version", "message", "draft"}
              and safe_text(doc.get("draft", ""), 4096, line=True)
              and (doc.get("message") or doc.get("draft")), "Invalid draft response.")
        return {"result": doc, "allowedActions": [], "withheldActions": []}
    check(set(doc) <= {"version", "message", "facts", "actions"}, "Unexpected result field.")
    facts, actions = doc.get("facts", []), doc.get("actions", [])
    check(type(facts) is list and len(facts) <= 24 and type(actions) is list and len(actions) <= 8,
          "Too many facts or actions, or invalid array.")
    check(doc.get("message") or facts or actions, "Empty result.")
    for fact in facts:
        check(type(fact) is dict and set(fact) == {"label", "value"}
              and safe_text(fact["label"], 100, line=True, nonempty=True)
              and safe_text(fact["value"], 2048), "Invalid fact.")
    seen = set()
    state_proposed = False
    storage_keys = set()
    for action in actions:
        check(type(action) is dict and set(action) == {"id", "kind", "label", "value"}
              and all(isinstance(v, str) for v in action.values()), "Invalid action shape.")
        ident, kind, label, value = (action[k] for k in ("id", "kind", "label", "value"))
        check(ID.fullmatch(ident) and ident not in seen and kind in KINDS[version]
              and safe_text(label, 100, line=True, nonempty=True)
              and safe_text(value, 8192, nonempty=kind != "save-storage"), "Invalid action fields.")
        seen.add(ident)
        if kind.startswith("save-"):
            check(label.strip() == label, "Saved name cannot have leading/trailing whitespace.")
        if kind == "paste-draft":
            check(safe_text(value, 4096, line=True, nonempty=True), "Invalid draft.")
        elif kind == "open-https":
            url = urlsplit(value)
            check(safe_text(value, 2048, line=True, nonempty=True)
                  and url.scheme == "https" and bool(url.hostname) and url.username is None,
                  "Invalid HTTPS address.")
        elif kind in ("open-folder", "open-local-shell"):
            check(safe_text(value, 4096, line=True, nonempty=True)
                  and (PurePosixPath(value).is_absolute() or PureWindowsPath(value).is_absolute()), "Expected an absolute directory.")
        elif kind in ("save-host", "connect-ssh"):
            check(literal_destination(value), "Invalid SSH destination.")
        elif kind == "save-watch":
            check(safe_text(value, 256, line=True, nonempty=True) and len(value.encode("utf-8")) <= 256,
                  "Invalid watch phrase.")
        elif kind == "save-state":
            check(not state_proposed and safe_text(value, 4096, nonempty=True)
                  and len(value.encode("utf-8")) <= 8192, "Invalid or repeated state proposal.")
            state_proposed = True
        elif kind == "save-storage":
            check(STORAGE_KEY.fullmatch(label) and label not in storage_keys
                  and valid_storage_text(value, nonempty=False),
                  "Invalid or repeated storage key proposal.")
            storage_keys.add(label)
        elif kind == "save-snippet":
            check(bool(value.strip()), "Empty snippet.")
        elif kind == "save-composed-watch":
            watch = package.decode_manifest(value)
            check(type(watch) is dict and set(watch) == {"terms", "mode", "repeat"}
                  and type(watch["terms"]) is list and 2 <= len(watch["terms"]) <= 4
                  and all(safe_text(term, 256, line=True, nonempty=True) and len(term.encode("utf-8")) <= 256 for term in watch["terms"])
                  and len(set(watch["terms"])) == len(watch["terms"])
                  and watch["mode"] in ("any", "all", "ordered") and type(watch["repeat"]) is bool,
                  "Invalid composed watch.")
        elif kind == "save-serial-profile":
            profile = package.decode_manifest(value)
            check(type(profile) is dict and set(profile) == {"baud", "dataBits", "stopBits", "parity", "flow"}
                  and all(type(profile[k]) is int for k in ("baud", "dataBits", "stopBits"))
                  and 50 <= profile["baud"] <= 4000000 and 5 <= profile["dataBits"] <= 8
                  and profile["stopBits"] in (1, 2) and profile["parity"] in ("n", "e", "o")
                  and profile["flow"] in ("n", "x", "h"), "Invalid serial profile.")
        elif kind == "save-runbook":
            recipe = package.decode_manifest(value)
            check(type(recipe) is dict and set(recipe) == {"steps"} and type(recipe["steps"]) is list
                  and 1 <= len(recipe["steps"]) <= 16, "Invalid runbook structure.")
            # The desktop checks its complete dependency/rollback/input schema.
    check(all(isinstance(x, str) and x in KINDS[version] for x in grants), "Unknown grant.")
    return {"result": doc,
            "allowedActions": [a["id"] for a in actions if a["kind"] in grants],
            "withheldActions": [a["id"] for a in actions if a["kind"] not in grants]}


def bounded_runtime(module, request, runtime):
    executable = shutil.which(runtime)
    check(executable is not None, "Wasmtime executable unavailable.")
    executable = os.path.abspath(executable)
    with tempfile.TemporaryDirectory(prefix="kwing-sdk-run-") as tmp:
        target = Path(tmp) / "extension.wasm"
        target.write_bytes(module)
        env = {"HOME": tmp, "XDG_CACHE_HOME": tmp}
        if os.name == "nt" and "SystemRoot" in os.environ:
            env["SystemRoot"] = os.environ["SystemRoot"]
        args = [executable, "run", "-C", "cache=n", "-W", "fuel=20000000",
                "-W", "max-memory-size=33554432", "-W", "max-instances=1",
                "-W", "max-memories=1", "-W", "max-tables=2", "-W", "max-table-elements=4096",
                "-S", "inherit-network=n", "-S", "inherit-env=n", str(target)]
        with subprocess.Popen(args, cwd=tmp, env=env, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL) as child:
            output = bytearray()
            failed = []
            def feed():
                try:
                    child.stdin.write(request)
                    child.stdin.close()
                except (BrokenPipeError, OSError):
                    pass
            def read():
                try:
                    while True:
                        chunk = child.stdout.read(min(4096, MAX_REPLY + 1 - len(output)))
                        if not chunk:
                            return
                        output.extend(chunk)
                        if len(output) > MAX_REPLY:
                            failed.append("Module exceeded output limit.")
                            child.kill()
                            return
                except OSError:
                    failed.append("Failed to read guest output.")
            writer = threading.Thread(target=feed, daemon=True)
            reader = threading.Thread(target=read, daemon=True)
            writer.start()
            reader.start()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
                failed.append("Module exceeded the five-second deadline.")
            writer.join(timeout=1)
            reader.join(timeout=1)
            check(not reader.is_alive() and not writer.is_alive(), "Guest I/O did not finish.")
            child.stdout.close()
            check(not failed and child.returncode == 0, failed[0] if failed else "Guest trapped or exited unsuccessfully.")
            return bytes(output)


def exercise(path, fingerprint, context="", grants=(), *, pane=False, metadata=None, state=None,
             storage_values=None, review_state=False, runtime="wasmtime"):
    grants = tuple(grants)
    record = package.load_manifest(path)
    package.verify(record, fingerprint)
    module, _, _ = package.validated_fields(record)
    version = VERSIONS[record["capability"]]
    request = build_request(version, context, grants, pane=pane, metadata=metadata, state=state,
                            storage_values=storage_values, review_state=review_state)
    result = validate_result(bounded_runtime(module, request, runtime), version, grants)
    return {"protocol": version, "simulationOnly": True,
            "publisherFingerprint": fingerprint, **result}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", required=True)
    parser.add_argument("--fingerprint", required=True)
    parser.add_argument("--context-file", help="Optional reviewed UTF-8 context file (not uploaded)")
    parser.add_argument("--grant", action="append", default=[], choices=sorted(KINDS[6]))
    parser.add_argument("--pane", action="store_true", help="Simulate a reviewed non-private pane; does not access the desktop")
    parser.add_argument("--metadata-file", help="Optional synthetic v4 metadata JSON; requires --pane")
    parser.add_argument("--review-state", action="store_true", help="Simulate explicit review of installed state (required for state grants or input)")
    parser.add_argument("--state-file", help="Optional synthetic v5/v6 UTF-8 text state to include; requires --review-state")
    parser.add_argument("--storage-file", help="Optional synthetic v6 JSON key/value object to include; requires --review-state")
    parser.add_argument("--runtime", default="wasmtime", help="Trusted Wasmtime executable")
    args = parser.parse_args()
    try:
        context = package.read_bounded(args.context_file, MAX_REQUEST).decode("utf-8") if args.context_file else ""
        metadata = package.decode_manifest(package.read_bounded(args.metadata_file, 4096).decode("utf-8")) if args.metadata_file else None
        state = package.read_bounded(args.state_file, 8192).decode("utf-8") if args.state_file else None
        storage_values = package.decode_manifest(package.read_bounded(args.storage_file, MAX_REQUEST).decode("utf-8")) if args.storage_file else None
        result = exercise(args.package, args.fingerprint, context, args.grant,
                          pane=args.pane, metadata=metadata, state=state, storage_values=storage_values,
                          review_state=args.review_state, runtime=args.runtime)
    except (ValueError, OSError, RecursionError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Extension refused: {error}\n")
    print(json.dumps(result, ensure_ascii=True, indent=2))


if __name__ == "__main__":
    main()
