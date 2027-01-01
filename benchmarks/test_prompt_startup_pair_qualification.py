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
            "process_to_worker_input_response_ms": 500.0,
            "worker_prompt_to_input_response_ms": 300.0,
            "prompt_to_input_dispatch_ms": 0.0,
            "first_input_round_trip_ms": 20.0,
            "wayland_frame_callback_ms": 20.0,
        }
        pair.validate_trial(record, wayland_frame_callback=True)
        with self.assertRaisesRegex(ValueError, "wayland_frame_callback_ms"):
            pair.validate_trial({key: value for key, value in record.items() if key != "wayland_frame_callback_ms"}, True)
        record["first_prompt_ms"] = 0.0
        with self.assertRaisesRegex(ValueError, "first_prompt_ms"):
            pair.validate_trial(record, wayland_frame_callback=False)
        record["first_prompt_ms"] = 200.0
        record.pop("process_to_worker_input_response_ms")
        with self.assertRaisesRegex(ValueError, "process_to_worker_input_response_ms"):
            pair.validate_trial(record, wayland_frame_callback=False)
        record["process_to_worker_input_response_ms"] = 500.0
        record["prompt_to_input_dispatch_ms"] = -1.0
        with self.assertRaisesRegex(ValueError, "prompt_to_input_dispatch_ms"):
            pair.validate_trial(record, wayland_frame_callback=False)

    def test_thirty_pairs_apply_the_shared_ten_percent_bootstrap_bar(self):
        pairs = []
        for iteration in range(30):
            pairs.append(
                {
                    "before": {
                        "first_prompt_ms": 100.0,
                        "first_prompt_to_frame_ms": 10.0,
                        "process_to_worker_input_response_ms": 350.0,
                        "worker_prompt_to_input_response_ms": 280.0,
                        "prompt_to_input_dispatch_ms": 1.0,
                        "first_input_round_trip_ms": 20.0,
                        "wayland_frame_callback_ms": 20.0,
                    },
                    "after": {
                        "first_prompt_ms": 84.0,
                        "first_prompt_to_frame_ms": 8.0,
                        "process_to_worker_input_response_ms": 300.0,
                        "worker_prompt_to_input_response_ms": 230.0,
                        "prompt_to_input_dispatch_ms": 1.0,
                        "first_input_round_trip_ms": 16.0,
                        "wayland_frame_callback_ms": 16.0,
                    },
                }
            )
        summary = pair.summarize_pairs(pairs, wayland_frame_callback=True, seed=1)
        self.assertNotIn("prompt_to_input_dispatch_ms", summary)
        self.assertAlmostEqual(summary["first_prompt_ms"]["paired_median_percent_change"], -16.0)
        self.assertTrue(summary["first_prompt_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["first_prompt_to_frame_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["process_to_worker_input_response_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["worker_prompt_to_input_response_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["first_input_round_trip_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["wayland_frame_callback_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["process_to_prompt_frame_ms"]["at_least_10_percent_better_with_95_ci"])
        self.assertTrue(summary["process_to_wayland_frame_callback_ms"]["at_least_10_percent_better_with_95_ci"])

    def test_cumulative_metrics_bootstrap_each_pair_total(self):
        pairs = []
        for iteration in range(30):
            pairs.append(
                {
                    "before": {
                        "first_prompt_ms": 100.0 + iteration,
                        "first_prompt_to_frame_ms": 4.0 + (iteration % 5),
                        "process_to_worker_input_response_ms": 360.0 + iteration,
                        "worker_prompt_to_input_response_ms": 280.0 + (iteration % 6),
                        "prompt_to_input_dispatch_ms": 1.0 + (iteration % 2),
                        "first_input_round_trip_ms": 20.0 + (iteration % 4),
                        "wayland_frame_callback_ms": 18.0 + (iteration % 7),
                    },
                    "after": {
                        "first_prompt_ms": 96.0 + iteration * 0.8,
                        "first_prompt_to_frame_ms": 8.0 + (iteration % 3),
                        "process_to_worker_input_response_ms": 345.0 + iteration * 0.8,
                        "worker_prompt_to_input_response_ms": 260.0 + (iteration % 3),
                        "prompt_to_input_dispatch_ms": 0.5 + (iteration % 2),
                        "first_input_round_trip_ms": 17.0 + (iteration % 3),
                        "wayland_frame_callback_ms": 22.0 + (iteration % 4),
                    },
                }
            )

        seed = 49_031
        summary = pair.summarize_pairs(pairs, wayland_frame_callback=True, seed=seed)
        for offset, (name, tail) in enumerate(
            (
                (pair.PROCESS_TO_PROMPT_FRAME_METRIC, "first_prompt_to_frame_ms"),
                (pair.PROCESS_TO_WAYLAND_CALLBACK_METRIC, "wayland_frame_callback_ms"),
            ),
            start=len(pair.metric_names(wayland_frame_callback=True)),
        ):
            before = [row["before"]["first_prompt_ms"] + row["before"][tail] for row in pairs]
            after = [row["after"]["first_prompt_ms"] + row["after"][tail] for row in pairs]
            expected = pair._startup_pair.summarize_metric(
                before, after, lower_is_better=True, seed=seed + offset
            )
            self.assertEqual(summary[name], expected)

    def test_prompt_frame_total_is_available_without_wayland_measurement(self):
        pairs = [
            {
                "before": {
                    "first_prompt_ms": 100.0,
                    "first_prompt_to_frame_ms": 10.0,
                    "process_to_worker_input_response_ms": 380.0,
                    "worker_prompt_to_input_response_ms": 280.0,
                    "prompt_to_input_dispatch_ms": 1.0,
                    "first_input_round_trip_ms": 20.0,
                },
                "after": {
                    "first_prompt_ms": 95.0,
                    "first_prompt_to_frame_ms": 12.0,
                    "process_to_worker_input_response_ms": 365.0,
                    "worker_prompt_to_input_response_ms": 270.0,
                    "prompt_to_input_dispatch_ms": 1.0,
                    "first_input_round_trip_ms": 18.0,
                },
            }
            for _ in range(30)
        ]
        summary = pair.summarize_pairs(pairs, wayland_frame_callback=False, seed=1)
        self.assertEqual(summary["process_to_prompt_frame_ms"]["before_median"], 110.0)
        self.assertEqual(summary["process_to_prompt_frame_ms"]["after_median"], 107.0)
        self.assertEqual(summary["process_to_worker_input_response_ms"]["before_median"], 380.0)
        self.assertEqual(summary["process_to_worker_input_response_ms"]["after_median"], 365.0)
        self.assertNotIn("process_to_wayland_frame_callback_ms", summary)


if __name__ == "__main__":
    unittest.main()
