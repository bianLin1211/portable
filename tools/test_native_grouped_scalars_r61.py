#!/usr/bin/env python3
"""Regression and adversarial checks for the R61 forensic audit; no vendor calls."""
from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
TOOL = Path(__file__).with_name("audit_native_grouped_scalars_r61.py")
spec = importlib.util.spec_from_file_location("audit_r61", TOOL)
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


class GroupedSurveyAuditTests(unittest.TestCase):
    def test_frozen_survey_reproduces_and_preserves_boundary(self) -> None:
        result = audit.evaluate()
        encoded = (json.dumps(result, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
        saved = (ROOT / audit.ARCHIVE / "audit.json").read_bytes()
        self.assertEqual(encoded, saved)
        self.assertEqual(hashlib.sha256(saved).hexdigest(), "867ce82729fae620e0a8e9e7dba30bc4dcbb8768ed9d1f6876d55827f87a6d76")
        self.assertEqual(result["polls"], 1906)
        self.assertEqual(len(result["grouped_nonzero_examples"]), 105)
        self.assertEqual(result["same_id_container_equals_direct_until_snapshot"]["191"]["differing_polls"], 22)
        self.assertFalse(result["portable_independent_run"]["fed_to_vendor"])
        self.assertTrue(all(v["matches_R54_A_and_B_transition_sequence"] for v in result["direct_raw_F6_F9_transitions"].values()))

    def test_pin_tamper_same_length_rejected_before_parsing(self) -> None:
        with tempfile.TemporaryDirectory(prefix="r61-pin-") as temporary:
            candidate = Path(temporary) / "sample.bin"
            candidate.write_bytes(b"abcd")
            fake = {"sample.bin": (4, "0" * 64)}
            with mock.patch.object(audit, "PINS", fake):
                with self.assertRaisesRegex(ValueError, "pinned file differs"):
                    audit.evaluate(Path(temporary))

    def test_vendor_nan_spelling_and_float32_roundtrip(self) -> None:
        prefix = "0\t0\t10009\t176\t"
        nanrow = prefix + "4290772992\t-nan(ind)\t0.0\t0\t0\t0\n"
        valuerow = "1" + prefix[1:] + "1121504007\t108.396538\t0.0\t0\t0\t0\n"
        with tempfile.TemporaryDirectory(prefix="r61-parse-") as temporary:
            path = Path(temporary) / "one.tsv"
            path.write_text(audit.HEADER + "\n" + nanrow + valuerow, encoding="utf-8")
            parsed = audit.parse_values(path, targets_per_poll=1)
            self.assertEqual(len(parsed[(10009, 176)]), 2)
            path.write_text(audit.HEADER + "\n" + prefix + "2143289344\t0\t0.0\t0\t0\t0\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "NaN bits have unexpected printed text"):
                audit.parse_values(path, targets_per_poll=1)
            path.write_text(audit.HEADER + "\n" + prefix + "1121504007\t108.5\t0.0\t0\t0\t0\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "bits disagree"):
                audit.parse_values(path, targets_per_poll=1)

    def test_plateau_collapse_and_return_to_zero_are_distinct(self) -> None:
        def reading(word: int) -> tuple[int, int, float, int]:
            return (0, word, 0.0, 0)
        values = [reading(0), reading(5), reading(5), reading(6), reading(6)]
        self.assertEqual(audit.raw_changes(values), [5, 6])
        with self.assertRaisesRegex(ValueError, "returned to zero"):
            audit.raw_changes(values + [reading(0)])

    def test_empty_direct_stream_is_not_silently_accepted(self) -> None:
        with self.assertRaisesRegex(ValueError, "direct raw stream is empty"):
            audit.raw_changes([(0, 0, 0.0, 0), (1, 0, 0.0, 0)])


if __name__ == "__main__":
    unittest.main()
