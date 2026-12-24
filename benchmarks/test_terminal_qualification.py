# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import unittest
spec=importlib.util.spec_from_file_location("qualification",Path(__file__).with_name("terminal-qualification.py"))
q=importlib.util.module_from_spec(spec);spec.loader.exec_module(q)
class Test(unittest.TestCase):
    def test_argv_boundaries(self):
        self.assertEqual(q.expand(["terminal","-e","{child}"],["python","a & b"]),["terminal","-e","python","a & b"])
        with self.assertRaises(ValueError):q.expand(["terminal"],["python"])
    def test_worker_attribution_excludes_only_the_actual_worker(self):
        import sys
        child = [sys.executable, str(Path(q.__file__).resolve()), "--worker", "/tmp/fixture", "plain", "1000"]
        self.assertTrue(q.workload_process(child, child))
        for parent in ("kwing", "alacritty", "kitty", "konsole", "xterm"):
            self.assertFalse(q.workload_process([parent, "-e", *child], child))
        self.assertFalse(q.workload_process([*child[:-1], "2000"], child))
        self.assertFalse(q.workload_process([], child))
    def test_missing_is_not_measured(self):
        self.assertEqual(q.run("missing",["kwing-definitely-missing","{child}"],"plain",1,5,True)["status"],"unavailable")
if __name__=="__main__":unittest.main()
