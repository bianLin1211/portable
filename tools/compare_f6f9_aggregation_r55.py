"""Compare the portable R55 F6/F9 aggregation leaf with frozen native evidence.

This tool reads R54's archived raw scalar sequences, executes the compiled
portable validator on those exact bit patterns, and compares all 18 outputs
per run with the normalized bits extracted from that run's native M XML.
It does not launch the vendor engine or modify production defaults.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_VALIDATOR = ROOT / "portable/build/Release/validate_f6f9_aggregation.exe"
DEFAULT_OUTPUT = ROOT / "analysis/portable_f6f9_aggregation_r55_compare.json"
R54_ARCHIVE = ROOT / "analysis/native_f6f9_aggregation_r54"
R54_AUDIT = R54_ARCHIVE / "audit.json"
R54_TOOL = ROOT / "portable/tools/audit_native_f6f9_aggregation_r54.py"
PINS = {
    "analysis/native_f6f9_aggregation_r54/audit.json":
        (11027, "c24a0e4f67659e2b3220bfe703df15abfc3fc45d82bd90fbe71f46083f10947f"),
    "portable/tools/audit_native_f6f9_aggregation_r54.py":
        (15785, "1d29051ef14185739c58eb31651410ff9e0f0a1d6d8c69d4b0c5407e32512204"),
    "analysis/native_f6f9_aggregation_r54/run_a_values.tsv":
        (2920619, "5cffff7801043096bbb9dc5997b8dd70385223ae267c2fc1b110838689892d18"),
    "analysis/native_f6f9_aggregation_r54/run_b_values.tsv":
        (2915535, "80269b1c18979cb0a1e3ff197dcc030ba250c382043359e989733e5d5b7ad2c3"),
}
ORDER = tuple((group, factor, field)
              for group in ("M", "M1", "M2")
              for factor in ("F6", "F9")
              for field in ("M", "S", "Vi"))


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def verify_pins() -> None:
    for relative, (expected_size, expected_sha) in PINS.items():
        data = (ROOT / relative).read_bytes()
        if len(data) != expected_size or sha256(data) != expected_sha:
            raise ValueError(f"reference fingerprint mismatch: {relative}")


def compare(validator: Path = DEFAULT_VALIDATOR, output: Path | None = DEFAULT_OUTPUT,
            *, verify_pins_flag: bool = True) -> dict[str, object]:
    if verify_pins_flag:
        verify_pins()
    if str(ROOT / "portable/tools") not in sys.path:
        sys.path.insert(0, str(ROOT / "portable/tools"))
    import audit_native_f6f9_aggregation_r54 as r54

    validator = Path(validator)
    if not validator.is_file():
        raise FileNotFoundError(f"portable validator not built: {validator}")
    vb = validator.read_bytes()
    audit = json.loads(R54_AUDIT.read_text(encoding="utf-8"))
    runs = ("run_a", "run_b")
    sequences: dict[str, tuple[tuple[int, ...], tuple[int, ...]]] = {}
    input_lines = [str(len(runs))]
    for run in runs:
        raw = r54._read_fast_values(R54_ARCHIVE / f"{run}_values.tsv")
        f6_bits, f9_bits = raw[191], raw[194]
        sequences[run] = (f6_bits, f9_bits)
        input_lines.append(f"{len(f6_bits)} {len(f9_bits)}")
        input_lines.append(" ".join(f"{word:08x}" for word in f6_bits))
        input_lines.append(" ".join(f"{word:08x}" for word in f9_bits))
    completed = subprocess.run(
        [str(validator), "--stdin-bits"],
        input="\n".join(input_lines) + "\n",
        capture_output=True, text=True, encoding="utf-8", check=False,
    )
    if completed.returncode != 0:
        raise RuntimeError(f"validator failed rc={completed.returncode}: {completed.stderr.strip()}")
    if completed.stderr.strip() != f"cases={len(runs)}":
        raise ValueError(f"unexpected validator status: {completed.stderr.strip()}")
    lines = [line.strip() for line in completed.stdout.splitlines() if line.strip()]
    if len(lines) != len(runs):
        raise ValueError("validator did not return one output line per run")

    cases: dict[str, object] = {}
    matched = total = 0
    for run, line in zip(runs, lines):
        words = line.split()
        if len(words) != len(ORDER):
            raise ValueError(f"{run}: expected {len(ORDER)} outputs, got {len(words)}")
        fields = []
        run_matched = 0
        for (group, factor, field), observed in zip(ORDER, words):
            expected = audit["runs"][run]["groups"][group][factor][field]["native_bits"]
            if not isinstance(expected, str) or not expected.startswith("0x"):
                raise ValueError(f"{run}/{group}/{factor}/{field}: malformed reference bits")
            exact = observed == expected[2:]
            run_matched += int(exact)
            matched += int(exact)
            total += 1
            fields.append({"group": group, "factor": factor, "field": field,
                           "validator_bits": observed, "native_reference_bits": expected,
                           "exact": exact})
        if run_matched != len(ORDER):
            raise ValueError(f"{run}: portable aggregation matched only {run_matched}/{len(ORDER)}")
        f6_bits, f9_bits = sequences[run]
        cases[run] = {
            "f6_count": len(f6_bits), "f9_count": len(f9_bits),
            "f6_nonzero_change_sequence_sha256": sha256(
                b"".join(word.to_bytes(4, "little") for word in f6_bits)),
            "f9_nonzero_change_sequence_sha256": sha256(
                b"".join(word.to_bytes(4, "little") for word in f9_bits)),
            "matched": run_matched, "total": len(ORDER), "fields": fields,
        }
    if matched != total or total != 36:
        raise ValueError("reference comparison coverage is not 36/36")
    result: dict[str, object] = {
        "schema": "vibra.portable-f6f9-aggregation-compare-r55/v1",
        "status": "exact-on-frozen-r54-captures",
        "validator": {"path": validator.relative_to(ROOT).as_posix(), "bytes": len(vb),
                      "sha256": sha256(vb)},
        "reference_audit_sha256": PINS["analysis/native_f6f9_aggregation_r54/audit.json"][1],
        "reference_tool_sha256": PINS["portable/tools/audit_native_f6f9_aggregation_r54.py"][1],
        "cases": cases,
        "comparisons_matched": matched,
        "comparisons_total": total,
        "all_exact": True,
        "production_integrated": False,
        "limitations": [
            "Tests the portable aggregation leaf only on frozen native F6/F9 raw scalar captures from one sample and configuration.",
            "The raw F6/F9 image-derived upstream, other measurement factors, histH counts, and vendor internals are not recovered or tested here.",
            "The leaf is not called by the production offline driver, live bridge, web page, or HTTP API.",
        ],
    }
    if output is not None:
        output = Path(output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_bytes((json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8"))
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--validator", type=Path, default=DEFAULT_VALIDATOR)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    result = compare(args.validator, args.output)
    print("OK vibra.portable-f6f9-aggregation-compare-r55/v1: "
          f"runs={len(result['cases'])} comparisons={result['comparisons_matched']}/{result['comparisons_total']} "
          f"exact={result['all_exact']} validator={sha256(Path(args.validator).read_bytes())[:12]}...")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
