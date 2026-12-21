"""Negative and frozen-result tests for the R80 candidate audit."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import unittest

import audit_f6_report_candidate_cpp_r80 as audit


class CandidateCppAuditTests(unittest.TestCase):
    def test_frozen_audit_recomputes_two_routes(self):
        frozen = audit.EVIDENCE / "audit.json"
        self.assertEqual(hashlib.sha256(frozen.read_bytes()).hexdigest(),
                         "61afbc9d49c201903a38eeb979b279796f09f9f870ef0a68b4624e03611d3844")
        result = audit.evaluate()
        self.assertEqual(result, json.loads(frozen.read_text(encoding="ascii")))
        self.assertEqual(result["pins_checked"], 11)
        self.assertEqual(set(result["routes"]), {"offline", "live"})
        for route in result["routes"].values():
            self.assertEqual(route["F6_bits"]["M"], "0x3E422316")
            self.assertEqual(route["F6_bits"]["S"], "0x3C46E944")
            self.assertEqual(route["F6_bits"]["Vi"], "0x3D8325D1")
            self.assertTrue(route["cpp_equals_independent_python"])
        self.assertFalse(result["native_compatible"])
        self.assertFalse(result["xml_generated"])

    def _copy_evidence(self) -> tuple[tempfile.TemporaryDirectory, Path]:
        temporary = tempfile.TemporaryDirectory(prefix=".r80-audit-neg-", dir=audit.ROOT / "portable/build")
        target = Path(temporary.name) / "evidence"
        shutil.copytree(audit.EVIDENCE, target)
        return temporary, target

    def test_one_candidate_ulp_is_rejected(self):
        temporary, target = self._copy_evidence()
        try:
            path = target / "live_candidate.json"
            candidate = json.loads(path.read_text(encoding="ascii"))
            candidate["F6"]["M"]["binary32_bits"] = "0x3E422317"
            path.write_text(json.dumps(candidate), encoding="ascii")
            with self.assertRaisesRegex(audit.AuditError, "C\\+\\+/Python M/S/Vi mismatch"):
                audit.evaluate_evidence(target)
        finally:
            temporary.cleanup()

    def test_one_published_tsv_value_is_rejected(self):
        temporary, target = self._copy_evidence()
        try:
            path = target / "offline_metrics.tsv"
            lines = path.read_text(encoding="ascii").splitlines()
            header = lines[0].split("\t")
            published, f6 = header.index("period_published"), header.index("f6")
            index = next(i for i in range(len(lines) - 1, 0, -1)
                         if lines[i].split("\t")[published] == "1")
            fields = lines[index].split("\t")
            fields[f6] = "0.1234567"
            lines[index] = "\t".join(fields)
            path.write_text("\n".join(lines) + "\n", encoding="ascii")
            with self.assertRaisesRegex(audit.AuditError, "C\\+\\+/Python M/S/Vi mismatch"):
                audit.evaluate_evidence(target)
        finally:
            temporary.cleanup()

    def test_one_byte_pin_change_is_rejected(self):
        original = audit.ROOT / "portable/web/normalized_f6_candidate.py"
        expected = audit.PINS["portable/web/normalized_f6_candidate.py"]
        audit.check_pin(original, expected)
        with tempfile.TemporaryDirectory(prefix=".r80-pin-neg-", dir=audit.ROOT / "portable/build") as td:
            altered = Path(td) / original.name
            data = bytearray(original.read_bytes())
            data[-1] ^= 1
            altered.write_bytes(data)
            with self.assertRaisesRegex(audit.AuditError, "pin mismatch"):
                audit.check_pin(altered, expected)


if __name__ == "__main__":
    unittest.main()
