#!/usr/bin/env python3
"""Read-only cross-check of native N_B0/F_B0 histogram identifiers.

Consumes an already captured original-engine probe JSON and the installed SDK
header/log. No vendor process is launched and no detector output is produced.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re


SCHEMA = "vibra.native-hist-export-observations/v1"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe-json", type=Path, required=True)
    parser.add_argument("--probe-log", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    log_text = args.probe_log.read_text(encoding="utf-8", errors="strict")
    match = re.search(r"^probe start constants .*?\bHIST_N_A0=(\d+)\b", log_text, re.M)
    if not match:
        raise SystemExit("probe log lacks its observed HIST_N_A0 numeric value")
    first = int(match.group(1))
    header_bytes = args.header.read_bytes()
    # Only the ASCII DEF_VI_VAR declarations are consumed. The legacy SDK
    # header also contains non-UTF-8 comments, so retain each input byte as a
    # one-character code point rather than interpreting those comments.
    header_text = header_bytes.decode("latin-1")
    macros = re.findall(r"^\s*DEF_VI_VAR\(\s*(VI_VAR_HIST_[A-Z0-9_]+)\s*\),\s*$", header_text, re.M)
    wanted = ("VI_VAR_HIST_N_A0", "VI_VAR_HIST_N_B0", "VI_VAR_HIST_F_A0", "VI_VAR_HIST_F_B0")
    if any(macros.count(name) != 1 for name in wanted):
        raise SystemExit("installed SDK header does not define each target histogram once")
    names = macros[macros.index("VI_VAR_HIST_N_A0"):macros.index("VI_VAR_HIST_F_B2") + 1]
    expected_order = [
        "VI_VAR_HIST_N_A0", "VI_VAR_HIST_N_B0", "VI_VAR_HIST_N_A1", "VI_VAR_HIST_N_B1",
        "VI_VAR_HIST_N_A2", "VI_VAR_HIST_N_B2", "VI_VAR_HIST_C_A0_FFTP", "VI_VAR_HIST_C_A0",
        "VI_VAR_HIST_C_B0", "VI_VAR_HIST_C_A1", "VI_VAR_HIST_C_B1", "VI_VAR_HIST_C_A2",
        "VI_VAR_HIST_C_B2", "VI_VAR_HIST_F_A0", "VI_VAR_HIST_F_B0", "VI_VAR_HIST_F_A1",
        "VI_VAR_HIST_F_B1", "VI_VAR_HIST_F_A2", "VI_VAR_HIST_F_B2",
    ]
    if names != expected_order:
        raise SystemExit("SDK histogram enumeration order changed; refusing ordinal inference")
    baseline = json.loads(args.probe_json.read_text(encoding="utf-8"))
    by_id = {h["id"]: h for h in baseline["histograms"]}
    if len(by_id) != len(baseline["histograms"]):
        raise SystemExit("probe output has duplicate histogram ids")
    observations = []
    for name in ("VI_VAR_HIST_N_B0", "VI_VAR_HIST_F_B0"):
        hid = first + names.index(name)
        h = by_id[hid]
        raw, fft = h["raw_values"], h["values"]
        if len(raw) != 256 or len(fft) != 256:
            raise SystemExit("native accessor did not return 256 entries")
        if any(not isinstance(v, int) or isinstance(v, bool) or v < 0 for v in raw):
            raise SystemExit("raw histogram is not nonnegative int32 values")
        if sum(raw) == 0 or max(raw) == 0:
            raise SystemExit("target native raw histogram is empty")
        if len(fft) != 256 or any(not isinstance(v, (int, float)) or isinstance(v, bool) for v in fft):
            raise SystemExit("normalized accessor return is malformed")
        observations.append({
            "name": name, "id_decimal": hid, "id_hex": hex(hid),
            "raw_return_code": h["raw_rc"], "raw_fps": h["raw_fps"],
            "raw_sum": sum(raw), "raw_peak": max(raw),
            "raw_peak_indices": [i for i, x in enumerate(raw) if x == max(raw)],
            "raw_nonzero_bins": sum(x != 0 for x in raw), "raw_values": raw,
            "fft_return_code": h["rc"], "fft_fps": h["fps"],
            "fft_accessed_nonzero": any(x != 0 for x in fft),
            "fft_values_all_zero": all(x == 0 for x in fft), "fft_values": fft,
            "raw_fps_equals_fft_fps": h["raw_fps"] == h["fps"],
        })
    result = {
        "schema": SCHEMA, "read_only_inputs": True,
        "input_sha256": {
            "probe_json": hashlib.sha256(args.probe_json.read_bytes()).hexdigest(),
            "probe_log": hashlib.sha256(args.probe_log.read_bytes()).hexdigest(),
            "header": hashlib.sha256(args.header.read_bytes()).hexdigest(),
        },
        "observed_hist_n_a0": first, "enumeration_order_cross_check": names,
        "target_frame_reported_by_original_probe": baseline["target_frame"],
        "observations": observations,
        "limits": [
            "The probe JSON is a previously captured output from the original engine, not a new capture.",
            "Numeric ids are established from the probe log's N_A0 constant plus two consecutive DEF_VI_VAR runs in the installed header.",
            "This establishes which exported raw accessor entries are labelled N_B0 and F_B0 in that capture; it does not establish report accumulation or a producer.",
            "The capture shows raw integer counts while the FFT accessor returned zeros for these two entries. It does not show why.",
            "No comparison with a same-window _histH.xml was made; probe fps and counts are not claimed equal to unrelated report runs.",
            "No portable histogram is emitted and these arrays must not be substituted for new camera measurements.",
        ],
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    n, f = observations
    print("OK %s: N_B0=%d raw_sum=%d raw_peak=%d fft_nonzero=%s; F_B0=%d raw_sum=%d raw_peak=%d fft_nonzero=%s" % (
        SCHEMA, n["id_decimal"], n["raw_sum"], n["raw_peak"], n["fft_accessed_nonzero"],
        f["id_decimal"], f["raw_sum"], f["raw_peak"], f["fft_accessed_nonzero"]))


if __name__ == "__main__":
    main()
