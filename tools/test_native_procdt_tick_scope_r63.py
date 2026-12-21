#!/usr/bin/env python3
"""Regression checks for Round 63's branch-scope correction."""
import hashlib
import json
import unittest
import audit_native_procdt_tick_scope_r63 as audit

ARCHIVE = audit.ROOT / "analysis/native_procdt_tick_scope_r63/audit.json"


class TickScopeTests(unittest.TestCase):
    def test_baseline_reproducible_and_limited_negative(self):
        raw = ARCHIVE.read_bytes()
        report = audit.audit()
        encoded = (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        self.assertEqual(encoded, raw)
        self.assertEqual(hashlib.sha256(raw).hexdigest(),
                         "ef607acdad889b89265a056e6c8a504536a4fdf0281b2566dc4977253eebf4c0")
        search = report["limited_one_gap_search"]
        self.assertEqual(search["phase_capacity_settings"], 5671)
        self.assertEqual(search["exact_hits"], 0)
        self.assertFalse(report["production_changed"])

    def test_sentinel_tick_advances_next_index(self):
        d = audit.audit()["synthetic_state_demonstration"]
        self.assertNotEqual(d["next_index_without_hidden_tick"], d["next_index_with_one_hidden_tick"])
        self.assertEqual(d["next_index_without_hidden_tick"], 2)
        self.assertEqual(d["next_index_with_one_hidden_tick"], 0)

    def test_pinned_source_change_is_rejected(self):
        original = audit.R62_PINS[audit.METHODS]
        try:
            audit.R62_PINS[audit.METHODS] = (original[0], "0" * 64)
            with self.assertRaisesRegex(ValueError, "pinned decompilation changed"):
                audit.audit()
        finally:
            audit.R62_PINS[audit.METHODS] = original


if __name__ == "__main__":
    unittest.main()
