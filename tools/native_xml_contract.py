"""Read-only shape validator for the first observed native XML contract.

This checks structure, never computes or fabricates detector measurements.
It has no dependency on the portable detector or the vendor DLL.
"""
from __future__ import annotations

import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ITEM_FIELDS = ("title", "M", "S", "Vi", "BMin", "CMin", "BMax", "CMax", "id")
BLOCK_FIELDS = ("cFPS", "vMax", "vMin", "xMax", "xMaxA", "M", "S", "D")
DECIMAL = re.compile(r"^[+-]?\d+(?:\.\d+)?$")


def _number(element: ET.Element) -> str:
    text = element.text or ""
    if not DECIMAL.fullmatch(text) or not set(text) <= set("0123456789.+-"):
        raise ValueError(f"not a fixed-point decimal: {element.tag}")
    return text


def inspect_m(root: ET.Element) -> dict:
    if root.tag != "stat":
        raise ValueError("M contract expects a stat root")
    result = {}
    for group in ("M", "M1", "M2"):
        nodes = root.findall(group)
        if len(nodes) != 1:
            raise ValueError(f"expected one {group} group")
        items = list(nodes[0])
        if len(items) != 50 or any(tuple(x.tag for x in item) != ITEM_FIELDS for item in items):
            raise ValueError(f"{group} does not have the observed item shape")
        ids, nonzero = [], 0
        for item in items:
            ident = (item.findtext("id") or "").strip()
            if not ident:
                raise ValueError(f"{group} has an empty identifier")
            ids.append(ident)
            for name in ITEM_FIELDS[1:-1]:
                if _number(item.find(name)) != "0.0000000000000000":
                    nonzero += 1
        result[group] = {"items": len(items), "unique_ids": len(set(ids)), "nonzero_fields": nonzero}
    return result


def inspect_hist(root: ET.Element) -> dict:
    if root.tag != "hist":
        raise ValueError("histH contract expects a hist root")
    for name in ("VER", "mFPS", "sDATE", "eDATE"):
        if len(root.findall(name)) != 1 or not (root.findtext(name) or "").strip():
            raise ValueError(f"missing native header {name}")
    blocks = root.findall("BLOCK")
    expected = [("1", "VI_VAR_HIST_N_B0"), ("2", "VI_VAR_HIST_F_B0")]
    if len(blocks) != 2:
        raise ValueError("expected two native histogram blocks")
    out = {"headers": {"VER": root.findtext("VER"), "mFPS": root.findtext("mFPS"),
                       "sDATE": root.findtext("sDATE"), "eDATE": root.findtext("eDATE")}, "blocks": []}
    for block, (bid, name) in zip(blocks, expected):
        if block.attrib != {"id": bid, "name": name} or tuple(x.tag for x in block) != BLOCK_FIELDS:
            raise ValueError("native histogram block differs from observed shape")
        for field in BLOCK_FIELDS:
            _number(block.find(field))
        out["blocks"].append({"id": bid, "name": name})
    for kind in ("ALIGNED", "UNALIGNED"):
        nodes = root.findall(kind)
        if len(nodes) != 1:
            raise ValueError(f"expected one {kind} histogram")
        entries = list(nodes[0])
        if len(entries) != 512:
            raise ValueError(f"{kind} must retain all 512 bins")
        nonzero = 0
        for index, entry in enumerate(entries):
            expected_h, expected_n = index % 2, index // 2
            if (entry.tag != "V" or entry.attrib.get("h") != str(expected_h)
                    or entry.attrib.get("n") != str(expected_n)):
                raise ValueError(f"unexpected {kind} bin key {entry.attrib}")
            _number(entry)
            if "".join((entry.text or "").split()) != "0.000000":
                nonzero += 1
        out[kind] = {"values": len(entries), "series": 2, "bins_per_series": 256,
                     "nonzero_text_values": nonzero}
    return out


def main(argv: list[str]) -> int:
    if len(argv) != 3:
        print("usage: native_xml_contract.py _M.xml _histH.xml", file=sys.stderr)
        return 64
    try:
        import json
        result = {"M": inspect_m(ET.parse(Path(argv[1])).getroot()),
                  "histH": inspect_hist(ET.parse(Path(argv[2])).getroot())}
        print(json.dumps(result, ensure_ascii=False, sort_keys=True))
        return 0
    except (OSError, ET.ParseError, ValueError) as exc:
        print(f"native XML contract error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
