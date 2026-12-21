"""Read-only audit of two high-rate captures of the unchanged vendor engine.

This checks an empirical aggregation relationship for normalized F6/F9 values
in one report configuration.  It is an audit of captured native data, not a
production measurement backend and not a claim to recover raw per-frame F6/F9.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_f6f9_aggregation_r54"

# The archive is the frozen evidence; changing bytes invalidates this ledger.
ARCHIVE_PINS = {
    "capture.json": (2210, "3f8e4dc140b35e915c0901f03d28735984d5a5429ea86d0310bf0297670367f3"),
    "native_fast_values_probe.cpp": (13102, "3fa053f9ad9b960391825c2caa206803d0497b0e38e270001cf3acfea031d415"),
    "run_a_native_M.xml": (713746, "39a38487a58687893bcdf2f6caabd551a61e7bcab38d2feafdc0bab62d855553"),
    "run_a_native_hist_h_stream.txt": (102859, "b2550b2fe8d15c897b31ee71ec651a8bfbe2c3a2ab42269c2b07728e67f15323"),
    "run_a_values.tsv": (2920619, "5cffff7801043096bbb9dc5997b8dd70385223ae267c2fc1b110838689892d18"),
    "run_a_probe.log": (15310, "d7584d2d3373f338c7bada93015e51de256ba2a8321df8ea13514f6b1d314003"),
    "run_b_native_M.xml": (714065, "f3021b499f2b3112916d89acfaf6142588bbe3038fea9477d4a86012d95bfef1"),
    "run_b_native_hist_h_stream.txt": (102859, "c02f7bcf3f49363ae9d8ebaf3806210bc2ff9414c4f30b01551a619cde936d39"),
    "run_b_values.tsv": (2915535, "80269b1c18979cb0a1e3ff197dcc030ba250c382043359e989733e5d5b7ad2c3"),
    "run_b_probe.log": (15260, "9bdc67b46ce4f0041e212288ddbed1ba133a1baf52d4b79124a7726ca52ddf99"),
}

# Read-only reference provenance; the audit never writes to these files.
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "Vibraimage_SDK/run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": (15382, "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188"),
    "report_video/sxt_640x480.avi": (45766482, "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22"),
}

TARGETS = ((191, 0), (192, 0), (193, 0), (194, 0),
           (10009, 191), (10009, 192), (10009, 193), (10009, 194))
FACTOR_IDS = {"F6": "VI_VAR_STAT_RES_F6", "F9": "VI_VAR_STAT_RES_F9"}
FIELDS = ("M", "S", "Vi")
# Offsets are relative to the end of the observed nonzero F6/F9 change sequence.
GROUPS = {
    "M": slice(-14, None),
    "M1": slice(-14, -10),
    "M2": slice(-10, None),
}


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _value(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def _median_f32(values: list[float]) -> float:
    ordered = sorted(values)
    n = len(ordered)
    if n == 0 or n % 2:
        raise ValueError("this observed four/ten/fourteen-sample relation uses even-sized subsets")
    return _f32((ordered[n // 2 - 1] + ordered[n // 2]) / 2.0)


def _population_sd_f32(values: list[float]) -> float:
    n = len(values)
    if n == 0:
        raise ValueError("empty dispersion sample")
    mean = math.fsum(values) / n
    return _f32(math.sqrt(math.fsum((x - mean) ** 2 for x in values) / n))


def _predict(raw_f6: list[float], raw_f9: list[float]) -> dict[str, dict[str, float]]:
    result: dict[str, dict[str, float]] = {}
    for group, selection in GROUPS.items():
        f6 = raw_f6[selection]
        f9 = raw_f9[selection]
        if len(f6) != len(f9) or len(f6) % 2:
            raise ValueError("raw change sequences do not contain the expected paired subsets")
        m6 = _median_f32(f6)
        s6 = _population_sd_f32(f6)
        vi6 = _f32(s6 / m6)
        # F9.M is the scaled dispersion of F6, not the median of the raw F9 subset.
        m9 = _f32(10.0 * s6)
        s9 = _population_sd_f32(f9)
        vi9 = _f32(s9 / m9)
        result[group] = {"F6": {"M": m6, "S": s6, "Vi": vi6},
                         "F9": {"M": m9, "S": s9, "Vi": vi9}}
    return result


def _parse_native(path: Path) -> dict[str, dict[str, dict[str, float]]]:
    root = ET.parse(path).getroot()
    if root.tag != "stat":
        raise ValueError("unexpected native report root")
    parsed: dict[str, dict[str, dict[str, float]]] = {}
    for group in GROUPS:
        section = root.find(group)
        items = list(section) if section is not None else []
        if len(items) != 50:
            raise ValueError(f"{group}: expected 50 native rows")
        found: dict[str, list[dict[str, float]]] = {name: [] for name in FACTOR_IDS}
        for item in items:
            ident = item.findtext("id")
            for name, native_id in FACTOR_IDS.items():
                if ident == native_id:
                    try:
                        row = {field: _f32(float(item.findtext(field))) for field in FIELDS}
                    except (TypeError, ValueError) as exc:
                        raise ValueError(f"{group}/{name}: malformed numeric field") from exc
                    if not all(math.isfinite(row[f]) for f in FIELDS):
                        raise ValueError(f"{group}/{name}: non-finite native value")
                    found[name].append(row)
        parsed[group] = {}
        for name, rows in found.items():
            # Each native group contains a percentage triple followed by a normalized triple.
            if len(rows) != 2:
                raise ValueError(f"{group}/{name}: expected percentage and normalized rows")
            normalized = [r for r in rows if abs(r["M"]) < 1.0 and abs(r["S"]) < 1.0]
            if len(normalized) != 1:
                raise ValueError(f"{group}/{name}: cannot isolate normalized triple")
            parsed[group][name] = normalized[0]
    return parsed


def _read_fast_values(path: Path) -> dict[int, tuple[int, ...]]:
    lines = path.read_text(encoding="utf-8").splitlines()
    header = "poll\tms\tid\tsub_id\tbits\tf32\ttime\tprogress\tnframe\tready"
    if not lines or lines[0] != header:
        raise ValueError("unexpected scalar TSV header")
    if (len(lines) - 1) % len(TARGETS):
        raise ValueError("incomplete wide scalar poll")
    polls = (len(lines) - 1) // len(TARGETS)
    by_poll: dict[int, dict[tuple[int, int], int]] = {}
    for line in lines[1:]:
        cols = line.split("\t")
        if len(cols) != 10:
            raise ValueError("malformed scalar TSV row")
        poll_text, ms_text, id_text, sub_text, bits_text, f32_text, time_text, progress_text, nframe_text, ready_text = cols
        try:
            poll, ms, ident, sub, bits = map(int, (poll_text, ms_text, id_text, sub_text, bits_text))
            float(ms_text)
            float(f32_text)
            float(time_text)
            float(progress_text)
            float(nframe_text)
            int(ready_text)
        except ValueError as exc:
            raise ValueError("non-numeric scalar TSV cell") from exc
        if poll < 0 or poll >= polls or not 0 <= bits <= 0xFFFFFFFF:
            raise ValueError("scalar poll index or bits out of range")
        targets = by_poll.setdefault(poll, {})
        key = (ident, sub)
        if key not in TARGETS or key in targets:
            raise ValueError("unexpected or duplicate target in scalar poll")
        targets[key] = bits
    if sorted(by_poll) != list(range(polls)) or any(set(row) != set(TARGETS) for row in by_poll.values()):
        raise ValueError("scalar TSV lacks a complete contiguous poll range")
    direct: dict[int, list[int]] = {191: [], 194: []}
    for poll in range(polls):
        for sid in (191, 194):
            value_bits = by_poll[poll][(sid, 0)]
            if not direct[sid] or direct[sid][-1] != value_bits:
                direct[sid].append(value_bits)
    raw: dict[int, tuple[int, ...]] = {}
    for sid, expected in ((191, 110), (194, 109)):
        if not direct[sid] or direct[sid][0] != 0:
            raise ValueError(f"raw {sid}: missing initial zero")
        nonzero = direct[sid][1:]
        if len(nonzero) != expected or any(b == 0 for b in nonzero):
            raise ValueError(f"raw {sid}: unexpected number of nonzero value changes")
        raw[sid] = tuple(nonzero)
    return raw


def audit(archive: Path = ARCHIVE, *, verify_pins: bool = True,
          verify_vendor: bool = True, verify_capture_metadata: bool = True) -> dict[str, object]:
    archive = Path(archive)
    if verify_pins:
        for name, (size, digest) in ARCHIVE_PINS.items():
            path = archive / name
            data = path.read_bytes() if path.is_file() else b""
            if len(data) != size or _sha(data) != digest:
                raise ValueError(f"frozen archive fingerprint mismatch: {name}")
    if verify_vendor:
        for relative, (size, digest) in VENDOR_PINS.items():
            path = ROOT / relative
            data = path.read_bytes() if path.is_file() else b""
            if len(data) != size or _sha(data) != digest:
                raise ValueError(f"vendor/reference fingerprint mismatch: {relative}")

    captures = json.loads((archive / "capture.json").read_text(encoding="utf-8"))
    if captures.get("schema") != "vibra.native-high-rate-scalar-capture/v1" or set(captures.get("runs", {})) != {"run_a", "run_b"}:
        raise ValueError("unexpected capture metadata")
    if verify_capture_metadata:
        for run, entry in captures["runs"].items():
            for original, info in entry["files"].items():
                data = (archive / info["archived_name"]).read_bytes()
                if len(data) != info["bytes"] or _sha(data) != info["sha256"]:
                    raise ValueError(f"{run}: archived evidence differs from capture metadata")

    run_results: dict[str, object] = {}
    raw_by_run: dict[str, dict[int, tuple[int, ...]]] = {}
    native_bits: dict[str, dict[str, dict[str, int]]] = {}
    matched = total = 0
    for run, tag in (("run_a", "a"), ("run_b", "b")):
        native = _parse_native(archive / f"{run}_native_M.xml")
        raw_bits = _read_fast_values(archive / f"{run}_values.tsv")
        raw_by_run[run] = raw_bits
        raw_values = {sid: [_value(b) for b in values] for sid, values in raw_bits.items()}
        predicted = _predict(raw_values[191], raw_values[194])
        groups_result: dict[str, object] = {}
        native_bits[run] = {}
        for group in GROUPS:
            factors_result: dict[str, object] = {}
            native_bits[run][group] = {}
            for factor in ("F6", "F9"):
                fields_result: dict[str, object] = {}
                native_bits[run][group][factor] = {}
                for field in FIELDS:
                    expected = predicted[group][factor][field]
                    observed = native[group][factor][field]
                    exact = _bits(expected) == _bits(observed)
                    matched += int(exact)
                    total += 1
                    native_bits[run][group][factor][field] = _bits(observed)
                    fields_result[field] = {"predicted_bits": f"0x{_bits(expected):08x}",
                                            "native_bits": f"0x{_bits(observed):08x}",
                                            "predicted": expected, "native": observed, "exact": exact}
                factors_result[factor] = fields_result
            groups_result[group] = factors_result
        run_results[run] = {
            "polls": None,
            "raw_nonzero_change_count": {"F6": len(raw_bits[191]), "F9": len(raw_bits[194])},
            "raw_first_last": {sid: [_value(values[0]), _value(values[-1])] for sid, values in raw_bits.items()},
            "groups": groups_result,
        }
        # Record the count directly from the complete TSV without duplicating its payload in JSON.
        run_results[run]["polls"] = ((archive / f"{run}_values.tsv").read_bytes().count(b"\n") - 1) // len(TARGETS)

    if matched != total or total != 36:
        raise ValueError(f"aggregation prediction mismatch: matched={matched} total={total}")
    if raw_by_run["run_a"] != raw_by_run["run_b"]:
        raise ValueError("raw F6/F9 nonzero change sequences differ across the two runs")

    # The grouped (10009,*) direct reads expose two published values only near publication.
    # They are corroboration, not the source of the predicted numbers.
    grouped_final = {}
    for run in ("run_a", "run_b"):
        by_target = _final_grouped(archive / f"{run}_values.tsv")
        grouped_final[run] = {str(sid): f"0x{bits:08x}" for sid, bits in by_target.items()}
        for factor, sid in (("F6", 191), ("F9", 194)):
            if by_target[sid] != native_bits[run]["M"][factor]["M"]:
                raise ValueError(f"{run}: final grouped {factor}.M does not equal normalized native group M")

    return {
        "schema": "vibra.native-f6f9-aggregation-audit-r54/v1",
        "status": "empirical-aggregation-only",
        "runs": run_results,
        "comparisons_matched": matched,
        "comparisons_total": total,
        "all_exact": matched == total,
        "cross_run_raw_change_sequences_identical": True,
        "native_normalized_bits_identical_across_runs": native_bits["run_a"] == native_bits["run_b"],
        "final_grouped_values": grouped_final,
        "groups": {"M": "last 14", "M1": "indices [-14:-10] (four oldest within last 14)", "M2": "last 10"},
        "production_integrated": False,
        "limitations": [
            "Empirical relation for normalized F6/F9 only, on the unchanged vendor capture configuration and sxt sample.",
            "Raw F6/F9 upstream computation from image, other factors, and histH count production are not recovered.",
            "F6/F9 values were read by polling GetVarF1; consecutive equal bits are collapsed, not a vendor frame bus.",
        ],
    }


def _final_grouped(path: Path) -> dict[int, int]:
    lines = path.read_text(encoding="utf-8").splitlines()
    last_poll = max(int(line.split("\t")[0]) for line in lines[1:])
    result: dict[int, int] = {}
    for line in lines[1:]:
        cols = line.split("\t")
        if int(cols[0]) == last_poll and int(cols[2]) == 10009 and int(cols[3]) in (191, 194):
            result[int(cols[3])] = int(cols[4])
    if set(result) != {191, 194}:
        raise ValueError("final grouped observations missing")
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, default=ARCHIVE)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    try:
        result = audit(args.archive)
    except (OSError, ValueError, ET.ParseError, KeyError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(text.encode("utf-8"))
    print(f"OK vibra.native-f6f9-aggregation-audit-r54/v1: runs=2 comparisons={result['comparisons_matched']}/{result['comparisons_total']} exact={result['all_exact']} raw_identical=True json_sha256={_sha(text.encode('utf-8'))}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
