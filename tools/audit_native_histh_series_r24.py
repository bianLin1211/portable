"""Read-only audit of the two series in the observed vendor histH XML.

The 512 V nodes are not 256 bins for each of two camera channels.  ``h=0``
is the N histogram and ``h=1`` is the F histogram; each h has 256 bins.
This tool checks that assignment only against the stored vendor reports.
It does not execute the vendor engine or infer an upstream algorithm.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import xml.etree.ElementTree as ET


SCHEMA = "vibra.native-histh-series-audit/v1"
REPORTS = (
    "sdk-bl1", "sdk-bl2", "sdk-kjw1", "sdk-kjw2",
    "sdk-sxt1", "sdk-sxt2", "sdk-zlx", "skd-zlx2",
)
BLOCKS = ("VI_VAR_HIST_N_B0", "VI_VAR_HIST_F_B0")


def inspect_report(path: Path) -> dict[str, object]:
    raw = path.read_bytes()
    root = ET.fromstring(raw)
    blocks = root.findall("BLOCK")
    if [block.get("name") for block in blocks] != list(BLOCKS):
        raise ValueError(f"{path}: unexpected block names or order")
    aligned = root.findall("ALIGNED")
    unaligned = root.findall("UNALIGNED")
    if len(aligned) != 1 or len(unaligned) != 1:
        raise ValueError(f"{path}: expected one ALIGNED and one UNALIGNED")

    series: list[dict[str, object]] = []
    for h, name in enumerate(BLOCKS):
        values: dict[int, int] = {}
        for node in aligned[0].findall("V"):
            if node.get("h") != str(h):
                continue
            index = int(node.get("n", ""))
            number = float(node.text or "")
            if index in values or number < 0 or not number.is_integer():
                raise ValueError(f"{path}: invalid ALIGNED V for h={h}")
            values[index] = int(number)
        if sorted(values) != list(range(256)):
            raise ValueError(f"{path}: h={h} does not contain bins 0..255")
        counts = [values[index] for index in range(256)]
        peak = max(counts)
        peak_index = counts.index(peak)
        block = blocks[h]
        vmax = float(block.findtext("vMax", ""))
        xmax = int(block.findtext("xMax", ""))
        xmaxa = int(block.findtext("xMaxA", ""))
        if vmax != float(peak) or xmax != peak_index:
            raise ValueError(f"{path}: h={h} does not match its BLOCK peak")
        if xmaxa != peak_index:
            raise ValueError(f"{path}: h={h} does not match xMaxA")
        first_nonzero = next((i for i, count in enumerate(counts) if count), None)
        series.append({
            "h": h,
            "block_name": name,
            "bins": 256,
            "bin0": counts[0],
            "first_nonzero_bin": first_nonzero,
            "peak_bin_index": peak_index,
            "peak_count": peak,
            "nonzero_bins": sum(count > 0 for count in counts),
            "count_sum": sum(counts),
            "matches_block_vMax_xMax_xMaxA": True,
        })

    if series[0]["count_sum"] == series[1]["count_sum"]:
        raise ValueError(f"{path}: expected distinct N and F series")
    return {
        "file": path.name,
        "bytes": len(raw),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "series": series,
        "paired_text_exact": [
            node.text for node in aligned[0].findall("V")
        ] == [
            node.text for node in unaligned[0].findall("V")
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--result-root", type=Path, default=Path("zs/result"))
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    reports = []
    for name in REPORTS:
        paths = sorted((args.result_root / name).glob("*_histH.xml"))
        if len(paths) != 1:
            raise ValueError(f"{name}: expected exactly one histH file")
        reports.append({"directory": name, **inspect_report(paths[0])})
    payload = {
        "schema": SCHEMA,
        "scope": "stored vendor XML only; series assignment is not a producer proof",
        "assignment": {"h=0": "N_B0", "h=1": "F_B0"},
        "reports": reports,
    }
    args.output.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(
        f"OK {SCHEMA}: reports={len(reports)} series_each=256 "
        "h0=N_B0 h1=F_B0 peaks_match_all=True"
    )


if __name__ == "__main__":
    main()
