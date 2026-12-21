#!/usr/bin/env python3
"""Regression and negative checks for the frozen R78 queue-to-factor audit.

Tests modify only temporary copies or in-memory copies.  Original vendor
files and frozen run artifacts are never edited.
"""
from __future__ import annotations

import csv
import hashlib
import io
import json
import shutil
import tempfile
import unittest
from pathlib import Path

import audit_native_avx_f6_enqueue_r78 as a

EXPECTED_AUDIT_SHA = "2401bd9b5e6da09c2b603835a24f73d74d5aeae3cb929af0d54e19221d5a4c78"


class NativeF6EnqueueAuditTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.archive = a.ARCHIVE
        cls.audit_bytes = (cls.archive / "audit.json").read_bytes()
        cls.audit = json.loads(cls.audit_bytes)
        cls.events_text = (cls.archive / "avx_scalar_watch_events.tsv").read_text(encoding="utf-8")
        cls.monitor_text = (cls.archive / "avx_scalar_watch_monitor.tsv").read_text(encoding="utf-8")
        cls.log = (cls.archive / "probe.log").read_text(encoding="utf-8")
        cls.capture = json.loads((cls.archive / "capture.json").read_text(encoding="utf-8"))
        cls.live_text = (cls.archive / "live.tsv").read_text(encoding="utf-8")
        cls.leaf_text = (cls.archive / "exdbg_leaf_reads.tsv").read_text(encoding="utf-8")
        cls.xml_bytes = (cls.archive / "native_M.xml").read_bytes()

    def test_01_frozen_output_and_full_recompute(self):
        self.assertEqual(hashlib.sha256(self.audit_bytes).hexdigest(), EXPECTED_AUDIT_SHA)
        result = a.evaluate()
        encoded = (json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        self.assertEqual(hashlib.sha256(encoded).hexdigest(), EXPECTED_AUDIT_SHA)
        self.assertEqual(result["pinned_files"], 25)
        self.assertEqual(len(result["machine_code"]["signatures"]), 15)
        self.assertEqual(len(result["hardware_chain"]["producer"]["value_bits_hex"]), 28)
        self.assertTrue(result["live_correlation"]["producer_tail_matches"]["exact"])
        self.assertTrue(result["leaf_trace"]["observation_qpc_later_than_last_trim_count_store"])
        self.assertTrue(result["leaf_trace"]["observation_qpc_before_final_watch_count_clear"])
        self.assertTrue(result["cross_layer_result"]["all_exact"])

    def test_02_archive_single_byte_pin_tamper_rejected(self):
        with tempfile.TemporaryDirectory(prefix="vibra-r78-neg-") as td:
            archive = Path(td) / "archive"
            shutil.copytree(self.archive, archive)
            path = archive / "probe.log"
            data = bytearray(path.read_bytes())
            data[len(data) // 2] ^= 1
            path.write_bytes(data)
            with self.assertRaisesRegex(a.AuditError, "archive pin mismatch: probe.log"):
                a.evaluate(archive=archive)

    def test_03_producer_value_tamper_breaks_direct191_tail_identity(self):
        self.assertEqual(self.events_text.count("\t1033133316\t140733341829177\t"), 1)
        tampered = self.events_text.replace("\t1033133316\t140733341829177\t", "\t1033133317\t140733341829177\t", 1)
        hardware = a._audit_hardware(tampered, self.monitor_text, self.log, self.capture)
        producer = hardware.pop("_producer_bits")
        self.assertNotEqual(producer[0], 0x3D914A40)
        with self.assertRaisesRegex(a.AuditError, "producer records differ from final 28 direct191 nonzero changes"):
            a._audit_live(self.live_text, producer)

    def test_04_xml_normalized_M_one_ULP_rejected(self):
        old = "0.0712691918015480"
        new = format(a._from_bits(a.NORMALIZED_M_BITS + 1), ".16f")
        self.assertEqual(new, "0.0712691992521286")
        self.assertEqual(self.xml_bytes.count(old.encode("ascii")), 1)
        tampered = self.xml_bytes.replace(old.encode("ascii"), new.encode("ascii"), 1)
        window = a._audit_window([int(s, 16) for s in self.audit["window_arithmetic"]["values_hex"]])
        with self.assertRaisesRegex(a.AuditError, "M F6 normalized values differ from queue arithmetic"):
            a._audit_xml(tampered, window)

    def test_05_leaf_flag1_bits_tamper_rejected(self):
        old_bits = a.NORMALIZED_M_BITS
        new_bits = old_bits + 1
        pat = f"\t{a.LEAF_BASE}\t1\t{old_bits}\t"
        self.assertEqual(self.leaf_text.count(pat), 98)
        tampered = self.leaf_text.replace(pat, f"\t{a.LEAF_BASE}\t1\t{new_bits}\t")
        producer = [int(s, 16) for s in self.audit["window_arithmetic"]["values_hex"]]
        with self.assertRaisesRegex(a.AuditError, "watched leaf normalized state differs"):
            a._audit_leaf_trace(tampered, producer)

    def test_06_machine_code_one_bit_tamper_rejected(self):
        ex = bytearray((a.ROOT / "Vibraimage_SDK/run/ViEngineEx_dbg.dll").read_bytes())
        offset, expected_hex = a.SIGNATURES["insert_copy_records_links_and_count"]
        needle = bytes.fromhex(expected_hex)
        position = ex.find(needle)
        self.assertGreaterEqual(position, 0)
        self.assertEqual(ex.find(needle, position + 1), -1)
        original = bytes(ex)
        ex[position + len(needle) // 2] ^= 1
        with self.assertRaisesRegex(a.AuditError, "machine-code signature mismatch: insert_copy_records_links_and_count"):
            a._audit_machine_code(bytes(ex))
        self.assertEqual(a._read_rva(original, offset, len(needle)), needle)


if __name__ == "__main__":
    unittest.main(verbosity=2)
