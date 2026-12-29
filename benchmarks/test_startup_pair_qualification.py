# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from collections import Counter
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("startup_pair_qualification", Path(__file__).with_name("startup-pair-qualification.py"))
pair = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pair)


class StartupPairQualificationTest(unittest.TestCase):
    def test_trial_order_is_balanced_for_thirty_pairs(self):
        orders = [pair.order_for_trial("before", iteration) for iteration in range(1, 31)]
        self.assertEqual(Counter(order[0] for order in orders), {"before": 15, "after": 15})

    def test_thirty_stable_pairs_pass_ten_percent_threshold(self):
        result = pair.summarize_metric([100.0] * 30, [87.0] * 30, lower_is_better=True, seed=1)
        self.assertEqual(result["pairs"], 30)
        self.assertEqual(result["paired_median_percent_change"], -13.0)
        self.assertEqual(result["paired_median_percent_change_bootstrap_95_ci"], [-13.0, -13.0])
        self.assertTrue(result["at_least_10_percent_better_with_95_ci"])

    def test_under_sampled_result_is_not_qualified(self):
        result = pair.summarize_metric([100.0] * 5, [80.0] * 5, lower_is_better=True, seed=1)
        self.assertFalse(result["at_least_10_percent_better_with_95_ci"])

    def test_direction_is_reversed_for_throughput(self):
        result = pair.summarize_metric([10.0] * 30, [11.5] * 30, lower_is_better=False, seed=2)
        self.assertTrue(result["at_least_10_percent_better_with_95_ci"])

    def test_first_frame_startup_trace_is_parsed_once(self):
        trace = "kwing-startup phase=process-entry elapsed_ms=0.004\n" \
                "kwing-startup phase=first-frame elapsed_ms=321.456\n"
        self.assertEqual(pair._qualification.startup_trace_elapsed_ms(trace, "first-frame"), 321.456)

    def test_first_input_receipt_measures_positive_elapsed_time_for_z(self):
        self.assertAlmostEqual(pair.first_input_elapsed_ms("123456789 7a", 123446789), 0.01)

    def test_first_input_receipt_rejects_wrong_bytes_and_nonpositive_times(self):
        with self.assertRaises(ValueError):
            pair.first_input_elapsed_ms("123456789 78", 123446789)
        with self.assertRaises(ValueError):
            pair.first_input_elapsed_ms("123456789 7a", 123456789)
        with self.assertRaises(ValueError):
            pair.first_input_elapsed_ms("not-a-timestamp 7a", 123446789)

    def test_missing_or_duplicate_startup_trace_is_rejected(self):
        with self.assertRaises(ValueError):
            pair._qualification.startup_trace_elapsed_ms("", "first-frame")
        with self.assertRaises(ValueError):
            pair._qualification.startup_trace_elapsed_ms(
                "kwing-startup phase=first-frame elapsed_ms=1.000\n"
                "kwing-startup phase=first-frame elapsed_ms=2.000\n",
                "first-frame",
            )

    def test_invalid_pairs_are_rejected(self):
        with self.assertRaises(ValueError):
            pair.summarize_metric([], [], lower_is_better=True, seed=3)
        with self.assertRaises(ValueError):
            pair.summarize_metric([100.0], [90.0, 80.0], lower_is_better=True, seed=3)


if __name__ == "__main__":
    unittest.main()
