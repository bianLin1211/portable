#!/usr/bin/env python3
"""Negative tests for the saved R65 AVX entry-trace audit."""
from __future__ import annotations

import hashlib
import json
import shutil
import tempfile
import unittest
from pathlib import Path

import audit_native_avx_entry_trace_r65 as audit


class AvxEntryTraceR65Tests(unittest.TestCase):
    def test_saved_baseline_and_output_are_reproducible(self) -> None:
        result = audit.audit()
        text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
        digest = hashlib.sha256(text.encode("utf-8")).hexdigest()
        self.assertEqual(digest, "e420221498151317cfd13d476aa363b4d29f4b3f4a08c0a1a3f08627bb87d23c")
        self.assertEqual((audit.ROOT / audit.ARCHIVE / "audit.json").read_bytes(), text.encode("utf-8"))
        self.assertEqual(result["trace"]["records"], 1020)
        self.assertEqual(result["trace"]["pairs"], 510)
        self.assertEqual(result["trace"]["sentinel_pairs"], 280)
        self.assertEqual(result["trace"]["finite_pairs"], 230)
        matches = result["comparisons"]["exact_position_and_bit_matches"]
        self.assertEqual(matches["first_stream_vs_direct_193"], 230)
        self.assertEqual(matches["second_stream_vs_direct_191"], 230)
        self.assertFalse(result["production_integrated"])
        self.assertEqual(result["native_xml_acceptance"], {"measurement_factors": False, "hist_h": False})

    def test_one_byte_pin_mutation_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "sample.bin"
            path.write_bytes(b"abc")
            pin = (3, hashlib.sha256(b"abc").hexdigest())
            self.assertTrue(audit._check_pin(path, pin)["match"])
            path.write_bytes(b"abd")
            with self.assertRaisesRegex(ValueError, "pin mismatch"):
                audit._check_pin(path, pin)

    def test_changed_entry_argument_rejected_even_when_values_well_formed(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            scratch = Path(directory)
            shutil.copytree(audit.ROOT / audit.ARCHIVE, scratch / audit.ARCHIVE)
            path = scratch / audit.ARCHIVE / "procdt_entry_trace.tsv"
            lines = path.read_bytes().split(b"\r\n")
            changed = False
            finite_seen = 0
            for index in range(1, len(lines) - 1, 2):
                a = lines[index].split(b"\t")
                b = lines[index + 1].split(b"\t")
                if int(a[5]) != audit.SENTINEL:
                    finite_seen += 1
                    if finite_seen < 2:
                        continue
                    b[5] = str(0x3D800000).encode()  # finite positive 0.0625; not equal to first argument
                    b[6] = b"0.0625"
                    lines[index + 1] = b"\t".join(b)
                    changed = True
                    break
            self.assertTrue(changed)
            path.write_bytes(b"\r\n".join(lines))
            with self.assertRaisesRegex(ValueError, "traced arguments do not reproduce"):
                audit.audit(scratch, verify_pins=False)

    def test_changed_native_normalized_factor_rejected(self) -> None:
        raw = (audit.ROOT / audit.ARCHIVE / "native_M.xml").read_bytes()
        old = b"<M>0.0712691918015480</M>"
        self.assertEqual(raw.count(old), 1)
        altered = raw.replace(old, b"<M>0.0712691840000000</M>")
        with self.assertRaisesRegex(ValueError, "normalized F6/F9 bits changed"):
            audit._parse_native(altered)

    def test_avx_must_not_be_claimed_loaded_before_start(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            scratch = Path(directory)
            shutil.copytree(audit.ROOT / audit.ARCHIVE, scratch / audit.ARCHIVE)
            path = scratch / audit.ARCHIVE / "probe.log"
            raw = path.read_bytes()
            old = b"module after_start ViEngineAVX.dll"
            self.assertEqual(raw.count(old), 1)
            path.write_bytes(raw.replace(old, b"module before_load ViEngineAVX.dll"))
            with self.assertRaisesRegex(ValueError, "AVX loaded stages mismatch"):
                audit.audit(scratch, verify_pins=False)


if __name__ == "__main__":
    unittest.main()
