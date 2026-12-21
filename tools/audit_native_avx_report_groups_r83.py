#!/usr/bin/env python3
"""Read-only audit of R83 raw F9 queue reads and native M/M1/M2 factors.

Uses only the Python standard library.  The script never loads vendor DLLs,
never edits a raw archive, and never emits vendor XML.  All arithmetic below
is a portable check of the recorded values, not an upstream production path.
"""

from __future__ import annotations

import argparse
from collections import Counter
import csv
import hashlib
import json
import math
from pathlib import Path
import struct
import xml.etree.ElementTree as ET

SCHEMA = "vibra.native-avx-report-groups-audit-r83/v1"
ROOT = Path(__file__).resolve().parents[2]
R83 = ROOT / "analysis/native_avx_report_groups_r83"
R78 = ROOT / "analysis/native_avx_f6_enqueue_r78"

# Captured-observation pins.  Changing a byte of a pinned raw file is rejected.
R83_PINS = {
    "avx_scalar_watch_context.bin": "2260bde73f36fe9bf5fd2f8eeb999388cdfa24857afed7fab5bc484cf8f361f9",
    "avx_scalar_watch_events.tsv": "84cc4e1f0e501c237a5a4359933a4438f22a9c58d73e72f63baeec34f2ec5008",
    "avx_scalar_watch_monitor.tsv": "dfa9aa7c96ac2e7c65d827b1072901b7c95f5f352c21da3d27dc0cc405741e27",
    "avx_scalar_writer_trace.tsv": "89c4b48f1e7963fff119d33e33585ffd491f4861bdec60bb4ca208e3b9b1599b",
    "exdbg_leaf_reads.tsv": "d0f6a5bb3e350862c717cc31dd0e75ecc82be8d01c636c10a3e4c14516604718",
    "exdbg_leaf_snapshots.bin": "030a9775e54cd76d1eafe35f9ac0fb36f4ea66fe345267afee76b0dce2feb164",
    "live.tsv": "1d1800dc40792c41edc616fb49ff1f87148f1f3eae5a2cca753d8012566b8ec0",
    "native_hist_h_callback_stream.txt": "1d1511a8307d5cc9d81c20bfa41e39271ab59bc445a0ba0680d6f64789d9051d",
    "native_M.xml": "54f6eaf35ea24510aade555a99bfaef665b2c161de77cc4e25fac4e275b09986",
    "native_var_events.csv": "12f529805edf20886096c216495c31ea9d18ae89c6407cd12f250d1cb51c110a",
    "probe.log": "0206d667affc1ac3c4f996e63c689adb8648fb48997afef6b5033561845908f8",
    "r83-probe.cpp": "f65f151ef0a30da6ec14ef7cca4c4a134f02cf4f335802beb52d092692a47159",
    "capture.json": "ff25c989aa397b449a160365f769133055013e3db71dcb843c89fba91ca3d511",
}
R78_EVIDENCE_PINS = {
    R78 / "avx_scalar_watch_events.tsv": "8dda640748599844ff1becf572c3d508697b9677d36f684a9dd86f9537c5c023",
    R78 / "native_M.xml": "c72f471324bf6308de6dbfe36ad459c932acc668d64f6c51c27d13ebec0dd5f0",
}
VENDOR_PINS = {
    ROOT / "Vibraimage_SDK/run/ViEngineEx_dbg.dll": "9ab75190dc78884b971d61058440580014e41c4edba454f65012a57618d754c4",
    ROOT / "Vibraimage_SDK/run/ViEngineAVX.dll": "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f",
    ROOT / "analysis/native_f6f9_time_windows_r58/stimulus.avi": "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f",
}
R81_AUDIT_SHA = "46bcc7d0e24e18c47a2c5d62b1021f427da6968ecf2db8219df7bbb713ffdd73"
EXDBG_BASE = 140733340123136
UCRT_EVENT_ABS = 140733686881748
DR6 = 0xFFFF0FF1
WATCH_CELL = 2490175799976
GROUP_SLICES = {"M": slice(0, 28), "M1": slice(0, 14), "M2": slice(14, 28)}

# Direct reads of the final A registers at the observed normalized writes.
NORMALIZED_BITS = {
    "F6": {
        "M": {"M": 0x3D91F595, "S": 0x39EF455D, "Vi": 0x3BD1D48D},
        "M1": {"M": 0x3D92016E, "S": 0x39F11E88, "Vi": 0x3BD36257},
        "M2": {"M": 0x3D91E038, "S": 0x39ECFB96, "Vi": 0x3BCFF149},
    },
    "F9": {
        "M": {"M": 0x3B958B5A, "S": 0x3908D9D9, "Vi": 0x3CEA4548},
        "M1": {"M": 0x3B96B315, "S": 0x3916BD07, "Vi": 0x3D000873},
        "M2": {"M": 0x3B941D3E, "S": 0x38EF1F7A, "Vi": 0x3CCEA649},
    },
}
PERCENT_BITS = {
    "F6": {
        "M": {"M": 0x40E40FB9, "S": 0x3D3AEE31, "Vi": 0x3F23EE0E},
        "M1": {"M": 0x40E4223C, "S": 0x3D3C5FDA, "Vi": 0x3F2524D4},
        "M2": {"M": 0x40E3EE58, "S": 0x3D39248D, "Vi": 0x3F227481},
    },
    "F9": {
        "M": {"M": 0x3EE9A9BD, "S": 0x3C55D463, "Vi": 0x40370620},
        "M1": {"M": 0x3EEB77D1, "S": 0x3C6B875B, "Vi": 0x40480D34},
        "M2": {"M": 0x3EE76DB1, "S": 0x3C3AD097, "Vi": 0x402171E9},
    },
}


def sha(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def check_pins(root: Path, audit_pins: bool = True) -> dict[str, int]:
    counts = {"r83_observation": 0, "r78_evidence": 0, "vendor_and_input": 0}
    paths = list(R83_PINS) if audit_pins else [n for n in R83_PINS if n not in {"r83-probe.cpp"}]
    # The source and capture metadata are deliverables too.  Keep them pinned.
    for name in paths:
        path = root / "analysis/native_avx_report_groups_r83" / name
        if not path.is_file() or sha(path) != R83_PINS[name]:
            raise ValueError(f"R83 SHA-256 mismatch: {name}")
        counts["r83_observation"] += 1
    for path, expected in R78_EVIDENCE_PINS.items():
        if not path.is_file() or sha(path) != expected:
            raise ValueError(f"R78 evidence SHA-256 mismatch: {path.name}")
        counts["r78_evidence"] += 1
    for path, expected in VENDOR_PINS.items():
        if not path.is_file() or sha(path) != expected:
            raise ValueError(f"vendor/input SHA-256 mismatch: {path.name}")
        counts["vendor_and_input"] += 1
    r81 = root / "analysis/native_avx_f9_report_specialization_r81/audit.json"
    if not r81.is_file() or sha(r81) != R81_AUDIT_SHA:
        raise ValueError("R81 audit evidence SHA-256 mismatch")
    counts["r81_static_evidence"] = 1
    return counts


def f32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def narrow(value: float) -> float:
    return f32(bits(value))


def hexbits(value: float) -> str:
    return f"0x{bits(value):08X}"


def raw_stats(values: list[float]) -> dict[str, float | int]:
    """Ordered binary32 centring and median with binary64 accumulation."""
    n = len(values)
    total = 0.0
    for value in values:
        total += float(value)
    mean = narrow(total / n)
    squares = 0.0
    for value in values:
        difference = narrow(value - mean)
        squares += float(difference) * float(difference)
    sigma = narrow(math.sqrt(squares / n))
    ordered = sorted(values)
    middle = narrow(ordered[n // 2 - 1] + ordered[n // 2])
    median = narrow(middle * 0.5)
    return {
        "mean": mean, "mean_hex": hexbits(mean),
        "sigma": sigma, "sigma_bits": bits(sigma), "sigma_hex": hexbits(sigma),
        "median": median, "median_bits": bits(median), "median_hex": hexbits(median),
        "minimum_hex": hexbits(min(values)), "maximum_hex": hexbits(max(values)),
    }


def read_events(path: Path) -> list[dict[str, str]]:
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream, delimiter="\t"))


def audit_events(run_dir: Path) -> dict:
    rows = read_events(run_dir / "avx_scalar_watch_events.tsv")
    if len(rows) != 32 or [int(r["sequence"]) for r in rows] != list(range(32)):
        raise ValueError("R83 expected 32 ordered hardware events")
    if not all(int(a["qpc"]) < int(b["qpc"]) for a, b in zip(rows, rows[1:])):
        raise ValueError("R83 event QPC values are not strictly increasing")
    if any(int(r["dr6"]) != DR6 for r in rows) or any(int(r["cell_address"]) != WATCH_CELL for r in rows):
        raise ValueError("R83 DR6 or watched-cell identity mismatch")

    def check(index: int, rva: int | None, cell: int, previous: int, tid: int) -> None:
        row = rows[index]
        if int(row["tid"]) != tid or int(row["cell_bits"]) != cell or int(row["previous_bits"]) != previous:
            raise ValueError(f"R83 event {index} thread/count/previous mismatch")
        if rva is not None and int(row["rip_abs"]) - EXDBG_BASE != rva:
            raise ValueError(f"R83 event {index} Ex_dbg RVA mismatch")

    check(0, 0x190648, 0, 0, 47420)
    producers = rows[1:29]
    for i, row in enumerate(producers, 1):
        check(i, 0x1A6CA4, i, i - 1, 32304)
        for key in ("rsi", "rsp", "return58"):
            if not int(row[key]):
                raise ValueError(f"R83 producer {i} missing {key}")
    if len({r["rsi"] for r in producers}) != 1 or len({r["return58"] for r in producers}) != 1:
        raise ValueError("R83 producer source record or caller stack identity changed")
    source_bits = [int(r["source2"]) for r in producers]
    if any(int(r["source0"]) >= int(s["source0"]) or int(r["source1"]) >= int(s["source1"])
           for r, s in zip(producers, producers[1:])):
        raise ValueError("R83 source timestamp-derived fields are not increasing")
    check(29, 0x1A4D29, 0, 28, 18304)
    check(30, 0x190648, 0, 0, 18304)
    check(31, None, 0xDDDDDDDD, 0, 47420)
    if int(rows[31]["rip_abs"]) != UCRT_EVENT_ABS:
        raise ValueError("R83 final debug-heap fill identity mismatch")
    if len(set(source_bits)) != 28 or any(b == 0 for b in source_bits):
        raise ValueError("R83 expected 28 distinct nonzero raw F9 bit patterns")

    monitor = read_events(run_dir / "avx_scalar_watch_monitor.tsv")
    kinds = Counter((int(r["kind"]), int(r["status"])) for r in monitor)
    expected_kinds = {(1, 0): 45, (2, 87): 1, (3, 0): 10, (3, 87): 35}
    if len(monitor) != 91 or kinds != expected_kinds:
        raise ValueError("R83 monitor lifecycle counts mismatch")
    if int(monitor[0]["dr0"]) != WATCH_CELL or int(monitor[-1]["old_dr7"]) != 851969 or int(monitor[-1]["new_dr7"]) != 0:
        raise ValueError("R83 monitor DR0 installation/restoration mismatch")
    log = (run_dir / "probe.log").read_text(encoding="utf-8", errors="replace")
    expected_log = [
        f"[14984 ms] entry_trace=exdbg_base={EXDBG_BASE} leaf_site=1638741/original=00000080",
        "[33203 ms] M_XML retained bytes=714992 lock=1",
        f"[33750 ms] watch cell={WATCH_CELL} events=32 monitor_events=91 written=1",
        "[34031 ms] finished polls=5987 start=1 pulsed=1 session_started=1 M=714992 HIST_H_calls=1629 HIST_H_bytes=101014 elapsed_ms=33218",
    ]
    if any(line not in log.splitlines() for line in expected_log):
        raise ValueError("R83 probe.log expected lifecycle line missing")
    return {
        "events": len(rows), "producer_records": len(producers), "producer_tid": 32304,
        "producer_rva": "0x1a6ca4", "counts_delta": "0 -> 1 -> ... -> 28", "dr6": "0xffff0ff1",
        "watch_cell": WATCH_CELL, "raw_f9_bits": [hexbits(f32(b)) for b in source_bits],
        "first_last_qpc": [int(rows[0]["qpc"]), int(rows[-1]["qpc"])],
        "monitor_events": len(monitor), "monitor_kinds": {f"{kind}/{status}": count for (kind, status), count in sorted(kinds.items())},
        "non_algorithm_tail": "count cleared at RVA 0x1a4d29, leaf cleared at 0x190648, ucrtbased debug-heap fill 0xdddddddd",
    }


def read_factors(path: Path, group: str, tag: str, normalized: bool) -> dict[str, int]:
    result: dict[str, int] = {}
    expected_id = "VI_VAR_STAT_RES_F6" if tag == "F6" else "VI_VAR_STAT_RES_F9"
    for item in ET.parse(path).getroot().find(group):
        fields = {child.tag: (child.text or "").strip() for child in item}
        if fields.get("id") != expected_id:
            continue
        threshold_is_normalized = float(fields["BMin"]) < 1.0
        if threshold_is_normalized != normalized:
            continue
        if result:
            raise ValueError(f"duplicate {tag}/{group} normalized={normalized} item")
        for factor in ("M", "S", "Vi"):
            result[factor] = bits(float(fields[factor]))
    if set(result) != {"M", "S", "Vi"}:
        raise ValueError(f"missing {tag}/{group} normalized={normalized} factor")
    return result


def audit_arithmetic(run_dir: Path) -> dict:
    f6_rows = [r for r in read_events(R78 / "avx_scalar_watch_events.tsv") if int(r["source2"])]
    if len(f6_rows) != 28:
        raise ValueError("R78 expected 28 nonzero raw F6 producer records")
    f6_raw = [f32(int(r["source2"])) for r in f6_rows]
    r83_rows = read_events(run_dir / "avx_scalar_watch_events.tsv")[1:29]
    f9_raw = [f32(int(r["source2"])) for r in r83_rows]
    groups: dict[str, dict] = {}
    verified = 0
    for group, selection in GROUP_SLICES.items():
        f6 = raw_stats(f6_raw[selection])
        f9 = raw_stats(f9_raw[selection])
        f6_expected = NORMALIZED_BITS["F6"][group]
        f9_expected = NORMALIZED_BITS["F9"][group]
        if f6["median_bits"] != f6_expected["M"] or f6["sigma_bits"] != f6_expected["S"]:
            raise ValueError(f"F6 raw median/sigma mismatch for {group}")
        if f9["sigma_bits"] != f9_expected["S"]:
            raise ValueError(f"F9 raw own sigma mismatch for {group}")
        f6_vi = bits(narrow(f6["sigma"] / f6["median"]))
        f9_scaled = narrow(f6["sigma"] * 10.0)
        f9_m = 1.0 if f9_scaled >= 1.0 else f9_scaled
        f9_vi = bits(narrow(f9["sigma"] / f9_m))
        if f6_vi != f6_expected["Vi"] or f9_vi != f9_expected["Vi"]:
            raise ValueError(f"derived Vi mismatch for {group}")
        if bits(f9_m) != f9_expected["M"]:
            raise ValueError(f"F9 M = binary32(10 * F6 sigma) mismatch for {group}")
        verified += 3
        groups[group] = {
            "raw_f6": {key: value for key, value in f6.items() if key in {"mean_hex", "sigma_hex", "median_hex", "minimum_hex", "maximum_hex"}},
            "raw_f9": {key: value for key, value in f9.items() if key in {"mean_hex", "sigma_hex", "minimum_hex", "maximum_hex"}},
            "F6_normalized": {k: f"0x{v:08X}" for k, v in f6_expected.items()},
            "F9_normalized": {k: f"0x{v:08X}" for k, v in f9_expected.items()},
        }
    xml_checks: dict[str, dict] = {}
    for tag in ("F6", "F9"):
        xml_checks[tag] = {}
        for group in GROUP_SLICES:
            observed_norm = read_factors(R78 / "native_M.xml", group, tag, True)
            observed_pct = read_factors(R78 / "native_M.xml", group, tag, False)
            if observed_norm != NORMALIZED_BITS[tag][group]:
                raise ValueError(f"R78 native XML normalized bits mismatch: {tag}/{group}")
            if observed_pct != PERCENT_BITS[tag][group]:
                raise ValueError(f"R78 native XML percentage bits mismatch: {tag}/{group}")
            for factor, value_bits in observed_norm.items():
                if bits(narrow(f32(value_bits) * 100.0)) != observed_pct[factor]:
                    raise ValueError(f"percentage is not binary32 * 100: {tag}/{group}/{factor}")
                verified += 1
            # The newer independent run contains the same native group bits.
            if read_factors(run_dir / "native_M.xml", group, tag, True) != observed_norm:
                raise ValueError(f"R83 native XML normalized bits mismatch: {tag}/{group}")
            xml_checks[tag][group] = observed_norm
    return {"groups": groups, "xml": xml_checks, "arithmetic_relations_verified": verified}


def evaluate(root: Path | None = None, archive: Path | None = None) -> dict:
    global ROOT, R83, R78
    if root is not None:
        ROOT = Path(root)
        R83 = ROOT / "analysis/native_avx_report_groups_r83"
        R78 = ROOT / "analysis/native_avx_f6_enqueue_r78"
    run_dir = Path(archive) if archive is not None else R83
    pins = check_pins(root if root is not None else ROOT)
    return {
        "schema": SCHEMA, "status": "OK", "scope": "native observation and arithmetic audit; not production XML",
        "pins": pins, "events": audit_events(run_dir), "arithmetic": audit_arithmetic(run_dir),
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    audit = evaluate()
    text = json.dumps(audit, indent=2, ensure_ascii=False) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8", newline="\n")
    print(
        "OK r83 events=32 producer=28 F9_raw_sigma_bits="
        + ",".join(f"{g}:{audit['arithmetic']['groups'][g]['raw_f9']['sigma_hex']}" for g in GROUP_SLICES)
        + f" relations={audit['arithmetic']['arithmetic_relations_verified']} pins={sum(audit['pins'].values())}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
