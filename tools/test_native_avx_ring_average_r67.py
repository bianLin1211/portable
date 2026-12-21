#!/usr/bin/env python3
"""Regression and negative checks for the R67 read-only AVX ring replay."""
from __future__ import annotations

import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import audit_native_avx_ring_average_r67 as audit  # noqa: E402


class R67RingAuditTests(unittest.TestCase):
    def test_saved_baseline_and_unique_length(self) -> None:
        result = audit.audit_archive()
        saved = audit.ARCHIVE.parent / "native_avx_ring_average_r67" / "audit.json"
        self.assertEqual((json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8"),
                         saved.read_bytes())
        self.assertEqual(result["traced_module"], "Vibraimage_SDK/run/ViEngineAVX.dll")
        self.assertFalse(result["production_integrated"])
        self.assertEqual(len(result["verification"]["archive_pins"]), 6)
        self.assertEqual(len(result["verification"]["traced_module"]), 1)
        for run in ("run_a", "run_b"):
            r = result["runs"][run]
            self.assertEqual(r["predicted_bit_matches"], 1018)
            self.assertEqual(r["mismatch_call_indices"], [])
            self.assertEqual(r["zero_returns"], 30)
            self.assertEqual(r["nonzero_returns"], 988)
            self.assertEqual(r["unique_nonzero_return_bits"], 613)
            self.assertEqual(r["exact_fit_lengths_1_to_2048"], [100])
            self.assertEqual(r["per_context_nonzero_changes"], [471, 380])
            self.assertEqual(r["direct_F6_changes"], 230)
            self.assertEqual(r["direct_F6_fold_prefix_matches"], 11)
            self.assertEqual(r["first_nonzero_bits"], "0x3eb75cb4")
            self.assertEqual(r["final_return_bits"], "0x3d9198af")
        self.assertEqual(result["totals"], {"calls": 2036, "exact_return_bits": 2036, "mismatches": 0})

    def test_synthetic_shared_state_wrap_and_sentinel(self) -> None:
        b = audit._f32_bits
        sentinel = audit.FLT_MAX_BITS
        self.assertEqual(audit._replay([sentinel, sentinel], [0, 1], 100), [0, 0])
        self.assertEqual(audit._replay([b(1.0), b(3.0)], [0, 1], 100), [b(1.0), b(2.0)])
        self.assertEqual(audit._replay([b(1.0), b(2.0), b(3.0), b(4.0)], [0, 1, 0, 1], 2),
                         [b(1.0), b(1.5), b(2.5), b(3.5)])
        self.assertEqual(audit._replay([b(1.0), sentinel, b(3.0)], [0, 1, 0], 2),
                         [b(1.0), b(1.0), b(3.0)])

    def test_mutating_actual_entry_or_return_breaks_replay(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "native_avx_return_trace_r66"
            shutil.copytree(audit.ARCHIVE, dest)
            trace = dest / "run_a" / "avx_return_trace.tsv"
            original = trace.read_text(encoding="utf-8").splitlines()
            changed = original.copy()
            cols = changed[61].split("\t")  # sequence 60 / call 30: first nonzero input
            self.assertEqual(cols[3], "1052204212")
            cols[3] = str(audit._f32_bits(0.5))
            cols[4] = format(audit._bits_f32(int(cols[3])), ".9g")
            changed[61] = "\t".join(cols)
            trace.write_text("\r\n".join(changed) + "\r\n", encoding="utf-8", newline="")
            with self.assertRaisesRegex(audit.AuditError, "ring replay mismatch"):
                audit.audit_archive(root=audit.ROOT, archive=dest, verify_pins=False,
                                    verify_vendor=False, scan_lengths=False)
            trace.write_bytes((audit.ARCHIVE / "run_a" / "avx_return_trace.tsv").read_bytes())
            changed = original.copy()
            cols = changed[201].split("\t")  # sequence 200 / call 100, nonzero return
            self.assertNotEqual(int(cols[3]), 0)
            cols[3] = str(int(cols[3]) ^ 1)
            cols[4] = format(audit._bits_f32(int(cols[3])), ".9g")
            changed[201] = "\t".join(cols)
            trace.write_text("\r\n".join(changed) + "\r\n", encoding="utf-8", newline="")
            with self.assertRaisesRegex(audit.AuditError, "ring replay mismatch"):
                audit.audit_archive(root=audit.ROOT, archive=dest, verify_pins=False,
                                    verify_vendor=False, scan_lengths=False)

    def test_pin_mutations_are_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "native_avx_return_trace_r66"
            shutil.copytree(audit.ARCHIVE, dest)
            trace = dest / "run_b" / "avx_return_trace.tsv"
            raw = bytearray(trace.read_bytes())
            raw[-2] ^= 0x01
            trace.write_bytes(bytes(raw))
            with self.assertRaisesRegex(audit.AuditError, "pinned content mismatch"):
                audit.audit_archive(root=audit.ROOT, archive=dest, verify_pins=True,
                                    verify_vendor=False, scan_lengths=False)
            rel, (size, digest) = audit.AVX_PIN
            dll = Path(tmp) / "ViEngineAVX.dll"
            raw = bytearray((audit.ROOT / rel).read_bytes())
            raw[0] ^= 0x01
            dll.write_bytes(bytes(raw))
            with self.assertRaisesRegex(audit.AuditError, "pinned content mismatch"):
                audit._check_pin(dll, (size, digest))

    def test_wrong_window_does_not_reproduce_and_original_kept(self) -> None:
        parsed = audit._load_run(audit.ARCHIVE, "run_b")
        wrong = audit._replay(parsed["input_bits"], parsed["keys"], 101)
        actual = parsed["actual_return_bits"]
        self.assertGreater(sum(a != b for a, b in zip(wrong, actual)), 0)
        # Assigning every input to one buffer also reproduces this trace.  The
        # return values alone therefore do not identify RDX's two-buffer role;
        # that part comes from the instructions.  A block assignment, unlike
        # those constant assignments, is observably different.
        self.assertEqual(audit._replay(parsed["input_bits"], [0] * len(parsed["keys"]), 100), actual)
        block_keys = [int(i >= len(parsed["keys"]) // 2) for i in range(len(parsed["keys"]))]
        block = audit._replay(parsed["input_bits"], block_keys, 100)
        self.assertEqual(sum(a != b for a, b in zip(block, actual)), 508)
        self.assertEqual(audit._check_pin(audit.ARCHIVE / "run_b/avx_return_trace.tsv",
                                         audit.ARCHIVE_PINS["run_b/avx_return_trace.tsv"])["ok"], True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
