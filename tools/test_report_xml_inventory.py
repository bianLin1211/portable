#!/usr/bin/env python3
"""Standalone synthetic-fixture tests for report_xml_inventory.py.

The test never reads the original zs/result capture tree.  It creates small
two-report XML fixtures in a temporary directory below this tools directory,
checks the measured output, then proves that a changed display value and a
missing report row are observable.
"""

from __future__ import annotations

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import report_xml_inventory as inventory  # noqa: E402


def write_report(path: Path, f6_s: float) -> None:
    f6_s = inventory.binary32(f6_s)
    rows: list[dict[str, float]] = []
    for ordinal in range(len(inventory.VENDOR_METRICS)):
        values = {field: 0.0 for field in inventory.NUMERIC_FIELDS}
        if inventory.RAW_FIRST <= ordinal <= inventory.RAW_LAST:
            values.update(M=2.0, S=1.0, Vi=0.5, BMin=-0.125, CMin=0.0,
                          BMax=0.75, CMax=0.875)
            if ordinal == 25:
                # A signed raw ratio: both numerator and result are negative.
                values.update(M=-2.0, S=1.0, Vi=-0.5)
            elif ordinal == 30:
                values.update(M=0.4, S=0.25, Vi=inventory.binary32(0.25 / 0.4))
            elif ordinal == 32:
                values.update(M=0.2, S=f6_s, Vi=inventory.binary32(f6_s / 0.2))
            elif ordinal == 35:
                m = inventory.binary32(f6_s * 10.0)
                s = inventory.binary32(f6_s * 2.0)
                values.update(M=m, S=s, Vi=inventory.binary32(s / m),
                              BMin=inventory.binary32(-m), CMin=0.0,
                              BMax=inventory.binary32(m * 2.0),
                              CMax=inventory.binary32(m * 2.0))
            elif ordinal == 41:
                # Zero mean is represented by zero Vi for this raw row.
                values.update(M=0.0, S=0.4, Vi=0.0)
        elif ordinal in inventory.PERCENT_ORDINALS:
            values.update(M=2.0, S=1.0, Vi=50.0)
        elif 13 <= ordinal <= 17:
            values.update(M=1.0, S=0.0, Vi=0.0)
        rows.append(values)
    for shown, raw_ordinal, _ in inventory.MIRRORS:
        for field in inventory.MIRROR_FIELDS:
            rows[shown][field] = inventory.binary32(rows[raw_ordinal][field] * 100.0)

    root = ET.Element("stat")
    for section in inventory.SECTION_TAGS:
        container = ET.SubElement(root, section)
        for ordinal, (metric_id, title) in enumerate(inventory.VENDOR_METRICS):
            item = ET.SubElement(container, "item")
            ET.SubElement(item, "title").text = title
            for field in inventory.NUMERIC_FIELDS:
                ET.SubElement(item, field).text = repr(rows[ordinal][field])
            ET.SubElement(item, "id").text = metric_id
    ET.ElementTree(root).write(path, encoding="utf-8", xml_declaration=True)


def invoke(root: Path, output: Path | None = None) -> subprocess.CompletedProcess[str]:
    command = [sys.executable, "-B", "-X", "utf8", str(HERE / "report_xml_inventory.py"), "--root", str(root)]
    if output is not None:
        command += ["--output", str(output)]
    return subprocess.run(command, capture_output=True, text=True, encoding="utf-8", check=False)


def run() -> None:
    with tempfile.TemporaryDirectory(prefix="vibra-report-inventory-test-") as temporary:
        root = Path(temporary)
        sdk = root / "sdk-alpha"
        skd = root / "skd-beta"
        sdk.mkdir()
        skd.mkdir()
        write_report(sdk / "fixture_M.xml", 0.15)
        write_report(skd / "fixture_M.xml", 0.18)
        # A malformed lookalike outside the documented prefixes is out of scope.
        unrelated = root / "notes"
        unrelated.mkdir()
        (unrelated / "not-vendor_M.xml").write_text("not XML", encoding="utf-8")

        output = root / "evidence.json"
        completed = invoke(root, output)
        assert completed.returncode == 0, completed.stderr
        stdout_completed = invoke(root)
        assert stdout_completed.returncode == 0, stdout_completed.stderr
        report = json.loads(stdout_completed.stdout)
        assert json.loads(output.read_text(encoding="utf-8")) == report
        assert not list(root.glob("*.tmp")), "atomic writer left a temporary file"
        assert report["schema"] == "vibra.vendor-report-row-inventory/v1"
        assert report["source"]["reports"] == 2
        assert report["source"]["windows"] == 6
        assert report["source"]["rows"] == 300
        assert report["source"]["unique_ids"] == 47
        assert len(report["rows"]) == 50
        assert report["structure"]["numeric_cells"] == 2100
        assert report["structure"]["all_numeric_cells_finite_binary32"] is True
        raw = report["relations"]["raw_factor_rows_Vi"]
        assert (raw["total"], raw["nonzero_M"], raw["exact_signed"], raw["zero_M"]) == (174, 168, 168, 6)
        assert raw["zero_M_with_zero_Vi"] == 6 and raw["mismatches"] == []
        percent = report["relations"]["percent_scale_rows_Vi_recomputed_from_displayed_M_S"]
        assert percent["total"] == 72 and percent["within_two_ulp"] == 72
        assert percent["max_abs_ulp"] <= 2 and percent["beyond_two_ulp"] == []
        shown = report["relations"]["all_shown_fields"]
        assert (shown["total"], shown["exact"], shown["within_two_ulp"]) == (126, 126, 126)
        f9 = report["relations"]["F9_raw_M_from_F6_raw_S"]
        assert (f9["total"], f9["exact"], f9["within_two_ulp"]) == (6, 6, 6)
        assert report["relations"]["F9_observed_enclosure"]["satisfied"] == 6

        # Change only one shown M field.  Its raw source and all other fields
        # stay fixed, so the output-level checks must notice the regression.
        source = sdk / "fixture_M.xml"
        tree = ET.parse(source)
        shown_m = list(tree.getroot().find("M"))[5].find("M")
        assert shown_m is not None
        shown_m.text = repr(inventory.binary32(float(shown_m.text) + 10.0))
        tree.write(source, encoding="utf-8", xml_declaration=True)
        changed = inventory.analyze(root)
        assert changed["relations"]["all_shown_fields"]["exact"] == 125
        assert changed["relations"]["shown_to_raw_non_F9"]["exact"] == 83
        assert changed["relations"]["shown_to_raw_F9"]["exact"] == 42
        assert len(changed["relations"]["all_shown_fields"]["mismatches"]) == 1
        assert len(changed["relations"]["percent_scale_rows_Vi_recomputed_from_displayed_M_S"]["beyond_two_ulp"]) == 1

        # A report with 49 rows in one section is rejected, not silently
        # shortened or padded.
        tree = ET.parse(source)
        section = tree.getroot().find("M")
        assert section is not None
        section.remove(list(section)[-1])
        tree.write(source, encoding="utf-8", xml_declaration=True)
        rejected = invoke(root)
        assert rejected.returncode == 1
        assert "REPORT_XML_INVENTORY_ERROR" in rejected.stderr
        assert "has 49 rows, expected 50" in rejected.stderr

    print("PASS report_xml_inventory: 2 synthetic reports, 6 windows, 300 rows; mutation and malformed-row rejection detected")


if __name__ == "__main__":
    run()
