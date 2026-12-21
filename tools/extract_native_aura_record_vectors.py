"""Check raw Aura rows against same-run GetAura arrays and freeze expected lines."""

import argparse
import json
import pathlib
import struct


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("raw_dir", type=pathlib.Path)
    parser.add_argument("public_json", type=pathlib.Path)
    parser.add_argument("output_tsv", type=pathlib.Path)
    args = parser.parse_args()
    public = json.loads(args.public_json.read_text(encoding="utf-8"))
    fields = ("wl", "wr", "cl", "cr")
    lines = [
        "# nproc\tmode\trow\twl\twr\tcl\tcr",
        "# Four values are the same-run native GetAura export; rows outside",
        "# each view's used prefix are explicitly zero in the public wrapper.",
    ]
    for view in public["views"]:
        n, mode, used = view["nProc"], view["modeB"], view["size"]
        raw = (args.raw_dir / f"aura_rows_n{n}_m{mode}.bin").read_bytes()
        if len(raw) != 480 * 104:
            raise ValueError(f"unexpected row-array size for n{n} m{mode}: {len(raw)}")
        for row in range(480):
            r = struct.unpack_from("<26i", raw, row * 104)
            decoded = (r[24], r[25], r[18], r[19])
            expected = tuple(view[key][row] if row < used else 0 for key in fields)
            if decoded != expected:
                raise ValueError(
                    f"native export mismatch n{n} m{mode} row{row}: "
                    f"{decoded} != {expected}"
                )
            lines.append(f"{n}\t{mode}\t{row}\t" + "\t".join(map(str, expected)))
    args.output_tsv.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    print(f"wrote {args.output_tsv}: views=6 rows=2880 raw_public_comparisons=11520")


if __name__ == "__main__":
    main()
