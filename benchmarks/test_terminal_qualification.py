# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
import json
import sys
import tempfile
from pathlib import Path
from unittest.mock import patch
import unittest
spec=importlib.util.spec_from_file_location("qualification",Path(__file__).with_name("terminal-qualification.py"))
q=importlib.util.module_from_spec(spec);spec.loader.exec_module(q)
class Test(unittest.TestCase):
    def test_argv_boundaries(self):
        self.assertEqual(q.expand(["terminal","-e","{child}"],["python","a & b"]),["terminal","-e","python","a & b"])
        with self.assertRaises(ValueError):q.expand(["terminal"],["python"])
    def test_startup_trace_phases_keep_elapsed_and_duration_measurements(self):
        trace = "kwing-startup phase=process-entry elapsed_ms=0.006\n" \
                "kwing-startup phase=main-qml-created duration_ms=128.500\n"
        self.assertEqual(q.startup_trace_phases(trace), {
            "process-entry": {"kind": "elapsed", "ms": 0.006},
            "main-qml-created": {"kind": "duration", "ms": 128.5},
        })
        self.assertEqual(q.startup_trace_elapsed_ms(trace, "process-entry"), 0.006)
        self.assertEqual(q.startup_trace_duration_ms(trace, "main-qml-created"), 128.5)
        with self.assertRaisesRegex(ValueError, "duplicate startup trace"):
            q.startup_trace_phases(trace + "kwing-startup phase=process-entry elapsed_ms=0.007\n")
        with self.assertRaisesRegex(ValueError, "expected one elapsed startup trace"):
            q.startup_trace_elapsed_ms(trace, "main-qml-created")
        with self.assertRaisesRegex(ValueError, "expected one duration startup trace"):
            q.startup_trace_duration_ms(trace, "process-entry")
        with self.assertRaisesRegex(ValueError, "expected one duration startup trace"):
            q.startup_trace_duration_ms(trace, "missing-phase")
        with self.assertRaisesRegex(ValueError, "duplicate startup trace"):
            q.startup_trace_duration_ms(
                trace + "kwing-startup phase=main-qml-created duration_ms=129.000\n",
                "main-qml-created",
            )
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
            launcher.write_text(
                "import os, pty, sys\n"
                "if os.environ.get('KWI_STARTUP_TRACE') == '1':\n"
                " print('kwing-startup phase=window-context-ready duration_ms=0.125', file=sys.stderr, flush=True)\n"
                " print('kwing-startup phase=first-frame elapsed_ms=16.250', file=sys.stderr, flush=True)\n"
                "pty.spawn(sys.argv[1:])\n"
            )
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
            traced = q.run("test-pty", [sys.executable, str(launcher), "{child}"],
                           "plain", 3000, 10, True, trace_startup=True)
            self.assertEqual(traced["status"], "ok")
            self.assertEqual(traced["first_frame_ms"], 16.25)
            self.assertEqual(traced["startup_phases"]["window-context-ready"],
                             {"kind": "duration", "ms": 0.125})

    @unittest.skipUnless(sys.platform.startswith("linux"), "Requires a POSIX PTY")
    def test_interactive_prompt_worker_emits_the_controlled_shell_prompt(self):
        with tempfile.TemporaryDirectory() as folder:
            launcher = Path(folder) / "prompt-pty-launcher.py"
            launcher.write_text(
                "import os, pty, sys\n"
                "seen=bytearray()\n"
                "def read(fd):\n"
                " data=os.read(fd,4096)\n"
                " seen.extend(data)\n"
                " return data\n"
                "pty.spawn(sys.argv[1:], master_read=read)\n"
                "if b'KWI_FIRST_PROMPT_READY>' not in seen: raise SystemExit(4)\n"
                "print('kwing-startup phase=first-frame elapsed_ms=16.250', file=sys.stderr, flush=True)\n"
                "print('kwing-startup phase=first-prompt elapsed_ms=321.500', file=sys.stderr, flush=True)\n"
                "print('kwing-startup phase=first-prompt-to-frame duration_ms=15.625', file=sys.stderr, flush=True)\n"
            )
            measured = q.run(
                "test-prompt-pty",
                [sys.executable, str(launcher), "{child}"],
                "prompt",
                1,
                10,
                True,
                trace_prompt=True,
            )
            self.assertEqual(measured["status"], "ok", measured)
            self.assertEqual(measured["first_prompt_ms"], 321.5)
            self.assertEqual(measured["first_prompt_to_frame_ms"], 15.625)
            self.assertEqual(measured["startup_phases"]["first-prompt-to-frame"],
                             {"kind": "duration", "ms": 15.625})

    def test_cli_trace_startup_is_limited_to_kwing_and_summarized(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "trace.json"
            trace_by_app = {}

            def fake_run(app, template, workload, count, timeout, attributable,
                         profile=False, trace_startup=False):
                trace_by_app[app] = trace_startup
                result = {"status": "ok"}
                if trace_startup:
                    result["first_frame_ms"] = 16.25
                    result["startup_phases"] = {
                        "first-frame": {"kind": "elapsed", "ms": 16.25},
                        "main-qml-created": {"kind": "duration", "ms": 120.0},
                    }
                return result

            arguments = [
                str(Path(q.__file__)), "--apps", "kwing", "xterm",
                "--workloads", "plain", "--repeats", "1", "--lines", "1",
                "--trace-startup", "--out", str(output),
            ]
            with patch.object(sys, "argv", arguments), patch.object(q, "run", side_effect=fake_run):
                self.assertEqual(q.main(), 0)

            self.assertEqual(trace_by_app, {"kwing": True, "xterm": False})
            report = json.loads(output.read_text())
            summaries = {(row["app"], row["workload"]): row for row in report["summary"]}
            self.assertEqual(summaries[("kwing", "plain")]["first_frame_ms_median"], 16.25)
            self.assertEqual(summaries[("kwing", "plain")]["startup_phases_ms"]["main-qml-created"]["median"], 120.0)
            self.assertNotIn("first_frame_ms_median", summaries[("xterm", "plain")])
    def test_missing_is_not_measured(self):
        self.assertEqual(q.run("missing",["kwing-definitely-missing","{child}"],"plain",1,5,True)["status"],"unavailable")
if __name__=="__main__":unittest.main()
