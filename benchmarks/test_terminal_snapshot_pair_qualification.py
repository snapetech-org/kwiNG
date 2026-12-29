# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from collections import Counter
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location(
    "terminal_snapshot_pair_qualification",
    Path(__file__).with_name("terminal-snapshot-pair-qualification.py"),
)
pair = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pair)


class TerminalSnapshotPairQualificationTest(unittest.TestCase):
    def test_moved_row_timing_is_parsed(self):
        output = "QINFO : PerformanceQualificationTest::movedRowSnapshotReuse() " \
                 "kwing-moved-row-snapshot cycles=128 snapshots=256 capture_ms=91.500 us_per_snapshot=357.422\n"
        self.assertEqual(pair.moved_row_elapsed_us(output), 357.422)

    def test_moved_row_timing_rejects_missing_duplicate_and_invalid_counts(self):
        sample = "kwing-moved-row-snapshot cycles=128 snapshots=256 capture_ms=91.500 us_per_snapshot=357.422"
        with self.assertRaises(ValueError):
            pair.moved_row_elapsed_us("no timing")
        with self.assertRaises(ValueError):
            pair.moved_row_elapsed_us(f"{sample}\n{sample}")
        with self.assertRaises(ValueError):
            pair.moved_row_elapsed_us(sample.replace("snapshots=256", "snapshots=255"))
        with self.assertRaises(ValueError):
            pair.moved_row_elapsed_us(sample.replace("us_per_snapshot=357.422", "us_per_snapshot=0"))

    def test_trial_order_is_balanced_for_thirty_pairs(self):
        orders = [pair._analysis.order_for_trial("before", iteration) for iteration in range(1, 31)]
        self.assertEqual(Counter(order[0] for order in orders), {"before": 15, "after": 15})

    def test_qualified_improvement_uses_paired_bootstrap(self):
        result = pair._analysis.summarize_metric([100.0] * 30, [84.0] * 30, lower_is_better=True, seed=1)
        self.assertAlmostEqual(result["paired_median_percent_change"], -16.0)
        self.assertTrue(result["at_least_10_percent_better_with_95_ci"])


if __name__ == "__main__":
    unittest.main()
