"""Negative and frozen-baseline tests for the R58 C++ comparison audit."""
from __future__ import annotations

import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import compare_f6f9_timed_cpp_r58 as audit  # noqa: E402

OUTPUT = audit.ROOT / "analysis/native_f6f9_time_windows_r58/cpp_comparison.json"
R58_TSV = audit.ROOT / audit.RUN_FILES["R58"]["tsv"][0]


def float32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def value32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


class TimedCppR58Tests(unittest.TestCase):
    def test_frozen_output_reproducible_and_all_runs_exact(self) -> None:
        result = audit.compare()
        self.assertEqual(result, json.loads(OUTPUT.read_text(encoding="utf-8")))
        self.assertEqual(result["totals"], {"runs": 4, "fields_compared": 72, "exact_matches": 72, "mismatches": 0})
        for run, item in result["runs"].items():
            self.assertEqual(item["cpp_matches"], 18, run)
            self.assertEqual(item["mismatched_fields"], [], run)
        self.assertEqual(result["runs"]["R54_A"]["selected_counts"]["M"], {"F6": 14, "F9": 14})
        self.assertEqual(result["runs"]["R54_A"]["selected_counts"]["M1"], {"F6": 4, "F9": 4})
        self.assertEqual(result["runs"]["R57"]["selected_counts"]["M"], {"F6": 16, "F9": 16})
        self.assertEqual(result["runs"]["R58"]["raw_observed_changes"], {"F6": 230, "F9": 229})
        self.assertEqual(result["runs"]["R58"]["selected_counts"]["M"], {"F6": 28, "F9": 28})
        self.assertEqual(result["runs"]["R58"]["selected_counts"]["M1"], {"F6": 14, "F9": 14})
        self.assertEqual(result["runs"]["R58"]["selected_counts"]["M2"], {"F6": 14, "F9": 14})

    def test_frozen_pin_rejects_same_length_mutation(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "pinned.txt"
            original = b"unchanged frozen evidence\n"
            path.write_bytes(original)
            pin = (len(original), audit._sha(original))
            audit._check_pin(path, pin)
            path.write_bytes(b"unchanged frozen evidencE\n")
            with self.assertRaisesRegex(ValueError, "pinned file changed"):
                audit._check_pin(path, pin)

    def test_changed_observed_raw_value_is_not_silently_accepted(self) -> None:
        lines = R58_TSV.read_text(encoding="utf-8").splitlines()
        direct: list[int] = []
        last_index: int | None = None
        last_bits = 0
        seen = False
        for index, line in enumerate(lines[1:], 1):
            cols = line.split("\t")
            if (int(cols[2]), int(cols[3])) != (191, 0):
                continue
            direct.append(index)
            word = int(cols[4])
            if not seen and word:
                seen = True
                last_bits = word
                last_index = index
            elif seen and word != last_bits:
                last_bits = word
                last_index = index
        self.assertIsNotNone(last_index)
        changed = float32(value32(last_bits) + 0.05)
        changed_bits = audit._bits(changed)
        self.assertNotEqual(changed, value32(last_bits))
        for index in direct:
            if index >= last_index:
                cols = lines[index].split("\t")
                cols[4] = str(changed_bits)
                cols[5] = repr(changed)
                lines[index] = "\t".join(cols)
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "native_values_fast.tsv"
            path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
            result = audit.compare(verify_pins=False, overrides={"R58": {"tsv": path}})
            self.assertEqual(result["runs"]["R54_A"]["cpp_matches"], 18)
            self.assertLess(result["runs"]["R58"]["cpp_matches"], 18)
            self.assertTrue(result["runs"]["R58"]["mismatched_fields"])
            self.assertLess(result["totals"]["exact_matches"], 72)

    def test_f32_text_and_binary32_word_must_agree(self) -> None:
        lines = R58_TSV.read_text(encoding="utf-8").splitlines()
        for index, line in enumerate(lines[1:], 1):
            cols = line.split("\t")
            if (int(cols[2]), int(cols[3])) == (191, 0) and int(cols[4]) != 0:
                cols[4] = str(int(cols[4]) ^ 1)
                lines[index] = "\t".join(cols)
                break
        else:
            self.fail("no nonzero F6 raw value")
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "native_values_fast.tsv"
            path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
            with self.assertRaisesRegex(ValueError, "printed float32"):
                audit._parse_scalar(path)

    def test_cpp_leaf_rejects_empty_half_window(self) -> None:
        # Both streams have a sample at time 2, hence M is nonempty, but M1 is
        # empty.  A comparison must fail instead of fabricating a statistic.
        request = "1\n1 1 0 1 3\n2.0 3f800000\n2.0 3f800000\n"
        with self.assertRaisesRegex(ValueError, "rejected case 0"):
            audit._invoke_validator(audit.VALIDATOR, request, 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
