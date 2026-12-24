# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
import tempfile
import time
import unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location("background_tabs", Path(__file__).with_name("background-tabs.py"))
background = importlib.util.module_from_spec(spec)
spec.loader.exec_module(background)


class BackgroundTabsTests(unittest.TestCase):
    def test_summary_reports_median_peak_and_cpu_span(self):
        result = background.summarise([
            {"rss_mib": 10, "cpu_s": 1.0},
            {"rss_mib": 12, "cpu_s": 1.3},
            {"rss_mib": 11, "cpu_s": 1.75},
        ])
        self.assertEqual(result["samples"], 3)
        self.assertEqual(result["rss_median_mib"], 11)
        self.assertEqual(result["rss_peak_mib"], 12)
        self.assertEqual(result["cpu_span_s"], .75)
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


if __name__ == "__main__":
    unittest.main()
