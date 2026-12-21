"""Windows-only differential check for native contour source generation.

The first path compares raw [left, right] row extents from RVA 0x357150.
The second checks the complete mode-0 RVA 0x354250 path for both dimensions
at most 64, including the nonlinear 64x64 case. Caller-owned memory only;
this tool neither starts the vendor engine nor emits report XML.
"""

import argparse
import ctypes
import hashlib
import json
import random
import subprocess
from pathlib import Path

SCHEMA = "vibra.native-contour-bounds-compare/v2"
DLL_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
RAW_RVA = 0x357150
SMALL_RVA = 0x354250
RAW_BYTES = 0x80000


def raw_cases():
    edge = (1, 2, 7, 31, 32, 33, 47, 63, 64, 65, 95, 127, 128)
    cases = [(width, height) for width in edge for height in edge]
    cases += [
        (32, 240), (64, 65), (65, 65), (96, 96), (127, 65),
        (320, 240), (319, 241), (640, 480), (720, 480), (1280, 720),
        (1920, 1080), (3840, 2160), (4097, 65), (7680, 16),
        (16, 7680), (7680, 128), (257, 129), (129, 257), (255, 479),
        (256, 480), (481, 719), (720, 721), (1080, 1081), (2160, 1082),
        (4096, 65), (65, 480), (639, 63), (64, 1025),
    ]
    rng = random.Random("vibra.native-contour-bounds.r31.vertical")
    for _ in range(80):
        cases.append((rng.randrange(1, 8193), rng.randrange(1, 769)))
    return cases


def small_cases():
    return [(width, height) for width in range(1, 65)
            for height in range(1, 65)]


def put32(buffer, offset, value):
    ctypes.c_int32.from_address(ctypes.addressof(buffer) + offset).value = value


def put64(buffer, offset, value):
    ctypes.c_uint64.from_address(ctypes.addressof(buffer) + offset).value = value


def get64(buffer, offset):
    return ctypes.c_uint64.from_address(ctypes.addressof(buffer) + offset).value


def canonical(value):
    return json.dumps(value, separators=(",", ":")).encode()


def portable_raw(validator, cases):
    lines = ["%d %d" % item for item in cases]
    completed = subprocess.run(
        [str(validator), "--batch-vertical"], input="\n".join(lines) + "\n",
        text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise RuntimeError("portable raw validator failed: " + completed.stderr.strip())
    results = []
    for line, (_, height) in zip(completed.stdout.splitlines(), cases, strict=True):
        tokens = line.split()
        if not tokens or tokens[0] != "OK" or len(tokens) != 1 + 2 * height:
            raise RuntimeError("unexpected portable raw output: " + line[:120])
        results.append(tuple(int(value) for value in tokens[1:]))
    if len(results) != len(cases):
        raise RuntimeError("wrong number of portable raw results")
    return results


def portable_small(validator, cases):
    lines = ["%d %d" % item for item in cases]
    completed = subprocess.run(
        [str(validator), "--batch-small"], input="\n".join(lines) + "\n",
        text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise RuntimeError("portable small validator failed: " + completed.stderr.strip())
    results = []
    for line, (_, height) in zip(completed.stdout.splitlines(), cases, strict=True):
        tokens = line.split()
        if not tokens or tokens[0] != "OK" or len(tokens) != 2 + 4 * height:
            raise RuntimeError("unexpected portable small output: " + line[:120])
        values = [int(value) for value in tokens[1:]]
        results.append((values[0], tuple(values[1:1 + 2 * height]),
                        tuple(values[1 + 2 * height:])))
    if len(results) != len(cases):
        raise RuntimeError("wrong number of portable small results")
    return results


def native_raw(lib, cases):
    function = ctypes.CFUNCTYPE(None, ctypes.c_void_p)(
        ctypes.c_void_p(lib._handle).value + RAW_RVA)
    frame = ctypes.create_string_buffer(0x1000)
    raw = ctypes.create_string_buffer(RAW_BYTES)
    raw_address = ctypes.addressof(raw)
    results = []
    for width, height in cases:
        ctypes.memset(frame, 0, ctypes.sizeof(frame))
        put32(frame, 0x50, width)
        put32(frame, 0x54, height)
        put64(frame, 0x258, raw_address)
        put64(frame, 0x260, raw_address)
        put64(frame, 0x268, raw_address + RAW_BYTES)
        put64(frame, 0x278, 0)
        function(ctypes.addressof(frame))
        count = get64(frame, 0x278)
        pointer = get64(frame, 0x270)
        if count != height or pointer < raw_address or \
                pointer + 8 * height > raw_address + RAW_BYTES:
            raise RuntimeError("native raw scratch metadata differs at %dx%d" %
                               (width, height))
        results.append(tuple((ctypes.c_int32 * (2 * height)).from_address(pointer)))
    return results


def native_small(lib, cases):
    function = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p,
                                ctypes.c_int, ctypes.c_int)(
        ctypes.c_void_p(lib._handle).value + SMALL_RVA)
    engine = ctypes.create_string_buffer(0x2000)
    config = ctypes.create_string_buffer(0x16000)
    frame = ctypes.create_string_buffer(0x1000)
    raw = ctypes.create_string_buffer(0x20000)
    temporary = ctypes.create_string_buffer(0x40)
    raw_address = ctypes.addressof(raw)
    results = []
    for width, height in cases:
        ctypes.memset(frame, 0, ctypes.sizeof(frame))
        left = (ctypes.c_int32 * (2 * height))()
        right = (ctypes.c_int32 * (2 * height))()
        put64(frame, 8, ctypes.addressof(engine))
        put64(engine, 0x3f8, ctypes.addressof(config))
        put32(config, 0x1526c, 0)
        put32(frame, 0x58, 0)
        put64(frame, 0x258, raw_address)
        put64(frame, 0x260, raw_address)
        put64(frame, 0x268, raw_address + ctypes.sizeof(raw))
        put64(frame, 0x278, 0)
        put64(frame, 0x1e8, ctypes.addressof(left))
        put64(frame, 0x1f0, ctypes.addressof(left))
        put64(frame, 0x1f8, ctypes.addressof(left) + ctypes.sizeof(left))
        put64(frame, 0x200, ctypes.addressof(right))
        put64(frame, 0x208, ctypes.addressof(right))
        put64(frame, 0x210, ctypes.addressof(right) + ctypes.sizeof(right))
        function(ctypes.addressof(frame), ctypes.addressof(temporary), width, height)
        center = ctypes.c_int32.from_address(ctypes.addressof(frame) + 0x60).value
        results.append((center, tuple(left), tuple(right)))
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dll", type=Path, required=True)
    parser.add_argument("--validator", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    digest = hashlib.sha256(args.dll.read_bytes()).hexdigest()
    if digest != DLL_SHA256:
        raise RuntimeError("unexpected ViEngine.dll SHA-256: " + digest)
    lib = ctypes.WinDLL(str(args.dll.resolve()))

    raw = raw_cases()
    expected_raw = portable_raw(args.validator, raw)
    actual_raw = native_raw(lib, raw)
    checks = []
    for index, ((width, height), expected, actual) in enumerate(
            zip(raw, expected_raw, actual_raw, strict=True)):
        if expected != actual:
            for row in range(height):
                if expected[2 * row:2 * row + 2] != actual[2 * row:2 * row + 2]:
                    raise RuntimeError(
                        "raw case %d %dx%d differs at row %d: portable=%r native=%r" %
                        (index, width, height, row, expected[2 * row:2 * row + 2],
                         actual[2 * row:2 * row + 2]))
            raise RuntimeError("raw case %d %dx%d differs" % (index, width, height))
        checks.append({
            "index": index, "width": width, "height": height,
            "kind": "rectangle" if width < 64 or height < 64 else "nonlinear",
            "pairs_sha256": hashlib.sha256(canonical(actual)).hexdigest(),
        })

    small = small_cases()
    expected_small = portable_small(args.validator, small)
    actual_small = native_small(lib, small)
    for index, ((width, height), expected, actual) in enumerate(
            zip(small, expected_small, actual_small, strict=True)):
        if expected != actual:
            for row in range(height):
                if expected[1][2 * row:2 * row + 2] != actual[1][2 * row:2 * row + 2] or \
                        expected[2][2 * row:2 * row + 2] != actual[2][2 * row:2 * row + 2]:
                    raise RuntimeError(
                        "small case %d %dx%d center expected=%r native=%r differs at row %d: "
                        "portable=%r/%r native=%r/%r" %
                        (index, width, height, expected[0], actual[0], row,
                         expected[1][2 * row:2 * row + 2],
                         expected[2][2 * row:2 * row + 2],
                         actual[1][2 * row:2 * row + 2],
                         actual[2][2 * row:2 * row + 2]))
            raise RuntimeError("small case %d %dx%d differs" % (index, width, height))

    evidence = {
        "schema": SCHEMA, "dll_sha256": digest,
        "raw_vertical": {
            "rva": hex(RAW_RVA), "cases": len(raw),
            "rows_total": sum(height for _, height in raw),
            "rectangle_cases": sum(width < 64 or height < 64 for width, height in raw),
            "nonlinear_cases": sum(width >= 64 and height >= 64 for width, height in raw),
            "exact_left_right_pairs": True, "checks": checks,
        },
        "mode0_small": {
            "rva": hex(SMALL_RVA), "width_range": [1, 64], "height_range": [1, 64],
            "cases": len(small), "rows_total": sum(height for _, height in small),
            "nonlinear_case": [64, 64], "exact_center_left_right_row_indices": True,
            "results_sha256": hashlib.sha256(canonical(actual_small)).hexdigest(),
        },
        "scope": "explicit branches in caller-owned buffers; not vendor engine initialization or XML",
    }
    if args.output is not None:
        args.output.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print("OK %s raw_cases=%d raw_rows=%d small_cases=%d small_rows=%d "
          "exact_raw_pairs=true exact_small=true rvas=0x357150,0x354250" %
          (SCHEMA, len(raw), evidence["raw_vertical"]["rows_total"],
           len(small), evidence["mode0_small"]["rows_total"]))


if __name__ == "__main__":
    main()
