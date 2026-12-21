#!/usr/bin/env python3
"""Negative regression checks for R96. Mutates only disposable copies."""
from __future__ import annotations

import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import tempfile
import unittest


TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parents[1]
spec = importlib.util.spec_from_file_location("audit_r96", TOOLS / "audit_native_avx_f1x_kernel_r96.py")
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)
ARCHIVE = audit.ARCHIVE
AUDIT_SHA256 = "93d90fbe89e6847b5a33cd0ef49b7990b72e74a4faaed21420bd2be44bf9b629"


class KernelEvidenceR96(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._tmp = tempfile.TemporaryDirectory(prefix="vibra-r96-negative-", dir=ROOT / "portable/build")
        cls.copy_root = Path(cls._tmp.name) / "copy"
        for rel in list(audit.EXTERNAL_PINS) + [ARCHIVE]:
            target = cls.copy_root / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            if (ROOT / rel).is_dir():
                shutil.copytree(ROOT / rel, target)
            else:
                shutil.copy2(ROOT / rel, target)

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def edit_result_file(self, rel, change):
        target = self.copy_root / rel
        original = target.read_bytes()
        try:
            payload = json.loads(original.decode("ascii"))
            change(payload)
            text = json.dumps(payload, indent=2).replace("\n", "\r\n").encode("ascii")
            # Keep the unprotected negative-copy byte length stable while
            # changing the parsed value. JSON whitespace padding is valid.
            self.assertLessEqual(len(text), len(original))
            text = text[:-1] + b" " * (len(original) - len(text)) + b"}"
            self.assertEqual(len(text), len(original))
            target.write_bytes(text)
            with self.assertRaises(audit.AuditError):
                audit.audit_root(self.copy_root, check_pin_values=False)
        finally:
            target.write_bytes(original)

    def test_01_frozen_baseline_recomputes_same_audit(self):
        original = audit.audit_root(ROOT)
        frozen = (ROOT / ARCHIVE / "audit.json").read_bytes()
        self.assertEqual(hashlib.sha256(frozen).hexdigest(), AUDIT_SHA256)
        self.assertEqual(original, json.loads(frozen.decode("utf-8")))
        self.assertEqual(original["replay_archive"]["sums_and_counts_bit_equal"], 8)
        self.assertEqual(original["replay_archive"]["history_output_bytes_equal"], 8)
        self.assertEqual(original["publications"]["raw_runs"], 509)
        self.assertFalse(original["publications"]["terminal_is_raw"])

    def test_02_replay_snapshot_one_ulp_changes_are_rejected(self):
        rel = ARCHIVE + "/replay_results.json"
        for key in ("native_words", "independent_words"):
            def corrupt(payload, key=key):
                w = payload["results"][3][key]
                w[1] = f"{int(w[1], 16) ^ 1:08x}"
            with self.subTest(key=key):
                self.edit_result_file(rel, corrupt)

    def test_03_ratio_and_history_claims_are_checked(self):
        rel = ARCHIVE + "/replay_results.json"
        def ratio(payload):
            q = payload["results"][0]
            q["independent_ratio_bits"] = f"{int(q['independent_ratio_bits'], 16) ^ 1:08x}"
        def history(payload):
            # Swap the parsed check flags without changing serialized length;
            # the earlier snapshot still claims a mismatch, later one a match.
            payload["results"][7]["history_equal"] = False
        for change in (ratio, history):
            with self.subTest(change=change.__name__):
                self.edit_result_file(rel, change)

    def test_04_changed_raw_input_or_live_terminal_is_rejected_by_pin(self):
        for rel, old, new in ((ARCHIVE + "/native_kernel_input_0.f32", b"\x00\x00\x00\x00", b"\x00\x00\x80\x3f"),
                              (ARCHIVE + "/native_kernel_history_after_100.f32", b"\x00\x00\x00\x00", b"\x00\x00\x80\x3f")):
            target = self.copy_root / rel
            original = target.read_bytes()
            try:
                self.assertIn(old, original)
                target.write_bytes(original.replace(old, new, 1))
                with self.assertRaisesRegex(audit.AuditError, "pin mismatch"):
                    audit.audit_root(self.copy_root)
            finally:
                target.write_bytes(original)

    def test_05_never_treat_final_live_value_as_kernel_raw(self):
        rel = ARCHIVE + "/live.tsv"
        target = self.copy_root / rel
        original = target.read_bytes()
        try:
            changed = original.replace(b"\t1015399584\t", b"\t1020312030\t", 1)
            self.assertNotEqual(changed, original)
            target.write_bytes(changed)
            with self.assertRaises(audit.AuditError):
                audit.audit_root(self.copy_root)
        finally:
            target.write_bytes(original)


if __name__ == "__main__":
    unittest.main()
