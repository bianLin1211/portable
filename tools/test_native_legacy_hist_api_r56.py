#!/usr/bin/env python3
"""Negative tests for the R56 classic histogram API evidence audit."""

from __future__ import annotations

import hashlib
import importlib.util
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location(
    "audit_native_legacy_hist_api_r56", HERE / "audit_native_legacy_hist_api_r56.py"
)
assert SPEC and SPEC.loader
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


class LegacyHistogramAuditTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = AUDIT.STDOUT.read_text(encoding="utf-8")

    def test_pinned_audit_is_negative_for_targets_not_for_the_api(self):
        result = AUDIT.audit(verify=True)
        self.assertEqual(result["integer_history_explicit"].keys(), {122, 123, 135, 136})
        self.assertEqual(result["target_histogram_ids_observed_in_any_returned_buffer"], [])
        self.assertEqual(result["float_getter_result_ids"], [191, 192, 193, 194])
        self.assertEqual(len(result["integer_scan_result_ids"]), 134)
        self.assertEqual(result["integer_scan_ids_in_history_family_122_142"], [129, 141, 142])
        self.assertEqual(result["scalar_integer_getter_positive_control"]["id"], 191)
        self.assertGreater(result["scalar_integer_getter_positive_control"]["count"], 0)
        self.assertEqual(len(result["inputs"]), 2)
        self.assertFalse(result["production_modified"])

    def test_target_integer_history_populated_is_rejected(self):
        tampered = self.text.replace(
            "hist id=123 tag=VI_VAR_HIST_N_B0 count=0 fps=-7",
            "hist id=123 tag=VI_VAR_HIST_N_B0 count=20 fps=-7", 1,
        )
        self.assertNotEqual(tampered, self.text)
        with self.assertRaisesRegex(ValueError, "no longer untouched"):
            AUDIT.analyze_text(tampered)

    def test_unexpected_float_getter_hit_is_rejected(self):
        line = ("scan_f id=123 count=20 fps=4000 nz=1 total=1 "
                "first=1,0,0,0")
        tampered = self.text.replace("stopped\n", line + "\nstopped\n", 1)
        with self.assertRaisesRegex(ValueError, "sentinel buffer"):
            AUDIT.analyze_text(tampered)

    def test_missing_stopped_marker_is_rejected(self):
        tampered = self.text.replace("stopped\n", "", 1)
        with self.assertRaisesRegex(ValueError, "stopped marker"):
            AUDIT.analyze_text(tampered)

    def test_pin_mismatch_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            original = "example".encode()
            path = Path(temporary) / "sample.bin"
            path.write_bytes(original)
            pins = {"sample.bin": (len(original), hashlib.sha256(original).hexdigest())}
            with mock.patch.object(AUDIT, "ROOT", Path(temporary)):
                AUDIT.verify_pins(pins)
                path.write_bytes(b"changd!")
                with self.assertRaisesRegex(ValueError, "pinned input changed"):
                    AUDIT.verify_pins(pins)


if __name__ == "__main__":
    unittest.main(verbosity=2)
