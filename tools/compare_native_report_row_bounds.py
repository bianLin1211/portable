"""Windows-only differential check for the isolated report row-bound helper.

The native function is called with caller-owned buffers. This does not start
the vendor engine or claim that synthetic source bounds produce report XML.
"""

import argparse
import ctypes
import hashlib
import json
import random
import subprocess
from pathlib import Path

SCHEMA = "vibra.native-report-row-bounds-compare/v1"
DLL_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
RVA = 0x354590
I32_MIN = -(1 << 31)
I32_MAX = (1 << 31) - 1


def make_cases():
    cases = [
        (64, 32, [10, 20, -1, 12, 13, 15], [50, 60, 70, 80, 90, 100]),
        (64, 32, [-1, 31, 30, 29, 31, 33], [100, 64, 65, 66, 63, 95]),
        (64, 32, [10], [50]),
        (64, 32, [-1], [50]),
        (64, 32, [1, 2, 3, 4], [63, 62, 61, 60]),
        (95, 48, [0, 20, -7], [95, 27, 80]),
        (32, 16, [1, 15, 10], [31, 17, 25]),
        (320, 160, [100, 70, 50, 80], [300, 200, 310, 290]),
        # Signed-int32 wrapping in the helper's comparisons.
        (0, 0, [0, -1, 1], [0, 1, -1]),
        (1, 0, [I32_MIN, I32_MAX, 0, 0], [I32_MIN, I32_MAX, I32_MAX, I32_MIN]),
        (I32_MAX // 2, I32_MAX, [I32_MIN, I32_MAX, 0],
         [I32_MIN, I32_MAX, I32_MIN]),
        (640, -640, [I32_MAX, 0, -1, 1], [I32_MAX, -1, 0, 1]),
    ]
    rng = random.Random("vibra.native-report-row-bounds.r29")
    widths = [0, 1, 15, 16, 31, 32, 33, 63, 64, 65, 95, 96, 319, 320,
              321, 640, 1920, 3840, 7680]
    for index in range(128):
        width = widths[index % len(widths)] if index < 64 else rng.randrange(1, 4097)
        rows = rng.randrange(1, 17)
        center = rng.randrange(-20, width + 21)
        margin = width // 32
        left = []
        right = []
        for _ in range(rows):
            if rng.randrange(8) == 0:
                left.append(rng.choice([I32_MIN, I32_MAX, -1, 0, center - margin - 1,
                                        center - margin, center - margin + 1]))
            else:
                left.append(rng.randrange(-width - 5, width + 6))
            if rng.randrange(8) == 0:
                right.append(rng.choice([I32_MIN, I32_MAX, -1, 0, center + margin - 1,
                                         center + margin, center + margin + 1]))
            else:
                right.append(rng.randrange(-width - 5, width + 6))
        cases.append((width, center, left, right))
    return cases


def portable_results(validator, cases):
    lines = []
    for width, center, left, right in cases:
        values = [len(left), width, center, *left, *right]
        lines.append(" ".join(str(value) for value in values))
    completed = subprocess.run(
        [str(validator), "--batch"], input="\n".join(lines) + "\n",
        text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise RuntimeError("portable validator failed: " + completed.stderr.strip())
    results = []
    for line, case in zip(completed.stdout.splitlines(), cases, strict=True):
        tokens = line.split()
        rows = len(case[2])
        if not tokens or tokens[0] != "OK":
            raise RuntimeError("unexpected portable validator output: " + line)
        values = [int(value) for value in tokens[1:]]
        if len(values) != 3 + 2 * rows:
            raise RuntimeError("unexpected portable validator output: " + line)
        results.append((values[0], values[1], values[2], values[3:3 + rows],
                        values[3 + rows:]))
    if len(results) != len(cases):
        raise RuntimeError("portable validator returned the wrong number of cases")
    return results


def native_results(dll, cases):
    digest = hashlib.sha256(dll.read_bytes()).hexdigest()
    if digest != DLL_SHA256:
        raise RuntimeError("unexpected ViEngine.dll SHA-256: " + digest)
    lib = ctypes.WinDLL(str(dll.resolve()))
    function = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p)(
        ctypes.c_void_p(lib._handle).value + RVA)

    def i32(buffer, offset):
        return ctypes.c_int32.from_address(ctypes.addressof(buffer) + offset).value

    def put32(buffer, offset, value):
        ctypes.c_int32.from_address(ctypes.addressof(buffer) + offset).value = value

    def put64(buffer, offset, value):
        ctypes.c_uint64.from_address(ctypes.addressof(buffer) + offset).value = value

    results = []
    for width, center, left, right in cases:
        rows = len(left)
        engine = ctypes.create_string_buffer(0x2000)
        config = ctypes.create_string_buffer(0x16000)
        frame = ctypes.create_string_buffer(0x400)
        destination = ctypes.create_string_buffer(0x600)
        source_left = (ctypes.c_int32 * (2 * rows))(
            *[value for bound in left for value in (bound, 0)])
        source_right = (ctypes.c_int32 * (2 * rows))(
            *[value for bound in right for value in (bound, 0)])
        out_left = (ctypes.c_int32 * rows)()
        out_right = (ctypes.c_int32 * rows)()
        put64(frame, 8, ctypes.addressof(engine))
        put64(engine, 0x3f8, ctypes.addressof(config))
        put32(config, 0x14fac, width)
        put32(config, 0x14fb0, rows)
        put32(frame, 0x60, center)
        put32(frame, 0x58, 0)
        put64(frame, 0x1e8, ctypes.addressof(source_left))
        put64(frame, 0x200, ctypes.addressof(source_right))
        put64(destination, 0x20, ctypes.addressof(out_left))
        put64(destination, 0x50, ctypes.addressof(out_right))
        function(ctypes.addressof(frame), ctypes.addressof(destination))
        results.append((i32(destination, 0x100), i32(destination, 0x60),
                        i32(destination, 0x64), list(out_left), list(out_right)))
    return digest, results


def canonical(result):
    center, last, first, left, right = result
    return json.dumps([center, last, first, left, right], separators=(",", ":")).encode()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dll", type=Path, required=True)
    parser.add_argument("--validator", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    cases = make_cases()
    portable = portable_results(args.validator, cases)
    digest, native = native_results(args.dll, cases)
    checks = []
    for index, ((width, center, left, right), expected, actual) in enumerate(
            zip(cases, portable, native, strict=True)):
        if expected != actual:
            raise RuntimeError(
                "case %d differs (width=%d center=%d): portable=%r native=%r" %
                (index, width, center, expected, actual))
        margin = width // 32
        valid_rows = sum(
            1 for value_l, value_r in zip(expected[3], expected[4], strict=True)
            if value_l > 0 and value_r > 0 and
            (((value_r - value_l + (1 << 31)) % (1 << 32)) - (1 << 31)) > margin)
        checks.append({
            "index": index, "rows": len(left), "width": width, "input_center": center,
            "output_center": actual[0], "last_valid_row": actual[1],
            "first_nonzero_valid_row": actual[2],
            "valid_rows": valid_rows,
            "canonical_output_sha256": hashlib.sha256(canonical(actual)).hexdigest(),
        })
    evidence = {
        "schema": SCHEMA, "dll_sha256": digest, "rva": "0x354590",
        "cases": len(checks),
        "rows_total": sum(item["rows"] for item in checks),
        "valid_rows_total": sum(item["valid_rows"] for item in checks),
        "exact_output_left": True, "exact_output_right": True,
        "exact_output_center": True, "exact_row_limits": True,
        "scope": "isolated native row-bound helper; caller-supplied source bounds; not XML",
        "checks": checks,
    }
    if args.output is not None:
        args.output.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print("OK %s cases=%d exact_output_left_right_center_limits=true rva=0x354590" %
          (SCHEMA, len(checks)))


if __name__ == "__main__":
    main()
