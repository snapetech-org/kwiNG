# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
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
            {"status": "ok", "first_prompt_ms": value, "first_prompt_to_frame_ms": value / 10}
            for value in values
        ]
        summary = prompt.summarize(records)
        self.assertEqual(summary["first_prompt_ms"]["p50_ms"], 15.5)
        self.assertEqual(summary["first_prompt_ms"]["p95_ms"], 29)
        self.assertEqual(summary["first_prompt_to_frame_ms"]["p95_ms"], 2.9)
        self.assertEqual(summary["first_prompt_to_frame_ms"]["trials"], 30)

    def test_wayland_summary_includes_compositor_frame_callback(self):
        records = [
            {
                "status": "ok",
                "first_prompt_ms": 300,
                "first_prompt_to_frame_ms": 16,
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

    def test_percentile_rejects_empty_and_out_of_range_requests(self):
        with self.assertRaises(ValueError):
            prompt.nearest_rank([], 95)
        with self.assertRaises(ValueError):
            prompt.nearest_rank([1, 2], 0)


if __name__ == "__main__":
    unittest.main()
