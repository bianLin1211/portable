#!/usr/bin/env python3
"""Focused regression and negative checks for the R59 diagnostic audit."""
from __future__ import annotations

import csv
import io
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import audit_portable_f6f9_window_r59 as audit


class PortableWindowAuditTests(unittest.TestCase):
    def test_pinned_saved_result_reproduces_and_is_not_native_exact(self):
        fresh = audit.evaluate()
        saved = json.loads((audit.ROOT / "analysis/native_f6f9_time_windows_r59/comparison.json").read_text(encoding="utf-8"))
        self.assertEqual(fresh, saved)
        self.assertEqual(fresh["comparison"]["exact_matches"], 0)
        self.assertEqual(fresh["comparison"]["total"], 18)
        self.assertFalse(fresh["comparison"]["all_exact"])
        self.assertFalse(fresh["scope"]["native_compatible"])
        self.assertFalse(fresh["scope"]["production_integration_complete"])
        self.assertEqual(fresh["inputs"]["published_f9_rows"], 329)
        self.assertEqual(fresh["inputs"]["positive_f9_samples"], 328)
        self.assertEqual(fresh["inputs"]["leading_zero_f9_samples_dropped"], 1)

    def test_changed_tsv_copy_changes_candidate_bits(self):
        baseline = audit.evaluate()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for relative in (audit.OWN, audit.NATIVE, audit.VALIDATOR, audit.OFFLINE):
                target = root / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(audit.ROOT / relative, target)
            path = root / audit.OWN
            lines = path.read_text(encoding="utf-8").splitlines()
            fieldnames = lines[0].split("\t")
            flags, f9 = fieldnames.index("period_published"), fieldnames.index("f9")
            changed = False
            for number in range(1, len(lines)):
                cells = lines[number].split("\t")
                if cells[flags] == "1" and float(cells[f9]) > 0 and 15.2 < float(cells[fieldnames.index("time_s")]) <= 16.0:
                    cells[f9] = format(float(cells[f9]) * 1.01, ".12g")
                    lines[number] = "\t".join(cells)
                    changed = True
                    break
            self.assertTrue(changed)
            path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="")
            altered = audit.evaluate(root, check_pins=False)
            self.assertNotEqual(altered["candidate"]["flattened_bits"], baseline["candidate"]["flattened_bits"])
            self.assertEqual(altered["comparison"]["exact_matches"], 0)
            self.assertEqual(altered["comparison"]["total"], 18)
            with self.assertRaises(ValueError):
                audit.evaluate(root)

    def test_removing_a_published_window_row_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for relative in (audit.OWN, audit.NATIVE, audit.VALIDATOR, audit.OFFLINE):
                target = root / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(audit.ROOT / relative, target)
            path = root / audit.OWN
            with path.open("r", encoding="utf-8", newline="") as stream:
                rows = list(csv.DictReader(stream, delimiter="\t"))
            for row in rows:
                if row["period_published"] == "1" and float(row["time_s"]) > 16.1:
                    self.assertTrue(float(row["f6"]) > 0)
                    row["period_published"] = "0"
                    break
            output = io.StringIO(newline="")
            writer = csv.DictWriter(output, fieldnames=list(rows[0]), delimiter="\t", lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
            path.write_text(output.getvalue(), encoding="utf-8", newline="")
            with self.assertRaisesRegex(ValueError, "published positive raw sample counts changed"):
                audit.evaluate(root, check_pins=False)

    def test_same_length_pin_change_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "evidence.bin"
            original = b"\x00" * 64
            path.write_bytes(original)
            digest = audit.hashlib.sha256(original).hexdigest()
            audit.verify_pin(path, (64, digest))
            path.write_bytes(b"\x00" * 63 + b"\x01")
            with self.assertRaisesRegex(ValueError, "pinned file changed"):
                audit.verify_pin(path, (64, digest))


if __name__ == "__main__":
    unittest.main(verbosity=2)
