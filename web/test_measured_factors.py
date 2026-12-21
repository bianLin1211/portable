"""Checks for the checked F9.M candidate and its public artifact boundary."""
from __future__ import annotations

import json
import math
from pathlib import Path
import struct
import sys
import unittest

WEB = Path(__file__).resolve().parent
if str(WEB) not in sys.path:
    sys.path.insert(0, str(WEB))
from measured_factors import FactorInputError, SCHEMA, binary32, measured_factor_candidates  # noqa: E402
from report_artifacts import COLUMNS, generate_artifacts, read_metrics  # noqa: E402
from server import ARTIFACTS  # noqa: E402
from test_support import test_workspace  # noqa: E402


class MeasuredFactorTests(unittest.TestCase):
    def test_rule_uses_published_binary32_samples_and_sample_deviation(self) -> None:
        # The three values are exactly representable; including unpublished
        # rows must not alter either the count or the result.
        values = [0.125, 0.25, 0.5]
        rows = [{"period_published": "0", "f6": "999"},
                {"period_published": "1", "f6": "0.125"},
                {"period_published": "0", "f6": "nan"},
                {"period_published": "1", "f6": "0.25"},
                {"period_published": "1", "f6": "0.5"}]
        result = measured_factor_candidates(rows)
        self.assertEqual(result["schema"], SCHEMA)
        self.assertFalse(result["native_compatible"])
        self.assertEqual(result["scope"], "partial_report_factor_candidate_not_vendor_xml")
        self.assertEqual([entry["symbol"] for entry in result["factors"]], ["F6.S", "F9.M"])
        candidate, derived = result["factors"]
        self.assertEqual((candidate["published_samples"], derived["published_samples"]), (3, 3))
        self.assertEqual((candidate["status"], derived["status"]), ("available", "available"))
        sd = binary32(math.sqrt(0.07291666666666667 / 2))
        # The sample deviation itself is unchanged; R81 caps only its F9.M
        # binary32 product at one.
        self.assertGreater(binary32(10.0 * sd), 1.0)
        expected = 1.0
        self.assertEqual((candidate["value"], candidate["f6_mean"]), (sd, 0.2916666666666667))
        self.assertEqual(candidate["binary32_bits"], f"0x{struct.unpack('<I', struct.pack('<f', sd))[0]:08X}")
        self.assertEqual(derived["f6_sample_sd_binary32"], sd)
        self.assertEqual(derived["value"], expected)
        self.assertEqual(derived["binary32_bits"], f"0x{struct.unpack('<I', struct.pack('<f', expected))[0]:08X}")
        self.assertEqual(derived["binary32_bits"], "0x3F800000")

    def test_legacy_f9_candidate_retains_a_sub_unit_binary32_product(self) -> None:
        rows = [{"period_published": "1", "f6": value} for value in ("0.125", "0.25")]
        candidate, derived = measured_factor_candidates(rows)["factors"]
        sample_sd = binary32(math.sqrt(0.0078125))
        expected = binary32(10.0 * sample_sd)
        self.assertLess(expected, 1.0)
        self.assertEqual(candidate["value"], sample_sd)
        self.assertEqual(derived["value"], expected)
        self.assertEqual(derived["binary32_bits"], "0x3F624630")

    def test_fewer_than_two_publications_is_unavailable_without_zero_fill(self) -> None:
        for rows, count in (([], 0), ([{"period_published": "1", "f6": "0.125"}], 1)):
            factors = measured_factor_candidates(rows)["factors"]
            self.assertEqual([entry["symbol"] for entry in factors], ["F6.S", "F9.M"])
            for candidate in factors:
                self.assertEqual(candidate["status"], "unavailable")
                self.assertEqual(candidate["published_samples"], count)
                self.assertIsNone(candidate["value"])
                self.assertIsNone(candidate["binary32_bits"])

    def test_broken_or_overflowing_published_value_is_rejected(self) -> None:
        for raw in ("nan", "inf", "1e100", "not-a-number"):
            with self.subTest(raw=raw), self.assertRaises(FactorInputError):
                measured_factor_candidates([{"period_published": "1", "f6": raw}])

    def test_generated_artifact_is_public_and_is_not_a_legacy_output(self) -> None:
        with test_workspace() as tmp:
            directory = Path(tmp)
            lines = ["\t".join(COLUMNS)]
            for index, f6 in enumerate(("0.125", "0.25", "0.5")):
                row = {name: "0" for name in COLUMNS}
                row.update({"frame": str(index), "period_published": str(int(index < 2)),
                            "f6": f6, "f7": "0", "f8": "0", "f9": "0"})
                lines.append("\t".join(row[name] for name in COLUMNS))
            (directory / "metrics.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
            state = {"f1x_mode": "default"}
            generate_artifacts(directory, state)
            artifact = json.loads((directory / "measured_factor_candidates.json").read_text(encoding="utf-8"))
            self.assertEqual(artifact["factors"][0]["published_samples"], 2)
            self.assertEqual([entry["symbol"] for entry in artifact["factors"]], ["F6.S", "F9.M"])
            # The generated artifact follows the bounded relation; these two
            # published samples produce an unsaturated product below one.
            self.assertLess(artifact["factors"][1]["value"], 1.0)
            self.assertEqual(artifact["factors"][1]["value"], binary32(10.0 * artifact["factors"][0]["value"]))
            self.assertIn("measured_factor_candidates.json", [a["name"] for a in state["artifacts"]])
            self.assertIn("measured_factor_candidates.json", ARTIFACTS)
            self.assertFalse(any((directory / name).exists() for name in
                                 ("M.xml", "histH.xml", "M.partial.xml", "report_aggregate.json")))


if __name__ == "__main__":
    unittest.main(verbosity=2)
