#!/usr/bin/env python3
"""Read-only internal audit of one output directory from the reference bridge.

Checks the declared capture hashes, all raw HIST_H documents, independently
recomputed weighted statistics, and cross-stream FH versus HIST_H h=0 equality.
It does not load a vendor DLL, synthesize a missing payload, or claim that the
callback document is a particular persisted vendor report file.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import xml.etree.ElementTree as ET

from audit_native_callback_capture_r41 import audit_native_m, split_documents
from audit_native_histh_contract import inspect as inspect_histh_file
from histh_weighted_statistics import histh_weighted_statistics

SCHEMA = "vibra.native-reference-capture-audit/v1"


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def file_bytes(path: Path) -> bytes:
    if not path.is_file() or path.is_symlink():
        raise ValueError(f"missing or non-regular capture input: {path.name}")
    return path.read_bytes()


def audit_capture(directory: Path) -> dict[str, object]:
    directory = Path(directory)
    declared = json.loads(file_bytes(directory / "capture.json").decode("utf-8"))
    if declared.get("schema") != "vibra.native-reference-capture/v1":
        raise ValueError("unexpected capture schema")
    files = declared.get("files")
    if not isinstance(files, dict) or set(files) != {"native_M.xml", "native_hist_h_callback_stream.txt", "bridge.log"}:
        raise ValueError("unexpected declared capture file set")
    actual_files = {}
    raw_files = {}
    for name in sorted(files):
        data = file_bytes(directory / name)
        actual = {"bytes": len(data), "sha256": digest(data)}
        if actual != files[name]:
            raise ValueError("capture declaration disagrees with actual file: " + name)
        actual_files[name] = actual
        raw_files[name] = data
    raw_m = raw_files["native_M.xml"]
    hist_raw = raw_files["native_hist_h_callback_stream.txt"]
    if list(directory.glob("*.partial")):
        raise ValueError("capture directory retains an unfinished partial file")
    documents = split_documents(hist_raw)
    if len(documents) != 3:
        raise ValueError("fresh reference capture did not contain the observed three HIST_H documents")
    hist_metadata = []
    hist_audit = []
    for index, raw_document in enumerate(documents):
        with tempfile.TemporaryDirectory(prefix="vibra-r48-audit-") as scratch:
            path = Path(scratch) / f"document_{index}.xml"
            path.write_bytes(raw_document)
            report = inspect_histh_file(path)
        root = ET.fromstring(raw_document)
        fps = float(root.findtext("mFPS"))
        if report["version"] != "7.0" or report["mFPS"] != "5.000000":
            raise ValueError("unexpected observed histogram version or FPS text")
        if not report["aligned_equals_unaligned_exact"]:
            raise ValueError("ALIGNED and UNALIGNED histogram counts differ")
        start, end = report["sample_start"], report["sample_end"]
        if start > end:
            raise ValueError("histogram wall-clock start is after its end")
        blocks = []
        for block_index, observed in enumerate(report["blocks"]):
            counts = [float(node.text) for node in root.find("ALIGNED").findall("V") if int(node.get("h")) == block_index]
            stats = histh_weighted_statistics(counts, fps)
            block_element = root.findall("BLOCK")[block_index]
            for field in ("M", "S", "D"):
                if block_element.findtext(field) != format(stats[field], ".6f"):
                    raise ValueError("weighted statistic disagrees with printed text: " + field)
            for field in ("vMax", "vMin", "xMax"):
                printed = float(observed["fields"][field])
                if not printed.is_integer() or int(printed) != stats[field]:
                    raise ValueError("count-derived summary disagrees with printed text: " + field)
            if observed["fields"]["xMaxA"] != observed["fields"]["xMax"]:
                raise ValueError("unexpected xMax/xMaxA difference")
            blocks.append({"id": observed["id"], "name": observed["name"],
                           "fields": observed["fields"], "sum_counts": observed["sum_counts"],
                           "nonzero_bins": observed["nonzero_bins"], "peak_bin_index": observed["peak_bin_index"],
                           "weighted_statistics_matched": ["M", "S", "D", "vMax", "vMin", "xMax"]})
        hist_metadata.append((start, end, report["mFPS"]))
        hist_audit.append({"index": index, "bytes": len(raw_document), "sha256": digest(raw_document),
                           "version": report["version"], "mFPS": report["mFPS"],
                           "sample_start": start, "sample_end": end,
                           "aligned_equals_unaligned_exact": report["aligned_equals_unaligned_exact"],
                           "blocks": blocks})
    if len(set(hist_metadata)) != 1:
        raise ValueError("the three HIST_H documents disagree on wall-clock/fps metadata")
    m_audit = audit_native_m(raw_m, hist_audit, documents)
    log = raw_files["bridge.log"].decode("utf-8")
    if "M_XML retained bytes=" not in log or "HIST_H_bytes=" not in log:
        raise ValueError("bridge log lacks callback accounting")
    return {"schema": SCHEMA, "directory": directory.as_posix(), "files": actual_files,
            "hist_h_document_count": len(documents), "hist_h_blocks": 2 * len(documents),
            "hist_h": hist_audit, "native_m": m_audit,
            "exact_relationships": {"weighted_fields_per_hist_document": 6,
                                    "m_fh_equals_hist_h_aligned_h0": True,
                                    "aligned_equals_unaligned_each_document": True}}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        result = audit_capture(args.capture_dir)
    except (OSError, ValueError, ET.ParseError, KeyError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"OK {SCHEMA}: native_M=1 hist_h_docs={result['hist_h_document_count']} "
          f"weighted_fields={result['exact_relationships']['weighted_fields_per_hist_document'] * result['hist_h_document_count']} "
          "M_FH_matches=3 aligned_equals_unaligned=True")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
