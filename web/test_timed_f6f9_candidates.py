"""Regression tests for the explicit non-native timed F6/F9 candidate projection."""
from __future__ import annotations

import json
import math
from pathlib import Path
import struct
import sys
import unittest

WEB = Path(__file__).resolve().parent
ROOT = WEB.parents[1]
if str(WEB) not in sys.path:
    sys.path.insert(0, str(WEB))
from measured_factors import binary32, measured_factor_candidates  # noqa: E402
from report_artifacts import COLUMNS, generate_artifacts, read_metrics  # noqa: E402
from timed_f6f9_candidates import (  # noqa: E402
    F9_M_UPPER_BOUND,
    SCHEMA,
    saturating_f9_m_from_f6_sigma,
    timed_window_candidates,
)
from test_support import test_workspace  # noqa: E402


class TimedCandidatesTests(unittest.TestCase):
    @staticmethod
    def rows():
        # The large boundary/outside values make accidental growth to a closed or
        # unbounded window observable. The unpublished NaN row must be ignored.
        values = [
            (14.5, 99.0, 99.0, "1"), (15.0, 77.0, 77.0, "1"),
            (15.5, 0.5, 0.25, "1"), (16.0, 1.0, 0.5, "1"),
            (16.5, 1.0, 0.75, "1"), (17.0, 2.0, 1.0, "1"),
            (17.5, 88.0, 88.0, "1"), (15.8, "nan", "nan", "0"),
        ]
        return [{"time_s": str(t), "f6": str(f6), "f9": str(f9),
                 "period_published": published} for t, f6, f9, published in values]

    def test_half_open_windows_population_sigma_and_relations(self) -> None:
        result = timed_window_candidates(self.rows())
        self.assertEqual(result["schema"], SCHEMA)
        self.assertEqual(result["status"], "available")
        self.assertFalse(result["native_compatible"])
        self.assertEqual(result["streams"]["F6"], {"positive_samples": 7, "leading_zeros_dropped": 0})
        groups = result["groups"]
        self.assertEqual(list(groups), ["M", "M1", "M2"])
        for name, selected in (("M", 4), ("M1", 2), ("M2", 2)):
            for factor in ("F6", "F9"):
                self.assertEqual(groups[name][factor]["selected_samples"], selected)

        m1f6, m1f9 = groups["M1"]["F6"], groups["M1"]["F9"]
        # R81: binary32(10 * sigma) is followed by the observed F9.M upper
        # bound. All three windows in this fixture exceed that bound.
        self.assertEqual((m1f6["M"], m1f6["S"]), (0.75, 0.25))
        self.assertEqual(m1f6["Vi"], binary32(0.25 / 0.75))
        self.assertEqual((m1f9["M"], m1f9["S"]), (F9_M_UPPER_BOUND, 0.125))
        self.assertEqual(m1f9["Vi"], binary32(0.125 / float(m1f9["M"])))

        m2f6, m2f9 = groups["M2"]["F6"], groups["M2"]["F9"]
        self.assertEqual((m2f6["M"], m2f6["S"]), (1.5, 0.5))
        self.assertEqual(m2f6["Vi"], binary32(0.5 / 1.5))
        self.assertEqual((m2f9["M"], m2f9["S"]), (F9_M_UPPER_BOUND, 0.125))
        self.assertEqual(m2f9["Vi"], binary32(0.125 / float(m2f9["M"])))

        mf6 = groups["M"]["F6"]
        self.assertEqual(mf6["M"], 1.0)
        sigma = binary32(math.sqrt(1.1875 / 4.0))
        self.assertEqual(mf6["S"], sigma)
        self.assertEqual(mf6["Vi"], binary32(sigma / 1.0))
        self.assertEqual(groups["M"]["F9"]["M"], F9_M_UPPER_BOUND)
        self.assertEqual(groups["M"]["F9"]["binary32_bits"]["M"], "0x3F800000")
        # Mean and variance use population normalization over the four values in
        # chronological order; half-open boundaries exclude 15.0 and 17.5.
        self.assertNotEqual(mf6["S"], binary32(math.sqrt(1.1875 / 3.0)))

    def test_f9_m_saturates_only_after_the_observed_binary32_multiply(self) -> None:
        # Below the bound the rounded product is retained, not replaced by 1.
        for sigma in (0.01, 0.099, binary32(0.099)):
            with self.subTest(sigma=sigma):
                expected = binary32(10.0 * sigma)
                self.assertLess(expected, 1.0)
                self.assertEqual(saturating_f9_m_from_f6_sigma(sigma), expected)
        # Exactly one, just above one, finite huge and binary32-overflowing
        # products all reach the same observed upper bound.
        for sigma in (0.1, binary32(0.1), 0.10000001, 1.0, 3.4028234663852886e38):
            with self.subTest(sigma=sigma):
                self.assertEqual(saturating_f9_m_from_f6_sigma(sigma), 1.0)
                self.assertEqual(struct.pack("<f", saturating_f9_m_from_f6_sigma(sigma)),
                                 struct.pack("<f", 1.0))
        for invalid in (-0.1, math.nan, math.inf):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                saturating_f9_m_from_f6_sigma(invalid)

        # A stream whose F6 sigma stays below 0.1 keeps a fractional F9.M.
        rows = [
            {"time_s": "15.25", "f6": "1.00", "f9": "0.25", "period_published": "1"},
            {"time_s": "15.50", "f6": "1.01", "f9": "0.25", "period_published": "1"},
            {"time_s": "15.75", "f6": "1.01", "f9": "0.25", "period_published": "1"},
            {"time_s": "16.25", "f6": "1.02", "f9": "0.50", "period_published": "1"},
            {"time_s": "16.50", "f6": "1.03", "f9": "0.50", "period_published": "1"},
            {"time_s": "16.75", "f6": "1.03", "f9": "0.50", "period_published": "1"},
        ]
        result = timed_window_candidates(rows)
        self.assertEqual(result["status"], "available")
        for name in ("M", "M1", "M2"):
            f6, f9 = result["groups"][name]["F6"], result["groups"][name]["F9"]
            self.assertLessEqual(float(f6["S"]) * 10.0, 1.0)
            self.assertEqual(f9["M"], binary32(10.0 * float(f6["S"])))
            self.assertLessEqual(float(f9["M"]), 1.0)

    def test_leading_zeros_are_dropped_but_a_later_zero_is_unavailable(self) -> None:
        rows = self.rows()
        rows[0]["f6"] = rows[0]["f9"] = "0"
        result = timed_window_candidates(rows)
        self.assertEqual(result["status"], "available")
        self.assertEqual(result["streams"]["F6"]["leading_zeros_dropped"], 1)
        self.assertEqual(result["streams"]["F9"]["leading_zeros_dropped"], 1)
        bad = self.rows()
        bad[4]["f9"] = "0"
        self.assertEqual(timed_window_candidates(bad)["status"], "unavailable")
        bad = self.rows()
        bad[4]["f6"] = "-0.1"
        self.assertEqual(timed_window_candidates(bad)["status"], "unavailable")

    def test_short_or_invalid_input_is_unavailable_without_zero_fill(self) -> None:
        for rows in ([], self.rows()[:2], [{**row, "time_s": "nan"} for row in self.rows()],
                     self.rows()[::-1], [{**self.rows()[2], "f6": "1e100"}]):
            with self.subTest(first=str(rows[:1])):
                result = timed_window_candidates(rows)
                self.assertEqual(result["schema"], SCHEMA)
                self.assertEqual(result["status"], "unavailable")
                self.assertIsNone(result["groups"])
                self.assertFalse(result["native_compatible"])

    def test_public_artifact_exposes_additive_candidate_without_claiming_xml(self) -> None:
        with test_workspace() as tmp:
            directory = Path(tmp)
            lines = ["\t".join(COLUMNS)]
            for index, values in enumerate(self.rows()):
                row = {name: "0" for name in COLUMNS}
                row.update({"frame": str(index), **values})
                lines.append("\t".join(row[name] for name in COLUMNS))
            (directory / "metrics.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
            state = {"f1x_mode": "default"}
            generate_artifacts(directory, state)
            artifact = json.loads((directory / "measured_factor_candidates.json").read_text(encoding="utf-8"))
            self.assertEqual([entry["symbol"] for entry in artifact["factors"]], ["F6.S", "F9.M"])
            candidate = artifact["timed_window_candidates"]
            self.assertFalse(candidate["native_compatible"])
            self.assertEqual(candidate["groups"]["M1"]["F6"]["M"], 0.75)
            self.assertEqual(candidate["groups"]["M1"]["F9"]["M"], 1.0)
            self.assertEqual(state["timed_f6f9_candidates"], candidate)
            self.assertIn("measured_factor_candidates.json", [a["name"] for a in state["artifacts"]])
            self.assertFalse(any((directory / name).exists() for name in ("M.xml", "histH.xml")))

    def test_python_projection_matches_archived_r59_cpp_bits_when_evidence_present(self) -> None:
        tsv = ROOT / "analysis/native_f6f9_time_windows_r59/portable_offline_r58.tsv"
        comparison = ROOT / "analysis/native_f6f9_time_windows_r59/comparison.json"
        # Workspace evidence is deliberately not a runtime dependency of production.
        if not tsv.is_file() or not comparison.is_file():
            self.skipTest("optional R59 local evidence not present")
        rows = read_metrics(tsv)
        timed = measured_factor_candidates(rows)["timed_window_candidates"]
        expected = json.loads(comparison.read_text(encoding="utf-8"))["candidate"]["flattened_bits"]
        actual = {f"{name}/{factor}/{metric}": bits.lower()
                  for name, group in timed["groups"].items()
                  for factor, triple in group.items()
                  for metric, bits in triple["binary32_bits"].items()}
        self.assertEqual(set(actual), set(expected))
        self.assertEqual(actual, expected)
        self.assertEqual(timed["streams"]["F6"]["positive_samples"], 329)
        self.assertEqual(timed["streams"]["F9"]["positive_samples"], 328)
        self.assertEqual(timed["streams"]["F9"]["leading_zeros_dropped"], 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
