#!/usr/bin/env python3
"""Negative and reproducibility tests for the R72 read-only audit; temp copies only."""
import hashlib
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_native_avx_input_cell_r72 as a


class R72Tests(unittest.TestCase):
    def test_frozen_result_and_counts(self):
        result = a.evaluate()
        payload = (json.dumps(result, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
        self.assertEqual(hashlib.sha256(payload).hexdigest(), "f79f0ae4b4161c94492f6ea0b26bf98949d4345800b89fd5c5249165d8f2ede8")
        self.assertEqual(result["trace"]["calls"], 509)
        self.assertEqual(result["trace"]["xmm1_equals_cell_per_call"], 509)
        self.assertEqual(result["trace"]["distinct_raw_inputs"], 182)
        rel = result["relationships"]["group183_ordered_nonzero_values"]
        self.assertEqual(rel["matched_outer_raw_inputs"], 509)
        self.assertEqual(rel["extra_terminal_bits"], "3c85c4a0")
        self.assertEqual(result["live"]["group183"]["zero_run_indices_zero_based"], [0, 5])

    def test_pin_change_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            arc = Path(td) / "r72"
            shutil.copytree(a.ARCHIVE, arc)
            p = arc / "probe.log"
            p.write_bytes(p.read_bytes() + b"\n")
            with self.assertRaisesRegex(ValueError, "pinned evidence changed: probe.log"):
                a.evaluate(root=a.ROOT, archive=arc)

    def test_input_cell_identity_mismatch_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            arc = Path(td) / "r72"
            shutil.copytree(a.ARCHIVE, arc)
            p = arc / "avx_outer_trace.tsv"
            lines = p.read_text(encoding="utf-8").splitlines()
            h = lines[0].split("\t")
            row = lines[1].split("\t")
            self.assertEqual(row[h.index("kind")], "0")
            row[h.index("input_cell_bits")] = str(a.bits_of(0.5))
            row[h.index("input_cell_f32")] = "0.5"
            lines[1] = "\t".join(row)
            p.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="")
            with self.assertRaisesRegex(ValueError, "outer XMM1 differs from the configured context cell"):
                a.evaluate(root=a.ROOT, archive=arc, check_pins=False)

    def test_getter_order_mismatch_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            arc = Path(td) / "r72"
            shutil.copytree(a.ARCHIVE, arc)
            p = arc / "live.tsv"
            lines = p.read_text(encoding="utf-8").splitlines()
            h = lines[0].split("\t")
            first = a.f32(0x3f5afcfd)
            old_bits = str(a.bits_of(first))
            changed = 0
            for i, line in enumerate(lines[1:], 1):
                row = line.split("\t")
                if (row[h.index("id")], row[h.index("sub_id")]) == ("10009", "183") and row[h.index("bits")] == old_bits:
                    row[h.index("bits")] = str(a.bits_of(0.5))
                    row[h.index("f32")] = "0.5"
                    lines[i] = "\t".join(row)
                    changed += 1
            self.assertGreater(changed, 0)
            p.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="")
            with self.assertRaisesRegex(ValueError, "group-183 ordered raw sequence differs from outer inputs at index 0"):
                a.evaluate(root=a.ROOT, archive=arc, check_pins=False)

    def test_terminal_cannot_be_a_repeated_raw_input_and_text_is_bits_checked(self):
        with tempfile.TemporaryDirectory() as td:
            arc = Path(td) / "r72"
            shutil.copytree(a.ARCHIVE, arc)
            p = arc / "live.tsv"
            lines = p.read_text(encoding="utf-8").splitlines()
            h = lines[0].split("\t")
            terminal_bits = str(int("3c85c4a0", 16))
            raw_first_bits = str(0x3f5afcfd)
            for i, line in enumerate(lines[1:], 1):
                row = line.split("\t")
                if (row[h.index("id")], row[h.index("sub_id")]) == ("10009", "183") and row[h.index("bits")] == terminal_bits:
                    row[h.index("bits")] = raw_first_bits
                    row[h.index("f32")] = str(a.f32(0x3f5afcfd))
                    lines[i] = "\t".join(row)
            p.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="")
            with self.assertRaisesRegex(ValueError, "terminal extra group-183 value unexpectedly repeats a raw input"):
                a.evaluate(root=a.ROOT, archive=arc, check_pins=False)
            # Separate one-row textual mutation: valid run structure, inconsistent binary32 text.
            q = arc / "live.tsv"
            lines = q.read_text(encoding="utf-8").splitlines()
            row = lines[1].split("\t")
            row[h.index("f32")] = "0.25"
            lines[1] = "\t".join(row)
            q.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="")
            with self.assertRaisesRegex(ValueError, "live text/bits mismatch"):
                a.evaluate(root=a.ROOT, archive=arc, check_pins=False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
