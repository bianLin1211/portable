"""Audit R82 delivery of the observed F9.M upper bound in portable web outputs.

This is a read-only source/evidence pin check plus a fresh calculation over a
synthetic published stream. It invokes the production Python projection and
artifact writer, not a reimplementation of the formula. It never launches the
vendor SDK and never writes a native-shaped XML document.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
WEB = ROOT / "portable/web"
sys.path.insert(0, str(WEB))

from measured_factors import binary32, measured_factor_candidates  # noqa: E402
from report_artifacts import COLUMNS, generate_artifacts  # noqa: E402

SCHEMA = "vibra.f9-report-bound-delivery-audit-r82/v1"
PINS = {
    "analysis/native_avx_f9_report_specialization_r81/audit.json":
        "46bcc7d0e24e18c47a2c5d62b1021f427da6968ecf2db8219df7bbb713ffdd73",
    "portable/web/timed_f6f9_candidates.py":
        "fac0d508b6423856abeb3743d50b1f1b0acc1cd8106f67acf4a8bf901b5be183",
    "portable/web/measured_factors.py":
        "aff6093489f26c1040b17ebc9fee21354b622e07b7ee273a252774fb6b2b633d",
    "portable/web/report_artifacts.py":
        "fe1283c9304d55df477516a25f44d16ac8b66ddc28ac206e0fdc3cb915b1c02a",
    "portable/web/app.js":
        "695372e67adbc0ea411536d98e8bfdd8146b3614ef15b53c1432d14d7b671143",
}


def need(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def bits(value: float) -> str:
    return f"0x{struct.unpack('<I', struct.pack('<f', value))[0]:08X}"


def published_rows() -> list[dict[str, str]]:
    values = [
        (14.5, 99.0, 99.0, "1"), (15.0, 77.0, 77.0, "1"),
        (15.5, 0.5, 0.25, "1"), (16.0, 1.0, 0.5, "1"),
        (16.5, 1.0, 0.75, "1"), (17.0, 2.0, 1.0, "1"),
        (17.5, 88.0, 88.0, "1"), (15.8, "nan", "nan", "0"),
    ]
    return [{"time_s": str(t), "f6": str(f6), "f9": str(f9),
             "period_published": published} for t, f6, f9, published in values]


def evaluate() -> dict[str, object]:
    for relative, expected in PINS.items():
        actual = sha((ROOT / relative).read_bytes())
        need(actual == expected, f"pin changed: {relative}")

    rows = published_rows()
    factors = measured_factor_candidates(rows)
    need(factors["native_compatible"] is False, "scope changed to native")
    legacy_f6s, legacy_f9m = factors["factors"]
    raw_product = binary32(10.0 * legacy_f6s["value"])
    need(raw_product > 1.0, "legacy fixture does not require saturation")
    need(legacy_f9m["value"] == 1.0 and legacy_f9m["binary32_bits"] == "0x3F800000",
         "legacy F9.M did not saturate")
    need(legacy_f9m["f6_sample_sd_binary32"] == legacy_f6s["value"],
         "raw sample sigma was incorrectly overwritten")

    timed = factors["timed_window_candidates"]
    need(timed["status"] == "available" and timed["native_compatible"] is False,
         "timed candidate changed status or native scope")
    timed_results = {}
    for group in ("M", "M1", "M2"):
        f6 = timed["groups"][group]["F6"]
        f9 = timed["groups"][group]["F9"]
        need(binary32(10.0 * f6["S"]) > 1.0, f"{group}: fixture not above bound")
        # R81 caps the mean; sigma belongs to F9's own selected samples and
        # is neither replaced by F6 sigma nor recomputed after the cap.
        need(f9["M"] == 1.0 and f9["binary32_bits"]["M"] == "0x3F800000",
             f"{group}: timed F9.M did not cap at one")
        expected_f9_sigma = binary32(math.sqrt(0.078125) if group == "M" else 0.125)
        need(f9["S"] == expected_f9_sigma,
             f"{group}: unexpected F9 sigma semantics")
        need(f9["Vi"] == binary32(f9["S"] / f9["M"]), f"{group}: F9.Vi drifted")
        timed_results[group] = {
            "f6_sigma_bits": f6["binary32_bits"]["S"],
            "uncapped_binary32_product": binary32(10.0 * f6["S"]),
            "F9_M": f9["M"], "F9_M_bits": f9["binary32_bits"]["M"],
            "F9_S": f9["S"], "F9_Vi": f9["Vi"],
        }

    below = measured_factor_candidates([
        {"period_published": "1", "f6": value} for value in ("0.125", "0.25")
    ])["factors"]
    need(below[0]["value"] == binary32(0.0078125 ** 0.5), "sub-unit fixture sigma changed")
    need(below[1]["value"] == binary32(10.0 * below[0]["value"]), "sub-unit product was unnecessarily clamped")
    need(below[1]["value"] < 1.0 and below[1]["binary32_bits"] == "0x3F624630",
         "sub-unit rounded product or bits changed")

    # Exercise the production artifact writer and exact job-state handoff.
    with tempfile.TemporaryDirectory(prefix="vibra-r82-audit-") as temporary:
        directory = Path(temporary)
        lines = ["\t".join(COLUMNS)]
        for index, values in enumerate(rows):
            row = {name: "0" for name in COLUMNS}
            row.update({"frame": str(index), **values})
            lines.append("\t".join(row[name] for name in COLUMNS))
        (directory / "metrics.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
        state: dict[str, object] = {"f1x_mode": "default"}
        generate_artifacts(directory, state)
        artifact_bytes = (directory / "measured_factor_candidates.json").read_bytes()
        artifact = json.loads(artifact_bytes)
        need(artifact["factors"][1]["value"] == 1.0, "artifact legacy F9.M not bounded")
        need(artifact["timed_window_candidates"]["groups"]["M1"]["F9"]["M"] == 1.0,
             "artifact timed F9.M not bounded")
        need(state["timed_f6f9_candidates"] == artifact["timed_window_candidates"],
             "API job state differs from the generated timed candidate")
        need(state["normalized_f6_candidate"] == artifact["normalized_f6_candidate"],
             "API job state differs from the generated normalized candidate")
        need(not any((directory / name).exists() for name in ("M.xml", "histH.xml", "M.partial.xml", "histH.partial.xml")),
             "audit unexpectedly emitted legacy-shaped XML")

    return {
        "schema": SCHEMA,
        "pins": PINS,
        "native_compatible": False,
        "proof_parent_audit": "analysis/native_avx_f9_report_specialization_r81/audit.json",
        "legacy_candidate": {
            "uncapped_product": raw_product, "raw_f6_sample_sd_preserved": True,
            "F9_M": legacy_f9m["value"], "F9_M_bits": legacy_f9m["binary32_bits"],
        },
        "timed_candidates": timed_results,
        "unsaturated_relation": {
            "raw_f6_sample_sd_bits": below[0]["binary32_bits"],
            "F9_M": below[1]["value"], "F9_M_bits": below[1]["binary32_bits"],
        },
        "generated_artifact": {
            "sha256": sha(artifact_bytes), "timed_state_matches_artifact": True,
            "native_compatible": False, "legacy_xml_absent": True,
        },
        "http_regression": {
            "suite": "portable/web/test_workbench.py",
            "scope": "status propagation in job state and manifest; synthetic saturation is covered by the production artifact writer above",
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    result = evaluate()
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    Path(args.output).write_text(text, encoding="utf-8")
    print("OK", result["schema"], "legacy_F9_M=1 timed_groups=3 unsaturated_bits=",
          result["unsaturated_relation"]["F9_M_bits"], "artifact_sha256=",
          result["generated_artifact"]["sha256"], "json_sha256=", sha(text.encode("utf-8")))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
