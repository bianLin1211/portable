"""Compare native F6/F9 with the built portable C++ timed-window leaf.

This reads frozen vendor captures and sends already-observed scalar samples to
the opt-in diagnostic validator executable.  It neither runs nor modifies the
vendor engine, and does not connect the leaf to production.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
SCHEMA = "vibra.native-f6f9-timed-cpp-r58/v1"
VALIDATOR = ROOT / "portable/build/Release/validate_f6f9_timed_statistics.exe"
VALIDATOR_SHA = "9a697fb2f69220c0e23ff3a44285bc478de9df4b57ac49c963e2168c5cdbdcef"
WINDOWS = (15.0, 16.0, 17.0)
GROUPS = ("M", "M1", "M2")
FACTORS = ("F6", "F9")
FIELDS = ("M", "S", "Vi")
FACTOR_IDS = {"F6": "VI_VAR_STAT_RES_F6", "F9": "VI_VAR_STAT_RES_F9"}
FLAT = tuple((group, factor, field) for group in GROUPS for factor in FACTORS for field in FIELDS)
DIRECT = ((191, 0), (194, 0))
HEADER = "poll\tms\tid\tsub_id\tbits\tf32\ttime\tprogress\tnframe\tready"

RUN_FILES = {
    "R54_A": {
        "m": ("analysis/native_f6f9_aggregation_r54/run_a_native_M.xml", 713746, "39a38487a58687893bcdf2f6caabd551a61e7bcab38d2feafdc0bab62d855553"),
        "tsv": ("analysis/native_f6f9_aggregation_r54/run_a_values.tsv", 2920619, "5cffff7801043096bbb9dc5997b8dd70385223ae267c2fc1b110838689892d18"),
    },
    "R54_B": {
        "m": ("analysis/native_f6f9_aggregation_r54/run_b_native_M.xml", 714065, "f3021b499f2b3112916d89acfaf6142588bbe3038fea9477d4a86012d95bfef1"),
        "tsv": ("analysis/native_f6f9_aggregation_r54/run_b_values.tsv", 2915535, "80269b1c18979cb0a1e3ff197dcc030ba250c382043359e989733e5d5b7ad2c3"),
    },
    "R57": {
        "m": ("analysis/native_f6f9_holdout_r57/native_M.xml", 715123, "e0a7703676c3777071a1a3559441d5ecec00620793b355db3f000ac066d00478"),
        "tsv": ("analysis/native_f6f9_holdout_r57/native_values_fast.tsv", 2974800, "922a7e4113ddb7cc80102bf3e88ce2878cd104a249c2747552ad14c58ca48d32"),
    },
    "R58": {
        "m": ("analysis/native_f6f9_time_windows_r58/native_M.xml", 714813, "9b51e7622dae6ec1915118f2bf230af2b9f69bff2b5346525e09f3b2a7c2ae92"),
        "tsv": ("analysis/native_f6f9_time_windows_r58/native_values_fast.tsv", 2998276, "042e5677163f323f04d9d62810d1ed305cb2d57267438b1cc29ca4a5c824c992"),
    },
}
R58_EXTRA_PINS = {
    "analysis/native_f6f9_time_windows_r58/preregistration.json": (3581, "8bd773d10daa7ba6fe658a17faca8c0270ae48f849e1d2e3740433fe25a68473"),
    "analysis/native_f6f9_time_windows_r58/capture.json": (1764, "9e8f3fb729e906f4f1c3b69233819cb19998b2bdd70aea87b374f2bde35a4bdf"),
    "analysis/native_f6f9_time_windows_r58/native_hist_h_callback_stream.txt": (100883, "fd36ed1db88405d73837fd1f831b970e78bb4c5cd08a4319815cc8be3590eb12"),
    "analysis/native_f6f9_time_windows_r58/native_var_events.csv": (65995, "45795d9e2e2d78d54fd6dfe72cebd8436cb093fde7df374caa43ace94e32bdf3"),
    "analysis/native_f6f9_time_windows_r58/probe.log": (15556, "797442d63b0f8f644b37cc71fba887affd3450d42a6ecba674b6803fd1f360a9"),
    "analysis/native_f6f9_time_windows_r58/stimulus.avi": (9364974, "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f"),
    "analysis/native_f6f9_time_windows_r58/native_fast_values_probe.cpp": (13102, "3fa053f9ad9b960391825c2caa206803d0497b0e38e270001cf3acfea031d415"),
}
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "Vibraimage_SDK/run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": (15382, "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188"),
    "Vibraimage_SDK/run/ffmpeg.exe": (68689920, "d31ebba89cb8769ee3b4de88c17d06fef6a00d818ff464e72740d4e7f0584aa7"),
}


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _value(word: int) -> float:
    return struct.unpack("<f", struct.pack("<I", word))[0]


def _hexword(word: int) -> str:
    return f"0x{word:08x}"


def _check_pin(path: Path, pin: tuple[int, str]) -> None:
    try:
        data = path.read_bytes()
    except OSError as exc:
        raise ValueError(f"cannot read pinned file {path}: {exc}") from exc
    if len(data) != pin[0] or _sha(data) != pin[1]:
        raise ValueError(f"pinned file changed: {path}")


def _parse_native(path: Path) -> dict[str, dict[str, dict[str, float]]]:
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as exc:
        raise ValueError(f"malformed native XML {path.name}: {exc}") from exc
    if root.tag != "stat":
        raise ValueError("native M root is not stat")
    normalized: dict[str, dict[str, dict[str, float]]] = {}
    for group in GROUPS:
        section = root.find(group)
        items = list(section) if section is not None else []
        if len(items) != 50:
            raise ValueError(f"{group}: expected 50 native rows")
        normalized[group] = {}
        for factor, native_id in FACTOR_IDS.items():
            rows: list[dict[str, float]] = []
            for item in items:
                if item.findtext("id") != native_id:
                    continue
                try:
                    triple = {field: _f32(float(item.findtext(field))) for field in FIELDS}
                except (TypeError, ValueError) as exc:
                    raise ValueError(f"{group}/{factor}: malformed numeric triple") from exc
                if not all(math.isfinite(value) and value >= 0.0 for value in triple.values()):
                    raise ValueError(f"{group}/{factor}: non-finite or negative triple")
                rows.append(triple)
            if len(rows) != 2:
                raise ValueError(f"{group}/{factor}: expected percentage then normalized row")
            percentage, norm = rows
            if any(_bits(percentage[field]) != _bits(_f32(norm[field] * 100.0)) for field in FIELDS):
                raise ValueError(f"{group}/{factor}: percentage companion differs")
            normalized[group][factor] = norm
        for factor in FACTORS:
            row = normalized[group][factor]
            if _bits(row["Vi"]) != _bits(_f32(row["S"] / row["M"])):
                raise ValueError(f"{group}/{factor}: native Vi relation differs")
        if _bits(normalized[group]["F9"]["M"]) != _bits(_f32(10.0 * normalized[group]["F6"]["S"])):
            raise ValueError(f"{group}: native F9.M relation differs")
    return normalized


def _parse_scalar(path: Path) -> tuple[list[tuple[int, str, float]], ...]:
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except (OSError, UnicodeError) as exc:
        raise ValueError(f"cannot read scalar TSV {path.name}: {exc}") from exc
    if not lines or lines[0] != HEADER:
        raise ValueError("unexpected scalar TSV header")
    by_poll: dict[int, dict[tuple[int, int], tuple[int, int, str]]] = {}
    for line in lines[1:]:
        cols = line.split("\t")
        if len(cols) != 10:
            raise ValueError("malformed scalar TSV row")
        try:
            poll, ms, ident, sub, word = map(int, cols[:5])
            float32, time_text, progress, nframe = cols[5:9]
            ready = int(cols[9])
            numeric_fields = (float(float32), float(time_text), float(progress), float(nframe))
        except ValueError as exc:
            raise ValueError("non-numeric scalar TSV cell") from exc
        if not all(math.isfinite(value) for value in numeric_fields):
            raise ValueError("non-finite scalar TSV cell")
        if poll < 0 or not 0 <= word <= 0xFFFFFFFF or not math.isfinite(_value(word)):
            raise ValueError("invalid poll or binary32 word")
        if _bits(float(float32)) != word:
            raise ValueError("printed float32, bits, or time differs")
        row = by_poll.setdefault(poll, {})
        key = (ident, sub)
        if key in DIRECT:
            if key in row:
                raise ValueError("duplicate direct target in poll")
            row[key] = (word, ms, time_text)
    if not by_poll or set(by_poll) != set(range(max(by_poll) + 1)):
        raise ValueError("non-contiguous scalar polls")
    if any(set(row) != set(DIRECT) for row in by_poll.values()):
        raise ValueError("direct target missing from a poll")
    streams: list[list[tuple[int, str, float]]] = []
    for key in DIRECT:
        changes: list[tuple[int, str, float]] = []
        seen_nonzero = False
        last = 0
        previous_ms = -1
        for poll in range(max(by_poll) + 1):
            word, ms, time_text = by_poll[poll][key]
            if ms < previous_ms:
                raise ValueError("direct scalar milliseconds decreased")
            previous_ms = ms
            if seen_nonzero:
                if word == 0:
                    raise ValueError("direct scalar returned to zero")
                if word != last:
                    changes.append((word, time_text, float(time_text)))
                    last = word
            elif word != 0:
                seen_nonzero = True
                last = word
                changes.append((word, time_text, float(time_text)))
        if not changes:
            raise ValueError("direct scalar never became nonzero")
        if any(float(t) < float(changes[i - 1][1]) for i, (_, t, _) in enumerate(changes) if i):
            raise ValueError("observed change timestamps decreased")
        if any(not math.isfinite(_value(word)) or _value(word) <= 0.0 for word, _, _ in changes):
            raise ValueError("observed change is not finite positive")
        streams.append(changes)
    return streams[0], streams[1]


def _selected(samples: list[tuple[int, str, float]], lower: float, upper: float) -> list[tuple[int, str, float]]:
    return [sample for sample in samples if lower < sample[2] <= upper]


def _batch_input(raw_runs: dict[str, tuple[list, list]]) -> str:
    lines = [str(len(raw_runs))]
    for f6, f9 in raw_runs.values():
        lines.append(f"{len(f6)} {len(f9)} {WINDOWS[0]:.17g} {WINDOWS[1]:.17g} {WINDOWS[2]:.17g}")
        for word, time_text, _ in (*f6, *f9):
            lines.append(f"{time_text} {word:x}")
    return "\n".join(lines) + "\n"


def _invoke_validator(validator: Path, stdin_text: str, cases: int) -> list[list[int]]:
    try:
        completed = subprocess.run(
            [str(validator), "--stdin-timed-bits"], input=stdin_text,
            text=True, encoding="ascii", capture_output=True, timeout=30, check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise ValueError(f"validator invocation failed: {exc}") from exc
    if completed.returncode != 0:
        raise ValueError(f"validator rejected input rc={completed.returncode}: {completed.stderr.strip()}")
    words = completed.stdout.splitlines()
    if len(words) != cases * 18 or any(not re.fullmatch(r"[0-9a-f]{8}", word) for word in words):
        raise ValueError("validator returned unexpected word count or format")
    if completed.stderr.strip() != f"cases={cases}":
        raise ValueError("validator returned unexpected completion marker")
    return [[int(word, 16) for word in words[i * 18:(i + 1) * 18]] for i in range(cases)]


def compare(validator: Path = VALIDATOR, *, verify_pins: bool = True,
            overrides: dict[str, dict[str, Path]] | None = None) -> dict[str, Any]:
    if verify_pins:
        _check_pin(validator, (35328, VALIDATOR_SHA))
        for spec in RUN_FILES.values():
            for value in spec.values():
                _check_pin(ROOT / value[0], (value[1], value[2]))
        for relative, pin in (*R58_EXTRA_PINS.items(), *VENDOR_PINS.items()):
            _check_pin(ROOT / relative, pin)
    raw_runs: dict[str, tuple[list, list]] = {}
    native_runs: dict[str, dict] = {}
    for name, spec in RUN_FILES.items():
        m_path = (overrides or {}).get(name, {}).get("m", ROOT / spec["m"][0])
        tsv_path = (overrides or {}).get(name, {}).get("tsv", ROOT / spec["tsv"][0])
        native_runs[name] = _parse_native(m_path)
        raw_runs[name] = _parse_scalar(tsv_path)
    outputs = _invoke_validator(validator, _batch_input(raw_runs), len(raw_runs))
    result_runs: dict[str, Any] = {}
    total_matches = 0
    for (name, (f6, f9)), words in zip(raw_runs.items(), outputs):
        native = native_runs[name]
        matches = 0
        mismatches = []
        predicted_bits: dict[str, int] = {}
        for (group, factor, field), word in zip(FLAT, words):
            label = f"{group}/{factor}/{field}"
            predicted_bits[label] = word
            if word == _bits(native[group][factor][field]):
                matches += 1
            else:
                mismatches.append(label)
        total_matches += matches
        result_runs[name] = {
            "raw_observed_changes": {"F6": len(f6), "F9": len(f9)},
            "selected_counts": {
                group: {"F6": len(_selected(f6, lo, hi)), "F9": len(_selected(f9, lo, hi))}
                for group, (lo, hi) in zip(GROUPS, ((WINDOWS[0], WINDOWS[2]), (WINDOWS[0], WINDOWS[1]), (WINDOWS[1], WINDOWS[2])))
            },
            "native_normalized_bits": {
                group: {factor: {field: _hexword(_bits(native[group][factor][field])) for field in FIELDS} for factor in FACTORS}
                for group in GROUPS
            },
            "cpp_bits": {label: _hexword(word) for label, word in predicted_bits.items()},
            "cpp_matches": matches,
            "total_fields": 18,
            "mismatched_fields": mismatches,
        }
    return {
        "schema": SCHEMA,
        "verification": {
            "frozen_evidence_bytes_match": verify_pins,
            "vendor_bytes_match": verify_pins,
            "validator_sha256": _sha(validator.read_bytes()),
            "validator_pinned_match": _sha(validator.read_bytes()) == VALIDATOR_SHA,
            "frozen_vendor_files_modified_by_this_tool": False,
        },
        "windows": {
            "time_basis": "printed caller-observed source `time` column parsed as binary64",
            "M": {"lower_exclusive": WINDOWS[0], "upper_inclusive": WINDOWS[2]},
            "M1": {"lower_exclusive": WINDOWS[0], "upper_inclusive": WINDOWS[1]},
            "M2": {"lower_exclusive": WINDOWS[1], "upper_inclusive": WINDOWS[2]},
            "stream_counts_independent": True,
            "predeclared_before_R58_capture": True,
        },
        "runs": result_runs,
        "totals": {"runs": len(result_runs), "fields_compared": len(FLAT) * len(result_runs), "exact_matches": total_matches, "mismatches": len(FLAT) * len(result_runs) - total_matches},
        "scope_limits": [
            "The predeclared time windows are evaluated prospectively on R58 after selection from R54/R57; the same arithmetic is also checked on those earlier runs.",
            "The C++ executable receives scalar samples already observed through vendor GetVarF1. It does not acquire raw F6/F9 values from images.",
            "The tested leaf is diagnostic-only and is not called by the default offline driver, real-time bridge, web page, or HTTP API.",
            "Agreement concerns normalized F6/F9 triples only; native histH count production and overall two-XML acceptance remain unimplemented (0/2).",
        ],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--validator", type=Path, default=VALIDATOR)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    try:
        result = compare(args.validator.resolve())
        text = json.dumps(result, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
        if args.output:
            args.output.write_text(text, encoding="utf-8", newline="\n")
        print(f"OK {SCHEMA}: runs={result['totals']['runs']} cpp_matches={result['totals']['exact_matches']}/{result['totals']['fields_compared']} "
              + " ".join(f"{name}={item['cpp_matches']}/18" for name, item in result["runs"].items())
              + f" json_sha256={_sha(text.encode('utf-8'))}")
        return 0
    except (OSError, ValueError, KeyError, TypeError) as exc:
        print(f"FAIL {SCHEMA}: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
