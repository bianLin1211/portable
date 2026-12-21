"""Read-only audit of histH summary arithmetic against eight vendor reports.

Optionally invokes the built portable C++ validator in --stdin-tsv mode.
Neither the vendor reports nor the vendor DLLs are modified or executed.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path

from histh_weighted_statistics import histh_weighted_statistics


SCHEMA = "vibra.histh-statistics-audit/v1"
DLL_SHA256 = "b764f4b306e464fd84ba70827453458473236ab0ce96c3ecf4192c2a6753d55a"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--results-root", type=Path, default=Path("zs/result"))
    parser.add_argument("--validator", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    reports = sorted(
        path for path in args.results_root.glob("*/*_histH.xml")
        if path.parent.name.startswith(("sdk-", "skd-"))
    )
    if len(reports) != 8:
        raise SystemExit(f"expected eight SDK reports, found {len(reports)}")

    rows = []
    batch = []
    observations = []
    for path in reports:
        raw = path.read_bytes()
        root = ET.fromstring(raw)
        fps_text = root.findtext("mFPS")
        fps = float(fps_text)
        blocks = root.findall("BLOCK")
        if len(blocks) != 2:
            raise ValueError(f"expected two blocks: {path}")
        aligned = root.find("ALIGNED").findall("V")
        for block in blocks:
            series = int(block.get("id")) - 1
            values = [0.0] * 256
            seen = 0
            for node in aligned:
                if int(node.get("h")) != series:
                    continue
                index = int(node.get("n"))
                count = float(node.text)
                if not count.is_integer() or count < 0 or values[index] != 0.0:
                    raise ValueError(f"unexpected count/bin in {path} {block.get('name')}")
                values[index] = count
                seen += 1
            if seen != 256:
                raise ValueError(f"expected 256 bins in {path} {block.get('name')}")
            summary = histh_weighted_statistics(values, fps)
            native = {key: block.findtext(key) for key in ("M", "D", "S", "vMin", "vMax", "xMax")}
            reconstructed = {
                "M": f"{summary['M']:.6f}", "D": f"{summary['D']:.6f}",
                "S": f"{summary['S']:.6f}", "vMin": f"{summary['vMin']:.6f}",
                "vMax": f"{summary['vMax']:.6f}", "xMax": str(summary["xMax"]),
                "total_count": summary["count_sum"],
            }
            matches = {key: native[key] == reconstructed[key]
                       for key in ("M", "D", "S", "vMin", "vMax", "xMax")}
            if not all(matches.values()):
                raise ValueError(f"native mismatch {path} {block.get('name')}: {native} {reconstructed}")
            rows.append({
                "directory": path.parent.name,
                "native_file": path.name,
                "file_sha256": hashlib.sha256(raw).hexdigest(),
                "block": block.get("name"),
                "series": series,
                "native_printed": native,
                "python_binary32": reconstructed,
                "printed_matches": matches,
            })
            batch.append(fps_text + " " + " ".join(f"{int(count)}" for count in values))
            observations.append(f"{reconstructed['M']} {reconstructed['D']} {reconstructed['S']} "
                                f"{summary['xMax']} {reconstructed['vMin']} {reconstructed['vMax']} "
                                f"{summary['count_sum']:.6f}")

    cpp = {"executed": False}
    if args.validator is not None:
        process = subprocess.run(
            [str(args.validator), "--stdin-tsv"], input="\n".join(batch) + "\n",
            capture_output=True, text=True, check=True,
        )
        lines = process.stdout.splitlines()
        if lines != observations:
            for index, (got, expected) in enumerate(zip(lines, observations), 1):
                if got != expected:
                    raise ValueError(f"C++ mismatch row {index}: {got!r} != {expected!r}")
            raise ValueError(f"C++ row count differs: {len(lines)} != {len(observations)}")
        cpp = {"executed": True, "rows_exact": len(lines), "printed_fields": len(lines) * 7}

    evidence = {
        "schema": SCHEMA,
        "scope": "stored native histH counts to printed block summaries; not count production",
        "vendor_dll_sha256": DLL_SHA256, "recovered_function": "FUN_180013960",
        "reports": len(reports), "blocks": len(rows),
        "printed_fields_exact": sum(sum(row["printed_matches"].values()) for row in rows),
        "cpp_validator": cpp, "rows": rows,
    }
    text = json.dumps(evidence, ensure_ascii=False, indent=2) + "\n"
    if args.output is not None:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8")
    print("OK " + SCHEMA + f" reports={len(reports)} blocks={len(rows)} "
          f"printed_fields={evidence['printed_fields_exact']} cpp_rows={cpp.get('rows_exact', 0)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
