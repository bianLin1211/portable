#!/usr/bin/env python3
"""Independent negative tests for the read-only R66 native return audit."""
from __future__ import annotations

import json
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import audit_native_avx_return_trace_r66 as audit  # noqa: E402


class R66AuditTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.baseline = audit.audit_archive()

    def _copy(self, tmp: str) -> Path:
        dest = Path(tmp) / "capture"
        shutil.copytree(audit.ARCHIVE, dest)
        return dest

    def test_saved_baseline_and_model_independence(self):
        result = self.baseline
        self.assertEqual(result["schema"], audit.SCHEMA)
        self.assertFalse(result["production_integrated"])
        self.assertEqual(len(result["verification"]["archive"]), 14)
        self.assertEqual(len(result["verification"]["vendor_and_stimulus"]), 7)
        self.assertTrue(result["verification"]["vendor_and_stimulus"]["Vibraimage_SDK/run/ViEngineAVX.dll"]["ok"])
        for run in ("run_a", "run_b"):
            row = result["runs"][run]
            self.assertEqual(row["trace"]["nonzero_return_unique_bits"], 613)
            self.assertEqual(row["raw_targets"]["191"]["greedy_ordered_matches"], 230)
            self.assertEqual(row["raw_targets"]["191"]["unique_bits_found_in_nonzero_returns"], 230)
            for other in ("192", "193", "194"):
                self.assertFalse(row["raw_targets"][other]["all_changes_in_order"])
            bits = row["native_normalized"]
            self.assertEqual(bits["M"]["F6"]["M"], 0x3D91F595)
            self.assertEqual(bits["M"]["F9"]["S"], 0x3908D9D9)
        self.assertEqual(result["runs"]["run_a"]["raw_targets"]["191"]["sequence_sha256_u32le"],
                         result["runs"]["run_b"]["raw_targets"]["191"]["sequence_sha256_u32le"])
        self.assertEqual(result["runs"]["run_a"]["native_normalized"],
                         result["runs"]["run_b"]["native_normalized"])
        stored = json.loads((audit.ARCHIVE / "audit.json").read_bytes())
        self.assertEqual(stored["conclusions"], result["conclusions"])

    def test_pin_mutation_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy(tmp)
            path = dest / "run_a" / "probe.log"
            raw = bytearray(path.read_bytes())
            raw[-2] ^= 1
            path.write_bytes(raw)
            with self.assertRaisesRegex(audit.AuditError, "pin mismatch"):
                audit.audit_archive(archive=dest, verify_vendor=False)

    def test_changed_raw_191_value_breaks_ordered_match(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy(tmp)
            path = dest / "run_a" / "native_values.tsv"
            lines = path.read_bytes().split(b"\n")
            changed = False
            for i, line in enumerate(lines):
                columns = line.rstrip(b"\r").split(b"\t")
                if len(columns) == 10 and columns[2:4] == [b"191", b"0"] and columns[5] == b"0.358129144":
                    value = struct.unpack("<f", struct.pack("<I", int(columns[4])))[0]
                    bits = struct.unpack("<I", struct.pack("<f", value + 0.05))[0]
                    columns[4] = str(bits).encode("ascii")
                    columns[5] = format(struct.unpack("<f", struct.pack("<I", bits))[0], ".9g").encode("ascii")
                    lines[i] = b"\t".join(columns) + (b"\r" if line.endswith(b"\r") else b"")
                    changed = True
                    break
            self.assertTrue(changed)
            path.write_bytes(b"\n".join(lines))
            with self.assertRaises(audit.AuditError):
                audit.audit_archive(archive=dest, verify_pins=False, verify_vendor=False)

    def test_trace_bits_decimal_or_zero_kind_mismatch_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy(tmp)
            path = dest / "run_a" / "avx_return_trace.tsv"
            original = path.read_bytes()
            lines = original.split(b"\n")
            columns = lines[1].rstrip(b"\r").split(b"\t")
            columns[3] = str(int(columns[3]) ^ 1).encode("ascii")
            lines[1] = b"\t".join(columns) + (b"\r" if lines[1].endswith(b"\r") else b"")
            path.write_bytes(b"\n".join(lines))
            with self.assertRaisesRegex(audit.AuditError, "decimal does not match binary32"):
                audit.audit_archive(archive=dest, verify_pins=False, verify_vendor=False)
            # A nonzero value tagged as the zero-return kind is not accepted as
            # an upstream candidate merely by changing the tag.
            columns = original.split(b"\n")[1].rstrip(b"\r").split(b"\t")
            columns[2], columns[3], columns[4] = b"2", str(0x3F800000).encode(), b"1"
            lines = original.split(b"\n")
            lines[1] = b"\t".join(columns) + (b"\r" if lines[1].endswith(b"\r") else b"")
            path.write_bytes(b"\n".join(lines))
            with self.assertRaisesRegex(audit.AuditError, "kind mismatch"):
                audit.audit_archive(archive=dest, verify_pins=False, verify_vendor=False)

    def test_one_ulp_normalized_change_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = self._copy(tmp)
            path = dest / "run_b" / "native_M.xml"
            text = path.read_text(encoding="utf-8")
            old = "<M>0.0712691918015480</M>"
            value = struct.unpack("<f", struct.pack("<I", 0x3D91F596))[0]
            new = f"<M>{value:.16f}</M>"
            self.assertEqual(text.count(old), 1)
            path.write_text(text.replace(old, new), encoding="utf-8", newline="")
            with self.assertRaises(audit.AuditError):
                audit.audit_archive(archive=dest, verify_pins=False, verify_vendor=False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
