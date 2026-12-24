# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
import package


class SignedPackageTest(unittest.TestCase):
    def test_sign_verify_and_tamper(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            key = root / "test-only.pem"
            wasm = root / "fixture.wasm"
            output = root / "fixture.kwiext"
            subprocess.run(["openssl", "genpkey", "-algorithm", "ED25519", "-out", str(key)], check=True)
            wasm.write_bytes(package.MAGIC)
            expected = package.pack(wasm, key, "example.fixture", "Fixture", "1.0.0", output)
            record = package.load_manifest(output)
            self.assertEqual(package.verify(record, expected), expected)
            self.assertEqual(expected, hashlib.sha256(bytes.fromhex(record["publisherKey"])).hexdigest())
            for field, replacement in [("name", "Replacement"), ("id", "example.changed"),
                                       ("release", "2"), ("module", "AGFzbQEAAAAA"),
                                       ("signature", "0" * 128)]:
                with self.subTest(field=field), self.assertRaises((ValueError, subprocess.SubprocessError)):
                    package.verify({**record, field: replacement}, expected)
            with self.assertRaises(ValueError):
                package.verify(record, "0" * 64)
            action_file = root / "action.kwiext"
            self.assertEqual(package.pack(wasm, key, "example.actions", "Actions", "2", action_file,
                                          package.ACTION_CAPABILITY), expected)
            action = package.load_manifest(action_file)
            self.assertEqual(package.verify(action, expected), expected)
            self.assertEqual(action["capability"], package.ACTION_CAPABILITY)
            with self.assertRaises(subprocess.SubprocessError):
                package.verify({**action,"capability":package.CAPABILITY}, expected)
            workflow_file = root / "workflow.kwiext"
            self.assertEqual(package.pack(wasm, key, "example.workflow", "Workflows", "3",
                                          workflow_file, package.WORKFLOW_CAPABILITY), expected)
            workflow = package.load_manifest(workflow_file)
            self.assertEqual(package.verify(workflow, expected), expected)
            self.assertEqual(workflow["capability"], package.WORKFLOW_CAPABILITY)
            info = package.inspect_package(workflow_file)
            self.assertEqual(info["publisherTrust"], "unverified")
            self.assertEqual(info["packageSha256"], hashlib.sha256(workflow_file.read_bytes()).hexdigest())
            self.assertEqual(info["moduleSha256"], hashlib.sha256(wasm.read_bytes()).hexdigest())
            self.assertEqual(package.inspect_package(workflow_file, expected)["publisherTrust"], "fingerprint-matched")
            with self.assertRaises(ValueError):
                package.inspect_package(workflow_file, "0" * 64)

            with self.assertRaises(subprocess.SubprocessError):
                package.verify({**workflow, "capability": package.ACTION_CAPABILITY}, expected)
            pane_file = root / "pane.kwiext"
            self.assertEqual(package.pack(wasm, key, "example.pane", "Pane", "4", pane_file,
                                          package.PANE_CAPABILITY), expected)
            pane = package.load_manifest(pane_file)
            self.assertEqual(package.verify(pane, expected), expected)
            self.assertEqual(package.inspect_package(pane_file)["capability"], package.PANE_CAPABILITY)
            with self.assertRaises(subprocess.SubprocessError):
                package.verify({**pane, "capability": package.WORKFLOW_CAPABILITY}, expected)
            with self.assertRaises(FileExistsError):
                package.pack(wasm, key, "example.fixture", "Fixture", "1.0.0", output)
            output.write_text('{"version":1,"version":1}')
            with self.assertRaises(ValueError):
                package.load_manifest(output)
            wasm.write_bytes(b"invalid")
            with self.assertRaises(ValueError):
                package.pack(wasm, key, "example.fixture", "Fixture", "1.0.0", root / "bad.kwiext")


if __name__ == "__main__":
    unittest.main()
