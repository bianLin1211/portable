#!/usr/bin/env python3
"""Regression tests for the read-only R64 trace audit; uses temporary copies."""
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_native_procdt_entry_trace_r64 as audit


class TraceAuditTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="r64-audit-")
        self.root = Path(self.tmp.name)
        self.archive = self.root / audit.ARCHIVE
        shutil.copytree(audit.ROOT / audit.ARCHIVE, self.archive)

    def tearDown(self):
        self.tmp.cleanup()

    def test_saved_run_is_reproducible(self):
        first = audit.audit()
        second = audit.audit()
        self.assertEqual(first, second)
        self.assertEqual(first["schema"], audit.SCHEMA)
        self.assertEqual(first["setup"]["local_self_test_records"], 1)
        self.assertEqual(first["setup"]["original_first_byte"], 72)
        self.assertEqual(first["lifecycle"]["vendor_entry_records_written"], 0)
        self.assertEqual(first["observed_outputs"]["values"]["polls"], 6085)
        self.assertEqual(first["observed_outputs"]["values"]["direct"]["191"]["nonzero_changes"], 230)
        self.assertEqual(first["observed_outputs"]["values"]["direct"]["194"]["nonzero_changes"], 229)
        self.assertFalse(first["production_integrated"])
        self.assertEqual(first["native_xml_acceptance"], {"measurement_factors": False, "hist_h": False})

    def test_fabricated_trace_record_is_rejected(self):
        path = self.archive / "procdt_entry_trace.tsv"
        path.write_bytes(path.read_bytes() + b"1\t2\t3\t4\t5\t6\t7\t8\r\n")
        with self.assertRaisesRegex(ValueError, "entry trace"):
            audit.audit(root=self.root, verify_pins=False)

    def test_failed_or_missing_local_self_test_is_rejected(self):
        path = self.archive / "probe.log"
        original = path.read_bytes()
        for changed in (original.replace(b"selftest_records=1", b"selftest_records=0"),
                        original.replace(b"selftest_result=42", b"selftest_result=41")):
            self.assertNotEqual(original, changed)
            path.write_bytes(changed)
            with self.assertRaisesRegex(ValueError, "self-test"):
                audit.audit(root=self.root, verify_pins=False)

    def test_same_length_source_byte_change_fails_pin(self):
        path = self.archive / "native_procdt_probe.cpp"
        original = path.read_bytes()
        path.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
        with self.assertRaisesRegex(ValueError, "pin mismatch"):
            audit.audit(root=self.root)

    def test_tsv_numeric_mismatch_and_observable_change(self):
        path = self.archive / "native_values.tsv"
        original = path.read_bytes()
        lines = original.decode("utf-8").splitlines()
        indexes = [i for i, line in enumerate(lines) if i and line.split("\t")[2:4] == ["191", "0"]]
        last = indexes[-1]
        fields = lines[last].split("\t")
        bad = fields.copy()
        bad[4] = str(int(fields[4]) ^ 1)
        lines[last] = "\t".join(bad)
        path.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
        with self.assertRaisesRegex(ValueError, "roundtripping"):
            audit.audit(root=self.root, verify_pins=False)
        prior_fields = [lines[i].split("\t") for i in indexes[:-1]]
        old_fields = next(row for row in reversed(prior_fields) if row[4] != fields[4])
        fields[4], fields[5] = old_fields[4], old_fields[5]
        lines[last] = "\t".join(fields)
        path.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
        result = audit.audit(root=self.root, verify_pins=False)
        self.assertNotEqual(result["observed_outputs"]["values"]["direct"]["191"]["nonzero_changes"], 230)

    def test_non_xml_report_payload_is_rejected(self):
        (self.archive / "native_M.xml").write_bytes(b"not xml")
        with self.assertRaises(Exception):
            audit.audit(root=self.root, verify_pins=False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
