#!/usr/bin/env python3
"""Read-only structural audit of eight frozen original SDK _histH.xml reports.

This records the exact container and numeric text shape needed by a future
producer. It does not derive vendor Aura counts or implement either histogram.
"""
import argparse
import json
import math
from pathlib import Path
import xml.etree.ElementTree as ET


SCHEMA = "vibra.native-histh-contract-audit/v1"
BLOCK_NAMES = ["VI_VAR_HIST_N_B0", "VI_VAR_HIST_F_B0"]
BLOCK_FIELDS = ["cFPS", "vMax", "vMin", "xMax", "xMaxA", "M", "S", "D"]


def decimal_number(text, field):
    if text is None or text.strip() != text or not text:
        raise ValueError(field + ": missing or padded number")
    value = float(text)
    if not math.isfinite(value):
        raise ValueError(field + ": not finite")
    return value, value.as_integer_ratio()


def inspect(path):
    root = ET.parse(path).getroot()
    if root.tag != "hist":
        raise ValueError("root is not hist")
    if [x.tag for x in root] != ["VER", "mFPS", "sDATE", "eDATE", "BLOCK", "BLOCK", "ALIGNED", "UNALIGNED"]:
        raise ValueError("unexpected root children")
    fps, fps_ratio = decimal_number(root.findtext("mFPS"), "mFPS")
    if fps <= 0:
        raise ValueError("mFPS must be positive")
    for name in ("sDATE", "eDATE"):
        stamp = root.findtext(name)
        if len(stamp) != 14 or not stamp.isdigit():
            raise ValueError(name + " is not a fourteen-digit timestamp")
    blocks = []
    for index, element in enumerate(root.findall("BLOCK"), 1):
        expected_id = str(index)
        if element.attrib != {"id": expected_id, "name": BLOCK_NAMES[index - 1]}:
            raise ValueError("unexpected BLOCK identity")
        if [x.tag for x in element] != BLOCK_FIELDS:
            raise ValueError("unexpected BLOCK field order")
        fields = {}
        rationals = {}
        for name in BLOCK_FIELDS:
            value, ratio = decimal_number(element.findtext(name), "BLOCK/" + name)
            fields[name] = value
            rationals[name] = ratio
        if fields["cFPS"] != fps:
            raise ValueError("BLOCK cFPS differs from mFPS")
        if not (0 <= fields["vMin"] <= fields["vMax"]):
            raise ValueError("invalid vMin/vMax ordering")
        if not (0 <= fields["xMax"] < 256 and fields["xMaxA"] < 256):
            raise ValueError("xMax outside byte domain")
        blocks.append({"id": index, "name": BLOCK_NAMES[index - 1], "fields": fields,
                       "fields_exact_rational": rationals})
    alignments = []
    for name in ("ALIGNED", "UNALIGNED"):
        element = root.find(name)
        nodes = element.findall("V")
        if len(nodes) != 512 or len(element) != 512:
            raise ValueError(name + " must contain exactly 512 V elements")
        pairs = []
        hists = [[None] * 256 for _ in range(2)]
        for node in nodes:
            if list(node.attrib) != ["h", "n"] or len(node):
                raise ValueError(name + ": unexpected V shape")
            h, n = int(node.attrib["h"]), int(node.attrib["n"])
            if h not in (0, 1) or not 0 <= n < 256 or hists[h][n] is not None:
                raise ValueError(name + ": invalid or duplicate h/n")
            value, ratio = decimal_number(node.text, name + "/V")
            if value < 0:
                raise ValueError(name + ": negative histogram value")
            hists[h][n] = value
            pairs.append([h, n, node.text])
        if any(x is None for hist in hists for x in hist):
            raise ValueError(name + ": incomplete h/n grid")
        for h in range(2):
            block = blocks[h]
            if max(hists[h]) != block["fields"]["vMax"] or min(hists[h]) != block["fields"]["vMin"]:
                raise ValueError(name + ": vMin/vMax disagree with raw bins")
            if any(x != int(x) for x in hists[h]):
                raise ValueError(name + ": non-integral count")
            if name == "ALIGNED":
                peak_index = max(range(256), key=lambda i: hists[h][i])
                if block["fields"]["xMax"] != peak_index or block["fields"]["xMaxA"] != peak_index:
                    raise ValueError(name + ": xMax/xMaxA differ from peak bin")
                block["sum_counts"] = sum(hists[h])
                block["nonzero_bins"] = sum(x != 0 for x in hists[h])
                block["peak_bin_index"] = peak_index
        alignments.append({"name": name, "nodes": pairs})
    if alignments[0]["nodes"] != alignments[1]["nodes"]:
        raise ValueError("ALIGNED/UNALIGNED differ in observed report")
    return {"source": path.as_posix(), "byte_count": path.stat().st_size,
            "version": root.findtext("VER"), "mFPS": root.findtext("mFPS"),
            "mFPS_exact_rational": fps_ratio, "sample_start": root.findtext("sDATE"),
            "sample_end": root.findtext("eDATE"), "blocks": blocks,
            "aligned_equals_unaligned_exact": True,
            "aligned_ordered_pairs": alignments[0]["nodes"]}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--result-root", type=Path, default=Path("zs/result"))
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    folders = sorted(p for p in args.result_root.iterdir()
                     if p.is_dir() and p.name.startswith(("sdk-", "skd-")))
    if len(folders) != 8:
        raise SystemExit("expected eight frozen native sample folders")
    reports = []
    for folder in folders:
        files = list(folder.glob("*_histH.xml"))
        if len(files) != 1:
            raise SystemExit("expected one histH file in " + folder.name)
        reports.append({"name": folder.name, **inspect(files[0])})
    result = {
        "schema": SCHEMA, "read_only_inputs": True, "reports": reports,
        "observed_minimum": {
            "root": "hist", "version_text": "7.0",
            "root_fields": ["VER", "mFPS", "sDATE", "eDATE"],
            "block_count": 2,
            "block_names_and_ids": [[1, BLOCK_NAMES[0]], [2, BLOCK_NAMES[1]]],
            "block_fields": BLOCK_FIELDS,
            "aligned": "512 V nodes, two h values times 256 n indices, decimal counts",
            "unaligned": "identical text and ordering to ALIGNED in all eight inputs",
        },
        "limits": [
            "This is a reader contract inferred only from eight frozen SDK reports, not a full SDK schema.",
            "VER is recorded, not asserted universal; only SDK 7.0 samples were inspected.",
            "xMax/xMaxA and M/S/D meanings are not inferred from the counts; no formula is filled in.",
            "ALIGNED equality is an observation on these samples, not a reason for a producer to fabricate UNALIGNED.",
            "No output histogram is produced, and no portable M.partial.xml/histH.partial.xml is native-compatible.",
            "The histogram origin, accumulation window, bin transform and interlocks require recovered engine evidence.",
        ],
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("OK " + SCHEMA + ": reports=8 blocks=16 nodes_per_report=1024 paired_text_exact=True")


if __name__ == "__main__":
    main()
