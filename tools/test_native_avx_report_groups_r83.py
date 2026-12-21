#!/usr/bin/env python3
"""Negative tests for the R83 report-group audit; originals stay read-only."""

from __future__ import annotations

import csv
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import audit_native_avx_report_groups_r83 as audit

EXPECTED_AUDIT_SHA = "ccd4c1dc812bb2a8fc46a746d544bdfefd85852f53efd77e199598896c5242d0"
ORIGINAL_ROOT = audit.ROOT
ORIGINAL_R83 = audit.R83
ORIGINAL_R78 = audit.R78


def write_json(audit_data: dict) -> str:
    return json.dumps(audit_data, indent=2, ensure_ascii=False) + "\n"


class ReportGroupsAuditTests(unittest.TestCase):
    def setUp(self) -> None:
        audit.ROOT, audit.R83, audit.R78 = ORIGINAL_ROOT, ORIGINAL_R83, ORIGINAL_R78

    def tearDown(self) -> None:
        audit.ROOT, audit.R83, audit.R78 = ORIGINAL_ROOT, ORIGINAL_R83, ORIGINAL_R78

    def temp_tree(self) -> tuple[tempfile.TemporaryDirectory, Path, Path]:
        temporary = tempfile.TemporaryDirectory(prefix="vibra-r83-test-")
        root = Path(temporary.name)
        run = root / "analysis" / ORIGINAL_R83.name
        shutil.copytree(ORIGINAL_R83, run)
        r78 = root / "analysis" / ORIGINAL_R78.name
        r78.mkdir()
        for name in ("avx_scalar_watch_events.tsv", "native_M.xml"):
            shutil.copy2(ORIGINAL_R78 / name, r78 / name)
        r81 = root / "analysis/native_avx_f9_report_specialization_r81"
        r81.mkdir(parents=True)
        shutil.copy2(ORIGINAL_ROOT / r81.relative_to(root) / "audit.json", r81 / "audit.json")
        return temporary, root, run

    def test_frozen_audit_and_relations(self) -> None:
        actual_path = ORIGINAL_R83 / "audit.json"
        self.assertEqual(audit.sha(actual_path), EXPECTED_AUDIT_SHA)
        frozen = json.loads(actual_path.read_text(encoding="utf-8"))
        observed = audit.evaluate()
        self.assertEqual(write_json(observed), actual_path.read_text(encoding="utf-8"))
        self.assertEqual(observed["schema"], audit.SCHEMA)
        self.assertEqual(observed["arithmetic"]["arithmetic_relations_verified"], 27)
        self.assertEqual(sum(observed["pins"].values()), 19)
        self.assertEqual(len(observed["events"]["raw_f9_bits"]), 28)
        self.assertEqual(observed["arithmetic"]["groups"]["M1"]["raw_f9"]["sigma_hex"], "0x3916BD07")
        self.assertEqual(observed["arithmetic"]["xml"], frozen["arithmetic"]["xml"])
        self.assertEqual(len({r for r in observed["arithmetic"]["xml"]["F9"]["M"].values()}), 3)

    def test_tampered_raw_file_is_rejected_by_pin(self) -> None:
        temporary, root, run = self.temp_tree()
        try:
            log = run / "probe.log"
            data = bytearray(log.read_bytes())
            data[0] ^= 1
            log.write_bytes(data)
            with self.assertRaisesRegex(ValueError, "R83 SHA-256 mismatch: probe.log"):
                audit.evaluate(root=root)
        finally:
            temporary.cleanup()

    def test_tampered_probe_source_is_rejected_by_pin(self) -> None:
        temporary, root, run = self.temp_tree()
        try:
            source = run / "r83-probe.cpp"
            data = bytearray(source.read_bytes())
            data[100] ^= 1
            source.write_bytes(data)
            with self.assertRaisesRegex(ValueError, "R83 SHA-256 mismatch: r83-probe.cpp"):
                audit.evaluate(root=root)
        finally:
            temporary.cleanup()

    def test_tampered_f9_producer_value_is_rejected_by_arithmetic(self) -> None:
        temporary, root, run = self.temp_tree()
        try:
            audit.R78 = root / "analysis" / ORIGINAL_R78.name
            path = run / "avx_scalar_watch_events.tsv"
            with path.open(encoding="utf-8", newline="") as stream:
                reader = csv.DictReader(stream, delimiter="\t")
                headings = reader.fieldnames
                rows = list(reader)
            rows[1]["source2"] = str(0x3B800000)
            with path.open("w", encoding="utf-8", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=headings, delimiter="\t", lineterminator="\n")
                writer.writeheader()
                writer.writerows(rows)
            with self.assertRaisesRegex(ValueError, "F9 raw own sigma mismatch for M"):
                audit.audit_arithmetic(run)
        finally:
            temporary.cleanup()

    def test_tampered_f6_producer_value_is_rejected_by_arithmetic(self) -> None:
        temporary, root, run = self.temp_tree()
        try:
            audit.R78 = root / "analysis" / ORIGINAL_R78.name
            path = audit.R78 / "avx_scalar_watch_events.tsv"
            with path.open(encoding="utf-8", newline="") as stream:
                reader = csv.DictReader(stream, delimiter="\t")
                headings = reader.fieldnames
                rows = list(reader)
            first = next(row for row in rows if int(row["source2"]))
            first["source2"] = str(0x3F800000)
            with path.open("w", encoding="utf-8", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=headings, delimiter="\t", lineterminator="\n")
                writer.writeheader()
                writer.writerows(rows)
            with self.assertRaisesRegex(ValueError, "F6 raw median/sigma mismatch for M"):
                audit.audit_arithmetic(run)
        finally:
            temporary.cleanup()

    def _flip_xml(self, path: Path, group: str, tag: str, normalized: bool, field: str) -> None:
        target_id = "VI_VAR_STAT_RES_F6" if tag == "F6" else "VI_VAR_STAT_RES_F9"
        tree = ET.parse(path)
        matches = []
        for item in tree.getroot().find(group):
            fields = {child.tag: (child.text or "").strip() for child in item}
            if fields.get("id") == target_id and (float(fields["BMin"]) < 1.0) == normalized:
                matches.append(item)
        self.assertEqual(len(matches), 1)
        element = matches[0].find(field)
        value = float(element.text)
        element.text = repr(audit.f32(audit.bits(value) + 1))
        tree.write(path, encoding="utf-8", xml_declaration=True)

    def test_tampered_r83_xml_f9_m_one_ulp_is_rejected(self) -> None:
        temporary, root, run = self.temp_tree()
        try:
            audit.R78 = root / "analysis" / ORIGINAL_R78.name
            self._flip_xml(run / "native_M.xml", "M", "F9", True, "M")
            with self.assertRaisesRegex(ValueError, "R83 native XML normalized bits mismatch: F9/M"):
                audit.audit_arithmetic(run)
        finally:
            temporary.cleanup()

    def test_tampered_r78_percentage_one_ulp_is_rejected(self) -> None:
        temporary, root, run = self.temp_tree()
        try:
            audit.R78 = root / "analysis" / ORIGINAL_R78.name
            self._flip_xml(audit.R78 / "native_M.xml", "M1", "F6", False, "S")
            with self.assertRaisesRegex(ValueError, "R78 native XML percentage bits mismatch: F6/M1"):
                audit.audit_arithmetic(run)
        finally:
            temporary.cleanup()


if __name__ == "__main__":
    unittest.main(verbosity=2)
