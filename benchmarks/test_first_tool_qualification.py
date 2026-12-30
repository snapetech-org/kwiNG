# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location(
    "first_tool_qualification", Path(__file__).with_name("first-tool-qualification.py")
)
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


class FirstToolQualificationTest(unittest.TestCase):
    def test_first_tool_timing_is_parsed_once(self):
        self.assertEqual(tool.first_tool_elapsed_ms("QINFO : ApplicationTest::firstToolLatency() kwing-first-tool latency_ms= 42.750\n"), 42.75)
        self.assertEqual(
            tool.first_tool_elapsed_ms(
                "QINFO : ApplicationTest::keyToolBarFirstUseLatency() kwing-first-key-toolbar latency_ms= 18.250\n",
                "kwing-first-key-toolbar",
            ),
            18.25,
        )

    def test_first_tool_timing_rejects_missing_duplicate_and_nonpositive_values(self):
        with self.assertRaisesRegex(ValueError, "found 0"):
            tool.first_tool_elapsed_ms("no timing")
        duplicate = "kwing-first-tool latency_ms=42\nkwing-first-tool latency_ms=43\n"
        with self.assertRaisesRegex(ValueError, "found 2"):
            tool.first_tool_elapsed_ms(duplicate)
        with self.assertRaisesRegex(ValueError, "must be positive"):
            tool.first_tool_elapsed_ms("kwing-first-tool latency_ms=0")

    def test_summary_uses_nearest_rank_p95(self):
        records = [{"status": "ok", "first_tool_ms": value} for value in range(1, 31)]
        summary = tool.summarize(records)
        self.assertEqual(summary["p50_ms"], 15.5)
        self.assertEqual(summary["p95_ms"], 29)
        self.assertEqual(summary["trials"], 30)

    def test_summary_rejects_incomplete_trials(self):
        with self.assertRaisesRegex(ValueError, "every first-tool trial"):
            tool.summarize([{"status": "error"}])

    def test_profile_environment_uses_fresh_directories(self):
        with tempfile.TemporaryDirectory() as directory:
            values = tool.profile_environment(Path(directory))
            self.assertEqual(set(values), {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME"})
            self.assertTrue(all(Path(path).is_dir() for path in values.values()))


if __name__ == "__main__":
    unittest.main()
