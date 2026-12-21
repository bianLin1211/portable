"""Windows-only differential test of one native high-mode row-producer pass.

The pinned vendor DLL is loaded read-only. The probe supplies caller-owned
worker/config/source buffers and invokes only RVA 0x392690. No vendor init,
engine run, report writer, or file mutation is involved. This does not prove
which engine channel/mode the old reports selected or their window totals.
"""
import argparse
import ctypes
import hashlib
import json
import math
import struct
import subprocess
from pathlib import Path

DLL_SHA = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
SCHEMA = "vibra.native-report-histogram-producer-compare/v1"
RVA = 0x392690

def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]

def bits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]

def parse(line):
    fields = line.split()
    if len(fields) != 261 or fields[0] != "OK":
        raise ValueError("unexpected portable validator output")
    return ([int(x) for x in fields[1:257]], float.fromhex(fields[257]),
            float.fromhex(fields[258]), int(fields[259]), int(fields[260]))

def cases():
    result = []
    for c, (rows, width, split, p, q, start) in enumerate([
        (4, 16, 4, [1, 2, 3, 0], [10, 12, 15, 16], 0.0),
        (1, 8, 1, [0], [7], 0.1),
        (5, 24, 9, [8, 0, 4, 7, 1], [10, 23, 17, 12, 22], 0.25),
        (2, 32, 30, [29, 0], [32, 31], 0.75),
        (2, 16, 5, [-1, 4], [6, -1], 1.5),
        (7, 24, 13, [0, 1, 3, 7, 12, 11, 2], [14, 15, 18, 23, 17, 16, 15], 3.0),
        (6, 16, 3, [0, 2, 0, 2, 1, 2], [15, 4, 7, 14, 10, 8], 2.0),
    ]):
        rows_data = []
        for r in range(rows):
            row = []
            for col in range(width):
                if c == 1:
                    v = [0.2, 0.5, 1.4, 1.5, 2.5, 3.5, 254.5, 255.5][col]
                elif c == 2:
                    v = [0.2, 0.49, 0.5, 0.6, 1.49, 1.5, 1.6, 2.5, 3.5][(r * 3 + col) % 9]
                else:
                    v = ((r * 31 + col * 17 + c * 11) % 257) * (0.2 + c * 0.075) + start
                row.append(f32(min(v, 300.0)))
            rows_data.append(row)
        result.append({"rows": rows, "width": width, "split": split, "p": p, "q": q,
                       "values": rows_data})
    return result

def portable_counts(validator, case):
    lines = []
    for row in case["values"]:
        raw = " ".join("%08x" % bits(x) for x in row)
        lines.append("NA %d 0 %s" % (len(row), raw))
    for r, row in enumerate(case["values"]):
        split = case["split"]
        for base, stop in ((case["p"][r], split), (split, case["q"][r])):
            base, stop = ctypes.c_int32(base).value, ctypes.c_int32(stop).value
            if base >= 0 and stop > base:
                segment = row[base:stop]
                lines.append("FA %d %d %s" % (len(segment), base,
                             " ".join("%08x" % bits(x) for x in segment)))
    proc = subprocess.run([str(validator), "--batch"], input="\n".join(lines) + "\n",
                          text=True, capture_output=True, check=False)
    if proc.returncode:
        raise RuntimeError("portable validator failed: " + proc.stderr.strip())
    outputs = proc.stdout.splitlines()
    if len(outputs) != len(lines) + 1:
        raise RuntimeError("portable validator batch count mismatch")
    parsed = [parse(x) for x in outputs[:-1]]
    n_lines = parsed[:len(case["values"])]
    f_lines = parsed[len(case["values"]):]
    fcounts = f_lines[-1][0] if f_lines else [0] * 256
    ncounts = n_lines[-1][0] if n_lines else [0] * 256
    used = [0] * 256
    half = f32(0.5)
    for line in f_lines:
        maximum = line[2]
        biased = f32(maximum - half) if maximum < 0.0 else f32(maximum + half)
        index = max(0, min(255, math.trunc(biased)))
        used[index] += 1
    fcounts[0] = 0
    ncounts[0] = 0
    used[0] = 0
    return fcounts, ncounts, used

def native_counts(fn, case):
    rows, width, split = case["rows"], case["width"], case["split"]
    worker = ctypes.create_string_buffer(0x4000)
    engine = ctypes.create_string_buffer(0xa0000)
    config = ctypes.create_string_buffer(0x17000)
    record = ctypes.create_string_buffer(0x1000)
    desc = ctypes.create_string_buffer(0x100)
    scratch = ctypes.create_string_buffer(rows * 0x68)
    src = (ctypes.c_float * ((3 * rows + rows) * width))()
    left = (ctypes.c_uint32 * rows)(*case["p"])
    right = (ctypes.c_uint32 * rows)(*case["q"])

    def qword(buf, off, value):
        ctypes.c_uint64.from_buffer(buf, off).value = value

    def dword(buf, off, value):
        ctypes.c_int32.from_buffer(buf, off).value = value

    def addr(buf):
        return ctypes.addressof(buf)

    qword(worker, 8, addr(engine))
    qword(worker, 0x10, addr(config))
    qword(engine, 0x1050, addr(desc))
    qword(engine, 0x1068, addr(record))
    dword(config, 0x14fac, width)
    dword(config, 0x14fb0, rows)
    dword(config, 0x16c3c, 0)
    qword(desc, 0x28, addr(src))
    dword(desc, 0x38, 1)
    qword(record, 0x230, addr(left))
    qword(record, 0x260, addr(right))
    qword(record, 0x298, addr(scratch))
    dword(record, 0x2a0, rows)
    dword(record, 0x310, split)
    for r, row in enumerate(case["values"]):
        start = 3 * rows + r * width
        for col, value in enumerate(row):
            src[start + col] = value
    fn(addr(worker), 0, 1, 0)

    def published(off):
        ptr = ctypes.c_uint64.from_buffer(record, off + 0x20).value
        length = ctypes.c_uint64.from_buffer(record, off + 0x28).value
        if not ptr or length != 256:
            raise RuntimeError("unexpected native published length at %#x: %r" % (off, length))
        return list((ctypes.c_uint32 * 256).from_address(ptr))

    return published(0x3b8), published(0x358), published(0x328)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dll", type=Path, required=True)
    parser.add_argument("--validator", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if not hasattr(ctypes, "WinDLL"):
        raise RuntimeError("this probe requires Windows")
    digest = hashlib.sha256(args.dll.read_bytes()).hexdigest()
    if digest != DLL_SHA:
        raise RuntimeError("vendor DLL fingerprint does not match pinned sample")
    dll = ctypes.WinDLL(str(args.dll.resolve()))
    fn = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int, ctypes.c_int,
                          ctypes.c_int)(dll._handle + RVA)
    checked = []
    for index, case in enumerate(cases()):
        expected_f, expected_n, expected_used = portable_counts(args.validator, case)
        native_f, native_n, native_used = native_counts(fn, case)
        if (native_f != expected_f or native_n != expected_n or
                native_used != expected_used):
            raise RuntimeError("mismatch case %d: F %s rawN %s usedN %s" % (
                index,
                [(i, a, b) for i, (a, b) in enumerate(zip(native_f, expected_f)) if a != b],
                [(i, a, b) for i, (a, b) in enumerate(zip(native_n, expected_n)) if a != b],
                [(i, a, b) for i, (a, b) in enumerate(zip(native_used, expected_used)) if a != b]))
        checked.append({"rows": case["rows"], "width": case["width"], "split": case["split"],
                        "f_entries": sum(native_f), "n_raw_entries_after_bin0_clear": sum(native_n),
                        "n_used_bin_entries": sum(native_used),
                        "native_f_nonzero": [[i, x] for i, x in enumerate(native_f) if x],
                        "native_n_raw_nonzero": [[i, x] for i, x in enumerate(native_n) if x],
                        "native_n_used_nonzero": [[i, x] for i, x in enumerate(native_used) if x]})
    result = {"schema": SCHEMA, "dll_sha256": digest, "rva": hex(RVA),
              "cases": len(checked), "exact_f_aux_counts": True, "exact_n_raw_counts": True,
              "exact_n_used_bin_counts": True,
              "mode": "high-mode worker row producer", "config_coefficient_branch": 0,
              "observed": checked,
              "limits": ["Caller-owned inputs and buffers; fixed vendor producer RVA only.",
                         "Inputs nonnegative and bounded, accepted by portable N safe domain.",
                         "All three published arrays have index 0 cleared by the producer after accumulation.",
                         "High-mode N used-bin prediction consumes portable F maximum fields and the producer's half-away-from-zero integer clamp.",
                         "No vendor initialization, channel selection, report window accumulation or XML output."]}
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8")
    print("OK %s cases=%d exact_f_aux_n_raw_n_used=true rva=0x392690" %
          (SCHEMA, len(checked)))
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
