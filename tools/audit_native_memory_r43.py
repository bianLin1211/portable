#!/usr/bin/env python3
"""Read-only audit of the isolated Round 43 native callback memory snapshots.

Diagnostic evidence only. Finding float32 rows in a committed heap snapshot
does not establish which object owns them (or whether an intact freed block
merely retained them), recover the upstream generator, or validate a portable
report/XML producer.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EVIDENCE = ROOT / "analysis" / "native_report_r43"
PINS = {
    "memory_scan.txt": (3316, "1e0df8cb734a8b0be7de0937f115134aeae411650e7970e7077442d239d12777"),
    "native_hist_h_callback_stream.txt": (102859, "ac2ec79b541167fd429438bb4493e1a4d1ba437d1cc1927f74000b181f2d0c41"),
    "native_M.xml": (715104, "44a4c68e8e74c2467b28e12ab88ea2b8ff590b7ea6846c70999b7c534c087513"),
    "native_probe.cpp": (12631, "1bb8dba735f9f37a59e240fcc2b1a69e16324e1673aeefd919ea8055c9683ee6"),
    "native_probe_run.log": (355968, "a116dfd457723d172a25ea9125bb209baf56facf52610767e2397761d0bfba75"),
    "region_18509908000.bin": (3436544, "b3bc45592ccf00b7173aa50338df68b7c93c63475798d3a0a505cb681df46648"),
    "region_18514bc2000.bin": (1576960, "b4a384bac2d043c783f104cda2f82ebd93c6bb85ceaa868c9cbdd242a653032f"),
    "region_18514d86000.bin": (491520, "c920b45bf56c0d19e97b9284d0a1ed47c24c6fee091ac9dcd4b78a178c5bd089"),
    "region_18514e08000.bin": (274432, "5dcf5414f82e9d85e15a41e3ad0252334fee995d3df2abb9a12a04d423b88671"),
    "region_18514f24000.bin": (1404928, "a5d6704ab9dcf459e65099887c173b18b0feb27430d9792b5bf0ff6a1f9cdd0b"),
}


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def inspect() -> dict:
    files = {}
    for name, (size, sha) in PINS.items():
        data = (EVIDENCE / name).read_bytes()
        if len(data) != size or digest(data) != sha:
            raise ValueError(f"pinned evidence changed: {name}")
        files[name] = {"bytes": size, "sha256": sha}

    raw = (EVIDENCE / "native_hist_h_callback_stream.txt").read_bytes()
    pieces = raw.split(b"<?xml ")[1:]
    if len(pieces) != 3 or raw.count(b"<?xml ") != 3:
        raise ValueError("HIST_H callback must contain exactly three complete documents")
    documents = []
    rows = {}
    for di, piece in enumerate(pieces):
        doc = ET.fromstring(b"<?xml " + piece)
        aligned, unaligned = doc.find("ALIGNED"), doc.find("UNALIGNED")
        blocks = doc.findall("BLOCK")
        if doc.tag != "hist" or aligned is None or unaligned is None or len(blocks) != 2:
            raise ValueError(f"unexpected HIST_H document structure {di}")
        if len(aligned) != 512 or len(unaligned) != 512:
            raise ValueError(f"expected 2 by 256 count nodes in document {di}")
        ax = [(int(v.get("h")), int(float(v.text))) for v in aligned]
        ux = [(int(v.get("h")), int(float(v.text))) for v in unaligned]
        if ax != ux:
            raise ValueError(f"ALIGNED/UNALIGNED differ in document {di}")
        per_block = {}
        for k, block in enumerate(blocks):
            values = [value for h, value in ax if h == k]
            if len(values) != 256:
                raise ValueError(f"bad count row length {di}/{k}")
            per_block[k] = values
            rows[(di, k)] = values
        documents.append({"index": di, "sha256": digest(b"<?xml " + piece), "blocks": [
            {"name": b.get("name"), "sum": sum(per_block[k]), "max": max(per_block[k])}
            for k, b in enumerate(blocks)
        ]})

    scan = (EVIDENCE / "memory_scan.txt").read_bytes().decode("ascii")
    lines = scan.splitlines()
    if not lines or lines[0] != "SCAN_START" or not lines[-1].startswith("SCAN_END"):
        raise ValueError("incomplete memory scan trace")
    m = re.fullmatch(r"SCAN_END regions=(\d+) readable_scanned=(\d+) last_error=(\d+)", lines[-1])
    if not m:
        raise ValueError("bad scan footer")
    scan_footer = {"regions": int(m[1]), "readable_scanned": int(m[2]), "last_error": int(m[3])}
    dumps = {}
    for line in lines:
        m = re.fullmatch(r"REGION_DUMP base=0x([0-9a-f]+) size=0x([0-9a-f]+) file=(\S+)", line)
        if m:
            base, size, name = int(m[1], 16), int(m[2], 16), m[3]
            if name not in PINS or not name.startswith("region_"):
                raise ValueError("scan dumped an unpinned region")
            dumps[base] = {"size": size, "file": name}
    if len(dumps) != 5:
        raise ValueError("expected five matched-region snapshots")
    for base, entry in dumps.items():
        data = (EVIDENCE / entry["file"]).read_bytes()
        if len(data) != entry["size"]:
            raise ValueError("snapshot length differs from recorded region extent")

    hits = []
    for line in lines:
        m = re.fullmatch(r"HIT pattern=(\d) kind=(uint32|float32) address=0x([0-9a-f]+) region_base=0x([0-9a-f]+) region_size=0x([0-9a-f]+) protect=0x([0-9a-f]+) type=0x([0-9a-f]+)", line)
        if not m:
            continue
        pattern, kind, address, base, region_size, protect, memtype = (
            int(m[1]), m[2], int(m[3], 16), int(m[4], 16), int(m[5], 16), int(m[6], 16), int(m[7], 16)
        )
        if base not in dumps or dumps[base]["size"] != region_size or protect != 4 or memtype != 0x20000:
            raise ValueError("hit does not match a private read/write dumped region")
        data = (EVIDENCE / dumps[base]["file"]).read_bytes()
        offset = address - base
        start = offset - 20  # The 16 matched values begin at histogram bin 5.
        if start < 0 or start + 1024 > len(data):
            raise ValueError("hit outside snapshot")
        item = {"pattern": pattern, "kind": kind, "address": hex(address), "region_base": hex(base),
                "region_offset": hex(start), "protect": hex(protect), "type": hex(memtype)}
        if kind == "float32":
            values = list(struct.unpack_from("<256f", data, start))
            exact = []
            for (di, k), expected in sorted(rows.items()):
                if values == [float(x) for x in expected]:
                    exact.append({"document": di, "histogram": k})
            item["full_float32_row_exact"] = bool(exact)
            item["matches"] = exact
            if not exact:
                item["matched_values_best_row"] = max(sum(a == float(b) for a, b in zip(values, want)) for want in rows.values())
                item["first_four_candidates"] = [round(x, 6) if abs(x) < 1e20 else str(x) for x in values[:4]]
        else:
            expected = rows[(0, pattern)][5:21]
            observed = list(struct.unpack_from("<16I", data, offset))
            after = list(struct.unpack_from("<4I", data, offset + 64))
            item["matched_uint32_words_at_detected_span"] = observed == expected
            item["span_words_verified"] = 16
            item["following_words"] = after
            candidate = list(struct.unpack_from("<256I", data, start))
            item["full_uint32_row_exact"] = any(candidate == want for want in rows.values())
        hits.append(item)

    floats = [h for h in hits if h["kind"] == "float32"]
    exact = [h for h in floats if h["full_float32_row_exact"]]
    uint = [h for h in hits if h["kind"] == "uint32"]
    if len(hits) != 24 or len(floats) != 18 or len(exact) != 14 or len(uint) != 6:
        raise ValueError("hit classification differs from frozen observation")
    if any(h["full_uint32_row_exact"] or not h["matched_uint32_words_at_detected_span"] for h in uint):
        raise ValueError("unexpected uint32 classification")
    exact_types = sorted({(m["document"], m["histogram"]) for h in exact for m in h["matches"]})
    if exact_types != [(0, 0), (0, 1)] or any(len(h["matches"]) != 1 for h in exact):
        raise ValueError("unexpected exact float32 row identities")
    if len({h["region_base"] for h in exact}) != 2:
        raise ValueError("unexpected exact-row regions")

    log = (EVIDENCE / "native_probe_run.log").read_bytes().decode("utf-8")
    callbacks = {}
    for m in re.finditer(r"WriteFile entered tag=(\S+) nCount=(\d+) lock=(\d+)", log):
        tag = m[1]
        entry = callbacks.setdefault(tag, {"calls": 0, "bytes": 0, "all_lock_true": True})
        entry["calls"] += 1
        entry["bytes"] += int(m[2])
        entry["all_lock_true"] = entry["all_lock_true"] and m[3] == "1"
    if callbacks.get("HIST_H", {}).get("bytes") != len(raw):
        raise ValueError("HIST_H callback byte total differs from assembled stream")
    native_m = (EVIDENCE / "native_M.xml").read_bytes()
    if callbacks.get("M_XML", {}).get("bytes") != len(native_m) or callbacks["M_XML"]["calls"] != 1:
        raise ValueError("native M_XML callback total differs")
    if not log.count("action pulse returned") == 1:
        raise ValueError("missing completed action pulse")
    return {
        "schema": "vibra.native-memory-hist-r43/v1",
        "scope": "diagnostic callback snapshot only; portable production output not claimed",
        "files": files,
        "hist_h": {"documents": documents, "aligned_equals_unaligned": True},
        "scan": scan_footer,
        "dumps": {hex(k): v for k, v in dumps.items()},
        "hits": hits,
        "summary": {"hits": len(hits), "float32_hits": len(floats), "exact_full_float32_rows": len(exact),
                    "nonmatching_float32_hits": len(floats) - len(exact), "uint32_hits": len(uint),
                    "exact_full_uint32_rows": 0, "exact_row_regions": sorted({h["region_base"] for h in exact}),
                    "exact_document_histogram_pairs": exact_types},
        "callbacks": callbacks,
        "limits": [
            "private committed snapshot; a matching intact row is not proof of live ownership or eventual persistence",
            "only document 0 N_B0/F_B0 float32 rows matched exactly; documents 1 and 2 were not found as complete rows in this scan",
            "six uint32 hits preserve a 16-word beginning and then allocator fill; they are not complete arrays",
            "no object/owner identification, reportState location, upstream generator, integration, or portable XML acceptance is claimed",
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = inspect()
    text = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8")
    s, c = report["summary"], report["callbacks"]
    print(f"OK {report['schema']}: hits={s['hits']} float_hits={s['float32_hits']} exact_full_rows={s['exact_full_float32_rows']} "
          f"uint_hits={s['uint32_hits']} exact_row_regions={len(s['exact_row_regions'])} callback_bytes_exact=True "
          f"HIST_H_calls={c['HIST_H']['calls']} M_XML_calls={c['M_XML']['calls']}")


if __name__ == "__main__":
    main()
