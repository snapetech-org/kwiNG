# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
import json
import sys
import tempfile
from datetime import datetime, timedelta, timezone
from pathlib import Path
from unittest.mock import patch
import unittest
spec=importlib.util.spec_from_file_location("qualification",Path(__file__).with_name("terminal-qualification.py"))
q=importlib.util.module_from_spec(spec);spec.loader.exec_module(q)
class Test(unittest.TestCase):
    def test_prompt_worker_does_not_poll_a_reaped_child_again(self):
        with patch.object(q.os, "waitpid", return_value=(31415, 0)) as waitpid:
            self.assertTrue(q.poll_child_exit(31415))
            self.assertTrue(q.poll_child_exit(31415, already_exited=True))
            waitpid.assert_called_once_with(31415, q.os.WNOHANG)

    def test_nearest_rank_p95_uses_the_documented_rank(self):
        self.assertEqual(q.nearest_rank(list(range(1, 31)), 95), 29)
        self.assertEqual(q.nearest_rank([8.0], 95), 8.0)
        with self.assertRaises(ValueError):
            q.nearest_rank([], 95)
        with self.assertRaises(ValueError):
            q.nearest_rank([1.0], 0)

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

    def test_wayland_frame_callback_matches_the_prompt_surface_commit(self):
        import time

        prompt_unix_us = time.time_ns() // 1000
        prompt_clock = datetime.fromtimestamp(prompt_unix_us / 1_000_000, tz=timezone.utc)
        frame_clock = prompt_clock + timedelta(milliseconds=19)
        callback_clock = prompt_clock + timedelta(milliseconds=37)
        stamp = lambda value: f"[{value.strftime('%H:%M:%S.%f')}]"
        trace = (
            f"{stamp(prompt_clock - timedelta(milliseconds=100))} -> wl_compositor#4.create_surface(new id wl_surface#13)\n"
            f"{stamp(prompt_clock - timedelta(milliseconds=99))} -> xdg_wm_base#3.get_xdg_surface(new id xdg_surface#14, wl_surface#13)\n"
            f"{stamp(prompt_clock - timedelta(milliseconds=98))} -> xdg_surface#14.get_toplevel(new id xdg_toplevel#15)\n"
            f"{stamp(prompt_clock - timedelta(milliseconds=97))} -> xdg_toplevel#15.set_app_id(\"io.github.snapetech_org.kwing\")\n"
            f"kwing-startup timestamp phase=first-prompt unix_us={prompt_unix_us}\n"
            f"{stamp(frame_clock)} -> wl_surface#13.frame(new id wl_callback#20)\n"
            f"{stamp(frame_clock)} -> wl_surface#13.attach(wl_buffer#19, 0, 0)\n"
            f"{stamp(frame_clock)} -> wl_surface#13.commit()\n"
            f"{stamp(callback_clock)} wl_callback#20.done(1)\n"
        )
        self.assertAlmostEqual(q.wayland_frame_callback_elapsed_ms(trace), 37, delta=1)
        with self.assertRaisesRegex(ValueError, "did not complete frame callback"):
            q.wayland_frame_callback_elapsed_ms(trace.replace("wl_callback#20.done(1)", ""))
        with self.assertRaisesRegex(ValueError, "expected one first-prompt wall-clock timestamp"):
            q.wayland_frame_callback_elapsed_ms(
                trace + f"kwing-startup timestamp phase=first-prompt unix_us={prompt_unix_us}\n"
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
                "if os.environ.get('KWI_PROFILE_EXPECT') == 'present' and os.environ.get('KWI_PROFILE_FIXTURE') != 'present':\n"
                " open(sys.argv[4] + '/error', 'w').write('profile environment was not forwarded')\n"
                " raise SystemExit(2)\n"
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
            isolated = q.run(
                "test-pty",
                [sys.executable, str(launcher), "{child}"],
                "plain",
                3000,
                10,
                True,
                extra_environment={"KWI_PROFILE_EXPECT": "present", "KWI_PROFILE_FIXTURE": "present"},
            )
            self.assertEqual(isolated["status"], "ok", isolated)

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
                "from datetime import datetime, timedelta, timezone\n"
                "prompt_us=__import__('time').time_ns()//1000\n"
                "prompt_time=datetime.fromtimestamp(prompt_us/1000000,tz=timezone.utc)\n"
                "stamp=lambda value: '['+value.strftime('%H:%M:%S.%f')+']'\n"
                "print('kwing-startup phase=first-frame elapsed_ms=16.250', file=sys.stderr, flush=True)\n"
                "print('kwing-startup phase=first-prompt elapsed_ms=321.500', file=sys.stderr, flush=True)\n"
                "print('kwing-startup phase=first-prompt-to-frame duration_ms=15.625', file=sys.stderr, flush=True)\n"
                "print('kwing-startup phase=first-input-response elapsed_ms=589.500', file=sys.stderr, flush=True)\n"
                "print('kwing-startup phase=first-prompt-to-input-response duration_ms=268.000', file=sys.stderr, flush=True)\n"
                "print(f'kwing-startup timestamp phase=first-prompt unix_us={prompt_us}', file=sys.stderr, flush=True)\n"
                "frame_time=prompt_time+timedelta(milliseconds=19)\n"
                "callback_time=prompt_time+timedelta(milliseconds=37)\n"
                "print(stamp(frame_time)+' -> wl_compositor#4.create_surface(new id wl_surface#13)', file=sys.stderr, flush=True)\n"
                "print(stamp(frame_time)+' -> xdg_wm_base#3.get_xdg_surface(new id xdg_surface#14, wl_surface#13)', file=sys.stderr, flush=True)\n"
                "print(stamp(frame_time)+' -> xdg_surface#14.get_toplevel(new id xdg_toplevel#15)', file=sys.stderr, flush=True)\n"
                "print(stamp(frame_time)+' -> xdg_toplevel#15.set_app_id(\\\"io.github.snapetech_org.kwing\\\")', file=sys.stderr, flush=True)\n"
                "print(stamp(frame_time)+' -> wl_surface#13.frame(new id wl_callback#20)', file=sys.stderr, flush=True)\n"
                "print(stamp(frame_time)+' -> wl_surface#13.attach(wl_buffer#19, 0, 0)', file=sys.stderr, flush=True)\n"
                "print(stamp(frame_time)+' -> wl_surface#13.commit()', file=sys.stderr, flush=True)\n"
                "print(stamp(callback_time)+' wl_callback#20.done(1)', file=sys.stderr, flush=True)\n"
            )
            measured = q.run(
                "test-prompt-pty",
                [sys.executable, str(launcher), "{child}"],
                "prompt",
                1,
                10,
                True,
                trace_prompt=True,
                trace_wayland_frame=True,
            )
            self.assertEqual(measured["status"], "ok", measured)
            self.assertEqual(measured["first_prompt_ms"], 321.5)
            self.assertEqual(measured["first_prompt_to_frame_ms"], 15.625)
            self.assertEqual(measured["process_to_first_input_response_ms"], 589.5)
            self.assertEqual(measured["first_prompt_to_input_response_ms"], 268.0)
            self.assertGreater(measured["first_input_round_trip_ms"], 0)
            self.assertAlmostEqual(measured["wayland_frame_callback_ms"], 37, delta=1)
            self.assertEqual(measured["startup_phases"]["first-prompt-to-frame"],
                             {"kind": "duration", "ms": 15.625})

    def test_launcher_exit_before_workload_is_reported_without_waiting_for_timeout(self):
        import time

        started = time.monotonic()
        measured = q.run(
            "exiting-launcher",
            [sys.executable, "-c", "raise SystemExit(23)", "{child}"],
            "plain",
            1,
            15,
            False,
            trace_startup=True,
        )
        self.assertEqual(measured["status"], "error")
        self.assertEqual(measured["diagnostics"]["launcher_returncode"], 23)
        self.assertFalse(measured["diagnostics"]["worker_started"])
        self.assertLess(time.monotonic() - started, 3)

    def test_timeout_keeps_marker_and_stderr_diagnostics(self):
        measured = q.run(
            "stalled-launcher",
            [
                sys.executable,
                "-c",
                "import time; print('fixture-stall', file=__import__('sys').stderr, flush=True); time.sleep(5)",
                "{child}",
            ],
            "plain",
            1,
            0.1,
            False,
            trace_startup=True,
        )
        self.assertEqual(measured["status"], "timeout")
        self.assertFalse(measured["diagnostics"]["worker_started"])
        self.assertIn("fixture-stall", measured["diagnostics"]["stderr_tail"])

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
                        "terminal-session-created": {"kind": "duration", "ms": 0.6},
                        "main-qml-loaded": {"kind": "duration", "ms": 72.0},
                        "main-qml-created": {"kind": "duration", "ms": 120.0},
                        "first-frame": {"kind": "elapsed", "ms": 16.25},
                    }
                    result["startup_phase_order"] = list(result["startup_phases"])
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
            self.assertEqual(summaries[("kwing", "plain")]["first_frame_ms_p50"], 16.25)
            self.assertEqual(summaries[("kwing", "plain")]["first_frame_ms_p95"], 16.25)
            self.assertEqual(summaries[("kwing", "plain")]["startup_phases_ms"]["main-qml-created"]["median"], 120.0)
            self.assertEqual(report["records"][0]["startup_phase_order"], [
                "terminal-session-created", "main-qml-loaded", "main-qml-created", "first-frame"
            ])
            self.assertNotIn("first_frame_ms_median", summaries[("xterm", "plain")])
    def test_missing_is_not_measured(self):
        self.assertEqual(q.run("missing",["kwing-definitely-missing","{child}"],"plain",1,5,True)["status"],"unavailable")
if __name__=="__main__":unittest.main()
