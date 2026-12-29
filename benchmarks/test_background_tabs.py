# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
import json
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("background_tabs", Path(__file__).with_name("background-tabs.py"))
background = importlib.util.module_from_spec(spec)
spec.loader.exec_module(background)


class BackgroundTabsTests(unittest.TestCase):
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
