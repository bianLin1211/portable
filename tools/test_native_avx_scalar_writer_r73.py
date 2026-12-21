#!/usr/bin/env python3
"""Negative and reproducibility checks; all mutations are in temporary copies."""
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import unittest

import audit_native_avx_scalar_writer_r73 as a

class ScalarWriterAuditTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.archive = Path(self.temp.name) / "analysis"
        for name in ("native_avx_scalar_writer_r73_run_a", "native_avx_scalar_writer_r73_run_b"):
            shutil.copytree(a.ARCHIVE / name, self.archive / name)

    def tearDown(self):
        self.temp.cleanup()

    def run_audit(self, check=False):
        return a.evaluate(a.ROOT, self.archive, check_pins=check)

    def edit_tsv(self, rel, predicate, column, transform):
        path = self.archive / rel
        lines = path.read_bytes().decode("utf-8").split("\r\n")
        hits = 0
        header = lines[0].split("\t")
        for i in range(1, len(lines) - 1):
            cols = lines[i].split("\t")
            row = dict(zip(header, cols))
            if predicate(row):
                j = header.index(column)
                cols[j] = str(transform(int(cols[j])))
                lines[i] = "\t".join(cols)
                hits += 1
        self.assertGreater(hits, 0)
        path.write_bytes("\r\n".join(lines).encode("utf-8"))

    def test_baseline_reproduces_and_counts(self):
        r = self.run_audit(check=True)
        data = (json.dumps(r, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
        self.assertEqual(hashlib.sha256(data).hexdigest(),
                         "ce34c7a0292214afc14dbdc0a94010cf1e98931aca853ec8f48cec569f644f70")
        b = r["run_b"]
        self.assertEqual((b["setter_id183_entries"], b["nonzero_args"], b["zero_args"]), (516, 509, 7))
        self.assertEqual(b["paired_setter_then_outer"], 509)
        self.assertEqual(r["polled_group_10009_sub_183"]["unexplained_final_hex"], "3c85c4a0")
        self.assertEqual((b["qpc_ticks"]["min"], b["qpc_ticks"]["median"], b["qpc_ticks"]["max"]),
                         (327, 352, 1497))

    def test_same_length_pin_tamper_rejected(self):
        p = self.archive / a.PREFIX_B / "avx_scalar_writer_trace.tsv"
        raw = bytearray(p.read_bytes())
        raw[0] ^= 1
        p.write_bytes(raw)
        with self.assertRaisesRegex(a.AuditError, "pin mismatch"):
            self.run_audit(check=True)
        with self.assertRaisesRegex(a.AuditError, "trace header"):
            self.run_audit(check=False)

    def test_outer_must_read_matching_new_cell(self):
        self.edit_tsv(str(Path(a.PREFIX_B) / "avx_scalar_writer_trace.tsv"),
                      lambda r: r["kind"] == "1" and r["sequence"] == "5",
                      "cell_before_bits", lambda x: x ^ 1)
        with self.assertRaisesRegex(a.AuditError, "outer observation"):
            self.run_audit()

    def test_clear_timestamp_cannot_become_nonzero(self):
        self.edit_tsv(str(Path(a.PREFIX_B) / "avx_scalar_writer_trace.tsv"),
                      lambda r: r["kind"] == "0" and r["sequence"] == "12",
                      "value_bits", lambda x: 1)
        with self.assertRaisesRegex(a.AuditError, "old cell|zero events|nonzero setter args"):
            self.run_audit()

    def test_narrow_run_argument_must_match_wide_setter(self):
        self.edit_tsv(str(Path(a.PREFIX_A) / "avx_scalar_writer_trace.tsv"),
                      lambda r: r["sequence"] == "10", "value_bits", lambda x: x ^ 1)
        with self.assertRaisesRegex(a.AuditError, "nonzero setter args"):
            self.run_audit()

    def test_poll_tail_is_not_silently_equated_to_setter_stream(self):
        path = self.archive / a.PREFIX_B / "live.tsv"
        lines = path.read_bytes().decode("utf-8").split("\r\n")
        changed = 0
        for i in range(1, len(lines) - 1):
            c = lines[i].split("\t")
            if c[2:4] == ["10009", "183"] and int(c[4]) == 0x3c85c4a0:
                c[4] = str(1020312030)
                lines[i] = "\t".join(c)
                changed += 1
        self.assertEqual(changed, 63)
        path.write_bytes("\r\n".join(lines).encode("utf-8"))
        with self.assertRaisesRegex(a.AuditError, "raw183|tail"):
            self.run_audit()

if __name__ == "__main__":
    unittest.main(verbosity=2)
