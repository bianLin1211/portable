"""Contract tests; synthetic XML only exercises validation, never detection."""
import json
import sys
import unittest
from pathlib import Path

from native_basic_xml_contract import (
    ContractError, DESCRIPTION, SCHEMA, _paired, inspect_hist, inspect_m, inspect_pair,
)

ROOT = Path(__file__).resolve().parents[2]
CONTRACT = ROOT / "portable/contracts/native_basic_xml_contract_v1.json"


def make_m(items=49, with_id=False):
    parts = ['<?xml version="1.0" encoding="UTF-8"?><stat>']
    for group in ("M", "M1", "M2"):
        parts.append("<" + group + ">")
        for index in range(items):
            title = "" if index == 1 else f"measurement-{index}"
            extra = f"<id>VI_VAR_REPEATED_{index % 2}</id>" if with_id else ""
            number = "-1.3e-05" if index == 2 else str(index)
            parts.append(
                f"<item><title>{title}</title><M>{number}</M><S>0.5</S><Vi>1</Vi>"
                "<BMin>0</BMin><CMin>0</CMin><BMax>2</BMax><CMax>3</CMax>"
                f"{extra}</item>"
            )
        parts.append(f"</{group}>")
    parts.append("</stat>")
    return "".join(parts).encode()


def make_hist_document():
    bins = "".join(f'<V h="{i % 2}" n="{i // 2}">{i % 7}</V>' for i in range(512))
    block_nums = "<cFPS>5.0</cFPS><vMax>10</vMax><vMin>0</vMin><xMax>4</xMax><xMaxA>4</xMaxA><M>1</M><S>2</S><D>3</D>"
    return (
        '<?xml version="1.0" encoding="UTF-8"?><hist>'
        "<VER>7.0</VER><mFPS>5.0</mFPS><sDATE>20261214161537</sDATE><eDATE>20261214161637</eDATE>"
        f'<BLOCK id="1" name="VI_VAR_HIST_N_B0">{block_nums}</BLOCK>'
        f'<BLOCK id="2" name="VI_VAR_HIST_F_B0">{block_nums}</BLOCK>'
        f"<ALIGNED>{bins}</ALIGNED><UNALIGNED>{bins}</UNALIGNED></hist>"
    ).encode()


class NativeBasicContractTests(unittest.TestCase):
    def test_contract_description_equals_frozen_artifact(self):
        frozen = json.loads(CONTRACT.read_text(encoding="utf-8"))
        self.assertEqual(frozen["schema"], SCHEMA)
        self.assertEqual(frozen["evidence"]["reference_pairs"], 16)
        self.assertEqual(frozen["evidence"]["profiles"], {"observed-49-title": 8, "observed-50-id": 8})
        del frozen["evidence"]
        self.assertEqual(frozen, json.loads(json.dumps(DESCRIPTION)))

    def test_synthetic_shapes_are_not_detection_or_calibration(self):
        profile, result = inspect_m(make_m())
        self.assertEqual(profile, "observed-49-title")
        self.assertEqual(result["groups"]["M"]["measurement_numeric_fields"], 343)
        self.assertEqual(result["scientific_notation_values"], 3)
        self.assertEqual(result["nonzero_numeric_values"], 3 * (48 + 4 * 49))
        profile, result = inspect_m(make_m(50, True))
        self.assertEqual(profile, "observed-50-id")
        self.assertEqual(result["ids_present"], 150)
        self.assertEqual(result["duplicate_ids_retained"], 148)
        profile, result = inspect_hist(make_hist_document())
        self.assertEqual(profile, "observed-50-id")
        self.assertEqual(result["histograms"][0]["distributions"]["ALIGNED"]["nonzero_values"], 512 - 74)
        data = b"\r\n".join([make_hist_document()] * 3)
        self.assertEqual(inspect_hist(data)[0], "observed-49-title")
        self.assertEqual(inspect_hist(data)[1]["documents"], 3)

    def test_profile_mismatch_is_not_silently_accepted(self):
        with self.assertRaisesRegex(ContractError, "does not match required"):
            inspect_m(make_m(), "observed-50-id")
        with self.assertRaisesRegex(ContractError, "does not match required"):
            inspect_hist(make_hist_document(), "observed-49-title")
        with self.assertRaisesRegex(ContractError, "id presence must be consistent"):
            inspect_m(make_m().replace(b"<M1><item>", b"<M1><item><id>x</id>", 1))

    def test_missing_duplicate_or_nonfinite_measurements_are_rejected(self):
        original = make_m()
        with self.assertRaisesRegex(ContractError, "expected one M1"):
            inspect_m(original.replace(b"<M1>", b"<X>").replace(b"</M1>", b"</X>"))
        with self.assertRaisesRegex(ContractError, "expected one Vi"):
            inspect_m(original.replace(b"<Vi>1</Vi>", b"", 1))
        with self.assertRaises(ContractError):
            inspect_m(original.replace(b"<M>1</M>", b"<M>1</M><M>1</M>", 1))
        for bad in (b"NaN", b"Infinity", b"1e999", b"0x1", b"1,2"):
            with self.subTest(bad=bad), self.assertRaises(ContractError):
                inspect_m(original.replace(b"<S>0.5</S>", b"<S>" + bad + b"</S>", 1))
        for payload in (b"<!DOCTYPE x>", b"<!ENTITY x 'a'>"):
            with self.subTest(payload=payload), self.assertRaisesRegex(ContractError, "DTD/entity"):
                inspect_m(payload + original)

    def test_histogram_axes_counts_and_values_are_not_guessed(self):
        original = make_hist_document()
        with self.assertRaisesRegex(ContractError, "512 V bins"):
            inspect_hist(original.replace(b'<V h="1" n="255">0</V>', b"", 1))
        with self.assertRaisesRegex(ContractError, "expected V h=0 n=1"):
            inspect_hist(original.replace(b'h="0" n="1"', b'h="2" n="1"', 1))
        with self.assertRaisesRegex(ContractError, "expected V h=0 n=0"):
            inspect_hist(original.replace(b'<V h="0" n="0">', b'<V h="0" n="0" extra="1">', 1))
        with self.assertRaisesRegex(ContractError, "negative histogram"):
            inspect_hist(original.replace(b">0</V>", b">-0.1</V>", 1))
        with self.assertRaises(ContractError):
            inspect_hist(original.replace(b">0</V>", b">not-a-number</V>", 1))
        with self.assertRaisesRegex(ContractError, "expected two BLOCK nodes"):
            inspect_hist(original.replace(b'<BLOCK id="2"', b'<BLOCKX id="2"', 1)
                         .replace(b'</BLOCK><ALIGNED>', b'</BLOCKX><ALIGNED>', 1))
        with self.assertRaisesRegex(ContractError, "unexpected BLOCK attributes"):
            inspect_hist(original.replace(b'name="VI_VAR_HIST_F_B0"', b'name="VI_VAR_HIST_X_B0"', 1))

    def test_all_sixteen_read_only_native_reference_pairs(self):
        pairs = _paired(ROOT / "zs/result")
        self.assertEqual(len(pairs), 16)
        counts = {"observed-49-title": 0, "observed-50-id": 0}
        results = {}
        for m_path, hist_path in pairs:
            result = inspect_pair(m_path, hist_path)
            results[m_path.parent.name] = result
            counts[result["profile"]] += 1
            self.assertEqual(result["files"]["M"]["summary"]["profile"], result["files"]["histH"]["summary"]["profile"])
        self.assertEqual(counts, {"observed-49-title": 8, "observed-50-id": 8})
        legacy = results["bl1"]["files"]["M"]["summary"]
        self.assertEqual((legacy["nonzero_numeric_values"], legacy["scientific_notation_values"]), (640, 3))
        sdk = results["skd-zlx2"]["files"]["M"]["summary"]
        self.assertEqual((sdk["ids_present"], sdk["ids_unique"], sdk["duplicate_ids_retained"]), (150, 47, 103))
        self.assertEqual(results["bl1"]["files"]["histH"]["summary"]["documents"], 3)
        self.assertEqual(results["skd-zlx2"]["files"]["histH"]["summary"]["documents"], 1)
        for name in ("ALIGNED", "UNALIGNED"):
            self.assertEqual(results["skd-zlx2"]["files"]["histH"]["summary"]["histograms"][0]["distributions"][name]["nonzero_values"], 260)


if __name__ == "__main__":
    unittest.main()
