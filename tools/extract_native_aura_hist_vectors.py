#!/usr/bin/env python3
"""Freeze all exported Aura views and their matching raw statHistW views."""
import json
import pathlib
import sys


def main() -> int:
    if len(sys.argv) != 6:
        print("usage: extract_native_aura_hist_vectors.py out.tsv aura1.json raw1.json aura2.json raw2.json")
        return 2
    output = [
        "# Native GetAura release views -> GetStatHist raw histograms (ids 122..127 in arrival order).",
        "# Aura columns are wl,wr,cl,cr; raw columns are integer counts.",
        "capture\tnProc\tmodeB\tnonzero\tsum\traw[0..255]\trows(wl,wr,cl,cr;...)",
    ]
    for pairs in (2, 4):
        aura_file, raw_file = sys.argv[pairs], sys.argv[pairs + 1]
        aura = json.loads(pathlib.Path(aura_file).read_text(encoding="utf-8"))
        raw_doc = json.loads(pathlib.Path(raw_file).read_text(encoding="utf-8"))
        raw = {h["id"]: h["raw_values"] for h in raw_doc["histograms"]}
        views = aura["views"]
        if len(views) != 6:
            raise ValueError(f"{aura_file}: expected six Aura views")
        for index, view in enumerate(views):
            if (view["nProc"], view["modeB"]) != divmod(index, 2):
                raise ValueError(f"{aura_file}: unexpected view ordering")
            fields = [view[k] for k in ("wl", "wr", "cl", "cr")]
            if len({len(field) for field in fields}) != 1:
                raise ValueError(f"{aura_file}: ragged Aura view")
            rows = ";".join(",".join(str(field[i]) for field in fields)
                             for i in range(len(fields[0])))
            histogram = raw[122 + index]
            if len(histogram) != 256 or any(type(v) is not int or v < 0 for v in histogram):
                raise ValueError(f"{raw_file}: malformed raw histogram")
            name = f"{pathlib.Path(aura_file).stem}/view{index}"
            output.append("\t".join(map(str, [
                name, view["nProc"], view["modeB"], sum(v != 0 for v in histogram),
                sum(histogram), ",".join(map(str, histogram)), rows,
            ])))
    pathlib.Path(sys.argv[1]).write_text("\n".join(output) + "\n", encoding="utf-8", newline="\n")
    print("wrote 12 native Aura -> statHistW vectors")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
