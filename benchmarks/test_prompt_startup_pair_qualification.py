# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from collections import Counter
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location(
    "prompt_startup_pair_qualification", Path(__file__).with_name("prompt-startup-pair-qualification.py")
)
pair = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pair)


class PromptStartupPairQualificationTest(unittest.TestCase):
    def test_thirty_trial_orders_are_balanced_and_deterministic(self):
        orders = pair.trial_orders(30, 49031)
        self.assertEqual(Counter(order[0] for order in orders), {"before": 15, "after": 15})
        self.assertEqual(orders, pair.trial_orders(30, 49031))

    def test_odd_or_out_of_range_pair_count_is_rejected(self):
        for repeats in (0, 1, 3, 31):
            with self.subTest(repeats=repeats), self.assertRaises(ValueError):
                pair.trial_orders(repeats, 1)

    def test_prompt_and_wayland_metrics_are_required_and_positive(self):
        record = {
            "status": "ok",
            "first_prompt_ms": 200.0,
            "first_prompt_to_frame_ms": 10.0,
            "wayland_frame_callback_ms": 20.0,
        }
        pair.validate_trial(record, wayland_frame_callback=True)
        with self.assertRaisesRegex(ValueError, "wayland_frame_callback_ms"):
            pair.validate_trial({key: value for key, value in record.items() if key != "wayland_frame_callback_ms"}, True)
        record["first_prompt_ms"] = 0.0
        with self.assertRaisesRegex(ValueError, "first_prompt_ms"):
            pair.validate_trial(record, wayland_frame_callback=False)

    def test_thirty_pairs_apply_the_shared_ten_percent_bootstrap_bar(self):
        pairs = []
        for iteration in range(30):
            pairs.append(
                {
                    "before": {
                        "first_prompt_ms": 100.0,
                        "first_prompt_to_frame_ms": 10.0,
                        "wayland_frame_callback_ms": 20.0,
                    },
                    "after": {
                        "first_prompt_ms": 84.0,
                        "first_prompt_to_frame_ms": 8.0,
                        "wayland_frame_callback_ms": 16.0,
                    },
                }
            )
        summary = pair.summarize_pairs(pairs, wayland_frame_callback=True, seed=1)
        self.assertAlmostEqual(summary["first_prompt_ms"]["paired_median_percent_change"], -16.0)
        self.assertTrue(summary["first_prompt_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["first_prompt_to_frame_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["wayland_frame_callback_ms"]["at_least_10_percent_better_with_95_ci"])


if __name__ == "__main__":
    unittest.main()
