"""Negative and baseline tests for the R54 native F6/F9 aggregation audit."""
from __future__ import annotations

import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_native_f6f9_aggregation_r54 as audit


class NativeF6F9AggregationTests(unittest.TestCase):
    def copy_archive(self, tmp: Path) -> Path:
        destination = tmp / "evidence"
        shutil.copytree(audit.ARCHIVE, destination)
        return destination

    def test_saved_archive_matches_all_36_fields_and_pins(self) -> None:
        result = audit.audit(audit.ARCHIVE, verify_pins=True, verify_vendor=True)
        self.assertTrue(result["all_exact"])
        self.assertEqual(result["comparisons_matched"], 36)
        self.assertTrue(result["cross_run_raw_change_sequences_identical"])
        self.assertTrue(result["native_normalized_bits_identical_across_runs"])
        self.assertFalse(result["production_integrated"])
        self.assertEqual(result["final_grouped_values"]["run_a"],
                         {"191": "0x3e43da8a", "194": "0x3e12857f"})

    def test_changed_native_normalized_field_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            evidence = self.copy_archive(Path(td))
            path = evidence / "run_a_native_M.xml"
            original = "0.1912633478641510"
            changed = audit._f32(struct.unpack("<f", struct.pack("<I", 0x3E43DA8B))[0])
            text = path.read_text(encoding="utf-8")
            self.assertGreaterEqual(text.count(original), 1)
            path.write_text(text.replace(original, format(changed, ".16f")), encoding="utf-8", newline="")
            with self.assertRaisesRegex(ValueError, "aggregation prediction mismatch"):
                audit.audit(evidence, verify_pins=False, verify_vendor=False,
                            verify_capture_metadata=False)

    def test_changed_last_raw_f6_sample_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            evidence = self.copy_archive(Path(td))
            path = evidence / "run_a_values.tsv"
            lines = path.read_text(encoding="utf-8").splitlines()
            final_bits = next(line.split("\t")[4] for line in reversed(lines[1:])
                              if line.split("\t")[2:4] == ["191", "0"] and line.split("\t")[4] != "0")
            changed_lines = []
            replacements = 0
            for index, line in enumerate(lines):
                cols = line.split("\t")
                if index and cols[2:4] == ["191", "0"] and cols[4] == final_bits:
                    cols[4], cols[5] = str(0x3E800000), "0.25"
                    replacements += 1
                    line = "\t".join(cols)
                changed_lines.append(line)
            self.assertGreater(replacements, 1)
            path.write_bytes(("\n".join(changed_lines) + "\n").encode("utf-8"))
            with self.assertRaisesRegex(ValueError, "aggregation prediction mismatch"):
                audit.audit(evidence, verify_pins=False, verify_vendor=False,
                            verify_capture_metadata=False)

    def test_tampered_frozen_probe_log_rejected_by_ledger(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            evidence = self.copy_archive(Path(td))
            path = evidence / "run_a_probe.log"
            path.write_bytes(path.read_bytes() + b"tamper\n")
            with self.assertRaisesRegex(ValueError, "frozen archive fingerprint mismatch"):
                audit.audit(evidence, verify_pins=True, verify_vendor=False)

    def test_median_and_population_sd_not_mean_or_sample_sd(self) -> None:
        import math
        values = [float(i) for i in range(1, 15)]
        self.assertEqual(audit._median_f32(values), 7.5)
        pop = audit._population_sd_f32(values)
        sample = audit._f32(math.sqrt(math.fsum((x - 7.5) ** 2 for x in values) / 13.0))
        self.assertEqual(pop, audit._f32(math.sqrt(16.25)))
        self.assertNotEqual(pop, sample)
        self.assertNotEqual(pop, audit._f32(math.fsum(values) / 14.0))


if __name__ == "__main__":
    unittest.main()
