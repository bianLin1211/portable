"""Negative tests for the R81 read-only audit; only temporary copies are altered."""
from __future__ import annotations

import contextlib
import hashlib
import json
import shutil
import struct
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import audit_native_avx_f9_report_specialization_r81 as audit

FROZEN_AUDIT = "46bcc7d0e24e18c47a2c5d62b1021f427da6968ecf2db8219df7bbb713ffdd73"


@contextlib.contextmanager
def copied_archive():
    with tempfile.TemporaryDirectory(prefix="vibra-r81-test-") as name:
        root = Path(name)
        shutil.copytree(audit.ROOT / audit.ARCHIVE, root / audit.ARCHIVE)
        vendor = root / "Vibraimage_SDK/run"
        vendor.mkdir(parents=True)
        shutil.copy2(audit.ROOT / "Vibraimage_SDK/run/ViEngineEx_dbg.dll", vendor / "ViEngineEx_dbg.dll")
        yield root


def expect_reject(root: Path, check_pins: bool = False) -> str:
    try:
        audit.evaluate(root, check_pins=check_pins)
    except audit.AuditError as exc:
        return str(exc)
    raise AssertionError("changed evidence was accepted")


class R81AuditTests(unittest.TestCase):
    def test_frozen_report_sha(self) -> None:
        root = audit.ROOT
        report = audit.evaluate(root)
        raw = (root / audit.ARCHIVE / "audit.json").read_bytes()
        self.assertEqual(hashlib.sha256(raw).hexdigest(), FROZEN_AUDIT)
        self.assertEqual(json.loads(raw), report)

    def test_pin_rejects_one_changed_byte(self) -> None:
        with copied_archive() as root:
            target = root / audit.ARCHIVE / "run_live.tsv"
            target.write_bytes(target.read_bytes() + b"x")
            key = str(audit.ARCHIVE / "run_live.tsv").replace("\\", "/")
            with self.assertRaises(audit.AuditError) as caught:
                audit.evaluate(root, pins={key: audit.PINS[key]}, check_pins=True)
            self.assertIn("pin mismatch", str(caught.exception))

    def test_changed_hardware_bits_rejected(self) -> None:
        with copied_archive() as root:
            path = root / audit.ARCHIVE / "run_avx_scalar_watch_events.tsv"
            lines = path.read_text(encoding="utf-8").splitlines()
            fields = lines[2].split("\t")
            fields[6] = str(int(fields[6]) ^ 1)
            lines[2] = "\t".join(fields)
            path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            self.assertIn("watched cell sequence", expect_reject(root))

    def test_changed_mapped_f6_sigma_rejected(self) -> None:
        with copied_archive() as root:
            path = root / audit.ARCHIVE / "run_avx_scalar_watch_context.bin"
            data = bytearray(path.read_bytes())
            data[237768 + 0x30] ^= 1
            path.write_bytes(data)
            self.assertIn("mapped F6 report fields", expect_reject(root))

    def test_changed_object_sigma_rejects_xml_cross_check(self) -> None:
        with copied_archive() as root:
            path = root / audit.ARCHIVE / "run_avx_scalar_watch_context.bin"
            data = bytearray(path.read_bytes())
            data[256 + 8] ^= 1
            path.write_bytes(data)
            self.assertIn("F9 own sigma", expect_reject(root))

    def test_changed_xml_f9_one_ulp_rejected(self) -> None:
        with copied_archive() as root:
            path = root / audit.ARCHIVE / "run_native_M.xml"
            text = path.read_text(encoding="utf-8")
            row = next(item for item in ET.fromstring(text).find("M")
                       if item.findtext("id") == "VI_VAR_STAT_RES_F9" and float(item.findtext("BMin")) < 1.0)
            item = row.findtext("M")
            word = struct.unpack("<I", struct.pack("<f", float(item)))[0]
            replacement = format(struct.unpack("<f", struct.pack("<I", word + 1))[0], ".17g")
            self.assertNotEqual(item, replacement)
            needle = f"<M>{item}</M>"
            self.assertEqual(text.count(needle), 1)
            path.write_text(text.replace(needle, f"<M>{replacement}</M>", 1), encoding="utf-8")
            self.assertIn("XML F9 M", expect_reject(root))

    def test_changed_native_instruction_rejected(self) -> None:
        with copied_archive() as root:
            source = audit.ROOT / "Vibraimage_SDK/run/ViEngineEx_dbg.dll"
            target = root / "Vibraimage_SDK/run/ViEngineEx_dbg.dll"
            target.parent.mkdir(parents=True, exist_ok=True)
            pe = bytearray(source.read_bytes())
            pe_offset = struct.unpack_from("<I", pe, 0x3C)[0]
            count = struct.unpack_from("<H", pe, pe_offset + 6)[0]
            optional = struct.unpack_from("<H", pe, pe_offset + 20)[0]
            table = pe_offset + 24 + optional
            for index in range(count):
                block = table + index * 40
                vsize, va, rsize, raw = struct.unpack_from("<IIII", pe, block + 8)
                if va <= 0x18C470 < va + max(vsize, rsize):
                    pe[raw + 0x18C470 - va] ^= 1
                    break
            else:
                self.fail("instruction RVA not mapped")
            target.write_bytes(pe)
            self.assertIn("machine signature mismatch", expect_reject(root))


if __name__ == "__main__":
    unittest.main(verbosity=2)
