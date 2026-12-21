#!/usr/bin/env python3
"""Negative tests for the read-only R49 OnNewVar inventory audit."""
from __future__ import annotations

import shutil
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))
from audit_native_var_events_r49 import DEFAULT_EVIDENCE, audit


class NativeVarEventsAuditTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.evidence = Path(self.temp.name) / "evidence"
        shutil.copytree(DEFAULT_EVIDENCE, self.evidence)

    def tearDown(self):
        self.temp.cleanup()

    def mutate(self, name: str, old: str, new: str):
        path = self.evidence / name
        data = path.read_bytes().decode("utf-8-sig")
        self.assertIn(old, data)
        path.write_bytes(data.replace(old, new, 1).encode("utf-8"))

    def test_pinned_run_and_aggregate_counts(self):
        result = audit(DEFAULT_EVIDENCE)
        self.assertEqual(result["events"], 104921)
        self.assertEqual((result["paired_rows"], result["notification_ids"]), (1121, 208))
        self.assertEqual((result["id_tags_named"], result["sub_ids_named"]), (207, 150))

    def test_changed_csv_rejected_by_pin(self):
        self.mutate("native_var_events.csv", "144\t0\t89\t15000\t32437", "144\t0\t88\t15000\t32437")
        with self.assertRaisesRegex(ValueError, "pin mismatch"):
            audit(self.evidence)

    def test_changed_selected_count_rejected(self):
        self.mutate("native_var_events.csv", "144\t0\t89\t15000\t32437", "144\t0\t88\t15000\t32437")
        with self.assertRaisesRegex(ValueError, "trace totals changed"):
            audit(self.evidence, verify_pins=False)

    def test_changed_nested_tag_rejected(self):
        self.mutate("native_var_events.csv", "VI_INFO_STAT_VAR\tVI_VAR_HIST_FFT_READY", "VI_INFO_STAT_VAR\tVI_INFO_M_M")
        with self.assertRaisesRegex(ValueError, "selected callback"):
            audit(self.evidence, verify_pins=False)

    def test_reversed_time_bounds_rejected(self):
        self.mutate("native_var_events.csv", "191\t0\t115\t15000\t32453", "191\t0\t115\t15000\t14000")
        with self.assertRaisesRegex(ValueError, "invalid time bounds"):
            audit(self.evidence, verify_pins=False)

    def test_duplicate_identifier_pair_rejected(self):
        path = self.evidence / "native_var_events.csv"
        lines = path.read_text(encoding="utf-8-sig").splitlines()
        path.write_bytes(("\n".join(lines + [lines[1]]) + "\n").encode("utf-8"))
        with self.assertRaisesRegex(ValueError, "duplicate pair"):
            audit(self.evidence, verify_pins=False)

    def test_removed_bridge_milestone_rejected(self):
        self.mutate("bridge.log", "[30515 ms] action pulsed", "[30515 ms] action observed")
        with self.assertRaisesRegex(ValueError, "bridge milestone absent"):
            audit(self.evidence, verify_pins=False)


if __name__ == "__main__":
    unittest.main()
