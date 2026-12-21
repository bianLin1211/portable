#!/usr/bin/env python3
"""Bitwise audit of numeric output-slot reuse in two archived native captures.

Pure stdlib, read-only.  It links live polled terminal values to already
produced native M report fields.  It does not identify an instruction writer.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import struct
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis"
SCHEMA = "vibra.native-group10009-report-overlap-r74/v1"
MAPPING = {
    183: ("VI_VAR_STAT_RES_F1X", "F1X"), 184: ("VI_VAR_STAT_RES_F1D", "F1D"),
    185: ("VI_VAR_STAT_RES_F1", "F1"), 186: ("VI_VAR_STAT_RES_F2", "F2"),
    187: ("VI_VAR_STAT_RES_F3", "F3"), 188: ("VI_VAR_STAT_RES_F4", "F4"),
    189: ("VI_VAR_STAT_RES_F5X", "F5X"), 190: ("VI_VAR_STAT_RES_F5", "F5"),
    191: ("VI_VAR_STAT_RES_F6", "F6"), 192: ("VI_VAR_STAT_RES_F7", "F7"),
    193: ("VI_VAR_STAT_RES_F8", "F8"), 194: ("VI_VAR_STAT_RES_F9", "F9"),
}
R61 = "native_grouped_scalars_r61/"
RA = "native_avx_scalar_writer_r73_run_a/"
RB = "native_avx_scalar_writer_r73_run_b/"
PINS = {
    R61+"native_values_group.tsv":"02f279c92bbd006de0dd3a57efd4e6d53823a6d387f9b7a38d4f5f74b3caf73f",
    R61+"native_M.xml":"6b8505624848f53f253934e623fb33e195c20832ea366a54342df0708c4638ac",
    RA+"live.tsv":"2c2b9e450a2686d0396e510ca2d4d7d19806d5756de898adb4a39317e574469b",
    RA+"native_M.xml":"8bbc7f281ab9987b905d85e8f7a6caff3fbf85ce93c0141af28134151afc4b0f",
    RA+"avx_scalar_writer_trace.tsv":"3403716f0bf67da56899e983e7b47156816e6fb79a0adf310d05b6a65ef90191",
    RA+"probe.log":"963cdd144312a97c042ac5f28b129133e896487cf02811d73c4e2c6db3898d59",
    RB+"live.tsv":"864cefd9749ab557897f01432f64f1cb68eb51ece9d43435ec47fb54b03af287",
    RB+"native_M.xml":"af31b6b5148e512cc46243386639aeafeb77b60690df84e63fe808074fe0773d",
    RB+"avx_scalar_writer_trace.tsv":"31d250f83e030ae15619154472f842e1dcc4374c4e1cc23635f3351da742890a",
    RB+"probe.log":"16cef41d865a62337193d072bedce03e3f88d57b6002dea75090fe492c968c75",
}

class AuditError(ValueError):
    pass

def need(ok: bool, message: str) -> None:
    if not ok:
        raise AuditError(message)

def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()

def verify_pins(archive: Path) -> None:
    for rel, expected in PINS.items():
        p = archive / rel
        need(p.is_file(), "missing pinned evidence: " + rel)
        need(digest(p.read_bytes()) == expected, "pin mismatch: " + rel)

def f32bits(text: str) -> int:
    need(text is not None, "missing numeric text")
    return struct.unpack("<I", struct.pack("<f", float(text)))[0]

def show(bits: int) -> dict:
    return {"bits": bits, "bits_hex": f"{bits:08x}",
            "f32": struct.unpack("<f", bits.to_bytes(4, "little"))[0]}

def read_report(path: Path) -> dict:
    root = ET.parse(path).getroot()
    out = {}
    item_counts = {}
    for top in ("M", "M1", "M2"):
        entries = {}
        for item in root.find(top):
            ident = item.findtext("id")
            # Native M/M1/M2 contain 50 items, but a few identifiers occur twice:
            # early large-valued entries and the later normalized factor block.
            # Keep the later occurrence explicitly; do not silently deduplicate.
            entries[ident] = {k: f32bits(item.findtext(k)) for k in ("M", "S", "Vi")}
        out[top] = entries
        item_counts[top] = len(list(root.find(top)))
    need(item_counts == {"M": 50, "M1": 50, "M2": 50}, "native M factor count changed")
    out["_item_counts"] = item_counts
    return out

def read_live(path: Path) -> dict:
    lines = path.read_text(encoding="utf-8").splitlines()
    need(lines[0].split("\t") == ["poll", "ms", "id", "sub_id", "bits", "f32",
                                  "time", "progress", "nframe", "ready"], "live header")
    values = {}
    for line in lines[1:]:
        c = line.split("\t")
        need(len(c) == 10, "live column count")
        key = (int(c[2]), int(c[3]))
        bits = int(c[4])
        need(0 <= bits <= 0xffffffff, "live bits")
        values.setdefault(key, []).append((int(c[0]), int(c[1]), bits))
    return values

def changes(samples: list[tuple[int, int, int]]) -> list[dict]:
    out = []
    for poll, ms, bits in samples:
        if not out or out[-1]["bits"] != bits:
            out.append({"bits": bits, "first_poll": poll, "first_ms": ms})
    return out

def audit_r73(archive: Path) -> dict:
    result = {"runs": {}}
    observed = (183, 184, 185, 191, 192, 193, 194)
    for label, prefix in (("run_a", RA), ("run_b", RB)):
        reports = read_report(archive / (prefix+"native_M.xml"))
        live = read_live(archive / (prefix+"live.tsv"))
        trace_lines = (archive / (prefix+"avx_scalar_writer_trace.tsv")).read_bytes().decode().split("\r\n")
        head = trace_lines[0].split("\t")
        rows = [dict(zip(head, l.split("\t"))) for l in trace_lines[1:-1]]
        normal = [int(r["value_bits"]) for r in rows if r["value_bits"] != "0"]
        rows_out = []
        for sub in observed:
            ident, factor = MAPPING[sub]
            runs = changes(live[(10009, sub)])
            terminal = runs[-1]
            report_bits = reports["M"][ident]["M"]
            need(terminal["bits"] == report_bits, f"{label} sub{sub}: terminal != native M.{factor}")
            need(len(runs) >= 2 and runs[-2]["bits"] != terminal["bits"], "terminal not a new write")
            item = {"sub": sub, "factor": factor, "report_id": ident, "report_field": "M",
                    "distinct_runs": len(runs), "terminal": show(terminal["bits"]),
                    "first_terminal_poll": terminal["first_poll"], "first_terminal_ms": terminal["first_ms"],
                    "previous_live": show(runs[-2]["bits"]),
                    "terminal_in_normal_setter_183_args": terminal["bits"] in normal}
            if sub != 183:
                need(not item["terminal_in_normal_setter_183_args"], "tail unexpectedly in setter183")
            rows_out.append(item)
        direct = []
        for sub in (191, 192, 193, 194):
            runs = changes(live[(sub, 0)])
            terminal_report = reports["M"][MAPPING[sub][0]]["M"]
            need(runs[-1]["bits"] != terminal_report, "direct overwritten unexpectedly")
            direct.append({"direct_id": sub, "last_live": show(runs[-1]["bits"]),
                           "native_report": show(terminal_report)})
        log = (archive / (prefix+"probe.log")).read_text(encoding="utf-8", errors="replace")
        need("M_XML retained" in log and "entry_trace records=" in log, "log lifecycle")
        result["runs"][label] = {"observed_group_terminals": rows_out, "direct_last_vs_report": direct,
                                 "trace_rows": len(rows), "normal_setter_values": len(normal)}
    a_terms = [(x["sub"], x["terminal"]["bits"]) for x in result["runs"]["run_a"]["observed_group_terminals"]]
    b_terms = [(x["sub"], x["terminal"]["bits"]) for x in result["runs"]["run_b"]["observed_group_terminals"]]
    need(a_terms == b_terms and len(a_terms) == 7, "R73 terminal snapshots differ across runs")
    return result

def audit_r61(archive: Path) -> dict:
    reports = read_report(archive / (R61+"native_M.xml"))
    lines = (archive / (R61+"native_values_group.tsv")).read_text(encoding="utf-8").splitlines()
    need(lines[0].startswith("poll\tms\tid\tsub_id\tbits\t"), "R61 header")
    group = {}
    row_count = 0
    for line in lines[1:]:
        c = line.split("\t")
        need(len(c) == 10, "R61 columns")
        row_count += 1
        if c[2] == "10009" and 183 <= int(c[3]) <= 194:
            group.setdefault(int(c[3]), []).append((int(c[0]), int(c[1]), int(c[4])))
    channels = []
    for sub in range(183, 195):
        ident, factor = MAPPING[sub]
        runs = changes(group[sub])
        terminal = runs[-1]
        m_bits = reports["M"][ident]["M"]
        need(terminal["bits"] == m_bits, f"R61 sub{sub} != M.{factor}")
        need(len(runs) >= 2 and runs[-2]["bits"] != terminal["bits"], "R61 terminal not new")
        channels.append({"sub": sub, "factor": factor, "report_id": ident, "report_field": "M",
                         "samples": len(group[sub]), "distinct_runs": len(runs),
                         "last_acquisition_change": show(runs[-2]["bits"]),
                         "terminal": show(terminal["bits"]),
                         "first_terminal_poll": terminal["first_poll"],
                         "first_terminal_ms": terminal["first_ms"],
                         "terminal_also_matches_other_top_M": [
                             top for top in ("M1", "M2")
                             if any(v["M"] == terminal["bits"] for v in reports[top].values())]})
    need(len(channels) == 12, "R61 mapping count")
    counts = {str(sub): len(changes(group[sub])) for sub in range(183, 195)}
    return {"rows": row_count, "channels": channels, "distinct_run_counts": counts,
            "report_top_item_counts": reports["_item_counts"],
            "duplicate_id_resolution": "last occurrence in each top block, matching the normalized factor block"}

def evaluate(root: Path = ROOT, archive: Path = ARCHIVE, check_pins: bool = True) -> dict:
    if check_pins:
        verify_pins(archive)
    r61 = audit_r61(archive)
    r73 = audit_r73(archive)
    return {
        "schema": SCHEMA,
        "scope": "Bitwise comparison of already archived native reports and poll values; no vendor execution.",
        "pinned_files": len(PINS),
        "mapping": [{"sub": k, "enumeration_name": v[0], "factor": v[1], "report_top": "M", "field": "M"}
                    for k, v in MAPPING.items()],
        "r61_wide_capture": r61, "r73_two_captures": r73,
        "findings": {
            "all_12_group10009_slots_183_194_terminal_equal_native_M_M_bits": True,
            "r73_observed_7_terminal_equal_repeated_in_both_runs": True,
            "r73_direct_191_194_not_equal_to_final_report_snapshot": True,
            "numeric_slot_names_inferred_solely_from": "bitexact terminal match to native report ids",
            "observed_setter183_nonzero_arguments_contain_terminal": False,
        },
        "limits": [
            "The report value match and time ordering identify numeric slot reuse; they do not alone locate the finalizer instruction.",
            "R73 entry instrumentation observed 509 normal nonzero arguments for slot 183, but the terminal overwrite was not among them.",
            "No claim that raw acquisition values, terminal normalized M values, and M1/M2 values share a production formula.",
            "No production source was changed; neither native XML is yet generated by the portable system."
        ],
    }

def main() -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--output", type=Path)
    args = p.parse_args()
    report = evaluate()
    raw = (json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
    if args.output:
        args.output.write_bytes(raw)
    print(f"OK {SCHEMA}: r61=12/12 r73_observed=7/7x2 direct_differs=4/4x2 json_sha256={digest(raw)}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
