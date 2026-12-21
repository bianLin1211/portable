"""Baseline and negative tests for the R57 synthetic held-out audit."""
from __future__ import annotations

import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_native_f6f9_holdout_r57 as audit


class NativeF6F9HoldoutTests(unittest.TestCase):
    def copy_archive(self, tmp: Path) -> Path:
        destination = tmp / "evidence"
        shutil.copytree(audit.ARCHIVE, destination, ignore=shutil.ignore_patterns("audit.json"))
        return destination

    def test_saved_archive_and_frozen_output(self) -> None:
        result = audit.audit(audit.ARCHIVE, verify_pins=True)
        self.assertEqual(result, json.loads((audit.ARCHIVE / "audit.json").read_text(encoding="utf-8")))
        self.assertEqual(result["scalar_capture"]["polls"], 6147)
        self.assertEqual(result["scalar_capture"]["rows"], 49176)
        self.assertEqual(result["scalar_capture"]["nonzero_direct_change_counts"], {"F6": 131, "F9": 130})
        self.assertEqual(result["r55_fixed_partition"]["matches"], 0)
        self.assertEqual(result["holdout_observed_partition"]["matches"], 18)
        self.assertEqual(result["holdout_observed_partition"]["mismatched_fields"], [])
        self.assertFalse(result["verification"]["hist_stream_used_by_f6f9_analysis"])

    def test_changed_normalized_native_value_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            evidence = self.copy_archive(Path(td))
            path = evidence / "native_M.xml"
            original = "0.1239655464887619"
            text = path.read_text(encoding="utf-8")
            bits = int(audit._hexbits(audit._f32(float(original))), 16)
            self.assertGreaterEqual(text.count(original), 1)
            changed = audit._value(bits + 1)
            path.write_text(text.replace(original, format(changed, ".17g")), encoding="utf-8", newline="")
            with self.assertRaises(ValueError):
                audit.audit(evidence, verify_pins=False)

    def test_changed_last_raw_f6_value_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            evidence = self.copy_archive(Path(td))
            path = evidence / "native_values_fast.tsv"
            lines = path.read_text(encoding="utf-8").splitlines()
            final_bits = next(line.split("\t")[4] for line in reversed(lines[1:])
                              if line.split("\t")[2:4] == ["191", "0"] and line.split("\t")[4] != "0")
            replacements = 0
            changed_lines = [lines[0]]
            for line in lines[1:]:
                cols = line.split("\t")
                if cols[2:4] == ["191", "0"] and cols[4] == final_bits:
                    cols[4], cols[5] = str(0x3E800000), format(audit._value(0x3E800000), ".9g")
                    replacements += 1
                    line = "\t".join(cols)
                changed_lines.append(line)
            self.assertGreater(replacements, 1)
            path.write_bytes(("\n".join(changed_lines) + "\n").encode("utf-8"))
            with self.assertRaisesRegex(ValueError, "synthetic held-out partition no longer matches"):
                audit.audit(evidence, verify_pins=False)

    def test_tampered_probe_log_rejected_by_ledger(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            evidence = self.copy_archive(Path(td))
            path = evidence / "probe.log"
            path.write_bytes(path.read_bytes() + b"tamper\n")
            with self.assertRaisesRegex(ValueError, "frozen file changed: probe.log"):
                audit.audit(evidence, verify_pins=True)

    def test_tampered_stimulus_rejected_by_ledger(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            evidence = self.copy_archive(Path(td))
            path = evidence / "stimulus.avi"
            with path.open("ab") as stream:
                stream.write(b"x")
            with self.assertRaisesRegex(ValueError, "frozen file changed: stimulus.avi"):
                audit.audit(evidence, verify_pins=True)


if __name__ == "__main__":
    unittest.main()
