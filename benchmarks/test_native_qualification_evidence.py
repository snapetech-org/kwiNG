# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import platform
import tempfile
import unittest
from unittest.mock import patch
spec=importlib.util.spec_from_file_location("native_evidence",Path(__file__).with_name("native-qualification-evidence.py"))
q=importlib.util.module_from_spec(spec);spec.loader.exec_module(q)


class EvidenceTest(unittest.TestCase):
    def test_not_run_and_changed_artifact_never_pass(self):
        with tempfile.TemporaryDirectory() as directory:
            candidate=Path(directory)/"installer"
            candidate.write_bytes(b"synthetic artifact")
            with patch.object(q,"hardware_metadata",return_value={"os":platform.system()}):
                doc=q.prepare(candidate,"a"*40)
            self.assertEqual(len(doc["accessibility"]),60)
            self.assertTrue(q.validate(doc,candidate,"a"*40))
            candidate.write_bytes(b"changed synthetic artifact")
            self.assertIn("candidate identity/hash/build mismatch",q.validate(doc,candidate,"a"*40))

    def test_complete_record_and_duplicate_detection(self):
        with tempfile.TemporaryDirectory() as directory:
            candidate=Path(directory)/"installer"
            candidate.write_bytes(b"synthetic artifact")
            with patch.object(q,"hardware_metadata",return_value={"os":platform.system()}):
                doc=q.prepare(candidate,"a"*40)
            doc.update(physical_device_verified=True,operator="synthetic test",reader_version="fixture")
            doc["mode_configuration"]={mode:"synthetic" for mode in q.MODES}
            for row in doc["accessibility"]+doc["native_desktop_hardware"]+[doc["credential_interactive"],doc["installer_signature_and_clean_install"]]:
                row.update(status="pass",observation="fixture only",evidence="synthetic://fixture")
            self.assertEqual(q.validate(doc,candidate,"a"*40),[])
            doc["accessibility"].append(doc["accessibility"][0].copy())
            self.assertTrue(q.validate(doc,candidate,"a"*40))


if __name__=="__main__":
    unittest.main()
