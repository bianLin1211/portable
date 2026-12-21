#!/usr/bin/env python3
"""Audit a bounded exploratory call to the vendor's classic histogram API.

The archived stdout is a negative-result diagnostic, not an oracle for any
portable measurement.  It records one synthetic run of the classic engine
loaded by the installed ViEngine.dll.  This tool does not load that DLL.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EVIDENCE = ROOT / "analysis/native_legacy_hist_api_r56"
SOURCE = EVIDENCE / "legacy_hist_probe.cpp"
STDOUT = EVIDENCE / "legacy_probe_stdout.txt"

PINNED = {
    SOURCE.relative_to(ROOT).as_posix(): (
        6060, "b31f106b287e7b2c33d00c7d21f3db391754faf347dd94f8e14edbff31096ba3"
    ),
    STDOUT.relative_to(ROOT).as_posix(): (
        10088, "aa64526346770662613781479823ff2501c7a4ef81132edd5859cdaa967b4f7d"
    ),
}

VENDOR = {
    "Vibraimage_SDK/run/ViEngine.dll": (
        5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
    ),
    "Vibraimage_SDK/run/ViEngineEx.dll": (
        1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"
    ),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (
        192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"
    ),
    "Vibraimage_SDK/lib/ViEngine.lib": (
        43576, "82ff8d3a770e100561c89e1796c2a5e979c39b4c2be0e9e5ba1b82a6b8e0d452"
    ),
}

# INTEGER_HISTORY ids tested explicitly before the wider classic-API sweep.
TARGET_INTEGER_HISTORY = (122, 123, 135, 136)
TARGET_HISTORY_TAGS = {
    122: "VI_VAR_HIST_N_A0",
    123: "VI_VAR_HIST_N_B0",
    135: "VI_VAR_HIST_F_A0",
    136: "VI_VAR_HIST_F_B0",
}
TARGET_FLOAT_HISTORY = tuple(range(122, 128)) + tuple(range(135, 147))

HEADER = (
    "legacy sizeof=16",
    "ids: NFRAME=58 RES_F6=191 HIST_N_B0=123 HIST_F_B0=136 "
    "HIST_N_A0=122 HIST_F_A0=135",
    "constructed",
    "started",
    "zero_add=0",
    "reset",
    "seq=1 version=1",
)


def pin(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    return {
        "path": path.relative_to(ROOT).as_posix(),
        "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }


def verify_pins(paths: dict[str, tuple[int, str]]) -> None:
    for name, (size, digest) in paths.items():
        data = (ROOT / name).read_bytes()
        if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"pinned input changed: {name}")


def parse_fields(line: str, prefix: str) -> dict[str, str]:
    if not line.startswith(prefix):
        raise ValueError(f"unexpected record prefix: {line[:40]}")
    # All fields after the two-word prefix use simple key=value tokens.
    pattern = re.compile(r"([a-zA-Z_]+)=([^\s]+)")
    fields = dict(pattern.findall(line[len(prefix):]))
    if not fields:
        raise ValueError(f"record has no fields: {line[:60]}")
    return fields


def analyze_text(text: str) -> dict[str, object]:
    lines = text.splitlines()
    if lines[: len(HEADER)] != list(HEADER):
        raise ValueError("classic-API lifecycle header changed")
    if not lines or lines[-1] != "stopped":
        raise ValueError("run did not reach the stopped marker")

    explicit: dict[int, dict[str, object]] = {}
    history: list[dict[str, object]] = []
    preview_frames: list[dict[str, object]] = []
    for line in lines[len(HEADER):-1]:
        if line.startswith("frame="):
            fields = parse_fields(line, "")
            if fields.get("accepted") != "1":
                raise ValueError("a logged synthetic frame was not accepted")
            preview_frames.append({
                "frame": int(fields["frame"]),
                "t": float(fields["t"]),
                "accepted": True,
            })
        elif line.startswith("hist id="):
            id_text, _, tail = line[len("hist id="):].partition(" ")
            ident = int(id_text)
            fields = parse_fields(line, f"hist id={ident} ")
            if ident in TARGET_INTEGER_HISTORY:
                if fields.get("tag") != TARGET_HISTORY_TAGS[ident]:
                    raise ValueError(f"target history tag changed for id {ident}")
                words = [int(v) for v in fields["first"].split(",")]
                if (fields["count"] != "0" or fields["fps"] != "-7"
                        or fields["total"] != "-1792" or words != [-7] * 4):
                    raise ValueError(f"target integer history no longer untouched: {ident}")
                explicit[ident] = {"count": 0, "fps": fields["fps"], "sentinel_first": words}
            else:
                history.append({"id": ident, "kind": "scalar_requested_as_integer",
                                "count": int(fields["count"]), "fps_text": fields["fps"]})
        elif line.startswith("scan_i id="):
            id_text, _, _ = line[len("scan_i id="):].partition(" ")
            fields = parse_fields(line, f"scan_i id={int(id_text)} ")
            history.append({"id": int(id_text), "kind": "scan_integer",
                            "count": int(fields["count"]), "fps_text": fields["fps"]})
        elif line.startswith("scan_f id="):
            id_text, _, _ = line[len("scan_f id="):].partition(" ")
            fields = parse_fields(line, f"scan_f id={int(id_text)} ")
            history.append({"id": int(id_text), "kind": "scan_float",
                            "count": int(fields["count"]), "fps_text": fields["fps"]})
        else:
            raise ValueError(f"unexpected stdout record: {line[:60]}")

    if set(explicit) != set(TARGET_INTEGER_HISTORY):
        raise ValueError("explicit classic histogram calls incomplete")
    integer_rows = [row for row in history if row["kind"] == "scan_integer"]
    int_ids = {row["id"] for row in integer_rows}
    float_ids = {row["id"] for row in history if row["kind"] == "scan_float"}
    if int_ids & set(TARGET_INTEGER_HISTORY) or float_ids & set(TARGET_FLOAT_HISTORY):
        raise ValueError("a target history getter changed the sentinel buffer")
    if len(int_ids) != len(integer_rows):
        raise ValueError("duplicate integer scan result")
    if float_ids != {191, 192, 193, 194}:
        raise ValueError("unexpected float getter result set")
    scalar_int = next(row for row in history if row["kind"] == "scalar_requested_as_integer")
    if scalar_int["id"] != 191 or scalar_int["count"] <= 0:
        raise ValueError("scalar integer getter positive control missing")

    return {
        "schema": "vibra.native-legacy-hist-api-audit-r56/v1",
        "status": "negative-result-for-target-histograms",
        "classic_enum_ids": {"N_A0": 122, "N_B0": 123, "F_A0": 135, "F_B0": 136,
                             "STAT_RES_F6": 191},
        "synthetic_frame_call_count_from_source": 80,
        "stdout_logged_frame_previews": preview_frames,
        "integer_history_explicit": explicit,
        "integer_scan_result_ids": sorted(int_ids),
        "integer_scan_ids_in_history_family_122_142": sorted(set(range(122, 143)) & int_ids),
        "float_getter_ids_requested_from_source": list(TARGET_FLOAT_HISTORY) + [191, 192, 193, 194],
        "float_getter_result_ids": sorted(float_ids),
        "target_histogram_ids_observed_in_any_returned_buffer": [],
        "scalar_integer_getter_positive_control": scalar_int,
        "limits": [
            "Synthetic moving gradient only; no sxt or physical camera measurement.",
            "Classic low-level engine, not CViEngineExAPI callback state.",
            "Default settings and 80 calls are not proof that no other configuration can populate histograms.",
            "Non-target return buffers are not interpreted as physical values or histogram counts.",
            "No output field is evidence for the upstream algorithm or a production measurement.",
        ],
    }


def audit(verify: bool = True) -> dict[str, object]:
    if verify:
        verify_pins(PINNED)
        verify_pins(VENDOR)
    result = analyze_text(STDOUT.read_text(encoding="utf-8"))
    result["inputs"] = [pin(SOURCE), pin(STDOUT)]
    result["vendor_originals"] = [pin(ROOT / name) for name in VENDOR]
    result["production_modified"] = False
    return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    parser.add_argument("--skip-vendor-pin-check", action="store_true")
    args = parser.parse_args()
    result = audit(verify=not args.skip_vendor_pin_check)
    target = Path(args.output)
    target.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("OK vibra.native-legacy-hist-api-audit-r56/v1: target_history_buffers=0 "
          "integer_scan_ids={} float_getter_ids={} json_sha256={}".format(
              len(result["integer_scan_result_ids"]),
              ",".join(map(str, result["float_getter_result_ids"])),
              hashlib.sha256(target.read_bytes()).hexdigest()))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
