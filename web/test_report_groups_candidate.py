"""Frozen R83 vectors and failure semantics for the additive paired candidate."""
from __future__ import annotations

import json
import struct
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
TESTS = HERE.parent / "tests"
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from report_groups_candidate import SCHEMA, report_groups_candidate  # noqa: E402
from report_artifacts import COLUMNS, generate_artifacts  # noqa: E402
from measured_factors import measured_factor_candidates  # noqa: E402
from test_support import test_workspace  # noqa: E402


def value(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


RAW_F6 = [int(text, 16) for text in (
    "3d945d04 3d93b908 3d934247 3d91887e 3d920b76 3d91c7fe 3d91f767 "
    "3d9398ec 3d9365f6 3d930058 3d914552 3d91c8d9 3d91e41f 3d91f3c3 "
    "3d93b0c3 3d93acdf 3d9356c1 3d91c483 3d91bde3 3d91b611 3d91dc8f "
    "3d93b1c5 3d938dfb 3d931503 3d9152e3 3d919b8f 3d91e3e1 3d91872b").split()]
RAW_F9 = [int(text, 16) for text in (
    "3b96636c 3b98016c 3b94fe87 3b91b431 3b8ec38c 3b8cde66 3b8cd8be "
    "3b9131b0 3b92048c 3b8f0a13 3b8d83a2 3b8a5db0 3b8866e7 3b8857be "
    "3b8e830e 3b912f33 3b8f902e 3b8ed903 3b8d3ee2 3b8c6f98 3b8bd75a "
    "3b934d9d 3b95f80a 3b938185 3b8dd3c8 3b8ae520 3b89282d 3b8930f1").split()]
EXPECTED = {
    "M": {"raw6": (0x3D92804F, 0x39EF455D, 0x3D91F595),
          "raw9": (0x3B8EFF52, 0x3908D9D9),
          "F6": (0x3D91F595, 0x39EF455D, 0x3BD1D48D),
          "F9": (0x3B958B5A, 0x3908D9D9, 0x3CEA4548), "selection": (0, 28)},
    "M1": {"raw6": (0x3D928A5A, 0x39F11E88, 0x3D92016E),
           "raw9": (0x3B8F75E5, 0x3916BD07),
           "F6": (0x3D92016E, 0x39F11E88, 0x3BD36257),
           "F9": (0x3B96B315, 0x3916BD07, 0x3D000873), "selection": (0, 14)},
    "M2": {"raw6": (0x3D927643, 0x39ECFB96, 0x3D91E038),
           "raw9": (0x3B8E88BF, 0x38EF1F7A),
           "F6": (0x3D91E038, 0x39ECFB96, 0x3BCFF149),
           "F9": (0x3B941D3E, 0x38EF1F7A, 0x3CCEA649), "selection": (14, 14)},
}


def rows_native() -> list[dict[str, str]]:
    return [{"period_published": "1", "f6": repr(value(f6)), "f9": repr(value(f9))}
            for f6, f9 in zip(RAW_F6, RAW_F9)]


def bits(entry: dict[str, object]) -> int:
    return int(str(entry["binary32_bits"]), 16)


class ReportGroupsCandidateTests(unittest.TestCase):
    def test_frozen_native_vectors_all_three_groups(self):
        result = report_groups_candidate([{"period_published": "0", "f6": "NaN", "f9": "-1"}] + rows_native())
        self.assertEqual(result["schema"], SCHEMA)
        self.assertEqual(result["status"], "available")
        self.assertFalse(result["native_compatible"])
        self.assertEqual(result["published_rows"], 28)
        self.assertEqual(result["prepared_sample_pairs"], 28)
        self.assertEqual(result["leading_zero_pairs_dropped"], 0)
        self.assertEqual(result["selected_binary32_bits"],
                         {"f6": [f"0x{x:08X}" for x in RAW_F6],
                          "f9": [f"0x{x:08X}" for x in RAW_F9]})
        for name, expected in EXPECTED.items():
            group = result["groups"][name]
            self.assertEqual(tuple(group["selection"].values()), expected["selection"])
            self.assertEqual(tuple(bits(group["raw_f6"][key]) for key in ("mean", "population_sigma", "median")),
                             expected["raw6"])
            self.assertEqual(tuple(bits(group["raw_f9"][key]) for key in ("mean", "population_sigma")),
                             expected["raw9"])
            for symbol in ("F6", "F9"):
                self.assertEqual(tuple(bits(group[symbol][key]) for key in ("M", "S", "Vi")),
                                 expected[symbol])

    def test_sliding_window_drops_older_pair_not_middle(self):
        result = report_groups_candidate([{"period_published": "1", "f6": "0.125", "f9": "0.25"}] + rows_native())
        self.assertEqual(result["status"], "available")
        self.assertEqual(result["prepared_sample_pairs"], 29)
        self.assertEqual(result["selected_binary32_bits"]["f6"], [f"0x{x:08X}" for x in RAW_F6])
        self.assertEqual(result["selected_binary32_bits"]["f9"], [f"0x{x:08X}" for x in RAW_F9])
        self.assertEqual(bits(result["groups"]["M2"]["F9"]["Vi"]), 0x3CCEA649)

    def test_leading_warmup_zeros_ignored_as_pairs_but_trailing_zero_unavailable(self):
        leading = [{"period_published": "1", "f6": "-0.0", "f9": "0.0"},
                   {"period_published": "1", "f6": "0.0", "f9": "0.5"}] + rows_native()
        result = report_groups_candidate(leading)
        self.assertEqual(result["status"], "available")
        self.assertEqual((result["published_rows"], result["leading_zero_pairs_dropped"],
                          result["prepared_sample_pairs"]), (30, 2, 28))
        self.assertEqual(result["selected_binary32_bits"]["f6"], [f"0x{x:08X}" for x in RAW_F6])
        for field, other in (("f6", "0.25"), ("f9", "0.125")):
            bad = rows_native() + [{"period_published": "1", "f6": "0.0" if field == "f6" else other,
                                    "f9": "0.0" if field == "f9" else other}]
            result = report_groups_candidate(bad)
            self.assertEqual(result["status"], "unavailable")
            self.assertIsNone(result["groups"])
            self.assertEqual(result["reason"], "non-leading zero in f6 or f9 has unknown lifecycle")
            self.assertEqual((result["published_rows"], result["prepared_sample_pairs"]), (29, 28))

    def test_repeat_positive_pairs_are_retained(self):
        first = rows_native()[0]
        result = report_groups_candidate([first] + rows_native()[:27])
        self.assertEqual(result["status"], "available")
        self.assertEqual(result["prepared_sample_pairs"], 28)
        self.assertEqual(result["selected_binary32_bits"]["f6"][:2],
                         [f"0x{RAW_F6[0]:08X}"] * 2)
        self.assertEqual(result["selected_binary32_bits"]["f6"][2], f"0x{RAW_F6[1]:08X}")
        native = report_groups_candidate(rows_native())
        self.assertNotEqual(result["groups"]["M"]["raw_f6"]["population_sigma"]["binary32_bits"],
                            native["groups"]["M"]["raw_f6"]["population_sigma"]["binary32_bits"])

    def test_short_history_and_bad_inputs_are_explicit_unavailable(self):
        rows = rows_native()
        empty = report_groups_candidate([])
        self.assertEqual(empty["status"], "unavailable")
        self.assertIsNone(empty["groups"])
        self.assertEqual(empty["reason"], "fewer than 28 positive paired readings")
        self.assertEqual((empty["published_rows"], empty["prepared_sample_pairs"]), (0, 0))
        short = report_groups_candidate(rows[:27])
        self.assertEqual(short["status"], "unavailable")
        self.assertIsNone(short["groups"])
        self.assertEqual((short["published_rows"], short["prepared_sample_pairs"]), (27, 27))
        cases = [
            ({"f6": "-0.125", "f9": "0.25"}, "published f6 or f9 is negative"),
            ({"f6": "0.125", "f9": "-1e-30"}, "published f6 or f9 is negative"),
            ({"f6": "NaN", "f9": "0.25"}, "published row has missing, nonnumeric, nonfinite or overflowing f6 or f9"),
            ({"f6": "0.125", "f9": "inf"}, "published row has missing, nonnumeric, nonfinite or overflowing f6 or f9"),
            ({"f6": "bad", "f9": "0.25"}, "published row has missing, nonnumeric, nonfinite or overflowing f6 or f9"),
            ({"f9": "0.25"}, "published row has missing, nonnumeric, nonfinite or overflowing f6 or f9"),
            ({"f6": "1e39", "f9": "0.25"}, "published row has missing, nonnumeric, nonfinite or overflowing f6 or f9"),
        ]
        for bad, reason in cases:
            with self.subTest(bad=bad):
                result = report_groups_candidate(rows + [{"period_published": "1", **bad}])
                self.assertEqual(result["status"], "unavailable")
                self.assertEqual(result["reason"], reason)
                self.assertIsNone(result["groups"])
                self.assertEqual((result["published_rows"], result["prepared_sample_pairs"]), (29, 28))

    def test_f9_ceiling_and_own_sigma_via_alternating_values(self):
        rows = [{"period_published": "1", "f6": str(1 if i % 2 == 0 else 9),
                 "f9": str(1 if i % 2 == 0 else 9)} for i in range(28)]
        result = report_groups_candidate(rows)
        self.assertEqual(result["status"], "available")
        group = result["groups"]["M"]
        self.assertEqual(tuple(bits(group["F6"][key]) for key in ("M", "S", "Vi")),
                         (0x40A00000, 0x40800000, 0x3F4CCCCD))
        self.assertEqual(tuple(bits(group["F9"][key]) for key in ("M", "S", "Vi")),
                         (0x3F800000, 0x40800000, 0x40800000))

    def test_artifact_state_manifest_and_legacy_views_unchanged(self):
        rows = rows_native()
        factors = measured_factor_candidates(rows)
        self.assertEqual(factors["schema"], "vibra.measured-factor-candidates/v3")
        self.assertEqual(factors["report_groups_candidate"]["status"], "available")
        for key in ("factors", "timed_window_candidates", "normalized_f6_candidate"):
            self.assertIn(key, factors)
        self.assertEqual(factors["normalized_f6_candidate"]["status"], "available")
        with test_workspace(prefix=".report-groups-", parent=HERE.parent / "build") as td:
            directory = Path(td)
            lines = ["\t".join(COLUMNS)]
            for index, row in enumerate(rows):
                complete = {name: "0" for name in COLUMNS}
                complete.update(frame=str(index), time_s=str(0.2 + index * 0.2),
                                period_published="1", f6=row["f6"], f9=row["f9"])
                lines.append("\t".join(complete[name] for name in COLUMNS))
            (directory / "metrics.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
            state: dict[str, object] = {"id": "0123456789ab", "status": "done", "f1x_mode": "default"}
            generate_artifacts(directory, state)
            written = json.loads((directory / "measured_factor_candidates.json").read_text(encoding="utf-8"))
            self.assertEqual(written["report_groups_candidate"], state["report_groups_candidate"])
            self.assertEqual(written["report_groups_candidate"]["status"], "available")
            self.assertFalse(written["native_compatible"])
            self.assertEqual([item["name"] for item in state["artifacts"]],
                             ["metrics.tsv", "measured_factor_candidates.json"])
            manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["job"]["report_groups_candidate"], state["report_groups_candidate"])
            self.assertFalse(manifest["coverage"]["native_compatible"])
            self.assertEqual({p.name for p in directory.iterdir()},
                             {"metrics.tsv", "measured_factor_candidates.json", "manifest.json"})


if __name__ == "__main__":
    unittest.main()
