#!/usr/bin/env python3
"""Regression and negative checks for the bounded Round 62 diagnostic."""
import hashlib
import json
from pathlib import Path
import unittest

import audit_native_procdt_raw_r62 as audit

ARCHIVE = audit.ROOT / "analysis/native_procdt_raw_r62/audit.json"


class ProcDTBoundedAuditTests(unittest.TestCase):
    def test_frozen_baseline_and_reproducibility(self):
        raw = ARCHIVE.read_bytes()
        report = audit.audit()
        encoded = (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        self.assertEqual(encoded, raw)
        self.assertEqual(hashlib.sha256(raw).hexdigest(),
                         "8acbe9d5425415a8ddc6c5f25a08ce4ec552447a6a128701adfd66e9c661a219")
        self.assertEqual(report["comparisons"]["191"]["exact_prefix_length"], 11)
        self.assertEqual(report["comparisons"]["191"]["first_mismatch_index"], 12)
        self.assertEqual(report["comparisons"]["194"]["exact_prefix_length"], 10)
        self.assertTrue(report["comparisons"]["192_next_sample_is_one_ulp_away"])

    def test_changed_period_is_not_hidden(self):
        observed = audit.read_direct(audit.ROOT, audit.R61)
        changed = list(observed[193])
        changed[0] = f"{int(changed[0], 16) ^ 1:08x}"
        prediction = audit.candidate_prefix(changed)
        self.assertNotEqual(prediction[191][0], observed[191][0])
        self.assertGreaterEqual(audit._prefix_report(observed[191], prediction[191])["exact_prefix_length"], 0)
        self.assertLess(audit._prefix_report(observed[191], prediction[191])["exact_prefix_length"], 11)

    def test_post_prefix_difference_controls_first_mismatch(self):
        a = ["00000000"] * 3
        b = ["00000000", "00000000", "00000001"]
        r = audit._prefix_report(a, b)
        self.assertEqual(r["exact_prefix_length"], 2)
        self.assertEqual(r["first_mismatch_index"], 3)
        self.assertEqual(r["predicted_at_mismatch"], "00000001")

    def test_nonzero_bits_are_required(self):
        self.assertNotEqual(audit._bits(audit._value("3e39e7b2")), audit._bits(audit._value("3e39e7b3")))

    def test_pin_mismatch_rejected(self):
        original = audit.PINS[audit.R61]
        try:
            audit.PINS[audit.R61] = (original[0], "0" * 64)
            with self.assertRaisesRegex(ValueError, "evidence fingerprint mismatch"):
                audit.audit(check_pins=True)
        finally:
            audit.PINS[audit.R61] = original


if __name__ == "__main__":
    unittest.main()
