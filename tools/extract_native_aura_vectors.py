#!/usr/bin/env python3
"""Freeze exported native aura rows and their scalar oracle results as TSV."""
import json
import pathlib
import sys


def main() -> int:
    if len(sys.argv) != 4:
        print("usage: extract_native_aura_vectors.py baseline_aura.json baseline_fftraw.json out.tsv")
        return 2
    aura = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf-8"))
    raw = json.loads(pathlib.Path(sys.argv[2]).read_text(encoding="utf-8"))
    native = aura["native"]
    p16 = raw["results"][224]["f1"]
    p17 = native["p17"]
    p18 = native["p18"]
    if abs((p16 + p17) * 0.5 - p18) > 1e-6:
        raise ValueError("native P18 is not the average of captured P16 and P17")
    output = [f"# native_comfort p16={p16:.9g} p17={p17:.9g} p18={p18:.9g}"]
    output.append("# nProc\tmodeB\texpected_stress\texpected_coms\twl,wr,cl,cr;...")
    for view in aura["views"]:
        nproc = view["nProc"]
        mode = view["modeB"]
        fields = [view[k] for k in ("wl", "wr", "cl", "cr")]
        if len({len(field) for field in fields}) != 1:
            raise ValueError("ragged aura view")
        rows = ";".join(",".join(str(field[i]) for field in fields) for i in range(len(fields[0])))
        expected_stress = ""
        expected_coms = ""
        if nproc == 0:
            expected_stress = f"{native['p6a' if mode == 0 else 'p6f']:.9g}"
            if mode == 0:
                expected_coms = f"{native['p17']:.9g}"
        output.append(f"{nproc}\t{mode}\t{expected_stress}\t{expected_coms}\t{rows}")
    pathlib.Path(sys.argv[3]).write_text("\n".join(output) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {len(aura['views'])} native aura views")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
