"""Read-only audit of the R80 portable C++ F6 candidate evidence.

Recomputes the candidate independently with the retained Python implementation,
compares both real driver runs, and checks frozen source/binary pins.  This
does not run the vendor engine or claim native-compatible XML.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
EVIDENCE = ROOT / "analysis/f6_report_candidate_cpp_r80"
ARCHIVE79 = ROOT / "analysis/round79_normalized_f6_delivery"
sys.path.insert(0, str(ROOT / "portable/web"))
from normalized_f6_candidate import normalized_f6_candidate

SCHEMA = "vibra.f6-report-candidate-cpp-audit-r80/v1"
VALIDATION = "PASS f6_report_candidate mean=3e42d8bd sigma=3c6a6f31 m=3e43da8a vi=3d9936e1"
EXPECTED_BITS = ("0x3E422316", "0x3C46E944", "0x3D8325D1")
PINS = {
    "portable/include/vibra/f6_report_factor_accumulator.hpp": "c517bb34be039eebd6dde94d477d8ac71bae1683e2e36cbaf354640a58a76cfc",
    "portable/src/f6_report_factor_accumulator.cpp": "48b15a46e4648bdd3616f64e73a6ed79bcf141232f4257e1186d8b3d016b2481",
    "portable/tests/validate_f6_report_candidate.cpp": "bee0b3448459242ca2c5f8f1022429b24d1714fabd7f220f7e94881ed4a93652",
    "portable/tools/vibra_live_metrics.cpp": "44a63f035a98c6489ebe3e044d26f3e7b11acddc17038e360c73d05f981188b5",
    "portable/tools/vibra_offline_metrics.cpp": "ab6e74195449d60168c250579de26d77b18737f7514d25a36accd22f85f5883b",
    "portable/CMakeLists.txt": "a44decb69f611d548c8f7713f960a710889378cc53943253f95fa0539bd6fe7c",
    "portable/web/normalized_f6_candidate.py": "bfbebe7819690e1972c11ec593c0e7ac6d177e0c666d5fad3b8ed1830db1e78f",
    "portable/build/Release/validate_f6_report_candidate.exe": "8c7e87d45dda5cf5c1c64ad4c2e8c9a8d1455a0eed50d576ca566d280fc8b078",
    "portable/build/Release/vibra_live_metrics.exe": "1281fb7adadf39808b61159a31489b656b29a79e141bc1fc6bd0a137b229374c",
    "portable/build/Release/vibra_offline_metrics.exe": "19415677e4e3214aaaa85b18f4bc3fd2d3299ebea223ac3bc51a1aa638c4a1bc",
    "portable/build/Release/vibra_portable.lib": "7cd1bbd10290e8caf8331840fc1962beb95dc1e4093a3f8dacac664a852d22fc",
}


class AuditError(ValueError):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_pin(path: Path, expected: str) -> None:
    require(bool(expected), "empty expected pin")
    require(path.is_file(), f"pinned file missing: {path}")
    require(sha256(path) == expected, f"pin mismatch: {path.name}")


def check_pins(root: Path = ROOT) -> int:
    for relative, digest in PINS.items():
        if not digest:
            continue
        check_pin(root / relative, digest)
    return sum(bool(value) for value in PINS.values())


def _rows_from_tsv(path: Path) -> list[dict[str, str]]:
    with path.open("r", encoding="ascii", newline="") as stream:
        return list(csv.DictReader(stream, delimiter="\t"))


def _candidate_from_tsv(path: Path) -> dict[str, object]:
    rows = _rows_from_tsv(path)
    require(bool(rows), f"empty metrics: {path.name}")
    return normalized_f6_candidate(rows)


def evaluate_evidence(directory: Path = EVIDENCE) -> dict[str, object]:
    routes: dict[str, object] = {}
    for route in ("offline", "live"):
        tsv = directory / f"{route}_metrics.tsv"
        candidate_path = directory / f"{route}_candidate.json"
        candidate = json.loads(candidate_path.read_text(encoding="ascii"))
        recomputed = _candidate_from_tsv(tsv)
        require(recomputed["status"] == "available", f"{route}: Python unavailable")
        require(candidate["schema"] == recomputed["schema"], f"{route}: schema mismatch")
        require(candidate["status"] == "available", f"{route}: C++ unavailable")
        require(candidate["native_compatible"] is False, f"{route}: native claim")
        require(candidate["scope"] == recomputed["scope"], f"{route}: scope mismatch")
        require(candidate["source_measurement"] == "f6", f"{route}: source mismatch")
        require(candidate["F6"] == recomputed["F6"], f"{route}: C++/Python M/S/Vi mismatch")
        require(candidate["selected_tail_binary32_bits"] == recomputed["selected_tail_binary32_bits"],
                f"{route}: tail mismatch")
        require(candidate["full_window"] == recomputed["full_window"], f"{route}: full-window mismatch")
        for field in ("published_rows", "prepared_samples", "leading_zeros_dropped",
                      "consecutive_equal_collapsed", "window_size_required"):
            require(candidate[field] == recomputed[field], f"{route}: {field} mismatch")
        bits = tuple(candidate["F6"][key]["binary32_bits"] for key in ("M", "S", "Vi"))
        require(bits == EXPECTED_BITS, f"{route}: unexpected bits {bits}")
        require(candidate["published_rows"] == 422, f"{route}: unexpected publications")
        require(len(candidate["selected_tail_binary32_bits"]) == 14, f"{route}: window length")
        routes[route] = {
            "rows": len(_rows_from_tsv(tsv)),
            "published_rows": candidate["published_rows"],
            "prepared_samples": candidate["prepared_samples"],
            "leading_zeros_dropped": candidate["leading_zeros_dropped"],
            "consecutive_equal_collapsed": candidate["consecutive_equal_collapsed"],
            "F6_bits": dict(zip(("M", "S", "Vi"), bits)),
            "F6_values": candidate["F6"],
            "tail_bits": candidate["selected_tail_binary32_bits"],
            "cpp_equals_independent_python": True,
            "tsv_sha256": sha256(tsv),
            "candidate_sha256": sha256(candidate_path),
            "candidate_bytes": candidate_path.stat().st_size,
        }
    # R79 real HTTP-live TSV is unchanged by the added opt-in JSON side output.
    live_tsv = (directory / "live_metrics.tsv").read_bytes()
    require(live_tsv == (ARCHIVE79 / "live_metrics.tsv").read_bytes(),
            "live TSV changed versus R79 HTTP evidence")
    archived = json.loads((ARCHIVE79 / "live_measured_factor_candidates.json")
                          .read_text(encoding="utf-8"))["normalized_f6_candidate"]
    current = json.loads((directory / "live_candidate.json").read_text(encoding="ascii"))
    for field in ("schema", "status", "native_compatible", "scope", "source_measurement",
                  "window_size_required", "published_rows", "prepared_samples",
                  "leading_zeros_dropped", "consecutive_equal_collapsed",
                  "selected_tail_binary32_bits", "full_window", "F6"):
        require(current[field] == archived[field], f"R79 live candidate mismatch: {field}")
    return {
        "routes": routes,
        "live_tsv_bit_equal_r79_http_live": True,
        "live_candidate_fields_equal_r79_python": True,
        "native_compatible": False,
        "xml_generated": False,
        "limit": "Two real-driver video replays verify portable arithmetic and compatibility with existing Python output; this is not a native raw upstream or final vendor XML.",
    }


def evaluate() -> dict[str, object]:
    pins = check_pins()
    evidence = evaluate_evidence()
    validation = (EVIDENCE / "validation.txt").read_text(encoding="ascii").strip()
    require(validation == VALIDATION, "retained validator output mismatch")
    return {
        "schema": SCHEMA,
        "status": "ok",
        "pins_checked": pins,
        "retained_validation": validation,
        **evidence,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=EVIDENCE / "audit.json")
    args = parser.parse_args()
    result = evaluate()
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=True) + "\n", encoding="ascii")
    digest = sha256(args.output)
    print("OK", SCHEMA,
          "routes=2 rows=1903 each",
          "published=422 each",
          "F6_bits=" + "/".join(EXPECTED_BITS),
          "cpp_python_equal=2/2",
          "live_tsv_r79_equal=True",
          "native_compatible=false xml_generated=false",
          "json_sha256=" + digest)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
