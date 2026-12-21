#!/usr/bin/env python3
"""Read-only audit of the R77 native F6 report-normalization capture.

Standard library only.  The tool never loads or patches the vendor modules.
It pins the original files, checks selected machine-code signatures, replays
the arithmetic on one complete captured window, and compares the result with
the native XML.  The scope is one F6 leaf; this is not a report/hist producer.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
import math
import re
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_avx_report_normalizer_r77"
SCHEMA = "vibra.native-avx-report-normalizer-audit-r77/v1"

ARCHIVE_PINS = {
    "avx_scalar_watch_context.bin": "edcddf692b54f173a12db91577aae648a0fb767971c0fd46af0c49fd62bde5f6",
    "avx_scalar_watch_events.tsv": "887db14ac08120eb014c68b4993f7de3283f266421c6a98aa2e70a65fd4ba6c5",
    "avx_scalar_watch_monitor.tsv": "5bcc52491c108a361d7223980d85859f03c4c7fe1bb64891faa6ab05ae31bf93",
    "avx_scalar_writer_trace.tsv": "0c91b7204f7eb80a096cc1e984cc2f4b6519ab9d83c395ff276358b5a1a35313",
    "exdbg_leaf_reads.tsv": "75fa958ec95a0449bc54b4d8e21adfae2f80b03db750ea3ba138c1370a39552a",
    "exdbg_leaf_snapshots.bin": "bbf8d5d52c14bd0b4cf528478aea0342c1353eb14b91a7651af4ef8ac2ab94bc",
    "live.tsv": "2c1307ef370d442f50baf56ce9eb4b9bf57618acf56e78e24858d805287e8bff",
    "native_hist_h_callback_stream.txt": "e8a879eabe82cb66db44c153be0251e8352d121cf03e626fd602f8036006c8be",
    "native_M.xml": "80b0185ceedc02ca94fa70a84d931ad8ef8e796305d6b1887e079ec84d86bbac",
    "native_var_events.csv": "33ddac8547b1a9d9d7fa486c01ea11a74cd40b05db3933fa0da72dc67ee04a4b",
    "probe.log": "bf6e0a945209b61615c0dd26bc25420cb37d6127abb2f74f69b8c8b286a0ae52",
    "r77-call1a78a0.asm": "98630da0b49216919dd738eff131ba7bd927155317d92389ea24f2cd70283cb6",
    "r77-fn-18b9c0.asm": "1ab3b66dcc676a1f902748f3bf468a26531af9a788498c29c31c23af63a45c83",
    "r77-fn-1a7b20.asm": "9f44cb1a666ac55eb5135579e109ea4e0d5913d5db83064f655deb2814324406",
    "r77-probe.cpp": "3153b916caf52b5987c08d1fe4be4049abbe1987da60f02dd3d7118f5669db28",
    "capture.json": "d7ed6cd1fdfac4f89e3dd40faed891c8de4ecc995dd642e47cf2c2f01372f069",
}
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngineEx_dbg.dll": "9ab75190dc78884b971d61058440580014e41c4edba454f65012a57618d754c4",
    "Vibraimage_SDK/run/ViEngineEx.dll": "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba",
    "Vibraimage_SDK/run/ViEngineExAPI.dll": "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4",
    "Vibraimage_SDK/run/ViEngine.dll": "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f",
    "Vibraimage_SDK/run/ViEngineAVX.dll": "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f",
    "Vibraimage_SDK/run/ViStatHist_dbg.dll": "7fee7cdc5a936a8505b91aea5acfea9d86ef3454f0cdc8532982f0f0cf8b659e",
    "Vibraimage_SDK/run/ViStaticHist_dbg.dll": "1e02e291590ec3a3314794bfa211f0959dd5587cc0b7999933ce9b43c35c922a",
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188",
    "report_video/sxt_640x480.avi": "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22",
}

# Original ViEngineEx_dbg.dll bytes at the named RVAs.  These signatures bind
# the arithmetic interpretation to the exact module whose runtime write fired.
SIGNATURES = {
    "window_double_sum": (0x18BE94, "f30f1040100f5ac0f20f58f8488d4c24"),
    "mean_divsd_round_store": (0x18BFD4, "660f6e7530f30fe6f6f20f5efe0f57c0f20f5ac7f30f1106"),
    "centered_f32_square_double_accumulate": (0x18C2D1, "f30f104010f30f5c060f5ac8f20f59c9f2440f58c9"),
    "sqrt_round_store_f32": (0x18C3C4, "f2440f5ece410f28c1e87dd205000f57c9f20f5ac8f30f114e08"),
    "nonzero_count_then_sort_call": (0x18C4D5, "48837e40000f86aa000000488d5630498bcfe83462e7ff"),
    "trim_front_then_back": (0x18C500, "488b4638488b08488b5108488b01488902488b11488b410848894208ba28000000e88e4be7ff48ff4e40488b4638488b4808488b5108488b01488902488b11488b410848894208ba28000000e8634be7ff48ff4e4048837e400277"),
    "middle_front_back_add_mul_store": (0x18C55C, "488d4e30e89b59e7ff488bd8488d4e30e8e986e7fff30f104310f30f584010f30f59057da60900f30f114604eb"),
    "sigma_div_mean_store_ratio": (0x18C58E, "f30f1006410f2ec07a02740bf3440f104608f3440f5ec0f3440f11460c488d4e30e8af5ae7ff"),
    "sort_pivot_load": (0x1A7BB4, "488d0c40f20f104ccf10f20f"),
}


class AuditError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _from_bits(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def verify_pins(root: Path | None = None, archive: Path | None = None) -> dict[str, str]:
    root = Path(root or ROOT)
    archive = Path(archive or root / "analysis" / "native_avx_report_normalizer_r77")
    observed: dict[str, str] = {}
    for name, expected in ARCHIVE_PINS.items():
        path = archive / name
        _require(path.is_file(), f"missing archive file: {name}")
        observed[name] = _sha256(path.read_bytes())
        _require(observed[name] == expected, f"archive pin mismatch: {name}")
    for relative, expected in VENDOR_PINS.items():
        path = root / relative
        _require(path.is_file(), f"missing pinned input: {relative}")
        observed[relative] = _sha256(path.read_bytes())
        _require(observed[relative] == expected, f"vendor/input pin mismatch: {relative}")
    return observed


def _read_rva(pe: bytes, rva: int, size: int) -> bytes:
    pe_offset = struct.unpack_from("<I", pe, 0x3C)[0]
    _require(pe[pe_offset:pe_offset + 4] == b"PE\0\0", "not a PE file")
    count = struct.unpack_from("<H", pe, pe_offset + 6)[0]
    optional_size = struct.unpack_from("<H", pe, pe_offset + 20)[0]
    table = pe_offset + 24 + optional_size
    for index in range(count):
        section = table + 40 * index
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<4I", pe, section + 8)
        extent = max(virtual_size, raw_size)
        if virtual_address <= rva and rva + size <= virtual_address + extent:
            offset = raw_pointer + rva - virtual_address
            result = pe[offset:offset + size]
            _require(len(result) == size, f"short PE read at RVA 0x{rva:x}")
            return result
    raise AuditError(f"RVA outside PE sections: 0x{rva:x}")


def _audit_machine_code(pe: bytes) -> dict:
    hits = {}
    for name, (rva, expected_hex) in SIGNATURES.items():
        observed = _read_rva(pe, rva, len(bytes.fromhex(expected_hex)))
        _require(observed.hex() == expected_hex, f"machine-code signature mismatch: {name}")
        hits[name] = {"rva_hex": f"0x{rva:x}", "bytes": len(observed), "sha256": _sha256(observed)}
    half = _read_rva(pe, 0x226C00, 4)
    _require(half == struct.pack("<f", 0.5), "median multiplier is not binary32 0.5")
    thunk = _read_rva(pe, 0x1E964F, 6)
    _require(thunk.hex() == "ff2523331000", "sqrt call thunk differs")
    return {"signatures": hits, "median_multiplier_bits_hex": half.hex(), "sqrt_thunk_rva_hex": "0x1e964f"}


def _audit_events(text: str, log: str, mean_bits: int) -> dict:
    rows = list(csv.DictReader(io.StringIO(text), delimiter="\t"))
    _require(len(rows) == 4, "expected exactly four R77 watch events")
    match = re.search(r"module before_load ViEngineEx_dbg\.dll base=(\d+) bytes=(\d+)", log)
    _require(match is not None, "watched module base absent from log")
    base = int(match.group(1))
    _require(base == 140733340123136, "unexpected diagnostic module base")
    _require(base + 0x18BFEC == 140733341745132, "runtime mean-write address mismatch")
    records = []
    for i, row in enumerate(rows):
        absolute = int(row["rip_abs"])
        rva = absolute - base if absolute >= base else None
        records.append({
            "sequence": int(row["sequence"]), "tid": int(row["tid"]),
            "rip_abs": absolute, "exdbg_rva_hex": None if rva is None else f"0x{rva:x}",
            "cell_bits": int(row["cell_bits"]), "previous_bits": int(row["previous_bits"]),
        })
        _require(int(row["sequence"]) == i, "event sequence not contiguous")
    _require(records[1]["tid"] == 46368 and records[1]["cell_bits"] == mean_bits, "watched mean write absent")
    _require(records[1]["previous_bits"] == 0 and records[1]["exdbg_rva_hex"] == "0x18bfec", "mean write RIP/pre-state mismatch")
    _require(records[0]["exdbg_rva_hex"] == "0x190660" and records[0]["cell_bits"] == 0, "first clear mismatch")
    _require(records[2]["exdbg_rva_hex"] == "0x190660" and records[2]["previous_bits"] == mean_bits and records[2]["cell_bits"] == 0, "second clear mismatch")
    _require(records[3]["cell_bits"] == 0xDDDDDDDD and records[3]["exdbg_rva_hex"] is None, "allocator overwrite mismatch")
    for phrase in ("M_XML retained bytes=715395 lock=1", "watch cell=2902960762296 events=4 monitor_events=89 written=1", "entry_trace records=42250 setter_calls=0", "polls=6014", "HIST_H_bytes=102863"):
        _require(phrase in log, f"capture log phrase absent: {phrase}")
    return {"exdbg_base": base, "records": records}


def _audit_context(ctx: bytes, report: dict) -> dict:
    _require(len(ctx) == 230848, "R77 context byte length differs")
    counts = struct.unpack_from("<16I", ctx, 34176)
    _require(counts == (0, 14) + (0,) * 14, "expected only event-1 queue with 14 values")
    values = [struct.unpack_from("<f", ctx, 34240 + 256 * 48 + i * 48 + 0x20)[0] for i in range(14)]
    bits = [_bits(v) for v in values]
    _require(bits == [0x3E3E2A95, 0x3E442742, 0x3E457C6F, 0x3E4ED426, 0x3E5DF549, 0x3E571F42, 0x3E5038D9, 0x3E484C10, 0x3E438DD3, 0x3E3D0520, 0x3E3904F1, 0x3E32FC15, 0x3E2D3B9C, 0x3E29CEE4], "window value sequence differs")
    # Double running sum, in the original queue order, then divide by binary64
    # conversion of the integer count and round once to binary32.
    total = 0.0
    for value in values:
        total += value
    mean = _f32(total / 14.0)
    mean_bits = _bits(mean)
    # Each centered difference rounds to binary32; squaring and accumulation
    # are double; division and square root round at the explicitly stored points.
    squares = 0.0
    for value in values:
        difference = _f32(value - mean)
        squares += difference * difference
    sigma = _f32(math.sqrt(squares / 14.0))
    sigma_bits = _bits(sigma)
    obj = ctx[0x58:0x58 + 0x58]
    obj_bits = struct.unpack("<22I", obj)
    _require(obj_bits[0] == mean_bits == 0x3E42D8BD, "double-sum mean does not match watched object")
    _require(obj_bits[6] == _bits(min(values)) == 0x3E29CEE4, "object minimum differs from window")
    _require(obj_bits[8] == _bits(max(values)) == 0x3E5DF549, "object maximum differs from window")
    _require(obj_bits[9] == bits[0] and obj_bits[10] == bits[-1] and obj_bits[11] == bits[-1], "object ends differ from queue")
    _require(obj_bits[5] == 0x3DCCCCCD, "object scale differs")
    _require(struct.unpack_from("<Q", obj, 0x40)[0] == 14, "object count differs")
    _require(struct.unpack_from("<I", obj, 0x50)[0] == 191, "object is not the F6 leaf")
    ordered = sorted(values)
    _require(len(ordered) == 14 and _bits(ordered[6]) == 0x3E438DD3 and _bits(ordered[7]) == 0x3E442742, "middle pair differs from static trim rule")
    pair_sum = _f32(ordered[6] + ordered[7])
    normalized = _f32(pair_sum * _f32(0.5))
    normalized_bits = _bits(normalized)
    ratio = _f32(sigma / mean)
    _require(normalized_bits == 0x3E43DA8A, "middle-pair average does not match report")
    _require(sigma_bits == 0x3C6A6F31 and ratio_bits_ok(_bits(ratio)), "sigma/mean arithmetic differs")
    return {
        "count": 14, "values_hex": [f"0x{x:08x}" for x in bits],
        "object_offset": "event_object[1]+0x00..0x57",
        "double_sum": total, "full_mean": {"decimal": format(mean, ".17g"), "bits_hex": f"0x{mean_bits:08x}"},
        "overall_sigma": {"decimal": format(sigma, ".17g"), "bits_hex": f"0x{sigma_bits:08x}", "ddof": 0},
        "sorted_bits_hex": [f"0x{x:08x}" for x in map(_bits, ordered)],
        "remaining_sorted_indices_zero_based": [6, 7],
        "remaining_bits_hex": ["0x3e438dd3", "0x3e442742"],
        "normalized_M": {"decimal": format(normalized, ".17g"), "bits_hex": f"0x{normalized_bits:08x}"},
        "leaf_ratio_sigma_over_full_mean": {"decimal": format(ratio, ".17g"), "bits_hex": f"0x{_bits(ratio):08x}"},
    }


def ratio_bits_ok(bits: int) -> bool:
    # The final report Vi is sigma/normalized M, not the leaf's sigma/full mean.
    _require(bits == 0x3D9A0198, "leaf sigma/full-mean ratio bits differ")
    _require(_bits(_f32(_from_bits(0x3C6A6F31) / _from_bits(0x3E43DA8A))) == 0x3D9936E1, "normalized Vi arithmetic differs")
    return True


def _audit_xml(xml: bytes, mean_bits: int, sigma_bits: int, normalized_bits: int) -> dict:
    root = ET.fromstring(xml)
    _require(root.tag == "stat" and len(root) > 3, "unexpected native report root")
    _require([root[i].tag for i in range(3)] == ["M", "M1", "M2"], "report group order differs")
    groups = {}
    for name in ("M", "M1", "M2"):
        items = list(root.find(name))
        _require(len(items) == 50 and all(item.tag == "item" for item in items), f"{name} is not 50 items")
        f6 = [(i, item) for i, item in enumerate(items) if item.findtext("id") == "VI_VAR_STAT_RES_F6"]
        _require([i for i, _ in f6] == [11, 32], f"{name} duplicate F6 positions differ")
        percentage, normalized = [[float(item.findtext(k)) for k in ("M", "S", "Vi")] for _, item in f6]
        pbits = [_bits(value) for value in percentage]
        nbits = [_bits(value) for value in normalized]
        _require(pbits == [_bits(_f32(value * 100.0)) for value in normalized], f"{name} F6 percentages differ")
        _require(nbits[2] == _bits(_f32(normalized[1] / normalized[0])), f"{name} F6 normalized Vi differs")
        groups[name] = {"item_indices": [11, 32], "percentage_bits_hex": [f"0x{x:08x}" for x in pbits], "normalized_bits_hex": [f"0x{x:08x}" for x in nbits]}
    _require(groups["M"]["normalized_bits_hex"] == [f"0x{normalized_bits:08x}", f"0x{sigma_bits:08x}", "0x3d9936e1"], "native M F6 values differ from recovered M/S/Vi")
    _require(groups["M"]["percentage_bits_hex"] == ["0x419902bc", "0x3fb726de", "0x40ef65c0"], "native M F6 percentages differ")
    return {"groups": groups, "F6_percentages_are_100_times_normalized": True}


def evaluate(root: Path | None = None, archive: Path | None = None, check_pins: bool = True) -> dict:
    root = Path(root or ROOT)
    archive = Path(archive or root / "analysis" / "native_avx_report_normalizer_r77")
    pins = verify_pins(root, archive) if check_pins else {}
    ex = (root / "Vibraimage_SDK/run/ViEngineEx_dbg.dll").read_bytes()
    machine = _audit_machine_code(ex)
    ctx = (archive / "avx_scalar_watch_context.bin").read_bytes()
    log = (archive / "probe.log").read_text(encoding="utf-8")
    events = (archive / "avx_scalar_watch_events.tsv").read_text(encoding="utf-8")
    # The snapshot occurred immediately after the mean store; independent
    # arithmetic is checked against both the watched bits and native XML.
    # First parse the event independently, then bind the object value.
    prelim = list(csv.DictReader(io.StringIO(events), delimiter="\t"))
    _require(len(prelim) == 4, "watch event count differs")
    mean_bits = int(prelim[1]["cell_bits"])
    evidence = _audit_events(events, log, mean_bits)
    window = _audit_context(ctx, {})
    _require(mean_bits == int(window["full_mean"]["bits_hex"], 16), "event means differ")
    xml = _audit_xml((archive / "native_M.xml").read_bytes(), mean_bits, int(window["overall_sigma"]["bits_hex"], 16), int(window["normalized_M"]["bits_hex"], 16))
    return {
        "schema": SCHEMA, "scope": "one F6 leaf normalization computation; read-only local diagnostic",
        "pinned_files": len(pins), "pin_check_enabled": check_pins, "machine_code": machine,
        "hardware_events": evidence, "window": window, "xml": xml,
        "limitations": [
            "One F6 window and its output; F9, M1/M2 windows, input image provenance, later F6 reports and histogram accumulation are not reconstructed.",
            "Sorting/trimming semantics are fixed from instructions plus this measured window; no general performance or all-mode compatibility claim follows.",
            "The complete native report and histH XML producers remain unimplemented; report integration count is 0/2.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="write audit JSON to this path")
    args = parser.parse_args()
    report = evaluate()
    encoded = (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    if args.output:
        args.output.write_bytes(encoded)
    w = report["window"]
    print(f"OK {SCHEMA}: samples={w['count']} mean_bits={w['full_mean']['bits_hex']} sigma_bits={w['overall_sigma']['bits_hex']} normalized_M_bits={w['normalized_M']['bits_hex']} xml_groups=3 machine_signatures={len(report['machine_code']['signatures'])} json_sha256={_sha256(encoded)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
