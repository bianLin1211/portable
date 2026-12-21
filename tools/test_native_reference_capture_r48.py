#!/usr/bin/env python3
"""Regression tests for the read-only audit of a fresh vendor reference capture."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from audit_native_reference_capture import audit_capture

CAPTURE = Path(__file__).resolve().parents[2] / "analysis/native_reference_r48/capture"


def redigest(directory: Path) -> None:
    manifest = directory / "capture.json"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    for name in data["files"]:
        raw = (directory / name).read_bytes()
        data["files"][name] = {"bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}
    manifest.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


class FreshReferenceCaptureAudit(unittest.TestCase):
    def staged_copy(self, scratch: str) -> Path:
        target = Path(scratch) / "capture"
        shutil.copytree(CAPTURE, target)
        return target

    def test_fresh_capture_exact_relationships(self) -> None:
        report = audit_capture(CAPTURE)
        self.assertEqual(report["hist_h_document_count"], 3)
        self.assertEqual(report["hist_h_blocks"], 6)
        self.assertTrue(report["exact_relationships"]["m_fh_equals_hist_h_aligned_h0"])

    def test_mutated_value_without_manifest_update_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            target = self.staged_copy(scratch)
            path = target / "native_M.xml"
            raw = path.read_bytes()
            self.assertIn(b"<M>0.6748207211494446</M>", raw)
            path.write_bytes(raw.replace(b"<M>0.6748207211494446</M>", b"<M>0.6748207211494447</M>", 1))
            with self.assertRaisesRegex(ValueError, "declaration disagrees"):
                audit_capture(target)

    def test_mutated_printed_weighted_factor_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            target = self.staged_copy(scratch)
            path = target / "native_hist_h_callback_stream.txt"
            raw = path.read_bytes()
            self.assertIn(b"<M>1.347191</M>", raw)
            path.write_bytes(raw.replace(b"<M>1.347191</M>", b"<M>1.347192</M>", 1))
            redigest(target)
            with self.assertRaisesRegex(ValueError, "weighted statistic disagrees"):
                audit_capture(target)

    def test_one_aligned_count_changed_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            target = self.staged_copy(scratch)
            path = target / "native_hist_h_callback_stream.txt"
            raw = path.read_bytes()
            pattern = rb'(<V h="0" n=")([1-9][0-9]*)(">)'
            mutated, count = re.subn(pattern, lambda match: match.group(1) + str(int(match.group(2)) + 13).encode("ascii") + match.group(3), raw, count=1)
            self.assertEqual(count, 1)
            path.write_bytes(mutated)
            redigest(target)
            with self.assertRaises(ValueError):
                audit_capture(target)

    def test_mutated_native_FH_without_hist_change_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            target = self.staged_copy(scratch)
            path = target / "native_M.xml"
            raw = path.read_bytes()
            # Histogram values are printed as floats; the integer <h> in
            # Video_info is a frame height, not part of the FH series.
            pattern = rb'(<h>)([1-9][0-9]*)(\.[0-9]+</h>)'
            mutated, count = re.subn(pattern, lambda match: match.group(1) + str(int(match.group(2)) + 7).encode("ascii") + match.group(3), raw, count=1)
            self.assertEqual(count, 1)
            path.write_bytes(mutated)
            redigest(target)
            with self.assertRaises(ValueError):
                audit_capture(target)


if __name__ == "__main__":
    unittest.main(verbosity=2)
