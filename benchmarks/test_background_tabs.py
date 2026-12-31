# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
import json
from contextlib import nullcontext
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("background_tabs", Path(__file__).with_name("background-tabs.py"))
background = importlib.util.module_from_spec(spec)
spec.loader.exec_module(background)


class BackgroundTabsTests(unittest.TestCase):
    def test_sampler_uses_cached_processes_without_walking_the_tree(self):
        class Process:
            def __init__(self, pid, rss, user, system):
                self.pid = pid
                self.rss = rss
                self.user = user
                self.system = system

            def oneshot(self):
                return nullcontext()

            def memory_info(self):
                return type("Memory", (), {"rss": self.rss})()

            def cpu_times(self):
                return type("CpuTimes", (), {"user": self.user, "system": self.system})()

            def children(self, recursive=False):
                raise AssertionError("sampling must not rescan the process tree")

        app = Process(10, 8 * 1048576, 1.0, 0.25)
        worker = Process(11, 50 * 1048576, 3.0, 2.0)
        worker_child = Process(12, 70 * 1048576, 5.0, 4.0)
        result = background.sample([app, worker, worker_child], {worker.pid, worker_child.pid})
        self.assertEqual(result["rss_mib"], 8)
        self.assertEqual(result["cpu_s"], 1.25)
        self.assertGreaterEqual(result["sample_ms"], 0)

    def test_tab_scale_limit_is_100_and_pane_limit_stays_20(self):
        background.validate_terminal_count("tabs", 100)
        background.validate_terminal_count("panes", 20)
        with self.assertRaisesRegex(ValueError, "tabs count must be between 2 and 100"):
            background.validate_terminal_count("tabs", 101)
        with self.assertRaisesRegex(ValueError, "panes count must be between 2 and 20"):
            background.validate_terminal_count("panes", 21)
        with self.assertRaisesRegex(ValueError, "between 2"):
            background.validate_terminal_count("tabs", 1)

    def test_worker_exclusion_includes_descendants(self):
        child = type("Process", (), {"pid": 12})()

        class Worker:
            pid = 11

            def children(self, recursive=False):
                self.recursive = recursive
                return [child]

        worker = Worker()
        self.assertEqual(background.worker_process_ids(worker), {11, 12})
        self.assertTrue(worker.recursive)

    def test_summary_reports_median_peak_and_cpu_span(self):
        result = background.summarise([
            {"rss_mib": 10, "cpu_s": 1.0, "sample_ms": 4},
            {"rss_mib": 12, "cpu_s": 1.3, "sample_ms": 6},
            {"rss_mib": 11, "cpu_s": 1.75, "sample_ms": 5},
        ])
        self.assertEqual(result["samples"], 3)
        self.assertEqual(result["rss_median_mib"], 11)
        self.assertEqual(result["rss_peak_mib"], 12)
        self.assertEqual(result["cpu_span_s"], .75)
        self.assertEqual(result["sample_ms_median"], 5)
        self.assertEqual(result["sample_ms_max"], 6)
        with self.assertRaises(ValueError):
            background.summarise([])

    def test_atomic_marker_and_deadline(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "ready.json"
            background.atomic_json(path, {"pid": 123, "session": "unique"})
            self.assertEqual(background.wait_for(path.exists, time.monotonic()+1, "missing"), True)
            self.assertFalse(path.with_suffix(".tmp").exists())
            with self.assertRaisesRegex(TimeoutError, "expected"):
                background.wait_for(lambda: False, time.monotonic(), "expected")

    def test_pane_split_balances_largest_leaf(self):
        panes = [{"session": "0", "width": 1.6, "height": 1.0}]
        for index in range(1, 10):
            target, direction, width, height = background.next_pane_split(panes)
            self.assertEqual(target, max(range(len(panes)), key=lambda i: panes[i]["width"] * panes[i]["height"]))
            self.assertIn(direction, ("right", "below"))
            self.assertGreater(width, 0)
            self.assertGreater(height, 0)
            panes[target]["width"] = width
            panes[target]["height"] = height
            panes.append({"session": str(index), "width": width, "height": height})
        self.assertEqual(len(panes), 10)
        self.assertGreaterEqual(min(pane["width"] for pane in panes), 0.4)
        self.assertGreaterEqual(min(pane["height"] for pane in panes), 0.25)

    def test_generated_png_is_valid_and_has_requested_dimensions(self):
        import struct
        import zlib

        png = background.test_png(3, 17, 9)
        self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertEqual(png[12:16], b"IHDR")
        self.assertEqual(struct.unpack(">II", png[16:24]), (17, 9))
        self.assertIn(b"IDAT", png)
        self.assertIn(b"IEND", png)
        kind = png.index(b"IDAT")
        size = struct.unpack(">I", png[kind - 4:kind])[0]
        decoded = zlib.decompress(png[kind + 4:kind + 4 + size])
        self.assertEqual(len(decoded), 9 * (1 + 17 * 4))

    def test_kitty_png_traffic_uses_bounded_chunks_and_displays(self):
        payload = b"x" * 4096
        packet = background.kitty_image_packet(7, payload, chunk_size=1024)
        self.assertIn(b"\x1b_Ga=T,f=100,t=d,i=7,q=2,m=1;", packet)
        self.assertIn(b"\x1b_Gm=1;", packet)
        self.assertIn(b"\x1b_Gm=0;", packet)
        self.assertEqual(packet.count(b"\x1b_G"), 6)
        self.assertTrue(packet.endswith(b"\x1b\\\r\n"))

    def test_kitty_png_single_chunk_finishes_without_continuation(self):
        packet = background.kitty_image_packet(2, b"small image", chunk_size=1024)
        self.assertEqual(packet.count(b"\x1b_G"), 1)
        self.assertIn(b"a=T,f=100,t=d,i=2,q=2,m=0;", packet)
        self.assertNotIn(b"m=1;", packet)

    def test_cursor_report_detects_only_a_complete_terminal_reply(self):
        self.assertIsNone(background.cursor_report(b"still parsing"))
        self.assertEqual(background.cursor_report(b"prefix\x1b[17;42R"), "\x1b[17;42R")
        self.assertEqual(background.cursor_report(b"\x1b[?1;2R"), "\x1b[?1;2R")

    def test_session_listing_checks_a_single_pane_tab(self):
        payload = {"ok": True, "sessions": [
            {"sessionId": "a", "windowIndex": 0, "tabIndex": 0, "paneIndex": 0},
            {"sessionId": "b", "windowIndex": 0, "tabIndex": 0, "paneIndex": 1},
        ]}
        result = type("Completed", (), {"returncode": 0, "stdout": json.dumps(payload), "stderr": ""})()
        with patch.object(background.subprocess, "run", return_value=result):
            rows = background.verify_layout_sessions("kwing", {}, {"a", "b"}, "panes")
        self.assertEqual({row["paneIndex"] for row in rows}, {0, 1})

    def test_session_listing_rejects_panes_split_across_tabs(self):
        payload = {"ok": True, "sessions": [
            {"sessionId": "a", "windowIndex": 0, "tabIndex": 0, "paneIndex": 0},
            {"sessionId": "b", "windowIndex": 0, "tabIndex": 1, "paneIndex": 0},
        ]}
        result = type("Completed", (), {"returncode": 0, "stdout": json.dumps(payload), "stderr": ""})()
        with patch.object(background.subprocess, "run", return_value=result):
            with self.assertRaisesRegex(RuntimeError, "one tab"):
                background.verify_layout_sessions("kwing", {}, {"a", "b"}, "panes")

    def test_session_listing_rejects_duplicate_or_missing_session_ids(self):
        payload = {"ok": True, "sessions": [
            {"sessionId": "a", "windowIndex": 0, "tabIndex": 0, "paneIndex": 0},
            {"sessionId": "a", "windowIndex": 0, "tabIndex": 0, "paneIndex": 1},
        ]}
        result = type("Completed", (), {"returncode": 0, "stdout": json.dumps(payload), "stderr": ""})()
        with patch.object(background.subprocess, "run", return_value=result):
            with self.assertRaisesRegex(RuntimeError, "listed sessions"):
                background.verify_layout_sessions("kwing", {}, {"a", "b"}, "panes")


if __name__ == "__main__":
    unittest.main()
