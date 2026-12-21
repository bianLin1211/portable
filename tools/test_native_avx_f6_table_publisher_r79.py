#!/usr/bin/env python3
"""Positive recomputation and negative checks for the frozen R79 audit.

Only temporary archive copies and in-memory rows are changed.  The native
DLLs and frozen evidence remain untouched.
"""
from __future__ import annotations

import hashlib
import json
import shutil
import tempfile
import unittest
from pathlib import Path

import audit_native_avx_f6_table_publisher_r79 as a

EXPECTED_AUDIT_SHA = "f6da29e5d157bcf5722f9926d0fb72d698330e86169729f6d83891aba4238e78"


class NativeF6TablePublisherAuditTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.archive = a.ARCHIVE
        cls.audit_bytes = (cls.archive / "audit.json").read_bytes()

    @classmethod
    def run_parsed(cls, run: str):
        root = cls.archive / run
        def p(name, header):
            return a._tsv((root / name).read_text(encoding="utf-8"), header, name)
        return {
            "reads": p("vi_getf1_191_calls.tsv", a.GETF1_HEADER),
            "events": p("avx_scalar_watch_events.tsv", a.EVENT_HEADER),
            "monitor": p("avx_scalar_watch_monitor.tsv", a.MONITOR_HEADER),
            "writers": p("avx_scalar_writer_trace.tsv", a.WRITER_HEADER),
            "log": (root / "probe.log").read_text(encoding="utf-8"),
        }

    def test_01_frozen_output_and_full_recompute(self):
        self.assertEqual(hashlib.sha256(self.audit_bytes).hexdigest(), EXPECTED_AUDIT_SHA)
        result = a.evaluate()
        encoded = (json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        self.assertEqual(hashlib.sha256(encoded).hexdigest(), EXPECTED_AUDIT_SHA)
        self.assertEqual(result["pinned_files"], 50)
        self.assertEqual(len(result["machine_code_signatures"]), 7)
        self.assertEqual(result["run_a"]["monitored_count_stores"], 13)
        self.assertTrue(result["run_a"]["monitored_source_matches_feeder_nonzero_tail"])
        self.assertTrue(result["run_b"]["ordered_feeder_nonzero_equals_hardware_stores"])
        self.assertEqual(result["run_b"]["nonzero_stores"], 109)
        self.assertEqual(result["run_c"]["feeder_nonzero_calls"], 106)
        self.assertEqual(result["run_c"]["feeder_nonzero_not_recorded_by_return_breakpoint"], 2)
        self.assertTrue(result["run_c"]["wrapper_nonzero_xmm2_sequence_equals_hardware_stores"])

    def test_02_archive_single_byte_pin_tamper_rejected(self):
        with tempfile.TemporaryDirectory(prefix="vibra-r79-neg-") as td:
            archive = Path(td) / "archive"
            shutil.copytree(self.archive, archive)
            path = archive / "run_a_getf1_queue/probe.log"
            data = bytearray(path.read_bytes())
            data[len(data) // 2] ^= 1
            path.write_bytes(data)
            with self.assertRaisesRegex(a.AuditError, "archive pin mismatch: run_a_getf1_queue/probe.log"):
                a.evaluate(archive=archive)

    def test_03_run_a_count_store_source_tamper_rejected(self):
        data = self.run_parsed("run_a_getf1_queue")
        target = next(x for x in data["events"] if x["rip_rva"] == str(0xE826CA4))
        target["source2"] = str(int(target["source2"]) + 1)
        with self.assertRaisesRegex(a.AuditError, "feeder nonzero tail differs from count stores"):
            a._audit_run_a(data["reads"], data["events"], data["monitor"], data["log"])

    def test_04_run_b_store_one_value_tamper_rejected(self):
        data = self.run_parsed("run_b_publisher_slot")
        target = next(x for x in data["events"] if x["cell_bits"] != "0")
        target["cell_bits"] = str(int(target["cell_bits"]) + 1)
        with self.assertRaisesRegex(a.AuditError, "hardware stores differ from ordered nonzero feeder returns"):
            a._audit_run_b(data["reads"], data["events"], data["monitor"], data["log"])

    def test_05_run_c_wrapper_xmm2_tamper_rejected(self):
        data = self.run_parsed("run_c_callback_chain")
        target = next(x for x in data["writers"] if x["site"] == "0" and x["x2_bits"] != "0")
        changed = str(int(target["x2_bits"]) + 1)
        for field in ("x0_bits", "x1_bits", "x2_bits", "value_bits"):
            target[field] = changed
        with self.assertRaisesRegex(a.AuditError, "wrapper nonzero XMM2 sequence differs from hardware stores"):
            a._audit_run_c(data["reads"], data["events"], data["monitor"], data["writers"], data["log"])

    def test_06_native_machine_code_one_bit_tamper_rejected(self):
        pe = bytearray((a.ROOT / "Vibraimage_SDK/run/ViEngineAVX.dll").read_bytes())
        rva, expected_hex = a.SIGNATURES["setter_store"]
        needle = bytes.fromhex(expected_hex)
        position = pe.find(needle)
        self.assertGreaterEqual(position, 0)
        self.assertEqual(pe.find(needle, position + 1), -1)
        original = bytes(pe)
        pe[position + len(needle) // 2] ^= 1
        with self.assertRaisesRegex(a.AuditError, "machine-code signature mismatch: setter_store"):
            a._audit_machine_code(bytes(pe))
        self.assertEqual(a._read_rva(original, rva, len(needle)), needle)


if __name__ == "__main__":
    unittest.main(verbosity=2)
