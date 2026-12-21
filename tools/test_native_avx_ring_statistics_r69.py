#!/usr/bin/env python3
"""Regression and negative checks for the R69 native ring-statistics model."""
from __future__ import annotations

import hashlib
import json
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import audit_native_avx_ring_statistics_r69 as audit  # noqa: E402

OUTPUT = audit.ROOT / "analysis/native_avx_ring_statistics_r69/audit.json"


class NativeAvxRingStatisticsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.report = audit.evaluate()
        cls.entries = None
        cls.keys = None

    def _parsed_inputs(self) -> None:
        if self.entries is not None:
            return
        text = (audit.ARCHIVE / "avx_return_trace.tsv").read_text(encoding="utf-8")
        rows = [line.split("\t") for line in text.splitlines()[1:]]
        entries = rows[::2]
        receiver = int(entries[0][6])
        self.entries = [int(row[3]) for row in entries]
        self.keys = [0 if int(row[7]) - receiver == 224 else 1 for row in entries]

    def test_saved_audit_reproduces_exact_report(self) -> None:
        saved = json.loads(OUTPUT.read_bytes())
        self.assertEqual(saved, self.report)
        self.assertEqual(saved["schema"], audit.SCHEMA)
        ring = saved["ring_model"]
        self.assertEqual(ring["entry_calls_replayed"], 1018)
        self.assertEqual(ring["mean_returns_exact"], 1018)
        self.assertEqual(ring["main_publications"], 230)
        self.assertEqual(ring["selected_ascending_physical_traversal_logical_rotation"], 8)
        self.assertEqual(ring["inferred_physical_initial_cursor_if_logical_zero_maps_to_first_write"], 92)
        direct = saved["direct_getter_change_runs"]
        self.assertEqual({k: v["positionwise_exact"] for k, v in direct.items()},
                         {"191": 231, "192": 230, "193": 231, "194": 230})
        self.assertTrue(all(v["all_exact"] for v in direct.values()))
        self.assertEqual(saved["rotation_scan"]["both_192_and_194_exact_rotations"], [8])
        encoded = (json.dumps(saved, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        self.assertEqual(hashlib.sha256(encoded).hexdigest(),
                         "ddf50de0042e93910717957cc8a63532e32c7d0f45ac4badafa7b5a9cdff9dda")

    def test_tampered_ring_entry_is_not_silently_accepted(self) -> None:
        self._parsed_inputs()
        original, _ = audit._replay_snapshots(self.entries, self.keys)
        changed = list(self.entries)
        # First main-path period.  Move it by a few binary32 ULPs, retaining a
        # finite positive input, then replay the same fixed-size ring.
        at = next(i for i, (bits, key) in enumerate(zip(changed, self.keys))
                  if key == 0 and bits != audit.FLT_MAX_BITS)
        self.assertEqual(changed[at], changed[at + 1])
        self.assertLess(changed[at], 0x7F7FFFFF)
        changed[at] += 4
        tampered, _ = audit._replay_snapshots(changed, self.keys)
        self.assertNotEqual(original, tampered)
        self.assertGreater(sum(a != b for a, b in zip(original, tampered)), 0)

    def test_static_machine_signature_tamper_is_rejected(self) -> None:
        path = audit.ROOT / "Vibraimage_SDK/run/ViEngineAVX.dll"
        original = path.read_bytes()
        audit._inspect_static(original)  # Positive control with the pinned DLL.
        pattern = bytes.fromhex(audit.SIGNATURES["statistics_prologue"][1])
        self.assertEqual(original.count(pattern), 1)
        mutated = bytearray(original)
        at = original.index(pattern)
        mutated[at + len(pattern) - 1] ^= 1
        with self.assertRaisesRegex(ValueError, "machine signature changed"):
            audit._inspect_static(bytes(mutated))

    def test_wrong_walk_order_breaks_second_ring_statistics(self) -> None:
        self._parsed_inputs()
        _, snapshots = audit._replay_snapshots(self.entries, self.keys)
        saved = json.loads(OUTPUT.read_bytes())
        trace_text = (audit.ARCHIVE / "avx_return_trace.tsv").read_text(encoding="utf-8")
        trace = audit.r68._audit_trace(trace_text, (audit.ARCHIVE / "probe.log").read_text(encoding="utf-8"))
        live = audit.r68._audit_live((audit.ARCHIVE / "live.tsv").read_text(encoding="utf-8"), trace)
        for rotation in (7, 9, 0, 92):
            candidate = audit._predict_getters(snapshots, rotation)
            check_192 = audit._compare_runs(live["change_run_bits_hex"]["192"],
                                             audit._poll_changes(0, candidate["192"]))
            check_194 = audit._compare_runs(live["change_run_bits_hex"]["194"],
                                             audit._poll_changes(0, candidate["194"]))
            # Neighboring rotations can fit one ring by coincidence (7 fits
            # only 192, 9 only 194 here), but none fits both rings.
            self.assertFalse(check_192["positionwise_exact"] == check_194["positionwise_exact"] == 230)
        # Only traversal starting at logical position 8 fits both rings across
        # all 100 rotations, so the match is not merely a fitted statistic.
        self.assertEqual(saved["rotation_scan"]["both_192_and_194_exact_rotations"], [8])

    def test_statistics_is_population_variance_and_order_sensitive(self) -> None:
        sentinel = audit.FLT_MAX
        # A frozen positive fixture whose binary32 accumulation is measurably
        # order-sensitive.  Reversing it changes the recovered sigma by one
        # ULP; a binary64/fsum or reordered implementation is not equivalent.
        values = [0.9098830690560391, 0.7944472770823499, 1.339884028470046,
                  1.5908218096584377, 0.4776713916958465, 1.9785234360203012,
                  1.2368247324697874, 0.028388209437940293, 0.19277515946030377,
                  1.4805962766733942, 0.14015068248208473, 0.6147153345355512]
        bits = audit._population_sigma_bits(tuple(values + [sentinel] * 88))
        self.assertEqual(bits, 0x3F1AE318)
        value = audit.r68._f32(bits)
        self.assertTrue(audit.math.isfinite(value) and value > 0.0)
        reversed_slots = list(reversed(values)) + [sentinel] * 88
        self.assertEqual(audit._population_sigma_bits(tuple(reversed_slots)), 0x3F1AE317)


if __name__ == "__main__":
    unittest.main()
