#!/usr/bin/env python3
"""R96 read-only audit of captured native F1X kernel snapshots vs portable core.

Stdlib only for the baseline audit: no vendor DLL is loaded and no vendor
engine runs. `--replay-exe` additionally exercises a separately compiled scratch
replay vehicle against the same frozen input/history and output bytes.
Not production measurement, not an XML generator, not native compatibility proof.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import tempfile

ARCHIVE = "analysis/native_avx_f1x_kernel_r96"
EXPECTED_CALLS = (0, 1, 2, 3, 4, 10, 30, 100)
TRACE_HEADER = ("sequence qpc kind call tid rcx rdx r8 r9 rbp rsp width height out_flags "
    "gain_bits threshold_bits scale_gain_bits range_count central_begin central_end "
    "range0 range1 current_ptr history_entry_ptr history_post_ptr out_words_bits head_bits").split()
LIVE_HEADER = "poll ms id sub_id bits f32 time progress nframe ready".split()
ARCHIVE_PINS = {'avx_f1x_kernel_trace.tsv': 'a1a94f3ee70ed5e1b30f3beba11ade0f854658b9aa1038ec4b3b5ad092598736', 'bridge.log': '26d9a1f1f25ace1972c7d5db63cce31a81add0560a4b01145b0555cf3fd40001', 'live.tsv': '95e341438a7946bd259eae27357c82d6969df3f9dee6a540c90d592522b39036', 'native_M.xml': 'be449d9042bd9338a836dfe1ae21d5d7aad500dc91f27de07ef9c6a095b7e682', 'native_f1x_kernel_probe.cpp': 'f051dc570cc2125b9f2705d01dc81f034fee21fd99a6e4fa2e45f8591e293868', 'native_hist_h_callback_stream.txt': '8a2849973e93b13ddbfde3f8fd1bf507b890861d56daa8058bc1c7a67eb3eef5', 'native_kernel_history_after_0.f32': 'c5e1c8099d902c9670a303420ea3506da67bbbe8a614936b3ffa39a644d16e22', 'native_kernel_history_after_1.f32': 'fe903926eb9cf7ad048e054790a82f116a667cc4eed4e4207662fa7fbb621f6a', 'native_kernel_history_after_10.f32': '0093591d9ea1c934c2a2c2cadf21378c48ba7317d3c031be5ba7ceaea36b1c85', 'native_kernel_history_after_100.f32': '2fa9ef7c613fa4938aa039cf2ccb5623a9dba84bbd391c7dfb81e641e5902b20', 'native_kernel_history_after_2.f32': '53040ff112af725260faea81c7247761fb71e02296746473c4ad8d72b96ba478', 'native_kernel_history_after_3.f32': '8ec06fcb8435a694d7985a2531845c42f36bce3baff378887cd9c7b7820758c3', 'native_kernel_history_after_30.f32': '01afb8aeac20a41c5352bc58038e59e74994699d3c545279752cc812f3289eb7', 'native_kernel_history_after_4.f32': 'ff842030af0a6c5156d86e8f686709c1bb05212d39443fc1f5d1b6688561fa45', 'native_kernel_history_before_1.f32': 'c5e1c8099d902c9670a303420ea3506da67bbbe8a614936b3ffa39a644d16e22', 'native_kernel_history_before_10.f32': '8d90b9a3b7d631722058d5a8e326d140f4e26c040a35b4cdca9fdcfadce852f9', 'native_kernel_history_before_100.f32': 'f2a6b42d992be184041d38bd85abbbf0c050fb71bfbba1f4f98e4fe5eb6296b8', 'native_kernel_history_before_2.f32': 'fe903926eb9cf7ad048e054790a82f116a667cc4eed4e4207662fa7fbb621f6a', 'native_kernel_history_before_3.f32': '53040ff112af725260faea81c7247761fb71e02296746473c4ad8d72b96ba478', 'native_kernel_history_before_30.f32': 'fe235385398624862f224e341a83f8cb8e3f128cdf0b12c0f79186ffe7d6731f', 'native_kernel_history_before_4.f32': '8ec06fcb8435a694d7985a2531845c42f36bce3baff378887cd9c7b7820758c3', 'native_kernel_input_0.f32': '8f7434f3a894036f1b38fe200c62aa5c733b97d40911cf63f10c6d5b6d369bee', 'native_kernel_input_1.f32': 'df960cc363a1dfece6b36fa25842aae0377459b75d4d9fdce8d1956f362368b0', 'native_kernel_input_10.f32': '9b4fd8125bebb2d26fb48d5cb112a6652fd61d2a1277d5d17da5b2b264f58a31', 'native_kernel_input_100.f32': '51363369564d1662058c3c77edb9f28601e7ef5b34442068fdeb265b551afb69', 'native_kernel_input_2.f32': 'e99d336ad19dd3760acf955b82bebd8bfa6c92c8beb15eadfa241719913ac9ea', 'native_kernel_input_3.f32': '1ff6a2cb0809c70462b1df785638f55323623322b85f048148d03b01eceac4a7', 'native_kernel_input_30.f32': '9d9ee1294c29fee395022901cc0bee45dd749fe47be21785d2ae0769bc9cba1e', 'native_kernel_input_4.f32': 'ac9bf861292ee5abf75f86714dacf7570fdb22ee63edf5f9a47ed5cc244daeb8', 'native_var_events.csv': 'aafa33183bfcc416987e24f7cab01100998a5752363435ac7ae455dabb0dfb2c', 'portable_f1x_kernel_replay.cpp': '6760af24c88ffef3eba0d8c3ca76f36fde8eb1c77be4c06a02edf5814c44b3a3', 'replay_results.json': 'c7deed8840e54c0d10be5294cb4fc54dccab9bafb603ea13955ab84514a31bf9'}
EXTERNAL_PINS = {'Vibraimage_SDK/run/ViEngineAVX.dll': '29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f',
 'analysis/native_f6f9_time_windows_r58/stimulus.avi': '88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f',
 'portable/include/vibra/f1x.hpp': '2a8797adf72348191bd3f94909a369aa2c5aafc11f2fd0e4c4d3bb4d74c36004',
 'portable/src/default_stream.cpp': 'fd665714069db3bd91b5d98673addd94594343488bc48d634394e0d41b1023f6',
 'portable/src/f1x.cpp': '1b7e700d5594c00e4521e2e89567972f647c92076a5c53548cddbe2cd8507eb0',
 'portable/src/frame.cpp': '603f3a52fad4e8b07dd2c0a55bdcc02b61425dadb4a6d26e12a06425294a28c1'}
class AuditError(ValueError):
    pass

def require(ok, message):
    if not ok:
        raise AuditError(message)

def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def unpack_f32(code):
    return struct.unpack("<f", struct.pack("<I", code))[0]

def f32_bits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]

def check_pins(root, mapping, label):
    for rel, expected in mapping.items():
        p = root / rel
        require(p.is_file(), f"missing {label} {rel}")
        got = sha256(p)
        require(got == expected, f"{label} pin mismatch: {rel}")
    return len(mapping)

def words_field(row, key, count):
    words = row[key].split(",")
    require(len(words) == count and all(re.fullmatch(r"[0-9a-f]{8}", x) for x in words), f"invalid {key}")
    return words

def audit_root(root: Path, *, check_pin_values=True):
    root = Path(root).resolve()
    checked = 0
    if check_pin_values:
        checked += check_pins(root, {ARCHIVE + "/" + k: v for k, v in ARCHIVE_PINS.items()}, "archive")
        checked += check_pins(root, EXTERNAL_PINS, "external")
    archive = root / ARCHIVE
    lines = (archive / "avx_f1x_kernel_trace.tsv").read_text(encoding="utf-8").splitlines()
    require(lines and lines[0].split("\t") == TRACE_HEADER, "trace header mismatch")
    raw_rows = [line.split("\t") for line in lines[1:]]
    require(len(raw_rows) == 1018, "wrong trace row count")
    rows = [dict(zip(TRACE_HEADER, x)) for x in raw_rows]
    entries = []
    returns = []
    previous_qpc = -1
    for i,row in enumerate(rows):
        require(len(raw_rows[i]) == len(TRACE_HEADER), "trace field count")
        kind, call = int(row["kind"]), int(row["call"])
        require(kind == i % 2 and call == i // 2 and int(row["sequence"]) == i, "trace order/identity")
        require(int(row["width"]) == 640 and int(row["height"]) == 480, "snapshot dimensions")
        require(int(row["qpc"]) > previous_qpc, "QPC order")
        previous_qpc = int(row["qpc"])
        require(len(row["out_words_bits"].split(",")) == 12 and len(row["head_bits"].split(",")) == 8, "trace word layout")
        if kind == 0:
            entries.append(row)
            require(row["out_flags"] == "0" and row["gain_bits"] == "40800000" and row["threshold_bits"] == "41000000", "entry captured configuration")
            require(row["scale_gain_bits"] == "43770000" and row["range_count"] == "0", "scaling configuration")
            require((row["central_begin"], row["central_end"], row["range0"], row["range1"]) == ("160", "480", "0", "480"), "central range")
            require(int(row["current_ptr"]) != 0 and row["history_post_ptr"] == "0", "entry pointer")
            require(set(row["out_words_bits"].split(",")) == {"00000000"}, "nonzero entry outputs")
        else:
            returns.append(row)
            require(row["current_ptr"] == "0" and row["history_entry_ptr"] == "0" and int(row["history_post_ptr"]) != 0, "return pointer")
    require(len(entries) == len(returns) == 509, "call counts")
    require(all(entries[0][k] == e[k] for e in entries for k in ("rcx", "rdx", "rbp", "rsp")), "native call context changed")
    checks_passed = []
    saved = json.loads((archive / "replay_results.json").read_text(encoding="ascii"))
    require(saved["schema"] == "vibra.portable-f1x-native-kernel-replay-r96/v1", "replay schema")
    require(saved["kernel_input"] == "frozen actual native kernel current pointer snapshots; values unchanged", "replay input scope")
    require(saved["selected_calls"] == list(EXPECTED_CALLS) and len(saved["results"]) == 8, "replay selection")
    require(saved["portable_kernel_source"] == "portable/src/f1x.cpp", "replay kernel source")
    require(saved["portable_kernel_source_sha256"] == sha256(root / "portable/src/f1x.cpp"), "replay source SHA")
    require(saved["replay_source_sha256"] == sha256(archive / "portable_f1x_kernel_replay.cpp"), "replay vehicle source SHA")
    require(re.fullmatch(r"[0-9a-f]{64}", saved["replay_executable_sha256"]) is not None, "vehicle fingerprint shape")
    require(saved["matched_all_eight"] is True, "replay match summary")
    recorded_calls = []
    for item in saved["results"]:
        call = item["call"]
        recorded_calls.append(call)
        require(call in EXPECTED_CALLS, "unexpected selected call")
        native = words_field(returns[call], "out_words_bits", 12)
        require(item["native_words"] == native[:9], f"native words differ call {call}")
        own = item["independent_words"]
        require(len(own) == 9 and own == native[:9], f"independent words differ call {call}")
        require(item["sums_and_counts_equal"] is True and item["history_equal"] is True, f"replay checks flag {call}")
        counts = [int(x, 16) for x in native[5:9]]
        require(counts == [19040, 19040, 304640, 304640] and item["native_counts"] == counts, f"vector counts {call}")
        require(own[5:] == [f"{x:08x}" for x in counts], f"independent hex counts {call}")
        alive = unpack_f32(int(native[2], 16))
        evaluated = int(native[8], 16)
        ratio = f32_bits(alive / float(evaluated))
        want = f"{ratio:08x}"
        require(item["independent_ratio_bits"] == want and item["wrapper_ratio_from_native_words_bits"] == want, f"ratio mapping {call}")
    require(recorded_calls == list(EXPECTED_CALLS), "selected call ordinal order")
    # Validate raw snapshots and their provenance roles. Inputs are integral floats.
    input_summary = []
    for call in EXPECTED_CALLS:
        p = archive / f"native_kernel_input_{call}.f32"
        require(p.stat().st_size == 307200 * 4, f"input size {call}")
        values = struct.unpack("<307200f", p.read_bytes())
        require(all(math.isfinite(v) and v == int(v) and 0.0 <= v <= 255.0 for v in values), f"input not integral bytes {call}")
        input_summary.append({"call": call, "finite_integral_0_255": True, "distinct_values": len(set(values)), "first_sample": values[0]})
        after = archive / f"native_kernel_history_after_{call}.f32"
        require(after.stat().st_size == 307200 * 4, f"after history size {call}")
        if call > 0:
            before = archive / f"native_kernel_history_before_{call}.f32"
            require(before.stat().st_size == 307200 * 4, f"before history size {call}")
            require(before.read_bytes() != after.read_bytes(), f"history did not update {call}")
    require(not (archive / "native_kernel_history_before_0.f32").exists(), "call zero has implicit zero prior state")
    for left, right in zip(EXPECTED_CALLS[:5], EXPECTED_CALLS[1:5]):
        require((archive / f"native_kernel_history_after_{left}.f32").read_bytes() == (archive / f"native_kernel_history_before_{right}.f32").read_bytes(), f"contiguous history self-state {left}->{right}")
    # Link kernel outputs to raw native publications in the same child run.
    llines = (archive / "live.tsv").read_text(encoding="utf-8").splitlines()
    require(llines[0].split("\t") == LIVE_HEADER, "live header")
    target = [dict(zip(LIVE_HEADER, line.split("\t"))) for line in llines[1:] if line.split("\t")[2:4] == ["10009", "183"]]
    require(len(target) == 6017, "live target rows")
    runs = []
    for row in target:
        bits = int(row["bits"], 10)
        require(0 <= bits <= 0xffffffff, "live bits range")
        if bits and (not runs or runs[-1][0] != bits):
            runs.append([bits, 1])
        elif bits:
            runs[-1][1] += 1
    predicted = []
    for r in returns:
        w = words_field(r, "out_words_bits", 12)
        alive = unpack_f32(int(w[2], 16))
        denominator = float(int(w[8], 16))
        predicted.append(f32_bits(alive / denominator))
    pub = saved["native_publication"]
    require(len(runs) == 510 and len(predicted) == 509, "publication run count")
    require(sum(x[1] for x in runs) == 5971 == pub["nonzero_rows"], "nonzero rows")
    require([f"{x:08x}" for x in predicted] == pub["raw_patterns_hex"] == pub["run_bits_hex"][:509], "raw ratio sequence bits")
    require([f"{x[0]:08x}" for x in runs] == pub["run_bits_hex"] and [x[1] for x in runs] == pub["run_lengths"], "live run bits/lengths")
    require(predicted == [x[0] for x in runs[:509]], "kernel outputs differ from raw live publications")
    require(runs[-1][0] == 0x3c85c4a0 and runs[-1][0] not in predicted, "terminal value not raw")
    require(pub["live_target_rows"] == 6017 and pub["raw_runs"] == 509 and pub["raw_run_patterns_bit_equal"] == 509, "publication summary")
    return {
        "schema": "vibra.native-avx-f1x-kernel-audit-r96/v1",
        "scope": "read-only fixed Windows AVX capture, eight actual input/history replay snapshots, not an end-to-end native factor/histogram producer",
        "pins_checked": checked,
        "vendor_file": {"path": "Vibraimage_SDK/run/ViEngineAVX.dll", "sha256": EXTERNAL_PINS["Vibraimage_SDK/run/ViEngineAVX.dll"]},
        "stimulus": {"path": "analysis/native_f6f9_time_windows_r58/stimulus.avi", "sha256": EXTERNAL_PINS["analysis/native_f6f9_time_windows_r58/stimulus.avi"]},
        "trace": {"rows": len(rows), "entries": len(entries), "returns": len(returns), "first_input_bits": "3f5afcfd"},
        "replay_archive": {"results_sha256": ARCHIVE_PINS["replay_results.json"], "portable_source_sha256": saved["portable_kernel_source_sha256"], "replay_source_sha256": saved["replay_source_sha256"], "checked_calls": recorded_calls, "sums_and_counts_bit_equal": len(recorded_calls), "history_output_bytes_equal": len(recorded_calls), "ratio_mapping_bit_equal": len(recorded_calls)},
        "input_snapshots": input_summary,
        "contiguous_history_identity_0_through_4": True,
        "publications": {"target_rows": len(target), "nonzero_rows": sum(x[1] for x in runs), "raw_runs": len(predicted), "raw_run_patterns_bit_equal": len(predicted), "raw_patterns_first_five": pub["raw_patterns_hex"][:5], "last_raw": pub["raw_patterns_hex"][-1], "terminal": pub["terminal_bits_hex"], "terminal_is_raw": False},
        "limits": [
            "Only the observed Windows ViEngineAVX.dll configuration and eight selected calls were replayed; all other calls are not snapshotted.",
            "Native input arrays were captured at kernel entry; their production from pixels is not recovered or certified here.",
            "No vendor DLL is loaded or run by the baseline audit; no XML, M factors, report normalization or histH counts are produced.",
            "The production F1X kernel source is unchanged; this evidence does not make the upstream portable luminance chain native-equivalent."
        ],
    }

def verify_replay_exe(root, executable, saved):
    root = Path(root).resolve(); exe = Path(executable).resolve(); archive = root / ARCHIVE
    matched = history = 0
    # The scratch vehicle runs under the same workspace-write sandbox as the
    # repository. Its optional output is transient here, not archived evidence.
    scratch = root / "portable/build"
    with tempfile.TemporaryDirectory(prefix=".r96-replay-verify-", dir=scratch) as td:
        td = Path(td)
        for item in saved["results"]:
            call = item["call"]
            prior = "ZERO" if call == 0 else str(archive / f"native_kernel_history_before_{call}.f32")
            out = td / f"history_{call}.f32"
            proc = subprocess.run([str(exe), str(archive / f"native_kernel_input_{call}.f32"), prior, str(out)], capture_output=True, text=True, check=True)
            lines = proc.stdout.strip().splitlines()
            require(len(lines) == 2, "replay output lines")
            bits = [lines[0].split(k+"=")[1].split()[0] for k in ("sum_current", "sum_respond", "sum_alive", "sum_central", "sum_peripheral")]
            counts = [int(x) for x in lines[1].split("counts=")[1].split(" ratio=")[0].split(",")]
            bits = ["00000000" if b == "0" else b for b in bits]
            require(bits == [f"{int(x,16):08x}" for x in item["independent_words"][:5]], f"fresh sums {call}")
            require(counts == [19040,19040,304640,304640], f"fresh counts {call}")
            require(lines[1].split("ratio=")[1].strip() == item["independent_ratio_bits"], f"fresh ratio {call}")
            matched += 1
            require(out.read_bytes() == (archive / f"native_kernel_history_after_{call}.f32").read_bytes(), f"fresh history bytes {call}")
            history += 1
    return {"calls": matched, "history_bytes_equal": history}

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    ap.add_argument("--output", type=Path)
    ap.add_argument("--replay-exe", type=Path, help="optional separately compiled scratch replay executable")
    args = ap.parse_args()
    try:
        result = audit_root(args.root)
        print("OK vibra.native-avx-f1x-kernel-audit-r96/v1: " + " ".join(f"{k}={len(v['checked_calls'])}" for k,v in [("replay_equal",result["replay_archive"]),("history_equal",result["replay_archive"])]) + f" pins={result['pins_checked']} raw_runs={result['publications']['raw_runs']} terminal={result['publications']['terminal']}")
        if args.replay_exe:
            fresh = verify_replay_exe(args.root, args.replay_exe, json.loads((Path(args.root)/ARCHIVE/"replay_results.json").read_text(encoding="ascii")))
            print(f"FRESH_REPLAY calls={fresh['calls']} history_bytes_equal={fresh['history_bytes_equal']}")
        text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
        if args.output:
            args.output.write_text(text, encoding="utf-8")
        else:
            print(text, end="")
    except (AuditError, OSError, subprocess.SubprocessError, struct.error) as exc:
        print(f"AUDIT_REJECTED: {exc}")
        return 1
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
