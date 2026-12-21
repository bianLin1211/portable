#!/usr/bin/env python3
"""Negative tests for R84 delivery audit; edits only temporary copies."""
import hashlib
import importlib.util
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
AUDIT_PATH = HERE / "audit_report_groups_delivery_r84.py"
spec = importlib.util.spec_from_file_location("r84delivery", AUDIT_PATH)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)
ARCHIVE = ROOT / mod.REL
AUDIT_SHA = "1d370ab5a048a77cd955041be56ee2be68dd72b2e889fa4d90c3f7b74fc82184"
AUDIT_TOOL_SHA = "92d742cd88d2e26d13dd0333e9e3a5aac81da9d5d6135a30bc9045b105fdcaa3"


class AuditTests(unittest.TestCase):
    def test_pins_recompute_and_frozen_report(self):
        self.assertEqual(mod.sha(AUDIT_PATH.read_bytes()), AUDIT_TOOL_SHA)
        self.assertEqual(mod.sha((ARCHIVE / "audit.json").read_bytes()), AUDIT_SHA)
        frozen = json.loads((ARCHIVE / "audit.json").read_text())
        self.assertEqual(mod.audit(), frozen)
        self.assertEqual(set(frozen["routes"]), {"upload", "live", "offline_cpp", "live_cpp"})
        self.assertTrue(all(not r["native_compatible"] and not r["xml"] for r in frozen["routes"].values()))
        self.assertFalse(frozen["direct_cpp_legacy_warning_text_matches_current_python"])

    def _copy(self, tmp):
        dst = Path(tmp) / "archive"
        shutil.copytree(ARCHIVE, dst)
        return dst

    def test_one_changed_archive_byte_is_rejected_by_pin(self):
        with tempfile.TemporaryDirectory() as tmp:
            dst = self._copy(tmp)
            p = dst / "offline_groups.json"
            data = bytearray(p.read_bytes())
            data[-2] ^= 1
            p.write_bytes(data)
            with self.assertRaisesRegex(ValueError, "pin mismatch"):
                mod.audit(archive=dst)

    def test_changed_cpp_paired_result_is_rejected_semantically(self):
        with tempfile.TemporaryDirectory() as tmp:
            dst = self._copy(tmp)
            p = dst / "live_groups.json"
            d = json.loads(p.read_text())
            d["groups"]["M"]["F6"]["M"]["binary32_bits"] = "0x3E3682B3"
            p.write_text(json.dumps(d), encoding="utf-8")
            with self.assertRaisesRegex(AssertionError, "generated bits differ|direct C\\+\\+ paired result differs"):
                mod.audit(archive=dst, check_pins=False)

    def test_changed_http_candidate_is_rejected_semantically(self):
        with tempfile.TemporaryDirectory() as tmp:
            dst = self._copy(tmp)
            p = dst / "upload_measured_factor_candidates.json"
            d = json.loads(p.read_text())
            d["report_groups_candidate"]["groups"]["M1"]["F9"]["Vi"]["binary32_bits"] = "0x3E39F812"
            p.write_text(json.dumps(d), encoding="utf-8")
            with self.assertRaisesRegex(AssertionError, "generated bits differ|paired recomputation"):
                mod.audit(archive=dst, check_pins=False)

    def test_changed_published_f6_is_rejected_by_evidence_hash(self):
        with tempfile.TemporaryDirectory() as tmp:
            dst = self._copy(tmp)
            p = dst / "offline_metrics.tsv"
            lines = p.read_text(encoding="utf-8").splitlines()
            header = lines[0].split("\t")
            cols = [i for i in range(len(header)) if header[i] in ("f6", "period_published")]
            self.assertEqual(len(cols), 2)
            for i in range(1, len(lines)):
                cells = lines[i].split("\t")
                if cells[cols[1]] == "1":
                    cells[cols[0]] = "0.123456789"
                    lines[i] = "\t".join(cells)
                    break
            p.write_text("\n".join(lines) + "\n", encoding="utf-8")
            with self.assertRaisesRegex(AssertionError, "direct C\\+\\+ frame/TSV identity"):
                mod.audit(archive=dst, check_pins=False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
