#!/usr/bin/env python3
"""Negative tests for the read-only R52 native scalar callback audit."""
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from audit_native_callback_values_r52 import DEFAULT_EVIDENCE, audit


class CallbackAuditTests(unittest.TestCase):
    def test_pinned_fixture_and_saved_result(self):
        result = audit()
        saved = json.loads((DEFAULT_EVIDENCE / "audit.json").read_text(encoding="utf-8"))
        self.assertEqual(result, saved)
        self.assertEqual(result["window_scan"]["joint_mean_sd_hits"], [])
        self.assertEqual(result["conclusion"]["production_acceptance"], "0/2")
        self.assertEqual(result["native_measurement"]["M.F6"]["M_bits"], "0x3e43da8a")

    def _tampered(self, name, old, new):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        for item in DEFAULT_EVIDENCE.iterdir():
            if item.is_file() and item.name != "audit.json":
                shutil.copyfile(item, root / item.name)
        target = root / name
        data = target.read_bytes()
        self.assertIn(old, data)
        target.write_bytes(data.replace(old, new, 1))
        return root

    def test_changed_recorded_float_bits_rejected(self):
        root = self._tampered("callback_values.csv", b"1042927332\t0.165828288", b"1042927332\t0.175828288")
        with self.assertRaisesRegex(ValueError, "printed f32 does not encode"):
            audit(root, verify_pins=False)

    def test_modified_native_m_rejected(self):
        root = self._tampered("native_M.xml", b"<M>0.1912633478641510</M>", b"<M>0.1922633478641510</M>")
        with self.assertRaisesRegex(ValueError, "native factor bits changed"):
            audit(root, verify_pins=False)

    def test_aligned_hist_disagreement_rejected(self):
        root = self._tampered("native_hist_h_callback_stream.txt", b'<V h="0" n="0">0.000000</V>', b'<V h="0" n="0">1.000000</V>')
        with self.assertRaisesRegex(ValueError, "aligned and unaligned"):
            audit(root, verify_pins=False)

    def test_out_of_order_callbacks_rejected(self):
        root = self._tampered("callback_values.csv", b"\r\n14937\t191\t0\t0", b"\r\n14938\t191\t0\t0")
        with self.assertRaisesRegex(ValueError, "invalid callback order"):
            audit(root, verify_pins=False)

    def test_bad_pin_rejected(self):
        root = self._tampered("bridge.log", b"action pulsed", b"action pause!")
        with self.assertRaisesRegex(ValueError, "pin mismatch"):
            audit(root)


if __name__ == "__main__":
    unittest.main(verbosity=2)
