# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
import json
import os
from pathlib import Path
import pty
import select
import subprocess
import sys
import tempfile
import time
import unittest

spec = importlib.util.spec_from_file_location(
    "prompt_startup_qualification", Path(__file__).with_name("prompt-startup-qualification.py")
)
prompt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(prompt)


class PromptStartupQualificationTest(unittest.TestCase):
    def test_nearest_rank_p95_and_summary_metrics(self):
        values = list(range(1, 31))
        self.assertEqual(prompt.nearest_rank(values, 95), 29)
        records = [
            {
                "status": "ok",
                "first_prompt_ms": value,
                "first_prompt_to_frame_ms": value / 10,
                "process_to_first_input_response_ms": value + 260,
                "process_to_worker_input_response_ms": value + 260,
                "prompt_to_input_dispatch_ms": 0.4,
                "first_prompt_to_input_response_ms": 260,
                "worker_prompt_to_input_response_ms": 260,
                "first_input_round_trip_ms": 10,
            }
            for value in values
        ]
        summary = prompt.summarize(records)
        self.assertEqual(summary["first_prompt_ms"]["p50_ms"], 15.5)
        self.assertEqual(summary["first_prompt_ms"]["p95_ms"], 29)
        self.assertEqual(summary["first_prompt_to_frame_ms"]["p95_ms"], 2.9)
        self.assertEqual(summary["process_to_first_input_response_ms"]["p95_ms"], 289)
        self.assertEqual(summary["process_to_worker_input_response_ms"]["p95_ms"], 289)
        self.assertEqual(summary["prompt_to_input_dispatch_ms"]["p50_ms"], 0.4)
        self.assertEqual(summary["first_prompt_to_input_response_ms"]["p50_ms"], 260)
        self.assertEqual(summary["worker_prompt_to_input_response_ms"]["p50_ms"], 260)
        self.assertEqual(summary["first_input_round_trip_ms"]["p95_ms"], 10)
        self.assertEqual(summary["first_prompt_to_frame_ms"]["trials"], 30)

    def test_wayland_summary_includes_compositor_frame_callback(self):
        records = [
            {
                "status": "ok",
                "first_prompt_ms": 300,
                "first_prompt_to_frame_ms": 16,
                "process_to_first_input_response_ms": 590,
                "process_to_worker_input_response_ms": 590,
                "prompt_to_input_dispatch_ms": 0,
                "first_prompt_to_input_response_ms": 290,
                "worker_prompt_to_input_response_ms": 290,
                "first_input_round_trip_ms": 12,
                "wayland_frame_callback_ms": 33,
            }
        ]
        summary = prompt.summarize(records, wayland_frame_callback=True)
        self.assertEqual(summary["wayland_frame_callback_ms"]["p50_ms"], 33)
        self.assertEqual(summary["wayland_frame_callback_ms"]["p95_ms"], 33)

    def test_summary_rejects_incomplete_or_nonpositive_trials(self):
        with self.assertRaisesRegex(ValueError, "every prompt trial"):
            prompt.summarize([{"status": "timeout"}])
        with self.assertRaisesRegex(ValueError, "include a numeric"):
            prompt.summarize([{"status": "ok", "first_prompt_ms": 1}])
        with self.assertRaisesRegex(ValueError, "must be positive"):
            prompt.summarize([
                {"status": "ok", "first_prompt_ms": 1, "first_prompt_to_frame_ms": 0}
            ])

    def test_prompt_worker_sends_and_measures_a_controlled_first_input(self):
        worker = Path(__file__).with_name("terminal-qualification.py")
        with tempfile.TemporaryDirectory(prefix="kwing-prompt-worker-test-") as directory:
            master, slave = pty.openpty()
            started = time.monotonic()
            process = subprocess.Popen(
                [sys.executable, str(worker), "--worker", directory, "prompt", "0"],
                stdin=slave,
                stdout=slave,
                stderr=slave,
                close_fds=True,
            )
            os.close(slave)
            output = bytearray()
            deadline = time.monotonic() + 10
            try:
                while process.poll() is None and time.monotonic() < deadline:
                    readable, _, _ = select.select([master], [], [], 0.05)
                    if readable:
                        try:
                            output.extend(os.read(master, 4096))
                        except OSError:
                            break
                process.wait(timeout=2)
                while True:
                    readable, _, _ = select.select([master], [], [], 0)
                    if not readable:
                        break
                    try:
                        output.extend(os.read(master, 4096))
                    except OSError:
                        break
            finally:
                os.close(master)
                if process.poll() is None:
                    process.kill()
                    process.wait()

            self.assertEqual(process.returncode, 0, output.decode(errors="replace"))
            self.assertIn(b"KWI_FIRST_PROMPT_READY>", output)
            self.assertIn(b"KWI_FIRST_INPUT_OK", output)
            result = json.loads((Path(directory) / "result.json").read_text())
            self.assertGreater(result["writer_ns"], 0)
            self.assertEqual(result["input_dwell_ms"], 0)
            self.assertEqual(result["post_response_frame_settle_ms"], 100)
            self.assertGreaterEqual(time.monotonic() - started, 0.08)
            self.assertGreaterEqual(result["prompt_to_input_dispatch_ns"], 0)
            self.assertLess(result["prompt_to_input_dispatch_ns"], 250_000_000)
            self.assertGreater(result["prompt_to_input_response_ns"], result["prompt_to_input_dispatch_ns"])
            self.assertGreater(result["input_round_trip_ns"], 0)

    def test_prompt_worker_honors_optional_input_dwell(self):
        worker = Path(__file__).with_name("terminal-qualification.py")
        dwell_ms = 40
        with tempfile.TemporaryDirectory(prefix="kwing-prompt-worker-dwell-test-") as directory:
            master, slave = pty.openpty()
            process = subprocess.Popen(
                [sys.executable, str(worker), "--worker", directory, "prompt", str(dwell_ms)],
                stdin=slave,
                stdout=slave,
                stderr=slave,
                close_fds=True,
            )
            os.close(slave)
            output = bytearray()
            deadline = time.monotonic() + 10
            try:
                while process.poll() is None and time.monotonic() < deadline:
                    readable, _, _ = select.select([master], [], [], 0.05)
                    if readable:
                        try:
                            output.extend(os.read(master, 4096))
                        except OSError:
                            break
                process.wait(timeout=2)
                while True:
                    readable, _, _ = select.select([master], [], [], 0)
                    if not readable:
                        break
                    try:
                        output.extend(os.read(master, 4096))
                    except OSError:
                        break
            finally:
                os.close(master)
                if process.poll() is None:
                    process.kill()
                    process.wait()

            self.assertEqual(process.returncode, 0, output.decode(errors="replace"))
            result = json.loads((Path(directory) / "result.json").read_text())
            self.assertEqual(result["input_dwell_ms"], dwell_ms)
            self.assertGreaterEqual(result["prompt_to_input_dispatch_ns"], dwell_ms * 1_000_000)
            self.assertLess(result["prompt_to_input_dispatch_ns"], 250_000_000)
            self.assertIn(b"KWI_FIRST_INPUT_OK", output)

    def test_percentile_rejects_empty_and_out_of_range_requests(self):
        with self.assertRaises(ValueError):
            prompt.nearest_rank([], 95)
        with self.assertRaises(ValueError):
            prompt.nearest_rank([1, 2], 0)


if __name__ == "__main__":
    unittest.main()
