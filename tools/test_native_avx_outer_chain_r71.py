#!/usr/bin/env python3
"""Negative and reproducibility tests for the R71 readback audit."""

from __future__ import annotations

import copy
import hashlib
import importlib.util
import json
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
TOOL = HERE / "audit_native_avx_outer_chain_r71.py"
SPEC = importlib.util.spec_from_file_location("audit_r71", TOOL)
A = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(A)

EXPECTED_JSON_SHA256 = "9cae66f519cf555f9292544ea8c55e2d44acbd1cf290f39e5a01f2c1c1b08ead"


def _encoded(result: dict) -> bytes:
    return (json.dumps(result, indent=2, ensure_ascii=True) + "\n").encode("utf-8")


class OuterChainTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.files = A._verify_pins(A.ROOT, A.ARCHIVE)
        cls.calls = A._parse_trace(cls.files["avx_outer_trace.tsv"].decode("ascii"))["calls"]
        cls.y = A._filter_first_second(cls.calls)
        cls.publications = A._replay_tracker(cls.calls, cls.y)["publications"]

    def test_baseline_reproducibility_and_exact_counts(self) -> None:
        result = A.evaluate()
        self.assertEqual(hashlib.sha256(_encoded(result)).hexdigest(), EXPECTED_JSON_SHA256)
        self.assertEqual(result["schema"], A.SCHEMA)
        self.assertEqual(result["trace"]["filter_exact"], 509)
        self.assertEqual(result["trace"]["publications"], 230)
        self.assertEqual(result["trace"]["pre_state_checks"], {
            "last": 509, "prevtime": 508, "prevzero": 504, "shared_state": 509})
        self.assertEqual(result["trace"]["active_taps_bits_hex"],
                         ["3f2391f2", "bfa391f2", "3f2391f2", "bf924d2f", "3ed35abb"])
        self.assertEqual(result["comparison"], {
            "191": {"native_changes": 230, "exact": 230, "length": 230},
            "192": {"native_changes": 229, "exact": 229, "length": 229},
            "193": {"native_changes": 230, "exact": 230, "length": 230},
            "194": {"native_changes": 229, "exact": 229, "length": 229},
        })
        self.assertEqual(result["replay"]["output_bits_hex"]["192"][0], "00000000")
        self.assertEqual(result["replay"]["output_bits_hex"]["194"][0], "00000000")
        self.assertEqual(result["replay"]["output_bits_hex"]["194"][1], "3efe7cb1")
        self.assertEqual(result["replay"]["output_bits_hex"]["194"][-1], "3b8930f1")

    def test_one_byte_pin_tamper_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            archive = root / "analysis" / A.ARCHIVE.name
            shutil.copytree(A.ARCHIVE, archive)
            (root / "report_video").mkdir()
            shutil.copyfile(A.ROOT / "report_video" / "sxt_640x480.avi",
                            root / "report_video" / "sxt_640x480.avi")
            path = archive / "live.tsv"
            raw = bytearray(path.read_bytes())
            raw[0] ^= 1
            path.write_bytes(raw)
            with self.assertRaisesRegex(A.AuditError, r"live\.tsv SHA-256 differs from pin"):
                A.evaluate(root=root, archive=archive)

    def test_one_input_bit_change_breaks_filter_replay(self) -> None:
        mutated = copy.deepcopy(self.calls)
        mutated[100]["input_bits"] ^= 1
        mutated[100]["input"] = A._from_bits32(mutated[100]["input_bits"])
        wrong = A._filter_first_second(mutated)
        # Compare every predicted sample against the frozen native samples.
        native = [c["actual_output_bits"] for c in self.calls]
        differences = sum(x != y for x, y in zip(wrong, native))
        self.assertGreater(differences, 0)
        self.assertEqual(sum(x == y for x, y in zip(self.y, native)), len(native))

    def test_reset_is_required_and_scale_clamp_is_bits_accurate(self) -> None:
        with mock.patch.object(A, "RESET_CALL", 999):
            with self.assertRaisesRegex(A.AuditError, r"native last_filtered differs before call 4"):
                A._replay_tracker(self.calls, self.y)
        self.assertEqual(A._sig_scale(0x00000000), 0x00000000)
        self.assertEqual(A._sig_scale(0x3D000000), 0x3EA00000)
        self.assertEqual(A._sig_scale(0x3E000000), 0x3F800000)
        self.assertEqual(A._sig_scale(0x3F000000), 0x3F800000)

    def test_native_sequence_wrong_one_value_is_not_accepted(self) -> None:
        live = A._parse_live(self.files["live.tsv"].decode("ascii"))
        for key in (191, 192, 193, 194):
            predicted = [p[str(key)] for p in self.publications]
            if key in (192, 194):
                predicted = predicted[1:]
            observed = list(live["changes"][key])
            self.assertEqual(observed, predicted)
            bad = list(observed)
            bad[7] ^= 1
            self.assertLess(sum(a == b for a, b in zip(bad, predicted)), len(predicted))


if __name__ == "__main__":
    unittest.main(verbosity=2)
