#!/usr/bin/env python3
"""Focused positive and negative checks for the R51 read-only native scale audit."""
from __future__ import annotations

import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_native_measurement_scale_r51 as audit


def synthetic_group(root: ET.Element, name: str) -> ET.Element:
    group = ET.SubElement(root, name)
    base = {
        "F5X": {"M": 0.1, "S": 0.02, "Vi": 0.05},
        "F6": {"M": 0.2, "S": 0.014, "Vi": 0.07},
        "F9": {"M": 0.0, "S": 0.03, "Vi": 0.19},
    }
    for target in base:
        base[target] = {field: audit.binary32(value) for field, value in base[target].items()}
    base["F9"]["M"] = audit.binary32(base["F6"]["S"] * 10.0)
    seen = set()
    for identifier in audit.EXPECTED_IDS:
        target = identifier.removeprefix("VI_VAR_STAT_RES_")
        row = ET.SubElement(group, "item")
        ET.SubElement(row, "id").text = identifier
        for field in audit.FIELDS:
            if target in audit.TARGETS:
                value = base[target][field] if target in seen else audit.binary32(base[target][field] * 100.0)
            else:
                value = 0.0
            ET.SubElement(row, field).text = repr(value)
        if target in audit.TARGETS:
            seen.add(target)
    return group


def synthetic_document(directory: Path) -> Path:
    root = ET.Element("stat")
    for group in audit.GROUPS:
        synthetic_group(root, group)
    path = directory / "native.xml"
    ET.ElementTree(root).write(path, encoding="utf-8", xml_declaration=True)
    return path


class NativeScaleAuditTests(unittest.TestCase):
    def test_pinned_real_captures(self) -> None:
        paths = [audit.ROOT / path for path in audit.PINNED]
        result = audit.audit(paths, audit.ROOT / audit.PORTABLE_BASELINE, pinned=True)
        self.assertEqual(result["document_count"], 3)
        self.assertEqual(result["group_count"], 9)
        self.assertEqual(result["scale_triplets_verified"], 27)
        self.assertEqual(result["scale_fields_verified"], 81)
        self.assertEqual(result["native_f9m_relation_rows"], 9)
        self.assertTrue(result["native_f6f9_base_tables_identical_across_documents"])
        self.assertFalse(result["native_base_groups_identical_across_documents"])
        diagnostic = result["portable_baseline_diagnostic"]
        self.assertEqual(diagnostic["exact_matches"], 0)
        self.assertEqual(diagnostic["entries"]["F6.S"]["portable"]["binary32_bits"], "0x3DA9E595")
        self.assertEqual(diagnostic["entries"]["F9.M"]["native_M_base"]["binary32_bits"], "0x3E12857F")

    def test_companion_not_exact_x100_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = synthetic_document(Path(tmp))
            tree = ET.parse(path)
            row = tree.getroot().find("M")[5]
            value = float(row.findtext("M"))
            row.find("M").text = repr(audit.binary32(value * 1.00001))
            tree.write(path, encoding="utf-8", xml_declaration=True)
            with self.assertRaisesRegex(audit.AuditError, "not binary32.base \\* 100"):
                audit.analyze_document(path)

    def test_f9m_relation_uses_exact_binary32(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = synthetic_document(Path(tmp))
            tree = ET.parse(path)
            rows = list(tree.getroot().find("M"))
            f6_rows = [r for r in rows if r.findtext("id") == "VI_VAR_STAT_RES_F6"]
            changed = audit.binary32(float(f6_rows[1].findtext("S")) + 0.0001)
            f6_rows[1].find("S").text = repr(changed)
            f6_rows[0].find("S").text = repr(audit.binary32(changed * 100.0))
            tree.write(path, encoding="utf-8", xml_declaration=True)
            with self.assertRaisesRegex(audit.AuditError, "F9.M is not binary32"):
                audit.analyze_document(path)

    def test_missing_duplicate_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = synthetic_document(Path(tmp))
            tree = ET.parse(path)
            row = next(r for r in tree.getroot().find("M") if r.findtext("id") == "VI_VAR_STAT_RES_F6")
            row.find("id").text = "VI_VAR_STAT_RES_OTHER"
            tree.write(path, encoding="utf-8", xml_declaration=True)
            with self.assertRaisesRegex(audit.AuditError, "unexpected id"):
                audit.analyze_document(path)

    def test_nonfinite_value_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = synthetic_document(Path(tmp))
            tree = ET.parse(path)
            tree.getroot().find("M")[0].find("M").text = "nan"
            tree.write(path, encoding="utf-8", xml_declaration=True)
            with self.assertRaisesRegex(audit.AuditError, "non-finite"):
                audit.analyze_document(path)


if __name__ == "__main__":
    unittest.main()
