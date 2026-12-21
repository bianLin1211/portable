"""Windows-only differential test of the isolated report histogram entries.

The vendor DLL is loaded read-only. Calls target only the reconstructed leaf
RVAs with caller-owned buffers; no vendor initialization, output, or file
modification occurs. This is not an end-to-end report/XML comparison.
"""
from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import math
import random
import struct
import subprocess
from pathlib import Path


DLL_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
RVA_F = 0x387030
RVA_N_FLOAT_WORD = 0x387430
RVA_N_COUNT = 0x387500
SCHEMA = "vibra.native-report-histogram-compare/v2"


def f32bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def bits_float(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def same32(got: float, expected: float) -> bool:
    return f32bits(got) == f32bits(expected)


def parse_line(line: str):
    fields = line.split()
    if len(fields) != 261 or fields[0] != "OK":
        raise ValueError("unexpected validator output")
    return [int(x) for x in fields[1:257]], float.fromhex(fields[257]), float.fromhex(fields[258]), int(fields[259]), int(fields[260])


def make_f_cases():
    rng = random.Random(0x264500)
    fixed = [
        [0.49, -0.51, -1.6],
        [0.49, 0.5, 0.5, 255.9],
        [-1.5, -0.5, 0.0, 0.5, 1.49, 1.5, 254.49, 254.5, 255.4, 300.2],
        [0.0, -0.0, -0.50000006, -0.49999997, 0.49999997, 0.50000006],
        [254.49998, 254.49998, 254.5, 254.5, 255.49998, 255.5],
        [100.0] * 257,
    ]
    boundaries = []
    for k in range(0, 260, 7):
        for delta in (-2, -1, 0, 1, 2):
            boundaries.append(bits_float(f32bits(float(k) + 0.5) + delta))
    fixed.append(boundaries)
    cases = []
    for values in fixed:
        cases.append((0, values))
    for i, count in enumerate([1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 63, 64, 127, 256, 1000]):
        values = [rng.uniform(-4.0, 400.0) for _ in range(count)]
        cases.append((0 if i % 2 == 0 else 7 + i * 13, values))
    return cases


def make_n_cases():
    rng = random.Random(0x264501)
    fs = []
    fs.extend([0.0, -0.0, -0.1, 0.49999997, 0.5, 1.4999999, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5,
               254.5, 255.5, 300.0, 65535.499, 65536.0, 70000.0, 98303.0,
               float("inf"), float("-inf"), float("nan"), bits_float(0x7FC12345), 1.0e20])
    fs.extend(bits_float(f32bits(k + 0.5) + d) for k in range(0, 512, 17) for d in (-1, 0, 1))
    cases = []
    for start in range(0, len(fs), 16):
        chunk = fs[start:start + 16]
        while len(chunk) % 8:
            chunk.append(0.0)
        cases.append([f32bits(x) for x in chunk])
    for count in [8, 16, 24, 64, 256, 1024, 4096]:
        bits = []
        for i in range(count):
            value = rng.uniform(0.0, 255.6) if i % 4 else rng.choice([0.5, 1.5, 2.5, 127.5, 255.5, 65536.0, 70000.5])
            bits.append(f32bits(value))
        cases.append(bits)
    return cases


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--dll", type=Path, required=True)
    parser.add_argument("--validator", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if not hasattr(ctypes, "WinDLL"):
        raise RuntimeError("this differential runner requires Windows ctypes.WinDLL")
    digest = hashlib.sha256(args.dll.read_bytes()).hexdigest()
    if digest != DLL_SHA256:
        raise RuntimeError("vendor DLL fingerprint does not match the pinned analysis sample")
    # Load only the pinned, already-inspected DLL. No exported vendor API is called.
    dll = ctypes.WinDLL(str(args.dll.resolve()))
    base = dll._handle
    if not base:
        raise RuntimeError("unable to obtain in-memory DLL base")
    f_type = ctypes.CFUNCTYPE(None, ctypes.c_int32, ctypes.c_void_p, ctypes.c_int32,
                              ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                              ctypes.c_void_p, ctypes.c_void_p)
    float_word_type = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int32)
    count_type = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int32)
    native_f = f_type(base + RVA_F)
    native_float_words = float_word_type(base + RVA_N_FLOAT_WORD)
    native_count = count_type(base + RVA_N_COUNT)
    f_cases, n_cases = make_f_cases(), make_n_cases()
    batch = []
    for offset, values in f_cases:
        batch.append("FA %d %d %s" % (len(values), offset, " ".join("%08x" % f32bits(x) for x in values)))
    for values in n_cases:
        batch.append("NA %d 0 %s" % (len(values), " ".join("%08x" % x for x in values)))
    completed = subprocess.run([str(args.validator), "--batch"], input="\n".join(batch) + "\n",
                               text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise RuntimeError("validator rejected batch: " + completed.stderr.strip())
    lines = completed.stdout.splitlines()
    if not lines or lines[-1] != "CASES %d" % len(batch):
        raise RuntimeError("validator batch count mismatch")
    outputs = [parse_line(line) for line in lines[:-1]]
    f_count = len(f_cases)
    native_f_counts = (ctypes.c_uint32 * 256)()
    for index, (offset, values) in enumerate(f_cases):
        inp = (ctypes.c_float * len(values))(*values)
        total, maximum = ctypes.c_float(), ctypes.c_float()
        max_index, processed = ctypes.c_int32(-777), ctypes.c_int32(-777)
        native_f(offset, inp, len(values), ctypes.byref(total), ctypes.byref(maximum),
                 ctypes.byref(max_index), ctypes.byref(processed), native_f_counts)
        got_counts, got_sum, got_max, got_index, got_processed = outputs[index]
        if (got_counts != list(native_f_counts) or not same32(got_sum, total.value) or
                not same32(got_max, maximum.value) or got_index != max_index.value or
                got_processed != processed.value):
            raise RuntimeError("F mismatch at case %d" % index)
    native_n_counts = (ctypes.c_uint32 * 256)()
    for offset_index, raw_bits in enumerate(n_cases):
        inp = (ctypes.c_uint32 * len(raw_bits))(*raw_bits)
        words = (ctypes.c_int16 * len(raw_bits))()
        native_float_words(inp, words, len(raw_bits))
        # This guard ensures the native counting leaf will only index [0, 255].
        if any(x < 0 for x in words):
            raise RuntimeError("native conversion produced an unsupported negative word")
        native_count(native_n_counts, words, len(raw_bits))
        got_counts, got_sum, got_max, got_index, got_processed = outputs[f_count + offset_index]
        if (got_counts != list(native_n_counts) or got_sum != 0.0 or got_max != 0.0 or
                got_index != 0 or got_processed != 0):
            raise RuntimeError("N mismatch at case %d" % offset_index)
    result = {
        "schema": SCHEMA,
        "dll_sha256": digest,
        "rvAs": {"f_entries": hex(RVA_F), "n_float_to_signed_word": hex(RVA_N_FLOAT_WORD),
                 "n_count": hex(RVA_N_COUNT)},
        "cases": {"f": len(f_cases), "n": len(n_cases), "samples_f": sum(len(x[1]) for x in f_cases),
                  "samples_n": sum(len(x) for x in n_cases)},
        "exact": {"f_256_counts": True, "f_sum_binary32_bits": True, "f_maximum_binary32_bits": True,
                  "f_maximum_index": True, "f_processed": True, "n_256_counts": True,
                  "n_intermediate_signed_words_nonnegative": True},
        "accumulation": ["both native count arrays are cleared once, then persist across sequential cases",
                         "portable FA and NA accumulate into matching initially-zero arrays",
                         "F sum, maximum, index and processed describe the last call only"],
        "limits": ["entry functions only, not per-frame orchestration, report-window aggregation or XML serialization",
                   "N compared only on valid nonnegative-word inputs accepted by the safe portable API",
                   "F compared only on finite signed-int32-convertible biased samples with finite sums"],
    }
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8")
    print("OK %s F=%d N=%d exact_cumulative_counts=both F_fields=bits_or_int exact" %
          (SCHEMA, len(f_cases), len(n_cases)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
