#!/usr/bin/env python3
"""Reproducibility and negative tests for R74; mutations stay in temp copies."""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import tempfile
import unittest
import audit_native_group10009_report_overlap_r74 as a

class ReportOverlapTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.archive = Path(self.tmp.name) / "analysis"
        for name in ("native_grouped_scalars_r61", "native_avx_scalar_writer_r73_run_a",
                     "native_avx_scalar_writer_r73_run_b"):
            shutil.copytree(a.ARCHIVE / name, self.archive / name)

    def tearDown(self):
        self.tmp.cleanup()

    def evaluate(self, pins=False):
        return a.evaluate(a.ROOT, self.archive, check_pins=pins)

    def test_baseline_pins_hash_and_counts(self):
        r = self.evaluate(pins=True)
        raw = (json.dumps(r, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode()
        self.assertEqual(hashlib.sha256(raw).hexdigest(),
                         "bef96c547d4ae7055301911ca92010c8fcdf568b97f134888d745364ad23d378")
        channels = r["r61_wide_capture"]["channels"]
        self.assertEqual([x["sub"] for x in channels], list(range(183, 195)))
        self.assertEqual([x["factor"] for x in channels],
                         ["F1X","F1D","F1","F2","F3","F4","F5X","F5","F6","F7","F8","F9"])
        for run in ("run_a", "run_b"):
            d = r["r73_two_captures"]["runs"][run]
            self.assertEqual(len(d["observed_group_terminals"]), 7)
            self.assertTrue(all(not x["terminal_in_normal_setter_183_args"]
                                for x in d["observed_group_terminals"] if x["sub"] != 183))
            self.assertEqual(len(d["direct_last_vs_report"]), 4)

    def test_same_size_pin_tamper_rejected(self):
        p = self.archive / a.RB / "native_M.xml"
        b = bytearray(p.read_bytes())
        b[-1] ^= 1
        p.write_bytes(b)
        with self.assertRaisesRegex(a.AuditError, "pin mismatch"):
            self.evaluate(pins=True)

    def test_one_ulp_report_change_breaks_f1x_overlap(self):
        p = self.archive / a.R61 / "native_M.xml"
        text = p.read_bytes().decode("utf-8")
        old = "0.0034253546036780"  # R61 normalized F1X.M, bits 3b607bea
        self.assertEqual(struct.unpack("<I", struct.pack("<f", float(old)))[0], 0x3b607bea)
        new = format(struct.unpack("<f", (0x3b607bea + 1).to_bytes(4, "little"))[0], ".16f")
        self.assertEqual(struct.unpack("<I", struct.pack("<f", float(new)))[0], 0x3b607beb)
        self.assertEqual(text.count(old), 1)
        p.write_bytes(text.replace(old, new).encode("utf-8"))
        with self.assertRaisesRegex(a.AuditError, "R61 sub183 != M.F1X"):
            self.evaluate()

    def test_live_final_poll_payload_is_not_tolerated(self):
        p = self.archive / a.RB / "live.tsv"
        lines = p.read_bytes().decode().splitlines()
        hits = 0
        for i, line in enumerate(lines):
            c = line.split("\t")
            if len(c) == 10 and c[2:4] == ["10009", "183"] and int(c[4]) == 0x3c85c4a0:
                c[4] = str(0x3c85c4a1)
                lines[i] = "\t".join(c)
                hits += 1
        self.assertEqual(hits, 63)
        p.write_bytes(("\n".join(lines) + "\n").encode())
        with self.assertRaisesRegex(a.AuditError, "terminal != native M.F1X"):
            self.evaluate()

    def test_duplicate_identifier_not_silently_deduplicated(self):
        r = self.evaluate()
        self.assertEqual(r["r61_wide_capture"]["report_top_item_counts"], {"M":50,"M1":50,"M2":50})
        # The audit deliberately resolves duplicate IDs to their later occurrence.
        self.assertIn("last occurrence", r["r61_wide_capture"]["duplicate_id_resolution"])
        self.assertEqual(r["r61_wide_capture"]["channels"][6]["terminal"]["bits_hex"], "3dc7b0dc")

if __name__ == "__main__":
    unittest.main(verbosity=2)
