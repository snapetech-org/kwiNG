# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location(
    "k01_startup_profile_qualification", Path(__file__).with_name("k01-startup-profile-qualification.py")
)
profile = importlib.util.module_from_spec(spec)
spec.loader.exec_module(profile)


class K01StartupProfileQualificationTest(unittest.TestCase):
    def test_pair_orders_are_balanced_and_seeded(self):
        orders = profile.trial_orders(30, 61901)
        self.assertEqual(orders, profile.trial_orders(30, 61901))
        self.assertEqual(orders.count(("fresh_profile", "warm_profile")), 15)
        self.assertEqual(orders.count(("warm_profile", "fresh_profile")), 15)
        self.assertNotEqual(orders, [("fresh_profile", "warm_profile")] * 30)

    def test_pair_order_rejects_unbalanced_sample_counts(self):
        for repeats in (0, 1, 31, 3):
            with self.subTest(repeats=repeats), self.assertRaises(ValueError):
                profile.trial_orders(repeats, 1)

    def test_profile_environment_is_isolated_and_complete(self):
        with tempfile.TemporaryDirectory() as directory:
            values = profile.profile_environment(Path(directory) / "one")
            self.assertEqual(set(values), {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME"})
            self.assertTrue(all(Path(path).is_dir() for path in values.values()))

    def test_summary_reports_each_profile_p50_and_nearest_rank_p95(self):
        records = []
        for condition, offset in (("fresh_profile", 0), ("warm_profile", 100)):
            for index in range(1, 31):
                records.append({
                    "condition": condition,
                    "startup_to_child_ms": index + offset,
                    "first_frame_ms": (index + offset) / 2,
                    "first_prompt_ms": (index + offset) / 3,
                    "first_prompt_to_frame_ms": (index + offset) / 10,
                })
        summary = profile.summarize(records, wayland_frame_callback=False)
        self.assertEqual(summary["fresh_profile"]["startup_to_child_ms"]["p50_ms"], 15.5)
        self.assertEqual(summary["fresh_profile"]["startup_to_child_ms"]["p95_ms"], 29)
        self.assertEqual(summary["warm_profile"]["startup_to_child_ms"]["p50_ms"], 115.5)
        self.assertEqual(summary["warm_profile"]["first_prompt_ms"]["trials"], 30)

    def test_record_validation_requires_every_selected_measurement(self):
        record = {
            "status": "ok",
            "startup_to_child_ms": 100,
            "first_frame_ms": 80,
            "first_prompt_ms": 120,
            "first_prompt_to_frame_ms": 16,
            "wayland_frame_callback_ms": 33,
        }
        profile.validate_record(record, wayland_frame_callback=True)
        with self.assertRaisesRegex(ValueError, "wayland_frame_callback_ms"):
            profile.validate_record({key: value for key, value in record.items() if key != "wayland_frame_callback_ms"},
                                    wayland_frame_callback=True)
        with self.assertRaisesRegex(ValueError, "first_prompt_ms"):
            profile.validate_record({**record, "first_prompt_ms": 0}, wayland_frame_callback=False)


if __name__ == "__main__":
    unittest.main()
