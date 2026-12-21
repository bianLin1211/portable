#!/usr/bin/env python3
"""Regression and negative checks for the bounded R68 caller audit."""
from __future__ import annotations

import hashlib
import json
import tempfile
import unittest
from pathlib import Path

from audit_native_avx_callers_r68 import (
    ARCHIVE, ROOT, SCHEMA, _audit_live, _audit_trace, _bits, _check_file,
    _f32, evaluate, verify_pins,
)


class NativeAvxCallerAuditTests(unittest.TestCase):
    def test_saved_capture_reproduces_exact_report(self) -> None:
        report = evaluate()
        self.assertEqual(report["schema"], SCHEMA)
        trace, live = report["trace"], report["live"]
        self.assertEqual(trace["entry_calls"], 1018)
        self.assertEqual(trace["records"], 2036)
        self.assertEqual(trace["bank_two_fixed_length_replay_exact"], 1018)
        self.assertEqual(trace["first_bank_return_equals_second_bank_entry_bits"], 230)
        self.assertEqual(trace["caller_counts_observed"], {
            "zero_first": 0, "zero_second": 0, "main_first": 230,
            "main_second": 230, "reject_first": 279, "reject_second": 279,
        })
        self.assertEqual(live["relations"]["direct193_equals_main_first_entry_positionwise_bits"], 230)
        self.assertEqual(live["relations"]["direct191_equals_first_bank_return_positionwise_bits"], 230)
        self.assertEqual(live["relations"]["direct192_canonical_bits_exact"], 140)
        self.assertEqual(live["relations"]["direct192_canonical_abs_ulp_le_2"], 230)
        self.assertEqual(live["relations"]["direct192_canonical_max_abs_ulp"], 2)
        encoded = (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        saved = (ARCHIVE / "audit.json").read_bytes()
        self.assertEqual(encoded, saved)
        self.assertEqual(hashlib.sha256(encoded).hexdigest(),
                         "03f2e213f71f2087018a5a686f1996b28604e537247284c60cd4196fe06c2857")

    def test_original_pins_and_one_byte_mutation(self) -> None:
        self.assertEqual(len(verify_pins()), 15)
        original = (ARCHIVE / "live.tsv").read_bytes()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "capture.json"
            path.write_bytes((ARCHIVE / "capture.json").read_bytes())
            _check_file(path, (2335, "a7e43cb18c533f20903678b7e46c756412b452ef754ec081300d73ec15f2b9b7"))
            data = bytearray(original)
            data[-1] ^= 1
            path.write_bytes(data)
            with self.assertRaisesRegex(ValueError, "pin mismatch"):
                _check_file(path, (len(original), hashlib.sha256(original).hexdigest()))
        self.assertEqual((ARCHIVE / "live.tsv").read_bytes(), original)

    def test_changed_return_cannot_silently_replay(self) -> None:
        trace_text = (ARCHIVE / "avx_return_trace.tsv").read_text(encoding="utf-8")
        log_text = (ARCHIVE / "probe.log").read_text(encoding="utf-8")
        lines = trace_text.splitlines()
        header = lines[0].split("\t")
        target = None
        for i in range(len(lines) - 1, 0, -1):
            cells = lines[i].split("\t")
            if cells[2] == "2":
                target = i
                break
        self.assertIsNotNone(target)
        cells = lines[target].split("\t")
        old = int(cells[3])
        new = _bits(_f32(old) + 0.01)
        self.assertNotEqual(old, new)
        cells[3] = str(new)
        cells[4] = format(_f32(new), ".9g")
        self.assertEqual(_bits(float(cells[4])), new)
        lines[target] = "\t".join(cells)
        changed = "\n".join(lines) + "\n"
        self.assertNotEqual(changed, trace_text)
        with self.assertRaisesRegex(ValueError, "return replay mismatch"):
            _audit_trace(changed, log_text)

    def test_changed_direct191_breaks_positionwise_relation(self) -> None:
        report = _audit_trace((ARCHIVE / "avx_return_trace.tsv").read_text(encoding="utf-8"),
                              (ARCHIVE / "probe.log").read_text(encoding="utf-8"))
        text = (ARCHIVE / "live.tsv").read_text(encoding="utf-8")
        lines = text.splitlines()
        header = lines[0].split("\t")
        target = None
        for i in range(1, len(lines)):
            cells = lines[i].split("\t")
            if cells[2] == "191" and cells[3] == "0" and cells[4] != "0":
                target = i
                break
        self.assertIsNotNone(target)
        cells = lines[target].split("\t")
        cells[4] = str(_bits(0.2))
        cells[5] = "0.2"
        lines[target] = "\t".join(cells)
        with self.assertRaisesRegex(ValueError, "getter191"):
            _audit_live("\n".join(lines) + "\n", report)

    def test_getter194_is_not_promoted_to_a_formula(self) -> None:
        report = evaluate()
        live = report["live"]
        self.assertFalse(live["relations"]["direct194_simple_entry_or_return_equality_claimed"])
        self.assertEqual(live["direct_getter_observations"]["194"]["nonzero_changes"], 229)
        self.assertEqual(live["direct_getter_observations"]["192"]["nonzero_changes"], 229)
        self.assertNotIn("194", live["relations"])
        self.assertTrue(any("194" in item for item in report["limits"]))


if __name__ == "__main__":
    unittest.main()
