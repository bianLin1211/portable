#!/usr/bin/env python3
"""Baseline and negative tests for the read-only R50 value evidence audit."""
from __future__ import annotations

import csv
import io
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parents[1]
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import audit_native_callback_values_r50 as audit


class NativeCallbackValuesR50Tests(unittest.TestCase):
    def copies(self) -> tuple[tempfile.TemporaryDirectory, Path, Path]:
        temporary = tempfile.TemporaryDirectory(prefix="vibra-r50-test-")
        self.addCleanup(temporary.cleanup)
        src = ROOT / "analysis" / "native_callback_values_r50"
        dest = Path(temporary.name) / "evidence"
        shutil.copytree(src, dest)
        return temporary, src, dest

    def test_pinned_baseline_exact_hits(self) -> None:
        result = audit.audit()
        self.assertEqual(result["summary"], {
            "runs": 2, "rows": 10974, "grouped_report_hits": 6,
            "direct_report_hits": 0, "verify_pins": True,
        })
        a = result["runs"]["run_a"]
        b = result["runs"]["run_b"]
        self.assertEqual([(x["poll"], x["ms"], x["id"], x["sub_id"], x["bits"]) for x in a["normalized_F6_F9_hits"]["M/VI_VAR_STAT_RES_F6/M"]],
                         [(174, 32922, 10009, 191, "0x3e43da8a"), (175, 33015, 10009, 191, "0x3e43da8a")])
        self.assertEqual([(x["poll"], x["ms"], x["id"], x["sub_id"], x["bits"]) for x in b["normalized_F6_F9_hits"]["M/VI_VAR_STAT_RES_F9/M"]],
                         [(174, 32922, 10009, 194, "0x3e12857f"), (175, 33016, 10009, 194, "0x3e12857f")])
        self.assertEqual(a["hist_h_documents"][0]["blocks"]["VI_VAR_HIST_N_B0"]["vMax"], "18497.000000")
        self.assertEqual(b["exploratory_grouped_histogram_named_reads"]["145"]["grouped_nonzero_polls"], 166)
        saved = json.loads((ROOT / "analysis" / "native_callback_values_r50" / "audit.json").read_text(encoding="utf-8"))
        self.assertEqual(result, saved)

    def test_one_ulp_report_value_change_is_rejected(self) -> None:
        _temporary, _src, dest = self.copies()
        path = dest / "run_b_M.xml"
        text = path.read_bytes()
        old = b"<M>0.1912633478641510</M>"
        changed = struct.unpack("<f", struct.pack("<I", 0x3e43da8b))[0]
        self.assertEqual(text.count(old), 1)
        new = f"<M>{changed:.16f}</M>".encode("ascii")
        path.write_bytes(text.replace(old, new))
        with self.assertRaisesRegex(ValueError, "unexpected exact hits for M/VI_VAR_STAT_RES_F6/M"):
            audit.audit(dest, verify_pins=False)

    def test_replacing_grouped_finalize_sample_with_direct_is_rejected(self) -> None:
        _temporary, _src, dest = self.copies()
        path = dest / "run_b_values.tsv"
        reader = csv.DictReader(io.StringIO(path.read_text(encoding="ascii"), newline=""), delimiter="\t")
        rows = list(reader)
        direct = next(r for r in rows if r["poll"] == "174" and r["id"] == "191" and r["sub_id"] == "0")
        grouped = next(r for r in rows if r["poll"] == "174" and r["id"] == "10009" and r["sub_id"] == "191")
        self.assertNotEqual(direct["bits"], grouped["bits"])
        grouped["bits"], grouped["f32"] = direct["bits"], direct["f32"]
        out = io.StringIO(newline="")
        writer = csv.DictWriter(out, fieldnames=audit.FIELDS, delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
        path.write_bytes(out.getvalue().encode("ascii"))
        with self.assertRaisesRegex(ValueError, "unexpected exact hits for M/VI_VAR_STAT_RES_F6/M"):
            audit.audit(dest, verify_pins=False)

    def test_changed_direct_value_to_report_is_rejected(self) -> None:
        _temporary, _src, dest = self.copies()
        path = dest / "run_a_values.tsv"
        reader = csv.DictReader(io.StringIO(path.read_text(encoding="ascii"), newline=""), delimiter="\t")
        rows = list(reader)
        grouped = next(r for r in rows if r["poll"] == "174" and r["id"] == "10009" and r["sub_id"] == "191")
        direct = next(r for r in rows if r["poll"] == "174" and r["id"] == "191" and r["sub_id"] == "0")
        self.assertNotEqual(direct["bits"], grouped["bits"])
        direct["bits"], direct["f32"] = grouped["bits"], grouped["f32"]
        out = io.StringIO(newline="")
        writer = csv.DictWriter(out, fieldnames=audit.FIELDS, delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
        path.write_bytes(out.getvalue().encode("ascii"))
        with self.assertRaisesRegex(ValueError, "unexpected exact hits for M/VI_VAR_STAT_RES_F6/M"):
            audit.audit(dest, verify_pins=False)

    def test_appended_tail_after_hist_documents_is_rejected(self) -> None:
        _temporary, _src, dest = self.copies()
        data = (dest / "run_a_hist_h_stream.txt").read_bytes()
        with self.assertRaises(ET.ParseError):
            audit.parse_hist(data + b"junk")

    def test_nonzero_hist_printed_field_matching_a_sample_is_rejected(self) -> None:
        _temporary, _src, dest = self.copies()
        path = dest / "run_a_hist_h_stream.txt"
        # A sampled distinct float is 100.0 (0x42c80000), carried by the VI_FILTER_F6_N probe.
        # Putting that binary32 into a computed hist statistic must trigger the no-match check.
        old = b"<vMax>18497.000000</vMax>"
        new = b"<vMax>100.00000000</vMax>"
        self.assertEqual(len(old), len(new))
        self.assertEqual(path.read_bytes().count(old), 1)
        path.write_bytes(path.read_bytes().replace(old, new))
        with self.assertRaisesRegex(ValueError, "nonzero printed HIST_H fields unexpectedly equal sampled floats"):
            audit.audit(dest, verify_pins=False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
