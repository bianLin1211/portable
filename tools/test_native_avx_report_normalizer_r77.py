#!/usr/bin/env python3
"""Regression and tamper-rejection tests for the R77 read-only audit."""
from __future__ import annotations

import hashlib
import json
import shutil
import struct
import tempfile
import unittest
from pathlib import Path

import audit_native_avx_report_normalizer_r77 as a


class ReportNormalizerAuditTests(unittest.TestCase):
    def test_01_frozen_result_reproducible(self):
        first = (json.dumps(a.evaluate(), ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        second = (json.dumps(a.evaluate(), ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        self.assertEqual(first, second)
        self.assertEqual(hashlib.sha256(first).hexdigest(), "e07d209af6c393a5193e69a0bdc61422465b9b50fff5fc3e84c57926b38306ee")
        value = json.loads(first)
        self.assertEqual(value["pinned_files"], len(a.ARCHIVE_PINS) + len(a.VENDOR_PINS))
        self.assertEqual(value["window"]["remaining_sorted_indices_zero_based"], [6, 7])
        self.assertEqual(value["window"]["leaf_ratio_sigma_over_full_mean"]["bits_hex"], "0x3d9a0198")
        self.assertEqual(value["window"]["overall_sigma"]["bits_hex"], "0x3c6a6f31")
        self.assertEqual(value["xml"]["groups"]["M"]["normalized_bits_hex"], ["0x3e43da8a", "0x3c6a6f31", "0x3d9936e1"])
        self.assertEqual(len(value["hardware_events"]["records"]), 4)
        self.assertIsNone(value["hardware_events"]["records"][3]["exdbg_rva_hex"])

    def test_02_changed_archive_byte_rejected_by_pin(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "capture"
            shutil.copytree(a.ARCHIVE, archive)
            p = archive / "probe.log"
            p.write_bytes(p.read_bytes().replace(b"events=4", b"events=5", 1))
            with self.assertRaisesRegex(a.AuditError, "archive pin mismatch: probe.log"):
                a.verify_pins(a.ROOT, archive)

    def test_03_changed_scalar_in_context_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "capture"
            shutil.copytree(a.ARCHIVE, archive)
            p = archive / "avx_scalar_watch_context.bin"
            ctx = bytearray(p.read_bytes())
            offset = 34240 + 256 * 48 + 0x20
            ctx[offset:offset + 4] = struct.pack("<f", 0.75)
            p.write_bytes(ctx)
            with self.assertRaisesRegex(a.AuditError, "window value sequence differs"):
                a.evaluate(archive=archive, check_pins=False)

    def test_04_one_ulp_xml_change_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "capture"
            shutil.copytree(a.ARCHIVE, archive)
            p = archive / "native_M.xml"
            text = p.read_text(encoding="utf-8")
            original = "0.1912633478641510"
            replacement = format(a._from_bits(0x3E43DA8A + 1), ".16f")
            self.assertNotEqual(original, replacement)
            self.assertEqual(len(original), len(replacement))
            self.assertEqual(text.count(original), 1)
            p.write_text(text.replace(original, replacement), encoding="utf-8", newline="")
            with self.assertRaisesRegex(a.AuditError, "M F6 percentages differ"):
                a.evaluate(archive=archive, check_pins=False)

    def test_05_modified_event_bits_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            archive = Path(tmp) / "capture"
            shutil.copytree(a.ARCHIVE, archive)
            p = archive / "avx_scalar_watch_events.tsv"
            text = p.read_text(encoding="utf-8")
            old = "\t1044568253\t0\t"
            new = "\t1044568254\t0\t"
            self.assertEqual(text.count(old), 1)
            p.write_text(text.replace(old, new), encoding="utf-8", newline="")
            # The later clear records the old mean as its previous value; a
            # one-ULP change is already inconsistent with that event chain.
            with self.assertRaisesRegex(a.AuditError, "second clear mismatch"):
                a.evaluate(archive=archive, check_pins=False)

    def test_06_changed_machine_code_rejected(self):
        ex = (a.ROOT / "Vibraimage_SDK/run/ViEngineEx_dbg.dll").read_bytes()
        sig = bytes.fromhex(a.SIGNATURES["sqrt_round_store_f32"][1])
        self.assertEqual(ex.count(sig), 1)
        bad = bytearray(ex)
        bad[ex.index(sig)] ^= 1
        with self.assertRaisesRegex(a.AuditError, "signature mismatch: sqrt_round_store_f32"):
            a._audit_machine_code(bytes(bad))


if __name__ == "__main__":
    unittest.main()
