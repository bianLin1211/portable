#!/usr/bin/env python3
"""Regression and negative checks for the R75 read-only auditor."""
from __future__ import annotations
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_native_avx_scalar_slot_watch_r75 as audit


class ScalarSlotWatchAuditTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="vibra-r75-test-")
        self.addCleanup(self.temp.cleanup)
        base = Path(self.temp.name)
        self.root, self.archive = base / "root", base / "archive"
        (self.root / "Vibraimage_SDK/run").mkdir(parents=True)
        (self.root / "report_video").mkdir()
        self.archive.mkdir()
        shutil.copyfile(audit.ROOT / audit.AVX, self.root / audit.AVX)
        try:
            os.link(audit.ROOT / audit.STIMULUS, self.root / audit.STIMULUS)
        except OSError:
            shutil.copyfile(audit.ROOT / audit.STIMULUS, self.root / audit.STIMULUS)
        shutil.copytree(audit.ROOT / "analysis" / audit.RUN.rstrip("/"), self.archive / audit.RUN.rstrip("/"))
        self.run = self.archive / audit.RUN

    def evaluate_unpinned(self) -> dict:
        return audit.evaluate(self.root, self.archive, check_pins=False)

    def test_baseline_digest_and_machine_readable_claims(self) -> None:
        result = audit.evaluate(self.root, self.archive)
        data = (json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        self.assertEqual(hashlib.sha256(data).hexdigest(),
                         "f7a63b2e1383959e3b60fdf75c5e6f1442207ba1dea07df8dc808f072f1e6644")
        self.assertEqual(result["hardware_watch"]["events"], 512)
        self.assertEqual(result["publisher_crosscheck"]["entry_calls_before_watch_armed"], 4)
        self.assertEqual(result["overlap"]["new_capture_matches"], "7/7")
        self.assertFalse(result["overlap"]["scalar_cell_183"]["terminal_value_ever_observed_as_store"])

    def test_same_length_pin_tamper_is_rejected(self) -> None:
        path = self.run / "probe.log"
        data = bytearray(path.read_bytes())
        data[len(data) // 2] ^= 1
        path.write_bytes(data)
        with self.assertRaisesRegex(audit.AuditError, "pin mismatch"):
            audit.evaluate(self.root, self.archive)

    def test_injecting_terminal_bits_as_observed_store_is_rejected(self) -> None:
        path = self.run / "avx_scalar_watch_events.tsv"
        lines = path.read_text(encoding="utf-8").splitlines()
        cells = lines[-1].split("\t")
        self.assertEqual(cells[audit.WATCH_HEADER.index("cell_bits")], "0")
        cells[audit.WATCH_HEADER.index("cell_bits")] = "996178922"
        lines[-1] = "\t".join(cells)
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        with self.assertRaises(audit.AuditError):
            self.evaluate_unpinned()

    def test_changed_publisher_value_breaks_store_crosscheck(self) -> None:
        path = self.run / "avx_scalar_writer_trace.tsv"
        lines = path.read_text(encoding="utf-8").splitlines()
        rows = []
        for index, line in enumerate(lines[1:], 1):
            cells = line.split("\t")
            if cells[audit.WRITER_HEADER.index("kind")] == "0":
                rows.append(index)
                if len(rows) == 5:
                    column = audit.WRITER_HEADER.index("value_bits")
                    self.assertEqual(cells[column], "1065186953")
                    cells[column] = "1065186954"
                    lines[index] = "\t".join(cells)
                    break
        self.assertEqual(len(rows), 5)
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        with self.assertRaisesRegex(audit.AuditError, "stored value differs from publisher"):
            self.evaluate_unpinned()

    def test_changing_new_capture_terminal_value_is_rejected(self) -> None:
        path = self.run / "live.tsv"
        lines = path.read_text(encoding="utf-8").splitlines()
        changed = 0
        for index, line in enumerate(lines[1:], 1):
            cells = line.split("\t")
            if (cells[2], cells[3], cells[4]) == ("10009", "183", "996178922"):
                cells[4] = "996178923"
                lines[index] = "\t".join(cells)
                changed += 1
        self.assertEqual(changed, 83)
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        with self.assertRaisesRegex(audit.AuditError, "group terminal differs"):
            self.evaluate_unpinned()

    def test_vendor_store_machine_code_mutation_is_rejected(self) -> None:
        vendor = self.root / audit.AVX
        data = bytearray(vendor.read_bytes())
        at = audit.rva_offset(data, 0x371d94)
        self.assertEqual(data[at], 0xc5)
        data[at] = 0xc4
        vendor.write_bytes(data)
        with self.assertRaisesRegex(audit.AuditError, "unexpected slot store bytes"):
            self.evaluate_unpinned()


if __name__ == "__main__":
    unittest.main(verbosity=2)
