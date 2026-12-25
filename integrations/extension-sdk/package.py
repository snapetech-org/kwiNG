#!/usr/bin/env python3
"""Create and independently verify a signed kwiNG bounded WASI package."""
# SPDX-License-Identifier: MIT
import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile

MAX_MODULE = 2 * 1024 * 1024
MAX_PACKAGE = 3 * 1024 * 1024
SPKI = bytes.fromhex("302a300506032b6570032100")  # Ed25519 public key only
ABI = "wasi-preview1"
CAPABILITY = "explicit-context-draft"
ACTION_CAPABILITY = "explicit-context-actions-v2"
WORKFLOW_CAPABILITY = "explicit-context-actions-v3"
PANE_CAPABILITY = "explicit-context-actions-v4"
STATE_CAPABILITY = "explicit-context-actions-v5"
STORAGE_CAPABILITY = "explicit-context-actions-v6"
FIELDS = {"version", "id", "name", "release", "abi", "capability",
          "publisherKey", "module", "signature"}
MAGIC = b"\x00asm\x01\x00\x00\x00"


def check(condition, message):
    if not condition:
        raise ValueError(message)


def read_bounded(path, maximum):
    with Path(path).open("rb") as file:
        data = file.read(maximum + 1)
    check(len(data) <= maximum, "File exceeds the package limit.")
    return data


def transcript(record, module, public_key):
    fields = (record["id"], record["name"], record["release"], record["abi"], record["capability"])
    return b"KWING-EXTENSION-V1\0" + b"".join(field.encode("ascii") + b"\0" for field in fields) + public_key + hashlib.sha256(module).digest()


def validated_fields(record):
    check(type(record) is dict and set(record) == FIELDS and type(record["version"]) is int
          and record["version"] == 1, "Unsupported manifest.")
    check(all(isinstance(record[field], str) for field in FIELDS - {"version"}), "Invalid field type.")
    check(re.fullmatch(r"[a-z0-9][a-z0-9.-]{0,63}", record["id"]), "Invalid extension ID.")
    check(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 ._()&+-]{0,79}", record["name"]), "Invalid display name.")
    check(re.fullmatch(r"[0-9][A-Za-z0-9.+-]{0,47}", record["release"]), "Invalid release.")
    check(record["abi"] == ABI and record["capability"] in (CAPABILITY, ACTION_CAPABILITY, WORKFLOW_CAPABILITY, PANE_CAPABILITY, STATE_CAPABILITY, STORAGE_CAPABILITY), "Unsupported capability or ABI.")
    check(re.fullmatch(r"[0-9a-f]{64}", record["publisherKey"]), "Invalid publisher key.")
    check(re.fullmatch(r"[0-9a-f]{128}", record["signature"]), "Invalid signature.")
    check(len(record["module"]) <= ((MAX_MODULE + 2) // 3) * 4, "Module exceeds size limit.")
    module = base64.b64decode(record["module"], validate=True)
    check(module.startswith(MAGIC) and len(module) <= MAX_MODULE and base64.b64encode(module).decode() == record["module"],
          "Invalid raw WebAssembly v1 module.")
    return module, bytes.fromhex(record["publisherKey"]), bytes.fromhex(record["signature"])


def fingerprint(public_key):
    return hashlib.sha256(public_key).hexdigest()


def run_openssl(args):
    result = subprocess.run(["openssl", *args], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, timeout=30, check=True)
    return result.stdout


def decode_manifest(data):
    def unique_fields(pairs):
        record = {}
        for key, value in pairs:
            check(key not in record, "Duplicate manifest field.")
            record[key] = value
        return record
    return json.loads(data, object_pairs_hook=unique_fields)


def load_manifest(path):
    return decode_manifest(read_bounded(path, MAX_PACKAGE))


def verify(record, expected):
    module, public_key, signature = validated_fields(record)
    check(re.fullmatch(r"[0-9a-f]{64}", expected) and fingerprint(public_key) == expected,
          "Trusted fingerprint does not match.")
    with tempfile.TemporaryDirectory(prefix="kwing-extension-") as temp:
        root = Path(temp)
        (root / "key.der").write_bytes(SPKI + public_key)
        (root / "transcript").write_bytes(transcript(record, module, public_key))
        (root / "signature").write_bytes(signature)
        run_openssl(["pkeyutl", "-verify", "-rawin", "-pubin", "-keyform", "DER",
                     "-inkey", str(root / "key.der"), "-in", str(root / "transcript"),
                     "-sigfile", str(root / "signature")])
    return expected


def inspect_package(path, expected=None):
    # Hash and parse exactly the same bounded bytes. A valid signature
    # alone proves integrity, not a verified publisher identity.
    data = read_bounded(path, MAX_PACKAGE)
    record = decode_manifest(data)
    module, public_key, _ = validated_fields(record)
    publisher = fingerprint(public_key)
    verify(record, expected if expected is not None else publisher)
    return {
        **{key: record[key] for key in ("id", "name", "release", "abi", "capability")},
        "publisherFingerprint": publisher,
        "publisherTrust": "fingerprint-matched" if expected is not None else "unverified",
        "packageSha256": hashlib.sha256(data).hexdigest(),
        "moduleSha256": hashlib.sha256(module).hexdigest(),
        "moduleBytes": len(module),
        "signatureValid": True,
    }


def pack(module_path, private_key, ident, name, release, output, capability=CAPABILITY):
    module = read_bounded(module_path, MAX_MODULE)
    check(module.startswith(MAGIC), "Expected raw WebAssembly v1 input.")
    public_der = run_openssl(["pkey", "-in", str(private_key), "-pubout", "-outform", "DER"])
    check(public_der.startswith(SPKI) and len(public_der) == len(SPKI) + 32, "Only Ed25519 keys are supported.")
    public_key = public_der[len(SPKI):]
    record = {"version": 1, "id": ident, "name": name, "release": release, "abi": ABI,
              "capability": capability, "publisherKey": public_key.hex(),
              "module": base64.b64encode(module).decode("ascii"), "signature": "0" * 128}
    validated_fields(record)
    with tempfile.TemporaryDirectory(prefix="kwing-extension-") as temp:
        data = Path(temp) / "transcript"
        data.write_bytes(transcript(record, module, public_key))
        signature = run_openssl(["pkeyutl", "-sign", "-rawin", "-inkey", str(private_key), "-in", str(data)])
    check(len(signature) == 64, "Unexpected Ed25519 signature length.")
    record["signature"] = signature.hex()
    expected = fingerprint(public_key)
    verify(record, expected)
    data = json.dumps(record, sort_keys=True, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    check(len(data) <= MAX_PACKAGE and Path(output).suffix == ".kwiext", "Choose a new .kwiext file within the size limit.")
    with Path(output).open("xb") as target:
        target.write(data)
    return expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("pack")
    for argument in ("module", "private-key", "id", "name", "release", "output"):
        build.add_argument("--" + argument, required=True)
    build.add_argument("--capability", choices=(CAPABILITY, ACTION_CAPABILITY, WORKFLOW_CAPABILITY, PANE_CAPABILITY, STATE_CAPABILITY, STORAGE_CAPABILITY), default=CAPABILITY)
    check_package = commands.add_parser("verify")
    check_package.add_argument("--package", required=True)
    check_package.add_argument("--fingerprint", required=True, help="Previously trusted SHA-256 of raw Ed25519 public key")
    inspect = commands.add_parser("inspect", help="Read signature-checked metadata without executing the package")
    inspect.add_argument("--package", required=True)
    inspect.add_argument("--fingerprint", help="Optional previously trusted SHA-256 publisher fingerprint")
    args = parser.parse_args()
    try:
        if args.command == "pack":
            result = pack(args.module, args.private_key, args.id, args.name, args.release, args.output, args.capability)
        elif args.command == "verify":
            result = verify(load_manifest(args.package), args.fingerprint.strip().lower())
        else:
            result = json.dumps(inspect_package(args.package, args.fingerprint.strip().lower() if args.fingerprint is not None else None),
                                sort_keys=True, indent=2)
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        parser.exit(1, f"Package refused: {exc}\n")
    print(result)


if __name__ == "__main__":
    main()
