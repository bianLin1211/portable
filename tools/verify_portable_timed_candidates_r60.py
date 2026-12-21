"""Reproduce the R60 production report artifact from archived real R59 metrics.

Reads an already measured 24-column portable TSV, runs the production report
artifact generator in a temporary directory, and compares all 18 candidate bits
with the archived C++ timed-leaf output.  No video is decoded and no vendor DLL
is called here.  This verifies the own-stream artifact path, not native parity.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
WEB = ROOT / "portable" / "web"
if str(WEB) not in sys.path:
    sys.path.insert(0, str(WEB))
from report_artifacts import generate_artifacts, read_metrics  # noqa: E402

SCHEMA = "vibra.portable-timed-candidates-verification/v1"
DEFAULT_METRICS = ROOT / "analysis/native_f6f9_time_windows_r59/portable_offline_r58.tsv"
R59_CPP_COMPARISON = ROOT / "analysis/native_f6f9_time_windows_r59/comparison.json"
PINNED_INPUT = "f8f169459a7692e4e8ba3449a3feff1537e3928560afb8c5107e62568baef3c0"
PINNED_COMPARISON = "d3ad86946c92279775cba460309e23a4050ae59dda32ed064198cc769bae7350"


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _flatten(candidate: dict[str, object]) -> dict[str, str]:
    groups = candidate.get("groups")
    if not isinstance(groups, dict):
        raise ValueError("timed candidate has no groups mapping")
    return {f"{name}/{factor}/{metric}": bits.lower()
            for name, group in groups.items()
            for factor, triple in group.items()
            for metric, bits in triple["binary32_bits"].items()}


def verify(metrics: Path = DEFAULT_METRICS) -> tuple[dict[str, object], bytes]:
    raw = metrics.read_bytes()
    if metrics.resolve() == DEFAULT_METRICS.resolve() and _sha(raw) != PINNED_INPUT:
        raise ValueError("archived R59 TSV differs from its pinned SHA-256")
    rows = read_metrics(metrics)
    expected_bytes = R59_CPP_COMPARISON.read_bytes()
    if _sha(expected_bytes) != PINNED_COMPARISON:
        raise ValueError("archived R59 C++ comparison differs from its pinned SHA-256")
    expected = json.loads(expected_bytes)["candidate"]["flattened_bits"]
    with tempfile.TemporaryDirectory(prefix="vibra-r60-artifact-") as tmp:
        directory = Path(tmp)
        shutil.copyfile(metrics, directory / "metrics.tsv")
        state = {"f1x_mode": "default"}
        generate_artifacts(directory, state)
        artifact_bytes = (directory / "measured_factor_candidates.json").read_bytes()
        artifact = json.loads(artifact_bytes)
        names = [entry["name"] for entry in state["artifacts"]]
        if "measured_factor_candidates.json" not in names:
            raise ValueError("generated report artifact list omits candidate JSON")
        if any((directory / name).exists() for name in RETIRED_FOR_CHECK):
            raise ValueError("retired or native-compatible XML was unexpectedly emitted")
    candidate = artifact["timed_window_candidates"]
    if candidate["status"] != "available" or candidate["native_compatible"] is not False:
        raise ValueError("candidate is not available-and-explicitly-non-native")
    if artifact["native_compatible"] is not False or [x["symbol"] for x in artifact["factors"]] != ["F6.S", "F9.M"]:
        raise ValueError("legacy artifact contract changed")
    actual = _flatten(candidate)
    if set(actual) != set(expected):
        raise ValueError("generated candidate keys differ from R59 C++ leaf keys")
    exact = sum(actual[key] == expected[key] for key in sorted(expected))
    if exact != 18:
        raise ValueError(f"generated Python artifact matches {exact}/18 R59 C++ bits")
    sources = {name: _sha((WEB / name).read_bytes()) for name in
               ("timed_f6f9_candidates.py", "measured_factors.py", "report_artifacts.py")}
    report: dict[str, object] = {
        "schema": SCHEMA,
        "scope": "portable_report_candidate_projection_not_native_xml_or_calibration",
        "input": {"source": "archived own portable TSV from R59", "sha256": _sha(raw),
                  "rows": len(rows), "published_rows": sum(r["period_published"] == "1" for r in rows)},
        "artifact": {"bytes": len(artifact_bytes), "sha256": _sha(artifact_bytes),
                     "artifact_list": names, "global_native_compatible": artifact["native_compatible"],
                     "candidate_schema": candidate["schema"], "candidate_status": candidate["status"],
                     "candidate_native_compatible": candidate["native_compatible"],
                     "streams": candidate["streams"]},
        "legacy_factors": [{"symbol": entry["symbol"], "status": entry["status"],
                            "value": entry["value"], "bits": entry["binary32_bits"],
                            "evidence": entry["evidence"]} for entry in artifact["factors"]],
        "r59_cpp_comparison": {"source": "archived R59 C++ timed-leaf flattened bits",
                               "sha256": _sha(expected_bytes), "fields": len(expected),
                               "exact_bit_matches": exact},
        "normalized_candidate_bits": actual,
        "source_sha256": sources,
        "limits": [
            "Python projection agrees with the portable C++ timed leaf on the archived own-stream values.",
            "Portable raw streams were not bit-equal to native direct F6/F9 in R59; no native-compatible M.xml is produced.",
            "This offline artifact regeneration does not claim a new physical-camera live run or Linux execution.",
        ],
    }
    return report, artifact_bytes


RETIRED_FOR_CHECK = ("M.xml", "_M.xml", "histH.xml", "_histH.xml", "M.partial.xml", "histH.partial.xml")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--metrics", type=Path, default=DEFAULT_METRICS)
    parser.add_argument("--output", type=Path, help="write the exact generated candidate JSON bytes")
    parser.add_argument("--report", type=Path, help="write the verification JSON")
    args = parser.parse_args()
    report, artifact = verify(args.metrics)
    if args.output is not None:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(artifact)
    if args.report is not None:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"OK {SCHEMA}: fields={report['r59_cpp_comparison']['fields']} "
          f"exact={report['r59_cpp_comparison']['exact_bit_matches']} "
          f"artifact_sha256={report['artifact']['sha256']} native_compatible=false")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
