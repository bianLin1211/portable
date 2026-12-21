#!/usr/bin/env python3
"""Read-only audit of callback-time native scalar reads (Windows probe, R52).

The CSV contains one GetVarF1 read on selected OnNewVar notifications, not a
frame-by-frame capture of vendor internals.  This audit establishes provenance,
binary32 consistency, and the limits of a simple contiguous-window test.  It
does not turn diagnostic values into a portable implementation.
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
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_EVIDENCE = ROOT / "analysis" / "native_callback_values_r52"
FILE_PINS = {
    "bridge.log": (777, "141b2e583126b2cc8dc7eafdcfeb52e8b46f596bbafd2d8f7bea0f606f485254"),
    "callback_values.csv": (15367, "0e6d0c9ec739d5c475769bd0695f6eb069fe78029149d6047693550abaf87de8"),
    "native_hist_h_callback_stream.txt": (102859, "59d1ebb28476bd46d5f6c413e6e495944a27280b99babe3c7d6c966749e48791"),
    "native_M.xml": (713928, "7af5ec607cff667fe2d37a3095dcdc6f568f419082753b37e9eb643cbd0e63ad"),
    "native_var_events.csv": (65995, "5d8025bf664f6cda47157a18497856ea97bee03320d26d911054519da2bb3ef9"),
    "poll_values.tsv": (486325, "03f247ef040c1cc7dea0cbba3b4e9d39e5f09482d07fff0c4eff4d20cb5155eb"),
    "native_callback_values_probe.cpp": (14390, "6ccf90e1201eb57228e96a26552ec3abfae56ef6f21953cd3fffd4006a91f33b"),
}
DLL_PINS = {
    "ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
}
# Normalized (not percentage-scaled) F6/F9 rows in M, M1 and M2.
EXPECTED = {
    "F6": [(0x3E43DA8A, 0x3C6A6F31), (0x3E44D1D8, 0x3BBF02D4), (0x3E40497A, 0x3C86506B)],
    "F9": [(0x3E12857F, 0x3CE165D9), (0x3D6EC389, 0x3C3AEE67), (0x3E27E486, 0x3C9BE3FB)],
}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def read_checked(path: Path, pin: tuple[int, str]) -> bytes:
    data = path.read_bytes()
    if (len(data), sha256(data)) != pin:
        raise ValueError(f"pin mismatch: {path.name}")
    return data


def parse_callbacks(data: bytes) -> list[dict]:
    reader = csv.DictReader(io.StringIO(data.decode("ascii"), newline=""), delimiter="\t")
    if reader.fieldnames != ["ms", "id", "bits", "f32"]:
        raise ValueError("unexpected callback header")
    rows = []
    last = -1
    for raw in reader:
        if None in raw or any(v is None for v in raw.values()):
            raise ValueError("malformed callback row")
        ms, ident, value_bits = int(raw["ms"]), int(raw["id"]), int(raw["bits"])
        value = float(raw["f32"])
        if ident not in (191, 192, 193, 194) or ms < last or not math.isfinite(value):
            raise ValueError("invalid callback order, id or value")
        if bits(value) != value_bits:
            raise ValueError("printed f32 does not encode recorded bits")
        rows.append({"ms": ms, "id": ident, "bits": value_bits, "value": value})
        last = ms
    if len(rows) != 460 or rows[0]["ms"] != 14937 or rows[-1]["ms"] != 32343:
        raise ValueError("unexpected callback row count or time range")
    for ident in (191, 192, 193, 194):
        part = [r for r in rows if r["id"] == ident]
        if len(part) != 115 or part[0]["value"] != 0.0 or part[-1]["ms"] != 32343:
            raise ValueError(f"unexpected series shape for id {ident}")
    return rows


def parse_measurement(data: bytes) -> dict:
    root = ET.fromstring(data)
    if root.tag != "stat" or [g.tag for g in root] [:3] != ["M", "M1", "M2"]:
        raise ValueError("unexpected measurement root or primary groups")
    result = {}
    for group in ("M", "M1", "M2"):
        items = root.findall(f"./{group}/item")
        if len(items) != 50:
            raise ValueError(f"{group}: expected 50 items")
        entries = []
        for item in items:
            tag = item.findtext("id")
            if tag in ("VI_VAR_STAT_RES_F6", "VI_VAR_STAT_RES_F9"):
                entries.append((tag, item))
        for factor in ("F6", "F9"):
            matches = [it for tag, it in entries if tag.endswith(factor)]
            if len(matches) != 2:
                raise ValueError(f"{group}/{factor}: expected percentage and normalized rows")
            norm = min(matches, key=lambda it: float(it.findtext("M")))
            if float(norm.findtext("M")) >= 1.0:
                raise ValueError("normalized row missing")
            m, s, vi = (float(norm.findtext(k)) for k in ("M", "S", "Vi"))
            result[f"{group}.{factor}"] = {"M": m, "S": s, "Vi": vi,
                "M_bits": f"0x{bits(m):08x}", "S_bits": f"0x{bits(s):08x}", "Vi_bits": f"0x{bits(vi):08x}"}
    for factor, index in (("F6", 0), ("F9", 1)):
        for i, group in enumerate(("M", "M1", "M2")):
            r = result[f"{group}.{factor}"]
            if (bits(r["M"]), bits(r["S"])) != EXPECTED[factor][i]:
                raise ValueError(f"native factor bits changed: {group}.{factor}")
    return result


def parse_hist(raw: bytes) -> list[dict]:
    text = raw.decode("utf-8")
    parts = text.split('<?xml version="1.0" encoding="utf-8"?>\r\n')
    if parts[0] != "" or len(parts) != 4 or any(not p.endswith("</hist>\r\n") for p in parts[1:]):
        raise ValueError("hist stream is not three complete concatenated documents")
    docs = []
    for p in parts[1:]:
        root = ET.fromstring('<?xml version="1.0" encoding="utf-8"?>\r\n' + p)
        if root.tag != "hist" or len(root.findall("BLOCK")) != 2:
            raise ValueError("unexpected hist document shape")
        blocks = {}
        for b in root.findall("BLOCK"):
            name = b.get("name")
            if name not in ("VI_VAR_HIST_N_B0", "VI_VAR_HIST_F_B0") or name in blocks:
                raise ValueError("unexpected hist block identity")
            blocks[name] = {k: b.findtext(k) for k in ("cFPS", "vMax", "vMin", "xMax", "xMaxA", "M", "S", "D")}
        if len(blocks) != 2:
            raise ValueError("incomplete histogram blocks")
        sections = {}
        for section in ("ALIGNED", "UNALIGNED"):
            elem = root.find(section)
            if elem is None:
                raise ValueError(f"missing {section}")
            vals = {(v.get("h"), v.get("n")): float(v.text) for v in elem.findall("V")}
            if len(vals) != 512 or any(not math.isfinite(v) or v < 0 for v in vals.values()):
                raise ValueError(f"invalid {section} bins")
            if section == "ALIGNED" and any(v != int(v) for v in vals.values()):
                raise ValueError("non-count histogram value")
            sections[section] = vals
        if sections["ALIGNED"] != sections["UNALIGNED"]:
            raise ValueError("aligned and unaligned histograms disagree")
        for name, choose in (("VI_VAR_HIST_N_B0", "0"), ("VI_VAR_HIST_F_B0", "1")):
            counts = [v for (h, _), v in sections["ALIGNED"].items() if h == choose]
            blocks[name].update({"counts": len(counts), "sum": int(sum(counts)),
                                 "nonzero": sum(v != 0 for v in counts), "max": max(counts)})
            if len(counts) != 256:
                raise ValueError("incomplete histogram channel")
        docs.append({"VER": root.findtext("VER"), "mFPS": float(root.findtext("mFPS")),
                     "sDATE": root.findtext("sDATE"), "eDATE": root.findtext("eDATE"), "blocks": blocks})
    return docs


def audit(evidence: Path = DEFAULT_EVIDENCE, verify_pins: bool = True) -> dict:
    data = {name: read_checked(evidence / name, pin) for name, pin in FILE_PINS.items()} if verify_pins else {
        name: (evidence / name).read_bytes() for name in FILE_PINS}
    if verify_pins:
        for name, pin in DLL_PINS.items():
            read_checked(ROOT / "Vibraimage_SDK" / "run" / name, pin)
    rows = parse_callbacks(data["callback_values.csv"])
    factors = parse_measurement(data["native_M.xml"])
    docs = parse_hist(data["native_hist_h_callback_stream.txt"])
    log = data["bridge.log"].decode("ascii")
    for line in ("[14937 ms] base Start returned 1", "OpenDocument=0", "[30343 ms] action pulsed",
                 "[32968 ms] M_XML retained bytes=713928 lock=1", "[33484 ms] finished polls=176 start=1 pulsed=1 session_started=1 M=713928 HIST_H_calls=1629 HIST_H_bytes=102859 elapsed_ms=33015"):
        if line not in log:
            raise ValueError(f"missing probe log milestone: {line}")
    result = {"schema": "vibra.native-callback-values-audit-r52/v1", "verify_pins": verify_pins,
              "files": {name: {"bytes": len(blob), "sha256": sha256(blob)} for name, blob in data.items()},
              "log": {"started": 14937, "action_pulsed_ms": 30343, "m_xml_retained_ms": 32968,
                      "stopped_ms": 33468, "finished_ms": 33484, "elapsed_ms": 33015, "polls": 176,
                      "hist_calls": 1629, "hist_bytes": 102859}, "native_measurement": factors,
              "hist_documents": docs, "series": {}, "window_scan": {}}
    targets = {"F6": [(g, factors[f"{g}.F6"]["M"], factors[f"{g}.F6"]["S"]) for g in ("M", "M1", "M2")],
               "F9": [(g, factors[f"{g}.F9"]["M"], factors[f"{g}.F9"]["S"]) for g in ("M", "M1", "M2")]}
    exact_means, exact_sds, exact_pairs = [], [], []
    for ident in (191, 192, 193, 194):
        series = [r for r in rows if r["id"] == ident]
        positive = [r["value"] for r in series if r["value"] > 0]
        n = len(positive)
        mean = math.fsum(positive) / n
        squares = math.fsum((v - mean) ** 2 for v in positive)
        var1 = squares / (n - 1)
        family = "F6" if ident in (191, 192) else "F9"
        result["series"][str(ident)] = {"events": len(series), "positive": n, "zero": len(series)-n,
            "first_ms": series[0]["ms"], "last_ms": series[-1]["ms"], "mean_positive_float64": mean,
            "sample_sd_positive_float64": math.sqrt(var1), "population_sd_positive_float64": math.sqrt(squares/n),
            "min": min(r["value"] for r in series), "max": max(r["value"] for r in series),
            "last": series[-1]}
        # All contiguous runs of strictly positive callback values. This is a
        # deliberately narrow, post-hoc test, not a claim about vendor windows.
        for start in range(n):
            total = 0.0
            for end in range(start + 1, n + 1):
                total += positive[end - 1]
                size = end - start
                m = total / size
                mb = bits(m)
                for group, tm, ts in targets[family]:
                    if mb == bits(tm):
                        exact_means.append({"id": ident, "group": group, "start": start, "end_exclusive": end, "length": size})
                if size >= 2:
                    sd = math.sqrt(sum((v - m) ** 2 for v in positive[start:end]) / (size - 1))
                    sb = bits(sd)
                    for group, tm, ts in targets[family]:
                        if sb == bits(ts):
                            exact_sds.append({"id": ident, "group": group, "start": start, "end_exclusive": end, "length": size})
                        if mb == bits(tm) and sb == bits(ts):
                            exact_pairs.append({"id": ident, "group": group, "start": start, "end_exclusive": end, "length": size})
    result["window_scan"] = {"definition": "contiguous strictly-positive callback readings; mean and sample sd (n-1), compared after binary32 conversion to native normalized M and S",
        "mean_component_hits": exact_means, "sample_sd_component_hits": exact_sds, "joint_mean_sd_hits": exact_pairs}
    if exact_pairs:
        raise ValueError("unexpected joint native moment match in callback windows")
    result["conclusion"] = {"direct_scalar_equals_native_factor": False, "joint_window_formula_established": False,
                            "portable_upstream_implemented": False, "production_acceptance": "0/2"}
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
    w = result["window_scan"]
    print(f"OK vibra.native-callback-values-audit-r52/v1: rows=460 series=4 mean_hits={len(w['mean_component_hits'])} sd_hits={len(w['sample_sd_component_hits'])} joint_hits={len(w['joint_mean_sd_hits'])} json_sha256={sha256(text.encode('utf-8'))}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
