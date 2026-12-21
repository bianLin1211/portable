#!/usr/bin/env python3
"""Audit the preserved native callback capture from round 41, read-only.

The vendor engine ran in a separate diagnostic process.  This script does not
load the vendor DLL or produce XML.  It verifies the byte-exact captured files
and their observed cross-stream relationships, which are not a production
writer or a claim about a complete persisted vendor file.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import xml.etree.ElementTree as ET

from audit_native_histh_contract import inspect as inspect_histh_file
from histh_weighted_statistics import histh_weighted_statistics


SCHEMA = "vibra.native-callback-capture-audit/v1"
PINS = {
    "native_M.xml": "25de871dd2735b512f2e26015b259e301e4ced6eca4196bdca1c3e7fc4cb003b",
    "native_hist_h_callback_stream.txt": "682496d402f0621b21f6d2dc849582803514d39b5f6bff1b6b8ada73ee313514",
    "native_hist_t_callback_stream.txt": "183c6479e555fc27f0bff73340b922c8218beb2c91dc7387e84c9ba9ec6f0132",
    "native_callback_run.log": "b94367bfd97c1ed02a067c024a79532b3a001800951591b97108b09f447c42b1",
}
XML_DECLARATION = b'<?xml version="1.0" encoding="utf-8"?>'


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def split_documents(raw: bytes) -> list[bytes]:
    parts = [part for part in re.split(rb"(?=<\?xml )", raw) if part]
    if (not parts or b"".join(parts) != raw
            or any(not p.startswith(XML_DECLARATION) or not p.endswith(b"</hist>\r\n") for p in parts)):
        raise ValueError("capture is not a byte-exact concatenation of XML documents")
    return parts


def audit_hist_h_file(path: Path, raw_document: bytes) -> dict:
    if path.read_bytes() != raw_document:
        raise ValueError("standalone document differs from its captured bytes")
    report = inspect_histh_file(path)
    if report["version"] != "7.0" or report["mFPS"] != "5.000000":
        raise ValueError("unexpected observed histogram version or FPS text")
    if (report["sample_start"], report["sample_end"]) != ("20261219062634", "20261219062651"):
        raise ValueError("unexpected observed date range")
    root = ET.fromstring(raw_document)
    fps = float(root.findtext("mFPS"))
    blocks = []
    for index, block in enumerate(root.findall("BLOCK")):
        counts = [float(v.text) for v in root.find("ALIGNED").findall("V") if int(v.get("h")) == index]
        stats = histh_weighted_statistics(counts, fps)
        comparisons = {}
        for field in ("M", "S", "D"):
            printed = block.findtext(field)
            computed = format(stats[field], ".6f")
            comparisons[field] = {"printed": printed, "computed": computed, "centroid": stats[field]}
            if printed != computed:
                raise ValueError("weighted statistic disagrees with native printed text: " + field)
        observed = report["blocks"][index]
        for field, stat_name in (("vMax", "vMax"), ("vMin", "vMin"), ("xMax", "xMax")):
            printed = float(observed["fields"][field])
            if not printed.is_integer() or int(printed) != stats[stat_name]:
                raise ValueError("count-derived summary disagrees with native printed text: " + field)
        if observed["fields"]["xMaxA"] != observed["fields"]["xMax"]:
            raise ValueError("unexpected xMax/xMaxA difference in this capture")
        blocks.append({
            "id": observed["id"], "name": observed["name"], "fields": observed["fields"],
            "sum_counts": observed["sum_counts"], "nonzero_bins": observed["nonzero_bins"],
            "peak_bin_index": observed["peak_bin_index"], "weighted_comparisons": comparisons,
        })
    return {
        "byte_count": len(raw_document), "sha256": sha256(raw_document),
        "version": report["version"], "mFPS": report["mFPS"],
        "sample_start": report["sample_start"], "sample_end": report["sample_end"],
        "aligned_equals_unaligned_exact": report["aligned_equals_unaligned_exact"],
        "nodes_per_section": 512, "blocks": blocks,
    }


def audit_native_m(data: bytes, hist_docs: list[dict], raw_docs: list[bytes]) -> dict:
    root = ET.fromstring(data)
    if root.tag != "stat":
        raise ValueError("native M root is not stat")
    child_tags = [child.tag for child in root]
    expected_counts = {"M": 50, "M1": 50, "M2": 50, "FH": 256, "FH1": 256, "FH2": 256}
    for tag, count in expected_counts.items():
        element = root.find(tag)
        if element is None or len(element) != count or any(child.tag != "item" for child in element):
            raise ValueError("unexpected observed native M group size: " + tag)
    factors = []
    for tag in ("M", "M1", "M2"):
        rows = []
        for item in root.find(tag):
            row = {}
            for field in ("title", "M", "S", "Vi", "BMin", "CMin", "BMax", "CMax", "id"):
                text = item.findtext(field)
                if text is None:
                    raise ValueError("missing native M item field: " + field)
                row[field] = text
            for field in ("M", "S", "Vi"):
                value = float(row[field])
                if not math.isfinite(value):
                    raise ValueError("non-finite native M factor")
            rows.append(row)
        factors.append({
            "group": tag, "item_count": len(rows),
            "nonzero_triples": sum(any(float(row[f]) != 0 for f in ("M", "S", "Vi")) for row in rows),
            "nonzero_M": sum(float(row["M"]) != 0 for row in rows),
            "nonzero_S": sum(float(row["S"]) != 0 for row in rows),
            "nonzero_Vi": sum(float(row["Vi"]) != 0 for row in rows),
            "first_id": rows[0]["id"], "first_title": rows[0]["title"],
        })
    series = []
    for index, tag in enumerate(("FH", "FH1", "FH2")):
        rows = list(root.find(tag))
        h = [float(item.findtext("h")) for item in rows]
        ha = [float(item.findtext("ha")) for item in rows]
        if h != ha:
            raise ValueError("unexpected h/ha difference in native M group: " + tag)
        doc_root = ET.fromstring(raw_docs[index])
        native_h0 = [float(v.text) for v in doc_root.find("ALIGNED").findall("V") if v.get("h") == "0"]
        exact_match = h == native_h0
        if not exact_match:
            raise ValueError("native M group does not match the corresponding HIST_H h0 series")
        series.append({
            "group": tag, "item_count": len(rows), "h_equals_ha": True,
            "nonzero_entries": sum(value != 0 for value in h), "maximum": max(h),
            "exactly_equals_HIST_H_document": index, "exactly_equals_ALIGNED_h0_counts": exact_match,
        })
    return {
        "byte_count": len(data), "sha256": sha256(data), "root": root.tag,
        "top_level_section_counts": {tag: child_tags.count(tag) for tag in dict.fromkeys(child_tags)},
        "factor_groups": factors, "histogram_series_in_M": series,
    }


def audit_hist_t(raw: bytes) -> list[dict]:
    docs = []
    for data in split_documents(raw):
        root = ET.fromstring(data)
        if root.tag != "hist":
            raise ValueError("HIST_T document root is not hist")
        block_names = [(b.get("id"), b.get("name")) for b in root.findall("BLOCK")]
        aligned = [v for v in root.find("ALIGNED") if v.tag == "V"]
        unaligned = [v for v in root.find("UNALIGNED") if v.tag == "V"]
        if len(aligned) != len(unaligned) or not aligned:
            raise ValueError("unexpected HIST_T alignment sections")
        docs.append({
            "byte_count": len(data), "sha256": sha256(data), "root": root.tag,
            "version": root.findtext("VER"), "mFPS": root.findtext("mFPS"),
            "block_count": len(block_names), "block_names": [name for _, name in block_names],
            "aligned_V_count": len(aligned), "h_values": sorted({int(v.get("h")) for v in aligned}),
            "aligned_nonzero_V": sum(float(v.text) != 0 for v in aligned),
            "aligned_equals_unaligned_text": [v.text for v in aligned] == [v.text for v in unaligned],
        })
    return docs


def audit_log(text: str) -> dict:
    entered = re.findall(r"^\[(\d+) ms\] WriteFile entered tag=(\S+) nCount=(\d+) lock=(\d+)$", text, re.M)
    if not entered:
        raise ValueError("no captured WriteFile entries")
    by_tag = {}
    for stamp, tag, count, lock in entered:
        if lock != "1":
            raise ValueError("native callback did not request the observed lock mode")
        bucket = by_tag.setdefault(tag, {"calls": 0, "total_bytes": 0, "first_ms": int(stamp), "last_ms": int(stamp)})
        bucket["calls"] += 1
        bucket["total_bytes"] += int(count)
        bucket["last_ms"] = int(stamp)
    if by_tag.get("HIST_H", {}).get("total_bytes") != 102859 or by_tag.get("HIST_T", {}).get("total_bytes") != 788464:
        raise ValueError("captured stream byte totals disagree with callback log")
    if by_tag.get("M_XML", {}).get("calls") != 1 or by_tag["M_XML"]["total_bytes"] != 715105:
        raise ValueError("unexpected M_XML callback count or size")
    can_write = re.findall(r"^\[(\d+) ms\] canWrite tag=(\S+)$", text, re.M)
    polls = []
    for match in re.finditer(r"^\[(\d+) ms\] poll (\d+) time=(\S+) progress=(\S+) frames=(\S+) license=(\d+) ready=(\d+) action_enabled=(\d+) action_started=(\d+)$", text, re.M):
        stamp, number, time, progress, frames, license_, ready, enabled, started = match.groups()
        polls.append({"ms": int(stamp), "index": int(number), "time": float(time),
                      "progress": float(progress), "frames": float(frames), "license": int(license_),
                      "ready": int(ready), "enabled": int(enabled), "started": int(started)})
    if not polls or not any(p["enabled"] and p["started"] for p in polls):
        raise ValueError("native action start was not observed")
    started = [p for p in polls if p["started"]]
    def single(pattern: str) -> str:
        match = re.findall(pattern, text, re.M)
        if len(match) != 1:
            raise ValueError("expected single log landmark: " + pattern)
        return match[0]
    finish = re.findall(r"loop finished elapsed_ms=(\d+)", text, re.M)
    if len(finish) != 1:
        raise ValueError("expected single loop-finished elapsed time")
    return {
        "writefile_by_tag": by_tag, "canwrite_counts": {tag: len([x for x in can_write if x[1] == tag]) for tag in sorted({x[1] for x in can_write})},
        "poll_count": len(polls), "first_poll_ms": polls[0]["ms"], "last_poll_ms": polls[-1]["ms"],
        "first_action_started_ms": started[0]["ms"], "last_action_started_ms": started[-1]["ms"],
        "first_action_enabled_ms": min(p["ms"] for p in polls if p["enabled"]),
        "progress_max": max(p["progress"] for p in polls),
        "action_started_transitions": [{"ms": p["ms"], "started": p["started"], "progress": p["progress"]}
                                       for i, p in enumerate(polls) if i == 0 or p["started"] != polls[i - 1]["started"]],
        "start_returned": single(r"base Start returned (\d+)"),
        "configure_returned_observed": len(re.findall(r"^\[(\d+) ms\] Configure returned$", text, re.M)) == 1,
        "opendocument_returned": single(r"OpenDocument returned=(-?\d+)"),
        "M_XML_callback_ms": by_tag["M_XML"]["first_ms"],
        "loop_finished_elapsed_ms": int(finish[0]),
        "stop_returned_observed": len(re.findall(r"^\[(\d+) ms\] Stop returned$", text, re.M)) == 1,
    }


def audit(root: Path) -> dict:
    for name, expected in PINS.items():
        if sha256((root / name).read_bytes()) != expected:
            raise ValueError("preserved capture changed: " + name)
    m_bytes = (root / "native_M.xml").read_bytes()
    h_raw = (root / "native_hist_h_callback_stream.txt").read_bytes()
    t_raw = (root / "native_hist_t_callback_stream.txt").read_bytes()
    raw_h = split_documents(h_raw)
    if len(raw_h) != 3:
        raise ValueError("expected three complete HIST_H documents in this capture")
    doc_files = sorted((root / "native_hist_h_documents").glob("*.xml"))
    if [p.name for p in doc_files] != ["callback_00.xml", "callback_01.xml", "callback_02.xml"]:
        raise ValueError("unexpected preserved HIST_H document set")
    hist_docs = [audit_hist_h_file(path, raw) for path, raw in zip(doc_files, raw_h)]
    return {
        "schema": SCHEMA, "read_only_inputs": True, "producer_invoked": False,
        "origin": "original engine high-level callbacks in a diagnostic Windows process; not portable production output",
        "files": {name: {"sha256": digest, "exact_match": True} for name, digest in PINS.items()},
        "hist_h_stream": {"byte_count": len(h_raw), "document_count": len(raw_h),
                          "concatenation_byte_exact": True, "documents": hist_docs},
        "hist_t_stream": {"byte_count": len(t_raw), "documents": audit_hist_t(t_raw)},
        "native_M": audit_native_m(m_bytes, hist_docs, raw_h),
        "callback_log": audit_log((root / "native_callback_run.log").read_text(encoding="utf-8")),
        "limits": [
            "The callbacks were captured in a caller-owned diagnostic process; the vendor console itself produced no captured result.",
            "Streams are chunked callback payloads reassembled byte-for-byte, not files opened by the original GUI.",
            "Three complete HIST_H documents were emitted. Which one(s) an original consumer persists is not established.",
            "M_XML FH/FH1/FH2 equal the three HIST_H h0 N series; the h1 F series were checked against their own printed summaries only.",
            "Native captures are reference evidence for the two XML contracts, not portable routing, Python/C++ hist production, or offline/real-time acceptance.",
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path("analysis/native_report_r41"))
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    result = audit(args.root)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("OK " + SCHEMA + ": native_M=1 hist_h_docs=3 hist_h_blocks=6 aligned_series=6 "
          "weighted_fields=18 exact=True M_FH_matches=3 callback_bytes_exact=True")


if __name__ == "__main__":
    main()
