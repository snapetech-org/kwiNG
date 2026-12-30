# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location(
    "first_search_paired_qualification", Path(__file__).with_name("first-search-paired-qualification.py")
)
search = importlib.util.module_from_spec(spec)
spec.loader.exec_module(search)


class FirstSearchPairedQualificationTest(unittest.TestCase):
    def test_search_timing_is_parsed_once(self):
        self.assertEqual(search.first_search_elapsed_ms("kwing-first-search latency_ms= 17.625\n"), 17.625)

    def test_search_timing_rejects_missing_duplicate_and_nonpositive_values(self):
        with self.assertRaisesRegex(ValueError, "found 0"):
            search.first_search_elapsed_ms("no timing")
        with self.assertRaisesRegex(ValueError, "found 2"):
            search.first_search_elapsed_ms("kwing-first-search latency_ms=4\nkwing-first-search latency_ms=5")
        with self.assertRaisesRegex(ValueError, "must be positive"):
            search.first_search_elapsed_ms("kwing-first-search latency_ms=0")

    def test_pair_order_balances_each_build_first(self):
        order = [search._analysis.order_for_trial("before", iteration) for iteration in range(1, 31)]
        self.assertEqual(order.count(("before", "after")), 15)
        self.assertEqual(order.count(("after", "before")), 15)


if __name__ == "__main__":
    unittest.main()
