"""Negative checks for the read-only native callback-capture audit."""

from __future__ import annotations

from pathlib import Path
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))
from audit_native_callback_capture_r41 import (
    PINS, audit, audit_hist_h_file, sha256, split_documents,
)


ROOT = Path(__file__).resolve().parents[2] / "analysis" / "native_report_r41"


class NativeCallbackCaptureAuditTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.raw = (ROOT / "native_hist_h_callback_stream.txt").read_bytes()
        cls.documents = split_documents(cls.raw)

    def rejected(self, document: bytes) -> None:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "mutated.xml"
            path.write_bytes(document)
            with self.assertRaises((ValueError, ET.ParseError)):
                audit_hist_h_file(path, document)

    def test_capture_and_cross_stream_relationships(self):
        report = audit(ROOT)
        self.assertEqual(len(report["hist_h_stream"]["documents"]), 3)
        self.assertTrue(all(x["exactly_equals_ALIGNED_h0_counts"]
                            for x in report["native_M"]["histogram_series_in_M"]))
        self.assertEqual(report["callback_log"]["writefile_by_tag"]["HIST_H"]["total_bytes"], len(self.raw))
        self.assertEqual(sha256((ROOT / "native_M.xml").read_bytes()), PINS["native_M.xml"])

    def test_mutated_printed_sigma_is_rejected(self):
        original = self.documents[0]
        mutated = original.replace(b"<S>0.460671</S>", b"<S>0.460672</S>", 1)
        self.assertNotEqual(original, mutated)
        self.rejected(mutated)

    def test_mutated_peak_summary_is_rejected(self):
        original = self.documents[0]
        mutated = original.replace(b"<vMax>18497.000000</vMax>", b"<vMax>18498.000000</vMax>", 1)
        self.assertNotEqual(original, mutated)
        self.rejected(mutated)

    def test_missing_bin_is_rejected(self):
        original = self.documents[0]
        marker = b'<V h="0" n="255">0.000000</V>'
        self.assertEqual(original.count(marker), 2)  # ALIGNED and UNALIGNED
        self.rejected(original.replace(marker, b"", 1))

    def test_junk_between_or_before_documents_is_rejected(self):
        with self.assertRaises(ValueError):
            split_documents(self.raw + b"junk")
        with self.assertRaises((ValueError, ET.ParseError)):
            list(ET.fromstring(x) for x in split_documents(b"junk" + self.raw))


if __name__ == "__main__":
    unittest.main()
