"""Regression for the read-only shape contract; not a detector test."""
import hashlib
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

from native_xml_contract import inspect_hist, inspect_m

ROOT = Path(__file__).resolve().parents[2]
SAMPLE = ROOT / "zs/result/skd-zlx2/2026-12-14 17_03_49"


class NativeShapeContractTests(unittest.TestCase):
    def setUp(self):
        self.m = ET.parse(SAMPLE.with_name(SAMPLE.name + "_M.xml")).getroot()
        self.h = ET.parse(SAMPLE.with_name(SAMPLE.name + "_histH.xml")).getroot()

    def test_pinned_vendor_sample_has_expected_shape(self):
        for suffix, digest in (
            ("_M.xml", "576da4612810a3615d22e6d3bf2ce1be0f4cb9bac2efc796216a71b9cc2fb477"),
            ("_histH.xml", "fa4095928557d64210a151eaf621337844c4f672d995f0c002d73ae7ea5706b4"),
        ):
            self.assertEqual(hashlib.sha256(SAMPLE.with_name(SAMPLE.name + suffix).read_bytes()).hexdigest(), digest)
        groups = inspect_m(self.m)
        for name, nonzero in (("M", 205), ("M1", 233), ("M2", 202)):
            self.assertEqual(groups[name], {"items": 50, "unique_ids": 47, "nonzero_fields": nonzero})
        result = inspect_hist(self.h)
        for name in ("ALIGNED", "UNALIGNED"):
            self.assertEqual(result[name], {"values": 512, "series": 2, "bins_per_series": 256,
                                            "nonzero_text_values": 260})
        self.assertEqual(result["blocks"], [{"id": "1", "name": "VI_VAR_HIST_N_B0"},
                                            {"id": "2", "name": "VI_VAR_HIST_F_B0"}])

    def test_duplicate_id_is_not_collapsed_or_fabricated(self):
        ids = [x.findtext("id") for x in self.m.find("M")]
        self.assertEqual(len(ids), 50)
        for name in ("VI_VAR_STAT_RES_F5X", "VI_VAR_STAT_RES_F6", "VI_VAR_STAT_RES_F9"):
            self.assertEqual(ids.count(name), 2)
        self.assertEqual(len(set(ids)), 47)

    def test_hist_axes_are_series_and_bin_not_row_indexes(self):
        entries = list(self.h.find("ALIGNED"))
        self.assertEqual(entries[:6][2].attrib, {"h": "0", "n": "1"})
        self.assertEqual(entries[:6][3].attrib, {"h": "1", "n": "1"})
        # Swapping the meaning of the two attributes must fail validation.
        entries[2].set("h", "2")
        with self.assertRaises(ValueError):
            inspect_hist(self.h)

    def test_no_silent_partial_measurement_or_histogram(self):
        self.m.find("M").remove(self.m.find("M")[0])
        with self.assertRaises(ValueError):
            inspect_m(self.m)
        unaligned = self.h.find("UNALIGNED")
        unaligned.remove(list(unaligned)[-1])
        with self.assertRaises(ValueError):
            inspect_hist(self.h)


if __name__ == "__main__":
    unittest.main()
