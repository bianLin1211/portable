#!/usr/bin/env python3
"""Audit two read-only Windows probes of live native scalar queries (R50).

The archived TSV rows are 100 ms poll snapshots, not every callback and not
histogram bins.  A grouped query (10009, result-id) can expose a transient
value that the ordinary result-id query misses; the audit checks exact binary32
identity with the same run's native _M payload.  It does not infer how the
vendor computed that value, nor does it turn the diagnostic into a portable
measurement upstream.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
import math
from pathlib import Path
import re
import struct
from typing import Any
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_EVIDENCE = ROOT / "analysis" / "native_callback_values_r50"
# Files are written by the probe in the display order above; read by name.
FIELDS = ["poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready"]
FILE_PINS = {
    "run_a_M.xml": (715356, "c96d321be6341cd5690009dc1b492742bae2f5c33bccba651aa61009efb04b4c"),
    "run_a_hist_h_stream.txt": (102859, "7909c1a2510f328da722ce7d30e1ffb6c405a367d9568d4c491293ce5912ecd0"),
    "run_a_probe.log": (777, "dda66387c85385d0c4497d28f6600b63878038727a2ea952ed079a9ae605080a"),
    "run_a_values.tsv": (90260, "5f315c13c6338ed05efb96bc4d6eff76065af8dff37c49b4cc7f8d29c37b71b6"),
    "run_b_M.xml": (715139, "8bc4ce5b5e75bbaacf473ff25594cbc241585d339922849bf56368e3d9765608"),
    "run_b_hist_h_stream.txt": (102873, "35aff087da99371cd0161c47a700c6377c091cc033484744cf481c05f4f3dd77"),
    "run_b_probe.log": (777, "d4ab0ccdf54a31a5043b638f021ba961a36b62b6f5ef8b01c03def6cf4a4277f"),
    "run_b_values.tsv": (491906, "646832f51c4510b564d9faf0b4829f86306042517969728986e63e8179eda331"),
    "native_values_probe.cpp": (13271, "ca3b17987b578192c541c0627744ba0120ca6fb9b5a6558c5f351aa87b7c5c3b"),
}
DLL_PINS = {
    "ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
}
RUNS = {
    "run_a": {"targets": 11, "polls": 177, "rows": 1947, "M": 715356, "H": 102859, "subs": (191,)},
    "run_b": {"targets": 51, "polls": 177, "rows": 9027, "M": 715139, "H": 102873, "subs": (191, 194)},
}
FACTOR_IDS = {"VI_VAR_STAT_RES_F6": 191, "VI_VAR_STAT_RES_F9": 194}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def check_pin(label: str, data: bytes, pin: tuple[int, str]) -> None:
    if (len(data), sha256(data)) != pin:
        raise ValueError(f"pin mismatch: {label}")


def float_bits(text: str) -> tuple[float, int]:
    value = float(text)
    return value, struct.unpack("<I", struct.pack("<f", value))[0]


def from_bits(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def parse_values(data: bytes, spec: dict[str, Any]) -> tuple[list[dict[str, Any]], list[list[dict[str, Any]]], list[tuple[int, int]]]:
    text = data.decode("ascii")
    reader = csv.DictReader(io.StringIO(text, newline=""), delimiter="\t")
    if reader.fieldnames != FIELDS:
        raise ValueError("unexpected value-sample header")
    rows: list[dict[str, Any]] = []
    for line, raw in enumerate(reader, 2):
        if set(raw) != set(FIELDS) or any(raw[k] is None for k in FIELDS):
            raise ValueError(f"line {line}: malformed TSV row")
        try:
            row = {k: int(raw[k]) for k in ("poll", "ms", "id", "sub_id", "bits", "nframe", "ready")}
            for k in ("f32", "time", "progress"):
                row[k] = float(raw[k])
        except (TypeError, ValueError) as exc:
            raise ValueError(f"line {line}: invalid numeric field") from exc
        if not (0 <= row["bits"] <= 0xFFFFFFFF) or not math.isfinite(from_bits(row["bits"])):
            raise ValueError(f"line {line}: invalid finite float bits")
        if float_bits(raw["f32"])[1] != row["bits"]:
            raise ValueError(f"line {line}: f32 text disagrees with bits")
        if not all(math.isfinite(row[k]) for k in ("f32", "time", "progress")):
            raise ValueError(f"line {line}: non-finite context")
        if row["ready"] not in (0, 1) or row["ms"] < 0 or row["poll"] < 0:
            raise ValueError(f"line {line}: invalid context scalar")
        row["f32"] = from_bits(row["bits"])
        rows.append(row)
    if len(rows) != spec["rows"]:
        raise ValueError("sample row count differs from saved run")
    polls: list[list[dict[str, Any]]] = []
    order: list[tuple[int, int]] = []
    for start in range(0, len(rows), spec["targets"]):
        group = rows[start:start + spec["targets"]]
        keys = [(r["id"], r["sub_id"]) for r in group]
        if not order:
            order = keys
            if len(set(order)) != len(order):
                raise ValueError("duplicate sampled target")
        if keys != order:
            raise ValueError("inconsistent target order within poll")
        poll = len(polls)
        if any(r["poll"] != poll for r in group):
            raise ValueError("non-contiguous poll index")
        context = {(r["ms"], r["time"], r["progress"], r["nframe"], r["ready"]) for r in group}
        if len(context) != 1:
            raise ValueError("poll context differs between targets")
        polls.append(group)
    if len(polls) != spec["polls"] or [p[0]["poll"] for p in polls] != list(range(spec["polls"])):
        raise ValueError("poll sequence incomplete")
    ms = [p[0]["ms"] for p in polls]
    if any(a >= b for a, b in zip(ms, ms[1:])):
        raise ValueError("poll timestamps are not strictly increasing")
    time_decreases = [(p[0]["poll"], p[0]["time"], q[0]["poll"], q[0]["time"])
                      for p, q in zip(polls, polls[1:]) if p[0]["time"] > q[0]["time"]]
    if time_decreases:
        raise ValueError(f"video time decreased: {time_decreases[:3]}")
    if any(r["ready"] != 1 for r in rows):
        raise ValueError("not all sampled polls were ready")
    return rows, polls, order


def parse_log(data: bytes, spec: dict[str, Any], samples: list[list[dict[str, Any]]]) -> dict[str, Any]:
    text = data.decode("utf-8")
    for required in ("base Start returned 1", "Start=1", "OpenDocument=0", "action pulsed", "base Stop returned"):
        if required not in text:
            raise ValueError(f"log lacks successful marker: {required}")
    m = re.search(r"\[\d+ ms\] M_XML retained bytes=(\d+) lock=1", text)
    f = re.search(r"finished polls=(\d+) start=1 pulsed=1 session_started=1 M=(\d+) HIST_H_calls=(\d+) HIST_H_bytes=(\d+) elapsed_ms=(\d+)", text)
    if not m or not f:
        raise ValueError("log lacks retained-payload or finished line")
    values = tuple(map(int, f.groups()))
    result = {"M_bytes": int(m.group(1)), "polls": values[0], "M": values[1],
              "hist_calls": values[2], "hist_bytes": values[3], "elapsed_ms": values[4]}
    if result != {"M_bytes": spec["M"], "polls": spec["polls"], "M": spec["M"],
                  "hist_calls": 1629, "hist_bytes": spec["H"], "elapsed_ms": 33125}:
        raise ValueError("log counts differ from saved run")
    last_ms = samples[-1][0]["ms"]
    if last_ms > result["elapsed_ms"]:
        raise ValueError("sample timestamp is later than finished timestamp")
    return result


def parse_hist(data: bytes) -> list[dict[str, Any]]:
    parts = data.split(b"<?xml ")
    if parts[0] != b"" or b"<?xml ".join(parts) != data:
        raise ValueError("histogram stream is not a pure concatenation of XML documents")
    docs: list[dict[str, Any]] = []
    for part in parts[1:]:
        if not part.startswith(b'version="1.0"'):
            raise ValueError("unexpected XML stream prefix")
        root = ET.fromstring(b"<?xml " + part)
        if root.tag != "hist":
            raise ValueError("unexpected histogram root")
        blocks = root.findall("BLOCK")
        if [b.get("name") for b in blocks] != ["VI_VAR_HIST_N_B0", "VI_VAR_HIST_F_B0"]:
            raise ValueError("unexpected histogram block order")
        if len(root.findall("ALIGNED/V")) != 512 or len(root.findall("UNALIGNED/V")) != 512:
            raise ValueError("unexpected histogram vector length")
        fields: dict[str, dict[str, Any]] = {}
        for block in blocks:
            summary = {}
            for field in ("vMax", "vMin", "M", "S", "D", "cFPS"):
                value, bits = float_bits(block.findtext(field))
                summary[field] = {"text": block.findtext(field), "f32": value, "bits": f"0x{bits:08x}"}
            fields[block.get("name")] = summary
        docs.append({"sDATE": root.findtext("sDATE"), "eDATE": root.findtext("eDATE"), "fields": fields})
    if len(docs) != 3:
        raise ValueError("expected three histogram documents")
    return docs


def parse_report(data: bytes) -> dict[str, Any]:
    root = ET.fromstring(data)
    if root.tag != "stat":
        raise ValueError("unexpected measurement XML root")
    result: dict[str, Any] = {}
    for group in ("M", "M1", "M2"):
        node = root.find(group)
        items = node.findall("item") if node is not None else []
        if len(items) != 50:
            raise ValueError(f"{group}: expected fifty native items")
        factors = {}
        for ident in FACTOR_IDS:
            rows = [x for x in items if x.findtext("id") == ident]
            if len(rows) != 2:
                raise ValueError(f"{group}/{ident}: expected raw and normalized rows")
            record = {}
            for label, item in zip(("raw", "normalized"), rows):
                record[label] = {}
                for field in ("M", "S", "Vi"):
                    value, bits = float_bits(item.findtext(field))
                    record[label][field] = {"text": item.findtext(field), "f32": value, "bits": f"0x{bits:08x}"}
            factors[ident] = record
        result[group] = factors
    return result


def audit(evidence: Path = DEFAULT_EVIDENCE, verify_pins: bool = True) -> dict[str, Any]:
    evidence = Path(evidence).resolve()
    blobs = {name: (evidence / name).read_bytes() for name in FILE_PINS}
    if verify_pins:
        for name, pin in FILE_PINS.items():
            check_pin(name, blobs[name], pin)
        for name, pin in DLL_PINS.items():
            check_pin(name, (ROOT / "Vibraimage_SDK" / "run" / name).read_bytes(), pin)
    result: dict[str, Any] = {"schema": "vibra.native-callback-values-audit-r50/v1", "runs": {}}
    total_rows = 0
    total_hits = 0
    total_direct_hits = 0
    for run, spec in RUNS.items():
        rows, polls, order = parse_values(blobs[f"{run}_values.tsv"], spec)
        log = parse_log(blobs[f"{run}_probe.log"], spec, polls)
        m_data, h_data = blobs[f"{run}_M.xml"], blobs[f"{run}_hist_h_stream.txt"]
        if len(m_data) != log["M_bytes"] or len(m_data) != log["M"] or len(h_data) != log["hist_bytes"]:
            raise ValueError(f"{run}: payload sizes disagree with log")
        docs = parse_hist(h_data)
        report = parse_report(m_data)
        by_bits: dict[int, list[dict[str, Any]]] = {}
        for row in rows:
            by_bits.setdefault(row["bits"], []).append(row)
        def hit_view(hit: dict[str, Any]) -> dict[str, Any]:
            return {k: hit[k] for k in ("poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready")} | {"bits": f"0x{hit['bits']:08x}"}
        normalized_hits: dict[str, list[dict[str, Any]]] = {}
        for group, factors in report.items():
            for ident, rows_for_id in factors.items():
                for field, value in rows_for_id["normalized"].items():
                    bits = int(value["bits"], 16)
                    hits = [hit_view(h) for h in by_bits.get(bits, [])]
                    normalized_hits[f"{group}/{ident}/{field}"] = hits
        expected = {
            "M/VI_VAR_STAT_RES_F6/M": [(174, 10009, 191), (175, 10009, 191)],
        }
        if run == "run_b":
            expected["M/VI_VAR_STAT_RES_F9/M"] = [(174, 10009, 194), (175, 10009, 194)]
        for name in expected:
            actual = [(h["poll"], h["id"], h["sub_id"]) for h in normalized_hits[name]]
            if actual != expected[name]:
                raise ValueError(f"{run}: unexpected exact hits for {name}: {actual}")
            if any(h["progress"] != 0 or h["nframe"] != 85 or h["ready"] != 1 for h in normalized_hits[name]):
                raise ValueError(f"{run}: hit context differs from finalize hold")
        other = [name for name, hits in normalized_hits.items() if name not in expected and hits]
        if other:
            raise ValueError(f"{run}: unexpected normalized F6/F9 value matches: {other}")
        total_hits += sum(len(normalized_hits[name]) for name in expected)
        direct_checks = {}
        for sub in spec["subs"]:
            direct = [r for r in rows if (r["id"], r["sub_id"]) == (sub, 0)]
            grouped = [r for r in rows if (r["id"], r["sub_id"]) == (10009, sub)]
            if len(direct) != spec["polls"] or len(grouped) != spec["polls"]:
                raise ValueError(f"{run}: missing direct/grouped series for {sub}")
            differences = [(a, b) for a, b in zip(direct, grouped) if a["bits"] != b["bits"]]
            ident = "F6" if sub == 191 else "F9"
            report_bits = int(report["M"][f"VI_VAR_STAT_RES_{ident}"]["normalized"]["M"]["bits"], 16)
            if any(a["bits"] == report_bits or b["bits"] != report_bits for a, b in differences):
                raise ValueError(f"{run}: unexpected direction of direct/grouped difference")
            if [a["poll"] for a, b in differences] != [174, 175] or len(differences) != 2:
                raise ValueError(f"{run}: expected exactly two grouped-only finalize samples")
            direct_hits = [r for r in direct if r["bits"] == report_bits]
            if direct_hits:
                raise ValueError(f"{run}: direct result unexpectedly contains final report value")
            total_direct_hits += len(direct_hits)
            direct_checks[ident] = {
                "report_bits": f"0x{report_bits:08x}", "direct_report_hits": [],
                "differences": [{"poll": a["poll"], "ms": a["ms"], "direct": a["f32"], "grouped": b["f32"]} for a, b in differences],
                "grouped_matches": [hit_view(b) for a, b in differences if b["bits"] == report_bits],
            }
        printed_hits = []
        for index, doc in enumerate(docs):
            for block, fields in doc["fields"].items():
                for field, item in fields.items():
                    bits = int(item["bits"], 16)
                    if bits == 0 or field == "cFPS":
                        continue
                    if by_bits.get(bits):
                        printed_hits.append({"doc": index, "block": block, "field": field, "bits": item["bits"], "rows": len(by_bits[bits])})
        if printed_hits:
            raise ValueError(f"{run}: nonzero printed HIST_H fields unexpectedly equal sampled floats: {printed_hits}")
        run_result: dict[str, Any] = {
            "polls": len(polls), "targets": len(order), "rows": len(rows),
            "target_pairs": [list(x) for x in order], "log": log,
            "native_M_bytes": len(m_data), "native_M_sha256": sha256(m_data),
            "hist_h_bytes": len(h_data), "hist_h_sha256": sha256(h_data),
            "hist_h_documents": [{"sDATE": d["sDATE"], "eDATE": d["eDATE"],
                                   "blocks": {k: {f: v["text"] for f, v in fs.items()} for k, fs in d["fields"].items()}} for d in docs],
            "normalized_F6_F9_hits": {k: normalized_hits[k] for k in expected},
            "direct_vs_grouped": direct_checks, "nonzero_hist_printed_field_hits": printed_hits,
        }
        if run == "run_b":
            exploratory = {}
            for sub in (143, 144, 145):
                direct = [r for r in rows if (r["id"], r["sub_id"]) == (sub, 0)]
                grouped = [p[order.index((10038, sub))] for p in polls]
                if len(direct) != spec["polls"] or any(r["bits"] != 0 for r in direct):
                    raise ValueError("run_b: direct histogram-named probes unexpectedly nonzero")
                exploratory[str(sub)] = {"direct_zero": True, "grouped_nonzero_polls": sum(r["bits"] != 0 for r in grouped),
                                         "grouped_unique_values": len({r["bits"] for r in grouped}),
                                         "grouped_pre_reset": hit_view(grouped[175]), "grouped_post_reset": hit_view(grouped[176])}
            run_result["exploratory_grouped_histogram_named_reads"] = exploratory
            for sub in (143, 144, 145):
                if sub != 143 and not exploratory[str(sub)]["grouped_nonzero_polls"]:
                    raise ValueError("run_b: grouped exploratory series unexpectedly empty")
            if not exploratory["143"]["grouped_nonzero_polls"]:
                raise ValueError("run_b: first grouped exploratory series unexpectedly empty")
        result["runs"][run] = run_result
        total_rows += len(rows)
    result["summary"] = {"runs": len(RUNS), "rows": total_rows, "grouped_report_hits": total_hits,
                         "direct_report_hits": total_direct_hits, "verify_pins": verify_pins}
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence", type=Path, default=DEFAULT_EVIDENCE)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    try:
        result = audit(args.evidence)
    except (OSError, ValueError, KeyError, ET.ParseError) as exc:
        print(f"ERROR: {exc}")
        return 1
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8", newline="\n")
    print(f"OK vibra.native-callback-values-audit-r50/v1: runs={result['summary']['runs']} rows={result['summary']['rows']} grouped_report_hits={result['summary']['grouped_report_hits']} direct_report_hits={result['summary']['direct_report_hits']} json_sha256={sha256(text.encode('utf-8'))}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
