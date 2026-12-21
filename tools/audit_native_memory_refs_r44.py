#!/usr/bin/env python3
"""Read-only pointer-relationship audit over the frozen Round 43 snapshots.

This is diagnostic evidence about aliases in one process snapshot. Coherent
pointer triples do not identify a top-level object, prove the memory remained
live after capture, or implement a portable measurement/report producer.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parents[1]
EVIDENCE = ROOT / "analysis" / "native_report_r43"
sys.path.insert(0, str(TOOLS))
import audit_native_memory_r43 as base  # noqa: E402

R43_AUDIT_SHA256 = "e33be143f2ffbf61c60616b14d052da606e5b5a2b74789b324c9fc47a8532ba2"
R43_TOOL_SHA256 = "f18f9c82130748f14e5df9843b42ae8f9bd11514d3dbb795de08a6ea6cb8c40b"
ROW_BYTES = 256 * 4


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def inspect_references() -> dict:
    r43_audit = ROOT / "analysis" / "native_memory_r43_audit.json"
    r43_tool = TOOLS / "audit_native_memory_r43.py"
    if digest(r43_audit.read_bytes()) != R43_AUDIT_SHA256:
        raise ValueError("Round 43 audit output changed")
    if digest(r43_tool.read_bytes()) != R43_TOOL_SHA256:
        raise ValueError("Round 43 audit tool changed")
    audit = base.inspect()  # Re-hashes every raw evidence file and rechecks rows.
    exact = [hit for hit in audit["hits"] if hit.get("full_float32_row_exact")]
    targets = {int(hit["address"], 16) - 20: hit for hit in exact}
    if len(targets) != 14:
        raise ValueError("expected fourteen exact row addresses")

    snapshots = {int(k, 16): (EVIDENCE / v["file"]).read_bytes() for k, v in audit["dumps"].items()}
    rows = []
    references = []
    for region_base in sorted(snapshots):
        data = snapshots[region_base]
        for holder_offset in range(0, len(data) - 23, 8):
            begin, end, cap = struct.unpack_from("<QQQ", data, holder_offset)
            if begin not in targets:
                continue
            holder_address = region_base + holder_offset
            target_region = max(b for b in snapshots if b <= begin)
            if not (target_region == region_base and begin < region_base + len(data)):
                target_data = snapshots[target_region]
            else:
                target_data = data
            target_end_bound = target_region + len(target_data)
            if not (begin <= begin + ROW_BYTES <= target_end_bound):
                raise ValueError("target row not wholly in a frozen snapshot")
            if end == begin + ROW_BYTES and cap == end:
                layout = "begin_end_capacity_triple"
            elif end == 0x100:
                layout = "pointer_followed_by_0x100"
            else:
                raise ValueError(f"unrecognized descriptor layout at {hex(holder_address)}")
            hit = targets[begin]
            references.append({
                "holder_address": hex(holder_address),
                "holder_region_base": hex(region_base),
                "holder_region_offset": hex(holder_offset),
                "target_address": hex(begin),
                "target_region_base": hex(target_region),
                "target_region_offset": hex(begin - target_region),
                "target_byte_length": ROW_BYTES,
                "matched_rows": hit["matches"],
                "following_qwords": [hex(v) for v in (end, cap)],
                "layout": layout,
            })

    if len({ref["holder_address"] for ref in references}) != len(references):
        raise ValueError("duplicate holder address")
    for target in sorted(targets):
        hit = targets[target]
        rows.append({
            "target_address": hex(target),
            "target_region_base": hit["region_base"],
            "target_region_offset": hex(int(hit["region_offset"], 16)),
            "matched_rows": hit["matches"],
        })
    triples = [ref for ref in references if ref["layout"] == "begin_end_capacity_triple"]
    counts = [ref for ref in references if ref["layout"] == "pointer_followed_by_0x100"]
    referenced = {int(ref["target_address"], 16) for ref in references}
    triple_targets = {int(ref["target_address"], 16) for ref in triples}
    if len(references) != 16 or len(triples) != 14 or len(counts) != 2:
        raise ValueError("reference classification differs from frozen observation")
    if referenced != set(targets) or len(triple_targets) != 12:
        raise ValueError("unexpected target coverage")
    if any(ref["matched_rows"] != [{"document": 0, "histogram": 0}] and
           ref["matched_rows"] != [{"document": 0, "histogram": 1}] for ref in references):
        raise ValueError("references must match only the two frozen native rows")

    def by_region(items: list[dict], key: str) -> dict:
        result = {}
        for item in items:
            region = item[key]
            result[region] = result.get(region, 0) + 1
        return dict(sorted(result.items()))

    return {
        "schema": "vibra.native-memory-row-references-r44/v1",
        "scope": "offline pointer-alias audit of the frozen Round 43 Windows callback snapshot only",
        "source": {"audit_json_sha256": R43_AUDIT_SHA256, "audit_tool_sha256": R43_TOOL_SHA256,
                   "evidence_files_verified": len(audit["files"])},
        "exact_rows": rows,
        "references": references,
        "summary": {
            "exact_row_addresses": len(targets),
            "pointer_fields": len(references),
            "referenced_exact_row_addresses": len(referenced),
            "begin_end_capacity_triples": len(triples),
            "triples_with_span_1024_and_cap_equals_end": len(triples),
            "pointer_followed_by_0x100": len(counts),
            "triples_by_holder_region": by_region(triples, "holder_region_base"),
            "pointer_fields_by_holder_region": by_region(references, "holder_region_base"),
            "triples_by_target_region": by_region(triples, "target_region_base"),
            "triple_descriptors_cover_distinct_rows": len(triple_targets),
        },
        "limits": [
            "pointer values are aliases in one snapshot; reading them does not prove an allocation stayed live or was read after capture",
            "begin/end/cap coherence strongly describes a float range of 256 elements; it is not a C++ type/RTTI identification",
            "two raw pointers are followed by 0x100 and do not form the coherent triple; no interpretation beyond the observed words is asserted",
            "a holder address is not a top-level reportState address; object boundary, callback ownership, ordering, and mutation history remain unproved",
            "no upstream formula, persistence choice, portable producer, or production XML acceptance is established",
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = inspect_references()
    text = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8")
    s = report["summary"]
    print(f"OK {report['schema']}: exact_rows={s['exact_row_addresses']} pointer_fields={s['pointer_fields']} "
          f"referenced_rows={s['referenced_exact_row_addresses']} triples={s['begin_end_capacity_triples']} "
          f"count_pointers={s['pointer_followed_by_0x100']} triple_distinct_rows={s['triple_descriptors_cover_distinct_rows']}")


if __name__ == "__main__":
    main()
