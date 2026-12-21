"""Native-vs-C++ differential test for one validated high-mode producer pass.

Only the pinned vendor DLL's RVA 0x392690 is called, with caller-owned buffers.
No vendor initialization, channel selection, report accumulation or XML output
is involved. The portable validator receives only the case inputs and computes
all three 256-bin arrays itself.
"""
import argparse
import ctypes
import hashlib
import json
import struct
import subprocess
from pathlib import Path

DLL_SHA = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
SCHEMA = "vibra.native-report-row-histograms-compare/v1"
RVA = 0x392690


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def bits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def make_cases():
    specs = [
        (4, 16, 4, [1, 2, 3, 0], [10, 12, 15, 16], 0.0),
        (1, 8, 1, [0], [7], 0.1),
        (5, 24, 9, [8, 0, 4, 7, 1], [10, 23, 17, 12, 22], 0.25),
        (2, 32, 30, [29, 0], [32, 31], 0.75),
        (2, 16, 5, [-1, 4], [6, -1], 1.5),
        (7, 24, 13, [0, 1, 3, 7, 12, 11, 2], [14, 15, 18, 23, 17, 16, 15], 3.0),
        (6, 16, 3, [0, 2, 0, 2, 1, 2], [15, 4, 7, 14, 10, 8], 2.0),
    ]
    result = []
    # First seven reproduce the Round 28 input families.
    for c, (rows, width, split, p, q, start) in enumerate(specs):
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
        result.append({"name": "r28-%d" % c, "rows": rows, "width": width, "split": split,
                       "p": p, "q": q, "values": rows_data})
    # Additional boundary cases: no F segments at all; right bound == width;
    # stop <= base; split == 1; last column as a left bound; and a wider
    # deterministic mixed corpus. Widths stay on the original aligned-row
    # fixture grid (multiples of eight) to avoid SIMD overreads in the probe.
    extra = [
        ("ties-and-double-bias", 2, 16, 14, [0, 0], [16, 16],
         [[0.0, 0.49, 0.5, 1.49, 1.5, 2.5, 3.5, 4.5, 10.0, 20.0, 30.0, 40.0, 50.0, 60.0, 254.0, 300.0],
          [0.25, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 255.5, 300.0]]),
        ("inverted-and-excluded", 3, 16, 2, [15, 0, -1], [2, 16, -1],
         [[0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.2, 1.3, 1.4, 1.5],
          [1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5, 8.5, 9.5, 10.5, 11.5, 12.5, 13.5, 14.5, 15.5, 16.5],
          [5.0, 15.0, 25.0, 35.0, 45.0, 55.0, 65.0, 75.0, 85.0, 95.0, 105.0, 115.0, 125.0, 135.0, 145.0, 155.0]]),
        ("split-one-last-left", 3, 16, 1, [0, 15, 3], [16, 16, 16],
         [[0.0, 0.49, 0.5, 1.49, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5, 8.5, 9.5, 10.5, 11.5, 12.5],
          [13.5, 14.5, 15.5, 16.5, 17.5, 18.5, 19.5, 20.5, 21.5, 22.5, 23.5, 24.5, 25.5, 26.5, 27.5, 28.5],
          [29.5, 30.5, 31.5, 32.5, 33.5, 34.5, 35.5, 36.5, 37.5, 38.5, 39.5, 40.5, 41.5, 42.5, 43.5, 44.5]]),
        ("no-positive-f-reversed-p-zero-q", 1, 8, 4, [6], [4],
         [[0.2, 1.4, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5]]),
        ("no-positive-f-zero-p-zero-q", 1, 8, 4, [4], [4],
         [[0.2, 1.4, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5]]),
        ("no-positive-f-zero-p-reversed-q", 1, 8, 4, [4], [0],
         [[0.2, 1.4, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5]]),
        ("no-positive-f-reversed-p-and-q", 1, 8, 4, [5], [1],
         [[0.2, 1.4, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5]]),
    ]
    for name, rows, width, split, p, q, values in extra:
        result.append({"name": name, "rows": rows, "width": width, "split": split,
                       "p": p, "q": q, "values": [[f32(x) for x in row] for row in values]})
    rows, width, split = 6, 24, 12
    p = [-1 if r % 3 == 0 else (r * 7) % width for r in range(rows)]
    q = [-1 if r % 5 == 4 else (r * 11 + r) % (width + 1) for r in range(rows)]
    values = [[f32(((r * 37 + col * 13 + 11) % 3001) / 10.0)
               for col in range(width)] for r in range(rows)]
    result.append({"name": "wide-mixed", "rows": rows, "width": width, "split": split,
                   "p": p, "q": q, "values": values})
    return result


def run_portable(validator, cases):
    lines = [str(len(cases))]
    for case in cases:
        lines.append("%d %d %d" % (case["rows"], case["width"], case["split"]))
        for r in range(case["rows"]):
            raw = " ".join("%08x" % bits(x) for x in case["values"][r])
            lines.append("%d %d %s" % (case["p"][r], case["q"][r], raw))
    proc = subprocess.run([str(validator), "--batch"], input="\n".join(lines) + "\n",
                          text=True, capture_output=True, check=False)
    if proc.returncode:
        raise RuntimeError("portable validator failed: " + proc.stderr.strip())
    outputs = proc.stdout.splitlines()
    if len(outputs) != len(cases):
        raise RuntimeError("portable validator output count mismatch")
    result = []
    for line in outputs:
        tokens = line.split()
        if len(tokens) != 769 or tokens[0] != "OK":
            raise ValueError("unexpected portable validator output")
        counts = [int(x) for x in tokens[1:]]
        result.append((counts[:256], counts[256:512], counts[512:]))
    return result


def run_native(fn, case):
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
        return ptr, length

    locations = [published(off) for off in (0x3b8, 0x358, 0x328)]
    if any(not ptr or length != 256 for ptr, length in locations):
        raise RuntimeError("unexpected native publication for %s: %r" % (case["name"], locations))
    return tuple(list((ctypes.c_uint32 * 256).from_address(ptr)) for ptr, _ in locations)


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
    cases = make_cases()
    portable = run_portable(args.validator, cases)
    observed = []
    for case, expected in zip(cases, portable):
        native = run_native(fn, case)
        names = ("F_aux", "N_raw", "N_used")
        for label, wanted, got in zip(names, expected, native):
            if wanted != got:
                raise RuntimeError("%s %s mismatch: %s" % (
                    case["name"], label, [(i, a, b) for i, (a, b) in enumerate(zip(got, wanted)) if a != b]))
        observed.append({
            "name": case["name"], "rows": case["rows"], "width": case["width"],
            "split": case["split"], "left": case["p"], "right": case["q"],
            "sample_sha256": hashlib.sha256(
                b"".join(struct.pack("<I", bits(v)) for row in case["values"] for v in row)).hexdigest(),
            "F_aux": [[i, value] for i, value in enumerate(native[0]) if value],
            "N_raw": [[i, value] for i, value in enumerate(native[1]) if value],
            "N_used": [[i, value] for i, value in enumerate(native[2]) if value],
            "entry_totals": [sum(arr) for arr in native],
        })
    result = {
        "schema": SCHEMA, "dll_sha256": digest, "rva": hex(RVA),
        "cases": len(cases), "rows_total": sum(c["rows"] for c in cases),
        "samples_total": sum(c["rows"] * c["width"] for c in cases),
        "exact_f_aux_counts": True, "exact_n_raw_counts": True, "exact_n_used_bin_counts": True,
        "mode": "high-mode worker row producer", "config_coefficient_branch": 0,
        "observed": observed,
        "limits": [
            "Caller-owned inputs and buffers; fixed vendor producer RVA only.",
            "Samples finite in [0,300]; width>=3; left is -1 or [0,width-1]; right is -1 or [0,width]; split in [1,width-2]; empty/reversed ranges are allowed.",
            "The portable C++ function computes all three arrays from case inputs; it is not fed native outputs.",
            "All three published arrays have bin zero cleared after counting.",
            "No vendor initialization, channel selection, report-window accumulation or XML output.",
        ],
    }
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(text, encoding="utf-8")
    print("OK %s cases=%d rows_total=%d samples_total=%d exact_f_aux_n_raw_n_used=true rva=0x392690" %
          (SCHEMA, len(cases), result["rows_total"], result["samples_total"]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
