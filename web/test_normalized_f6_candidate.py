"""Regression checks for the non-native normalized F6 report candidate."""
from __future__ import annotations

import json
import struct
import sys
import unittest
from pathlib import Path

WEB = Path(__file__).resolve().parent
if str(WEB) not in sys.path:
    sys.path.insert(0, str(WEB))
from measured_factors import measured_factor_candidates  # noqa: E402
from normalized_f6_candidate import SCHEMA, WINDOW, normalized_f6_candidate  # noqa: E402
from report_artifacts import COLUMNS, generate_artifacts  # noqa: E402
from test_support import test_workspace  # noqa: E402


def values_from_bits(words: tuple[int, ...]) -> list[float]:
    return [struct.unpack("<f", struct.pack("<I", word))[0] for word in words]


def rows_from_values(values: list[float]) -> list[dict[str, str]]:
    return [{"period_published": "1", "f6": repr(value)} for value in values]


class NormalizedF6CandidateTests(unittest.TestCase):
    def test_frozen_native_arithmetic_vector_is_bit_exact(self) -> None:
        # R77 frozen native inputs, in queue order. They test the portable
        # arithmetic leaf; they are not raw values from a portable capture.
        raw_bits = (
            0x3E3E2A95, 0x3E442742, 0x3E457C6F, 0x3E4ED426,
            0x3E5DF549, 0x3E571F42, 0x3E5038D9, 0x3E484C10,
            0x3E438DD3, 0x3E3D0520, 0x3E3904F1, 0x3E32FC15,
            0x3E2D3B9C, 0x3E29CEE4,
        )
        rows = [{"period_published": "0", "f6": "not-used"}]
        rows.extend(rows_from_values(values_from_bits(raw_bits)))
        result = normalized_f6_candidate(rows)
        self.assertEqual(result["schema"], SCHEMA)
        self.assertEqual(result["status"], "available")
        self.assertFalse(result["native_compatible"])
        self.assertEqual(result["published_rows"], 14)
        self.assertEqual(result["prepared_samples"], 14)
        self.assertEqual(result["window_size_required"], WINDOW)
        self.assertEqual(result["selected_tail_binary32_bits"],
                         [f"0x{word:08X}" for word in raw_bits])
        expected = {"M": (0x3E43DA8A, 0.191263347864151),
                    "S": (0x3C6A6F31, 0.01430873665958643),
                    "Vi": (0x3D9936E1, 0.0748117044568062)}
        for name, (word, value) in expected.items():
            measure = result["F6"][name]
            self.assertEqual(measure["binary32_bits"], f"0x{word:08X}")
            self.assertEqual(struct.unpack("<I", struct.pack("<f", measure["value"]))[0], word)
            self.assertEqual(measure["value"], struct.unpack("<f", struct.pack("<f", value))[0])
        self.assertEqual(result["full_window"]["mean"]["binary32_bits"], "0x3E42D8BD")
        self.assertEqual(result["full_window"]["population_sigma"]["binary32_bits"], "0x3C6A6F31")
        # The observed full-window mean and the normalized report M differ.
        self.assertNotEqual(result["full_window"]["mean"]["binary32_bits"],
                            result["F6"]["M"]["binary32_bits"])

    def test_only_last_fourteen_changes_enter_the_statistic(self) -> None:
        raw = values_from_bits((
            0x3E3E2A95, 0x3E442742, 0x3E457C6F, 0x3E4ED426,
            0x3E5DF549, 0x3E571F42, 0x3E5038D9, 0x3E484C10,
            0x3E438DD3, 0x3E3D0520, 0x3E3904F1, 0x3E32FC15,
            0x3E2D3B9C, 0x3E29CEE4,
        ))
        baseline = normalized_f6_candidate(rows_from_values(raw))
        longer = normalized_f6_candidate(rows_from_values([0.25, 0.125] + raw))
        self.assertEqual(longer["status"], "available")
        self.assertEqual(longer["prepared_samples"], 16)
        self.assertEqual(longer["F6"], baseline["F6"])
        self.assertEqual(longer["full_window"], baseline["full_window"])
        self.assertEqual(longer["selected_tail_binary32_bits"],
                         baseline["selected_tail_binary32_bits"])

    def test_leading_zeros_and_consecutive_equal_readings_are_not_samples(self) -> None:
        raw = values_from_bits((
            0x3E3E2A95, 0x3E442742, 0x3E457C6F, 0x3E4ED426,
            0x3E5DF549, 0x3E571F42, 0x3E5038D9, 0x3E484C10,
            0x3E438DD3, 0x3E3D0520, 0x3E3904F1, 0x3E32FC15,
            0x3E2D3B9C, 0x3E29CEE4,
        ))
        rows = rows_from_values([0.0, -0.0, 0.0])
        for value in raw:
            rows.append({"period_published": "1", "f6": repr(value)})
            rows.append({"period_published": "1", "f6": repr(value)})
        result = normalized_f6_candidate(rows)
        self.assertEqual(result["status"], "available")
        self.assertEqual(result["leading_zeros_dropped"], 3)
        self.assertEqual(result["consecutive_equal_collapsed"], 14)
        self.assertEqual(result["prepared_samples"], 14)
        self.assertEqual(result["selected_tail_binary32_bits"],
                         [f"0x{word:08X}" for word in (0x3E3E2A95, 0x3E442742, 0x3E457C6F,
                                                        0x3E4ED426, 0x3E5DF549, 0x3E571F42,
                                                        0x3E5038D9, 0x3E484C10, 0x3E438DD3,
                                                        0x3E3D0520, 0x3E3904F1, 0x3E32FC15,
                                                        0x3E2D3B9C, 0x3E29CEE4)])

    def test_insufficient_or_ambiguous_input_is_explicitly_unavailable(self) -> None:
        rows = rows_from_values([0.25] * 13)
        short = normalized_f6_candidate(rows)
        self.assertEqual((short["status"], short["F6"]), ("unavailable", None))
        self.assertIn("fewer than 14", short["reason"])
        for bad in ([0.25, 0.0], [0.25, -0.125], [0.25, float("nan")], [0.25, 1e100]):
            with self.subTest(bad=bad):
                result = normalized_f6_candidate(rows_from_values(bad))
                self.assertEqual((result["status"], result["F6"]), ("unavailable", None))
        missing = normalized_f6_candidate([{"period_published": "1", "f6": "bad"}])
        self.assertEqual(missing["status"], "unavailable")

    def test_measured_artifact_and_completed_job_expose_non_native_candidate(self) -> None:
        raw_bits = (
            0x3E3E2A95, 0x3E442742, 0x3E457C6F, 0x3E4ED426,
            0x3E5DF549, 0x3E571F42, 0x3E5038D9, 0x3E484C10,
            0x3E438DD3, 0x3E3D0520, 0x3E3904F1, 0x3E32FC15,
            0x3E2D3B9C, 0x3E29CEE4,
        )
        values = values_from_bits(raw_bits)
        with test_workspace() as tmp:
            directory = Path(tmp)
            lines = ["\t".join(COLUMNS)]
            for index, f6 in enumerate([0.25] + values):
                row = {name: "0" for name in COLUMNS}
                row.update({"frame": str(index), "time_s": repr(index / 25.0),
                            "period_published": "1", "f6": repr(f6),
                            "f7": "0.01", "f8": repr(f6), "f9": "0.1"})
                lines.append("\t".join(row[name] for name in COLUMNS))
            (directory / "metrics.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
            state = {"f1x_mode": "default", "f1x_tuning": None}
            generate_artifacts(directory, state)
            written = json.loads((directory / "measured_factor_candidates.json").read_text(encoding="utf-8"))
            candidate = written["normalized_f6_candidate"]
            self.assertEqual(candidate["status"], "available")
            self.assertFalse(candidate["native_compatible"])
            self.assertEqual(candidate["F6"]["M"]["binary32_bits"], "0x3E43DA8A")
            self.assertEqual(state["normalized_f6_candidate"], candidate)
            self.assertEqual(measured_factor_candidates(
                [{"period_published": "0"}] + rows_from_values([0.25] + values)
            )["normalized_f6_candidate"]["F6"], candidate["F6"])
            self.assertEqual(written["schema"], "vibra.measured-factor-candidates/v3")
            manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["job"]["normalized_f6_candidate"], candidate)
            self.assertFalse((directory / "M.xml").exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
