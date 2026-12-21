"""Read-only checks of the recovered native histH summary arithmetic."""

from __future__ import annotations

import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

from histh_weighted_statistics import histh_weighted_statistics


ROOT = Path(__file__).resolve().parents[2]


class HisthWeightedStatisticsTests(unittest.TestCase):
    def test_all_sixteen_sdk_blocks_match_printed_native_values(self) -> None:
        result_root = ROOT / "zs" / "result"
        reports = sorted(
            path
            for path in result_root.glob("*/*_histH.xml")
            if path.parent.name.startswith(("sdk-", "skd-"))
        )
        self.assertEqual(len(reports), 8)
        checked = 0
        for report in reports:
            with self.subTest(report=report.parent.name):
                root = ET.parse(report).getroot()
                c_fps = float(root.findtext("mFPS"))
                blocks = root.findall("BLOCK")
                self.assertEqual(len(blocks), 2)
                for block in blocks:
                    series = int(block.get("id")) - 1
                    aligned = [
                        (int(node.get("n")), float(node.text))
                        for node in root.find("ALIGNED").findall("V")
                        if int(node.get("h")) == series
                    ]
                    counts = [0.0] * 256
                    for bin_index, count in aligned:
                        counts[bin_index] = count
                    actual = histh_weighted_statistics(counts, c_fps)
                    for field in ("M", "D", "S"):
                        self.assertEqual(
                            f"{actual[field]:.6f}",
                            block.findtext(field),
                            msg=f"{block.get('name')} {field}",
                        )
                    checked += 1
        self.assertEqual(checked, 16)

    def test_centered_and_endpoint_deltas(self) -> None:
        counts = [0.0] * 256
        counts[0] = counts[255] = 1.0
        result = histh_weighted_statistics(counts, 5.0)
        self.assertEqual(result["M"], 2.5)
        self.assertEqual(result["D"], 6.25)
        self.assertEqual(result["S"], 2.5)
        self.assertEqual(result["xMax"], 0)  # strict comparison keeps first peak
        self.assertEqual(result["vMin"], 0.0)

        counts = [0.0] * 256
        counts[255] = 3.0
        result = histh_weighted_statistics(counts, 5.0)
        self.assertEqual(result["M"], 5.0)
        self.assertEqual(result["D"], 0.0)
        self.assertEqual(result["S"], 0.0)
        self.assertEqual(result["xMax"], 255)
        self.assertEqual(result["count_sum"], 3.0)

    def test_rejects_inputs_outside_the_frozen_domain(self) -> None:
        for counts, fps in (([], 5.0), ([1.0], 5.0), ([1.0, 2.0], 0.0),
                            ([1.0, -1.0], 5.0), ([1.0, float("nan")], 5.0),
                            ([1.0, float("inf")], 5.0), ([0.0, 0.0], 5.0)):
            with self.subTest(counts=counts, fps=fps):
                with self.assertRaises(ValueError):
                    histh_weighted_statistics(counts, fps)


if __name__ == "__main__":
    unittest.main()
