"""Differential check of the portable histH-shaped XML formatter.

The three inputs are untouched native callback documents captured in R41.
This tool only reads their count values and caller-visible metadata, feeds
those inputs to our validator's writer, and compares the resulting bytes with
the original documents. It does not call a vendor DLL or generate counts.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_DIR = ROOT / "analysis" / "native_report_r41" / "native_hist_h_documents"
DEFAULT_VALIDATOR = ROOT / "portable" / "build" / "Release" / "validate_histh_xml_export.exe"
DEFAULT_OUTPUT = ROOT / "analysis" / "native_histh_xml_export_r45_compare.json"
EXPECTED = {
    "callback_00.xml": "b1d8a68f73e63669dacad22be8ee0a598c602ee16a8f541f399e8f1a5cd2ce2a",
    "callback_01.xml": "b4837348fbd54ab35681e24a24fd293c6485bd0e2616a306efced6ff423e009e",
    "callback_02.xml": "917273a4ecf6969a926648200549b08703473f46b063fd333c6a3972e6e534e1",
}


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def token(element: ET.Element) -> str:
    if element.text is None or not element.text.strip():
        raise ValueError(f"missing numeric text in {element.tag}")
    return element.text.strip()


def document_case(path: Path) -> tuple[str, dict]:
    raw = path.read_bytes()
    expected_sha = EXPECTED.get(path.name)
    if expected_sha is not None and sha(raw) != expected_sha:
        raise ValueError(f"pinned native document changed: {path.name}")
    root = ET.fromstring(raw)
    if root.tag != "hist":
        raise ValueError("not a hist document")
    tags = [child.tag for child in root]
    if tags != ["VER", "mFPS", "sDATE", "eDATE", "BLOCK", "BLOCK", "ALIGNED", "UNALIGNED"]:
        raise ValueError(f"unexpected native child sequence: {tags}")
    version, fps, start, end = (token(root.find(tag)) for tag in ("VER", "mFPS", "sDATE", "eDATE"))
    if any(any(ch.isspace() for ch in item) for item in (version, fps, start, end)):
        raise ValueError("batch metadata unexpectedly contains whitespace")
    blocks = root.findall("BLOCK")
    expected_names = [("1", "VI_VAR_HIST_N_B0"), ("2", "VI_VAR_HIST_F_B0")]
    series: list[list[str]] = [[], []]
    block_meta: list[dict] = []
    for index, (block, name) in enumerate(zip(blocks, expected_names)):
        if (block.get("id"), block.get("name")) != name:
            raise ValueError("unexpected native block identity")
        block_tags = [child.tag for child in block]
        if block_tags != ["cFPS", "vMax", "vMin", "xMax", "xMaxA", "M", "S", "D"]:
            raise ValueError(f"unexpected native block fields: {block_tags}")
        x_max_a = int(token(block.find("xMaxA")))
        block_meta.append({
            "id": int(name[0]), "name": name[1],
            "cFPS_text": token(block.find("cFPS")),
            "vMax_text": token(block.find("vMax")), "vMin_text": token(block.find("vMin")),
            "xMax_text": token(block.find("xMax")), "xMaxA_text": token(block.find("xMaxA")),
            "M_text": token(block.find("M")), "S_text": token(block.find("S")),
            "D_text": token(block.find("D")),
        })
    aligned = root.find("ALIGNED")
    unaligned = root.find("UNALIGNED")
    if aligned is None or unaligned is None or len(aligned) != 512 or len(unaligned) != 512:
        raise ValueError("native count sections are not 512 samples each")
    aligned_text: list[str] = []
    for index, (element, other) in enumerate(zip(aligned, unaligned)):
        if element.tag != "V" or other.tag != "V":
            raise ValueError("non-V element in native count section")
        h, n = index % 2, index // 2
        if (element.get("h"), element.get("n")) != (str(h), str(n)):
            raise ValueError("native V ordering differs from interleaved h0/h1")
        if (other.get("h"), other.get("n")) != (str(h), str(n)):
            raise ValueError("UNALIGNED ordering differs from interleaved h0/h1")
        text = token(element)
        if text != token(other):
            raise ValueError("native ALIGNED and UNALIGNED values differ")
        series[h].append(text)
        aligned_text.append(text)
    if any(len(items) != 256 for items in series):
        raise ValueError("native series is not 256 bins")
    header = [version, fps, start, end,
              block_meta[0]["cFPS_text"], str(int(block_meta[0]["xMaxA_text"])),
              block_meta[1]["cFPS_text"], str(int(block_meta[1]["xMaxA_text"]))]
    batch = " ".join(header) + "\n" + " ".join(series[0]) + "\n" + " ".join(series[1]) + "\n"
    detail = {
        "name": path.name, "bytes": len(raw), "sha256": sha(raw),
        "version": version, "mFPS": fps, "sDATE": start, "eDATE": end,
        "blocks": block_meta, "aligned_samples": len(aligned_text),
        "unaligned_samples": len(unaligned), "aligned_matches_unaligned": True,
        "bin_values": [
            {"series": "VI_VAR_HIST_N_B0" if h == 0 else "VI_VAR_HIST_F_B0",
             "numeric_text_count": len(series[h])} for h in (0, 1)
        ],
        "header_tokens": header,
    }
    return batch, detail


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input-dir", type=Path, default=DEFAULT_DIR)
    parser.add_argument("--validator", type=Path, default=DEFAULT_VALIDATOR)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    validator = args.validator.read_bytes()
    names = sorted(EXPECTED)
    cases: list[str] = []
    details: list[dict] = []
    expected_parts: list[bytes] = []
    for name in names:
        batch, detail = document_case(args.input_dir / name)
        cases.append(batch)
        details.append(detail)
        expected_parts.append((args.input_dir / name).read_bytes())
    completed = subprocess.run([str(args.validator), "--stdin-tsv"],
                               input="".join(cases).encode("ascii"),
                               capture_output=True, check=False)
    if completed.returncode != 0:
        print(completed.stderr.decode("utf-8", "replace"), file=sys.stderr)
        raise SystemExit(f"validator failed with exit code {completed.returncode}")
    if b"documents=3" not in completed.stderr:
        raise SystemExit(f"unexpected validator stderr: {completed.stderr!r}")
    actual_parts: list[bytes] = []
    boundary = b'<?xml version="1.0" encoding="utf-8"?>\r\n'
    offset = 0
    while offset < len(completed.stdout):
        if not completed.stdout.startswith(boundary, offset):
            raise SystemExit(f"output at byte {offset} is not the expected document boundary")
        next_offset = completed.stdout.find(boundary, offset + len(boundary))
        if next_offset < 0:
            next_offset = len(completed.stdout)
        actual_parts.append(completed.stdout[offset:next_offset])
        offset = next_offset
    if len(actual_parts) != len(expected_parts):
        raise SystemExit(f"expected {len(expected_parts)} emitted documents, got {len(actual_parts)}")
    for detail, expected, actual in zip(details, expected_parts, actual_parts):
        detail["emitted_bytes"] = len(actual)
        detail["emitted_sha256"] = sha(actual)
        detail["byte_exact"] = actual == expected
        detail["first_mismatch_offset"] = None if actual == expected else next(
            (i for i, (a, b) in enumerate(zip(actual, expected)) if a != b), min(len(actual), len(expected))
        )
    equal = all(item["byte_exact"] for item in details)
    report = {
        "schema": "vibra.histh-xml-export-compare/v1",
        "purpose": "Read-only differential of the portable XML formatter against captured native callback documents; inputs are supplied to our writer, not returned by a vendor DLL during this comparison.",
        "validator": {"path": "portable/build/Release/validate_histh_xml_export.exe", "bytes": len(validator), "sha256": sha(validator)},
        "documents": details,
        "summary": {"documents": len(details), "native_callback_bytes": sum(len(x) for x in expected_parts),
                    "emitted_bytes": len(completed.stdout), "byte_exact_documents": sum(item["byte_exact"] for item in details),
                    "byte_exact": equal, "stdout_matches_concatenated_native": completed.stdout == b"".join(expected_parts)},
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(("OK " if equal and report["summary"]["stdout_matches_concatenated_native"] else "FAIL ") +
          f"vibra.histh-xml-export-compare/v1 documents={len(details)} "
          f"native_callback_bytes={sum(len(x) for x in expected_parts)} emitted_bytes={len(completed.stdout)} "
          f"byte_exact={str(equal).lower()} validator_sha256={sha(validator)}")
    return 0 if equal and report["summary"]["stdout_matches_concatenated_native"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
