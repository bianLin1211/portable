#!/usr/bin/env python3
"""Audit the R61 read-only native grouped-scalar survey.

The survey is forensic evidence from a Windows vendor diagnostic process.  It is
not called by production, is not an own measurement implementation, and does
not establish that the exposed statistics are upstream of raw F6/F9.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import statistics
import struct
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = "analysis/native_grouped_scalars_r61"
SCHEMA = "vibra.native-grouped-scalars-audit-r61/v1"
HEADER = "poll\tms\tid\tsub_id\tbits\tf32\ttime\tprogress\tnframe\tready"
PINS = {
    ARCHIVE + "/native_M.xml": (715303, "6b8505624848f53f253934e623fb33e195c20832ea366a54342df0708c4638ac"),
    ARCHIVE + "/native_hist_h_callback_stream.txt": (102859, "47b26d28c1ccc2eb06c0c6bf5292aeb1fc25438f042f22f8d3abf43fc193c55a"),
    ARCHIVE + "/native_values_group.tsv": (17162914, "02f279c92bbd006de0dd3a57efd4e6d53823a6d387f9b7a38d4f5f74b3caf73f"),
    ARCHIVE + "/native_var_events.csv": (65995, "d63d3d84664a7f46839dc04c2eab61fb479c8b6bc7a9230d8d05c299f9678564"),
    ARCHIVE + "/probe.log": (5078, "4593c9c6d2392c5cce2f1cb16b861876156e0da66be67119fb6009cd0bbd3a4b"),
    ARCHIVE + "/native_grouped_values_probe.cpp": (15069, "f15fb6f9374d199495fe32f755e8a9e34761dfca1951a35bc1b980d712b44eb2"),
    ARCHIVE + "/portable_offline_sxt.tsv": (356962, "c459861ced1e9e12b9499f06a0f9b3de0f56566b44e4c40fae15c41e456d7d21"),
    "report_video/sxt_640x480.avi": (45766482, "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22"),
    "analysis/native_f6f9_aggregation_r54/run_a_values.tsv": (2920619, "5cffff7801043096bbb9dc5997b8dd70385223ae267c2fc1b110838689892d18"),
    "analysis/native_f6f9_aggregation_r54/run_b_values.tsv": (2915535, "80269b1c18979cb0a1e3ff197dcc030ba250c382043359e989733e5d5b7ad2c3"),
    "Vibraimage_SDK/run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "Vibraimage_SDK/run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": (15382, "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188"),
}
DIRECT = (191, 192, 193, 194)
NAMES = {
    45: "VI_FILTER_F6_N", 58: "VI_VAR_NFRAME", 191: "VI_VAR_STAT_RES_F6", 192: "VI_VAR_STAT_RES_F7",
    193: "VI_VAR_STAT_RES_F8", 194: "VI_VAR_STAT_RES_F9", 183: "VI_VAR_STAT_RES_F1X",
    184: "VI_VAR_STAT_RES_F1D", 185: "VI_VAR_STAT_RES_F1", 189: "VI_VAR_STAT_RES_F5X",
    190: "VI_VAR_STAT_RES_F5", 170: "VI_VAR_STAT_INTEGR2A", 171: "VI_VAR_STAT_INTEGR1A",
    172: "VI_VAR_STAT_INTEGR0A", 173: "VI_VAR_STAT_INTEGR2B", 174: "VI_VAR_STAT_INTEGR1B",
    175: "VI_VAR_STAT_INTEGR0B", 285: "VI_VAR_STAT_RES_II1", 286: "VI_VAR_STAT_RES_II2",
}


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def bits_float(word: int) -> float:
    return struct.unpack("<f", struct.pack("<I", word))[0]


def float_bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def read_native_normalized(path: Path) -> dict[str, dict[str, tuple[str, str, str]]]:
    """Read the second (normalized) F6/F9 occurrence in each native group."""
    root = ET.parse(path).getroot()
    result = {}
    for group in ("M", "M1", "M2"):
        section = root.find(group)
        if section is None or len(list(section)) != 50:
            raise ValueError(f"native M XML group {group} does not have 50 items")
        result[group] = {}
        for ident in ("VI_VAR_STAT_RES_F6", "VI_VAR_STAT_RES_F9"):
            matches = [item for item in section if item.findtext("id") == ident]
            if len(matches) != 2:
                raise ValueError(f"native {group}/{ident}: expected percentage and normalized items")
            triple = tuple(matches[1].findtext(key) for key in ("M", "S", "Vi"))
            if any(value is None for value in triple):
                raise ValueError(f"native {group}/{ident}: missing field")
            result[group][ident[-2:]] = triple
    return result


EXPECTED_NATIVE_BITS = {
    "M": {"F6": ("3e43da8a", "3c6a6f31", "3d9936e1"), "F9": ("3e12857f", "3ce165d9", "3e44e7e1")},
    "M1": {"F6": ("3e44d1d8", "3bbf02d4", "3cf871dd"), "F9": ("3d6ec389", "3c3aee67", "3e486cfa")},
    "M2": {"F6": ("3e40497a", "3c86506b", "3db2d175"), "F9": ("3e27e486", "3c9be3fb", "3dedb309")},
}


def parse_values(path: Path, targets_per_poll: int) -> dict[tuple[int, int], list[tuple[int, int, float, int]]]:
    with path.open("r", encoding="utf-8", newline="") as stream:
        lines = stream.read().splitlines()
    if not lines or lines[0] != HEADER:
        raise ValueError("unexpected native TSV header")
    rows: dict[tuple[int, int], list[tuple[int, int, float, int]]] = {}
    polls = 0
    for number, line in enumerate(lines[1:], 1):
        cols = line.split("\t")
        if len(cols) != 10:
            raise ValueError(f"row {number}: wrong column count")
        try:
            poll, ms, ident, sub, word = map(int, cols[:5])
            time_value = float(cols[6])
        except ValueError as exc:
            raise ValueError(f"row {number}: malformed numeric cell") from exc
        if poll != polls // targets_per_poll:
            raise ValueError(f"row {number}: poll order differs from {targets_per_poll} targets per poll")
        polls += 1
        if (ident, sub) not in rows:
            if polls > targets_per_poll:
                raise ValueError("inconsistent target order in later poll")
            rows[(ident, sub)] = []
        rows[(ident, sub)].append((ms, word, time_value, int(cols[9])))
        actual = bits_float(word)
        printed_text = cols[5].strip()
        if math.isnan(actual):
            if not re.fullmatch(r"[-+]?nan(?:\(ind\))?", printed_text, re.IGNORECASE):
                raise ValueError(f"row {number}: NaN bits have unexpected printed text")
        else:
            try:
                printed = float(printed_text)
            except ValueError as exc:
                raise ValueError(f"row {number}: malformed printed float") from exc
            # The vendor prints a shortest float32 decimal with limited digits;
            # its correct validation is round-trip to the recorded binary32.
            roundtrip = struct.unpack("<I", struct.pack("<f", printed))[0]
            if math.isnan(printed) or roundtrip != word:
                raise ValueError(f"row {number}: bits disagree with printed float")
    if not polls or polls % targets_per_poll:
        raise ValueError("incomplete poll block")
    if len(rows) != targets_per_poll or any(len(v) != polls // targets_per_poll for v in rows.values()):
        raise ValueError("target coverage is not rectangular")
    return rows


def raw_changes(values: list[tuple[int, int, float, int]]) -> list[int]:
    result: list[int] = []
    last = 0
    for _, word, _, _ in values:
        if word == 0:
            if result:
                raise ValueError("direct raw value returned to zero after positive samples")
            continue
        if word != last:
            last = word
            result.append(word)
    if not result:
        raise ValueError("direct raw stream is empty")
    return result


def evaluate(root: Path = ROOT) -> dict[str, object]:
    checked = []
    for relative, (length, digest) in PINS.items():
        data = (root / relative).read_bytes()
        if len(data) != length or sha(data) != digest:
            raise ValueError(f"pinned file differs: {relative}")
        checked.append(relative)
    capture = json.loads((root / ARCHIVE / "capture.json").read_text(encoding="utf-8"))
    if capture["run"]["polls"] != 1906 or capture["run"]["targets_per_poll"] != 171:
        raise ValueError("capture metadata dimensions changed")
    series = parse_values(root / ARCHIVE / "native_values_group.tsv", 171)
    native_normalized = read_native_normalized(root / ARCHIVE / "native_M.xml")
    actual_native_bits = {}
    for group, factors in native_normalized.items():
        actual_native_bits[group] = {}
        for factor, triple in factors.items():
            actual = tuple(f"{float_bits(float(value)):08x}" for value in triple)
            if actual != EXPECTED_NATIVE_BITS[group][factor]:
                raise ValueError(f"native normalized bits differ: {group}/{factor}")
            actual_native_bits[group][factor] = list(actual)
    polls = 1906
    if capture["run"]["data_rows"] != polls * 171 or capture["run"]["returncode"] != 0:
        raise ValueError("capture dimensions or return code mismatch")
    direct_sequences = {}
    for ident in DIRECT:
        own = raw_changes(series[(ident, 0)])
        for run in ("run_a", "run_b"):
            r54 = parse_values(root / f"analysis/native_f6f9_aggregation_r54/{run}_values.tsv", 8)
            if own != raw_changes(r54[(ident, 0)]):
                raise ValueError(f"wide survey direct sequence differs from R54 {run}: {ident}")
        nonzero = [word for _, word, _, _ in series[(ident, 0)] if word != 0]
        if len(set(nonzero)) != len(own) or not all(word in set(nonzero) for word in own):
            raise ValueError("direct transition count does not match unique nonzero readings")
        direct_sequences[str(ident)] = {
            "changes_after_leading_zero_and_plateau_collapse": len(own),
            "unique_nonzero_bits": len(set(nonzero)),
            "nonzero_polls": len(nonzero),
            "first_hex": f"0x{own[0]:08x}", "last_hex": f"0x{own[-1]:08x}",
            "matches_R54_A_and_B_transition_sequence": True,
        }
    if [direct_sequences[str(i)]["changes_after_leading_zero_and_plateau_collapse"] for i in DIRECT] != [110, 109, 110, 109]:
        raise ValueError("direct channel coverage changed")
    nonzero_direct = []
    for (ident, sub), values in sorted(series.items()):
        if ident != 10009 and sub == 0 and any(word for _, word, _, _ in values):
            nonzero_direct.append({"id": ident, "name": NAMES.get(ident, ""),
                                   "unique_nonzero_bits": len({word for _, word, _, _ in values if word})})
    grouped = {sub: values for (ident, sub), values in series.items() if ident == 10009}
    nonzero_groups = []
    for sub, values in sorted(grouped.items()):
        words = [word for _, word, _, _ in values if word]
        if words:
            nonzero_groups.append({"sub_id": sub, "name": NAMES.get(sub, ""),
                                   "unique_nonzero_bits": len(set(words)), "nonzero_polls": len(words)})
    if len(grouped) != 161 or len(nonzero_groups) != 105:
        raise ValueError("grouped channel coverage changed")
    snapshot = {}
    for ident in DIRECT:
        raw = series[(ident, 0)]
        group_values = grouped[ident]
        differing = [(poll, raw_row[1], group_row[1], raw_row[2], group_row[2]) for poll, (raw_row, group_row)
                     in enumerate(zip(raw, group_values)) if raw_row[1] and group_row[1] and raw_row[1] != group_row[1]]
        if len(differing) != 22 or differing[0][0] != 1884 or differing[-1][0] != 1905:
            raise ValueError(f"same-id grouped/direct divergence changed for {ident}")
        if any(a[1] != b[1] for a, b in zip(raw[:1884], group_values[:1884])) or any(
                a[1] == b[1] for a, b in zip(raw[1884:], group_values[1884:])):
            raise ValueError(f"same-id bitwise pattern changed outside terminal snapshot for {ident}")
        if any(not (values[3] == 17.0 and values[4] == 17.0) for values in differing):
            raise ValueError("divergence is not confined to terminal t=17.0 snapshot")
        eq = sum(raw_row[1] == group_row[1] for raw_row, group_row in zip(raw, group_values)
                 if raw_row[1] and group_row[1])
        snapshot[str(ident)] = {
            "identical_all_polls_before_snapshot": 1884,
            "equal_nonzero_polls": eq, "both_nonzero_polls": sum(bool(a[1] and b[1]) for a, b in zip(raw, group_values)),
            "differing_polls": len(differing), "first_differing_poll": differing[0][0],
            "first_differing_time": differing[0][3], "direct_final_float": bits_float(differing[0][1]),
            "grouped_final_float": bits_float(differing[0][2]),
            "direct_final_hex": f"0x{differing[0][1]:08x}", "grouped_final_hex": f"0x{differing[0][2]:08x}",
        }
    if grouped[191][-1][1] != int(actual_native_bits["M"]["F6"][0], 16) or grouped[194][-1][1] != int(actual_native_bits["M"]["F9"][0], 16):
        raise ValueError("final grouped F6.M/F9.M do not match normalized native M")
    if any(bits_float(grouped[ident][-1][1]) != bits_float(int(actual_native_bits["M"][factor][0], 16))
           for ident, factor in ((191, "F6"), (194, "F9"))):
        raise ValueError("grouped final values are not identical after decimal round-trip")
    return {
        "schema": SCHEMA, "scope": "read-only native forensic survey, not own upstream or production",
        "pins_checked": checked, "polls": polls, "targets_per_poll": 171, "data_rows": polls * 171,
        "direct_sampled_ids": [45, 58, 143, 144, 145, 146, 191, 192, 193, 194],
        "grouped_container_id": 10009, "grouped_sub_ids": "143..303 inclusive = 161 channels",
        "direct_nonzero_channels": nonzero_direct,
        "direct_raw_F6_F9_transitions": direct_sequences,
        "grouped_nonzero_channels": len(nonzero_groups), "grouped_all_zero_channels": len(grouped) - len(nonzero_groups),
        "grouped_nonzero_examples": nonzero_groups,
        "same_id_container_equals_direct_until_snapshot": snapshot,
        "native_M_XML_normalized_bits": actual_native_bits,
        "portable_independent_run": {"executable_sha256": "7f86c4704edf16e596822a761a4af2177eeae8f369a77434617d6abfa874afaa",
                                     "frames": 1903, "published_rows": 422,
                                     "fed_to_vendor": False, "used_to_fit_native_values": False},
        "negative_probe_boundary": "An earlier exploratory direct GetVarF1 sweep reached unsupported id141 and exited 0xC00000FD with only 143 partial rows. That failed scratch capture is not evidence or archived raw data.",
        "conclusion": "Direct channels191..194 reproduced R54 raw sequences. Container10009 exposed 105 varying result channels; existence of other result fields does not establish their use as upstream. Same-id container rows change to final normalized snapshots at t=17.0, and final grouped F6.M/F9.M equal native M. The image-to-F6/F9 upstream is not recovered.",
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    result = evaluate()
    encoded = json.dumps(result, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    args.output.write_text(encoded, encoding="utf-8", newline="\n")
    print(f"OK {SCHEMA}: polls=1906 targets=171 rows=325926 direct_sequences=R54_exact grouped_nonzero=105 json_sha256={sha(encoded.encode('utf-8'))}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
