# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
import sys
import tempfile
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
    @unittest.skipUnless(sys.platform.startswith("linux") and importlib.util.find_spec("psutil"),
                         "Requires Linux PTY and psutil")
    def test_real_pty_launcher_is_sampled(self):
        # No GUI dependency: this process has the worker argv embedded in its
        # own command line but is a separate, measurable PTY launcher.
        with tempfile.TemporaryDirectory() as folder:
            launcher = Path(folder) / "pty-launcher.py"
            launcher.write_text("import pty, sys\npty.spawn(sys.argv[1:])\n")
            measured = q.run("test-pty", [sys.executable, str(launcher), "{child}"],
                             "plain", 3000, 10, True)
            self.assertEqual(measured["status"], "ok")
            self.assertGreater(measured["peak_sampled_tree_rss_mib"], 0)
            self.assertIsNotNone(measured["sampled_tree_cpu_s"])
            phased = q.run("test-pty", [sys.executable, str(launcher), "{child}"],
                           "plain", 3000, 10, True, profile=True)
            self.assertEqual(phased["status"], "ok")
            self.assertGreater(phased["pre_output_samples"], 0)
            self.assertGreater(phased["settled_samples"], 0)
            self.assertGreater(phased["pre_output_median_rss_mib"], 0)
            self.assertGreater(phased["settled_median_rss_mib"], 0)
            self.assertIn("writing_samples", phased)
    def test_missing_is_not_measured(self):
        self.assertEqual(q.run("missing",["kwing-definitely-missing","{child}"],"plain",1,5,True)["status"],"unavailable")
if __name__=="__main__":unittest.main()
