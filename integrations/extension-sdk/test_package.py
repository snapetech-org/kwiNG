# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
import package
import exercise
import shutil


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
            state_file = root / "state.kwiext"
            self.assertEqual(package.pack(wasm, key, "example.state", "State", "5", state_file,
                                          package.STATE_CAPABILITY), expected)
            state = package.load_manifest(state_file)
            self.assertEqual(package.verify(state, expected), expected)
            self.assertEqual(package.inspect_package(state_file)["capability"], package.STATE_CAPABILITY)
            with self.assertRaises(subprocess.SubprocessError):
                package.verify({**state, "capability": package.PANE_CAPABILITY}, expected)
            with self.assertRaises(FileExistsError):
                package.pack(wasm, key, "example.fixture", "Fixture", "1.0.0", output)
            output.write_text('{"version":1,"version":1}')
            with self.assertRaises(ValueError):
                package.load_manifest(output)
            wasm.write_bytes(b"invalid")
            with self.assertRaises(ValueError):
                package.pack(wasm, key, "example.fixture", "Fixture", "1.0.0", root / "bad.kwiext")


class ExerciseTest(unittest.TestCase):
    def test_request_and_grants(self):
        meta = {"columns":80,"rows":24,"alternateScreen":False,"sshMetadataAvailable":False}
        request = json.loads(exercise.build_request(4,"reviewed",["save-host","copy-text"],pane=True,metadata=meta))
        self.assertEqual(request["grants"],["copy-text","save-host"])
        self.assertEqual(request["target"],{"scope":"reviewed-pane","metadata":meta})
        self.assertEqual(json.loads(exercise.build_request(4))["target"], {"scope":"none"})
        for kwargs in ({"grants":["save-host"]},{"grants":["copy-text","copy-text"]},
                       {"pane":True,"metadata":{**meta,"host":"secret"}},{"context":"bad\x1b"}):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValueError):
                exercise.build_request(4,**kwargs)
        result = b'{"version":4,"actions":[{"id":"h","kind":"save-host","label":"Host","value":"example.invalid"},{"id":"s","kind":"connect-ssh","label":"SSH","value":"example.invalid"}]}'
        parsed = exercise.validate_result(result,4,["save-host"])
        self.assertEqual(parsed["allowedActions"],["h"])
        self.assertEqual(parsed["withheldActions"],["s"])
        for invalid in (result.replace(b"example.invalid",b"-oProxyCommand=bad",1),
                        result.replace(b'"id":"s"',b'"id":"h"'),
                        b'{"version":4,"version":4,"message":"duplicate"}',
                        b'{"version":4,"message":12}',
                        b'{"version":4,"message":"bad\\u001b"}',
                        b' ' * (exercise.MAX_REPLY+1)):
            with self.subTest(invalid=invalid[:70]), self.assertRaises(ValueError):
                exercise.validate_result(invalid,4,["save-host"])

    def test_explicit_state_review(self):
        self.assertNotIn("storage", json.loads(exercise.build_request(5)))
        self.assertNotIn("storage", json.loads(exercise.build_request(5, grants=["save-state"], review_state=True)))
        self.assertEqual(json.loads(exercise.build_request(5, state="", review_state=True))["storage"], {"text": ""})
        self.assertEqual(json.loads(exercise.build_request(5, state="local", review_state=True))["storage"], {"text": "local"})
        for version, kwargs in ((4, {"state":"old","review_state":True}),
                                (5, {"state":"not reviewed"}), (5, {"grants":["save-state"]}),
                                (5, {"state":"x"*4097,"review_state":True}),
                                (5, {"state":"€"*2731,"review_state":True})):
            with self.subTest(version=version,kwargs=kwargs), self.assertRaises(ValueError):
                exercise.build_request(version, **kwargs)
        action = {"id":"state","kind":"save-state","label":"Local state","value":"updated state"}
        result = json.dumps({"version":5,"actions":[action]}).encode()
        self.assertEqual(exercise.validate_result(result,5,[])["withheldActions"],["state"])
        self.assertEqual(exercise.validate_result(result,5,["save-state"])["allowedActions"],["state"])
        for actions in ([{**action,"value":"€"*2731}],[action,{**action,"id":"second"}]):
            with self.assertRaises(ValueError):
                exercise.validate_result(json.dumps({"version":5,"actions":actions},ensure_ascii=False).encode(),5)

    @unittest.skipUnless(shutil.which("wasmtime") and shutil.which("wat2wasm"), "Requires actual WASI runtime")
    def test_real_signed_module_and_limits(self):
        root = Path(__file__).resolve().parent
        with tempfile.TemporaryDirectory() as storage:
            tmp=Path(storage)
            key=tmp/"fixture.pem"
            subprocess.run(["openssl","genpkey","-algorithm","ED25519","-out",str(key)],check=True)
            def signed(name, capability):
                module=tmp/(name+".wasm")
                output=tmp/(name+".kwiext")
                subprocess.run(["wat2wasm",str(root/(name+".wat")),"-o",str(module)],check=True)
                fingerprint=package.pack(module,key,"test."+name,"SDK fixture","1",output,capability)
                return output,fingerprint
            path,fingerprint=signed("actions-v4",package.PANE_CAPABILITY)
            meta={"columns":80,"rows":24,"alternateScreen":False,"sshMetadataAvailable":False}
            result=exercise.exercise(path,fingerprint,"reviewed",["save-host"],pane=True,metadata=meta)
            self.assertTrue(result["simulationOnly"])
            self.assertEqual(result["allowedActions"],["host"])
            self.assertEqual(len(result["withheldActions"]),4)
            with self.assertRaises(ValueError):
                exercise.exercise(path,"0"*64,"reviewed",["save-host"],pane=True,metadata=meta)
            path,fingerprint=signed("actions-v5",package.STATE_CAPABILITY)
            for state, message in ((None,"state withheld"),("","empty state included"),("updated state","state included")):
                result=exercise.exercise(path,fingerprint,grants=["save-state"],state=state,review_state=True)
                self.assertEqual(result["result"]["message"],message)
                self.assertEqual(result["allowedActions"],["state"])
            for fixture in ("loop","oversized","memory-limit"):
                path,fingerprint=signed(fixture,package.CAPABILITY)
                with self.subTest(fixture=fixture),self.assertRaises(ValueError):
                    exercise.exercise(path,fingerprint)


if __name__ == "__main__":
    unittest.main()
