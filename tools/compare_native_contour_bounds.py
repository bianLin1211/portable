"""Windows-only differential check for two native contour source branches.

This invokes only RVA 0x354250 with caller-owned buffers and explicit
configuration. It does not start the vendor engine or produce report XML.
"""

import argparse
import ctypes
import hashlib
import json
import random
import subprocess
from pathlib import Path

SCHEMA = "vibra.native-contour-bounds-compare/v1"
DLL_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
RVA = 0x354250


def make_cases():
    modes = [(0, width, height) for width in (1, 2, 3, 7, 15, 31, 32, 47, 63, 64)
             for height in (1, 2, 5, 16, 31, 32, 48, 63, 64)]
    fixed = [
        (1, 1), (2, 2), (2, 3), (3, 2), (3, 3), (7, 5), (31, 33),
        (32, 32), (33, 65), (64, 64), (65, 64), (95, 48), (95, 95),
        (96, 96), (127, 65), (319, 241), (320, 240), (640, 480),
        (720, 480), (1280, 720), (1920, 1080), (3840, 2160),
        (7680, 16), (16, 7680), (4097, 65), (3, 769),
    ]
    rng = random.Random("vibra.native-contour-bounds.r30.mode5")
    for _ in range(64):
        fixed.append((rng.randrange(1, 257), rng.randrange(1, 193)))
    return ([item for item in modes if item != (0, 64, 64)] +
            [(5, width, height) for width, height in fixed])


def portable_results(validator, cases):
    lines = ["%d %d %d" % (mode, width, height) for mode, width, height in cases]
    completed = subprocess.run(
        [str(validator), "--batch"], input="\n".join(lines) + "\n",
        text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise RuntimeError("portable validator failed: " + completed.stderr.strip())
    results = []
    for line, (_, _, height) in zip(completed.stdout.splitlines(), cases, strict=True):
        tokens = line.split()
        if not tokens or tokens[0] != "OK":
            raise RuntimeError("unexpected portable output: " + line)
        values = [int(value) for value in tokens[1:]]
        if len(values) != 1 + 4 * height:
            raise RuntimeError("wrong portable output length")
        center = values[0]
        left = values[1:1 + 2 * height]
        right = values[1 + 2 * height:]
        results.append((center, left, right))
    if len(results) != len(cases):
        raise RuntimeError("wrong number of portable results")
    return results


def native_results(dll, cases):
    digest = hashlib.sha256(dll.read_bytes()).hexdigest()
    if digest != DLL_SHA256:
        raise RuntimeError("unexpected ViEngine.dll SHA-256: " + digest)
    lib = ctypes.WinDLL(str(dll.resolve()))
    function = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p,
                                ctypes.c_int, ctypes.c_int)(
        ctypes.c_void_p(lib._handle).value + RVA)

    def put32(buffer, offset, value):
        ctypes.c_int32.from_address(ctypes.addressof(buffer) + offset).value = value

    def put64(buffer, offset, value):
        ctypes.c_uint64.from_address(ctypes.addressof(buffer) + offset).value = value

    results = []
    temporary = ctypes.create_string_buffer(0x40)
    for mode, width, height in cases:
        engine = ctypes.create_string_buffer(0x2000)
        config = ctypes.create_string_buffer(0x16000)
        frame = ctypes.create_string_buffer(0x1000)
        left = (ctypes.c_int32 * (2 * height))()
        right = (ctypes.c_int32 * (2 * height))()
        put64(frame, 8, ctypes.addressof(engine))
        put64(engine, 0x3f8, ctypes.addressof(config))
        put32(config, 0x1526c, mode)
        put32(frame, 0x58, 0)
        if mode == 0:
            # Give the native aligned scratch storage enough caller-owned
            # capacity, so it can populate the rectangular source extents
            # without calling a native heap allocator.
            raw = ctypes.create_string_buffer(0x20000)
            raw_address = ctypes.addressof(raw)
            put64(frame, 0x258, raw_address)
            put64(frame, 0x260, raw_address)
            put64(frame, 0x268, raw_address + ctypes.sizeof(raw))
            put64(frame, 0x278, 0)
        else:
            # Mode 5 retains the already provisioned output vector storage.
            put64(frame, 0x278, height)
        put64(frame, 0x1e8, ctypes.addressof(left))
        put64(frame, 0x1f0, ctypes.addressof(left))
        put64(frame, 0x1f8, ctypes.addressof(left) + ctypes.sizeof(left))
        put64(frame, 0x200, ctypes.addressof(right))
        put64(frame, 0x208, ctypes.addressof(right))
        put64(frame, 0x210, ctypes.addressof(right) + ctypes.sizeof(right))
        function(ctypes.addressof(frame), ctypes.addressof(temporary), width, height)
        center = ctypes.c_int32.from_address(ctypes.addressof(frame) + 0x60).value
        results.append((center, list(left), list(right)))
    return digest, results


def canonical(result):
    return json.dumps(result, separators=(",", ":")).encode()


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
    for index, ((mode, width, height), expected, actual) in enumerate(
            zip(cases, portable, native, strict=True)):
        if expected != actual:
            for row in range(height):
                if expected[1][2 * row:2 * row + 2] != actual[1][2 * row:2 * row + 2] or \
                        expected[2][2 * row:2 * row + 2] != actual[2][2 * row:2 * row + 2]:
                    raise RuntimeError(
                        "case %d mode%d %dx%d center expected=%r native=%r differs at row %d: "
                        "portable=%r/%r native=%r/%r" %
                        (index, mode, width, height, expected[0], actual[0], row,
                         expected[1][2 * row:2 * row + 2],
                         expected[2][2 * row:2 * row + 2],
                         actual[1][2 * row:2 * row + 2],
                         actual[2][2 * row:2 * row + 2]))
            raise RuntimeError("case %d mode%d %dx%d differs" % (index, mode, width, height))
        checks.append({
            "index": index, "mode": mode, "width": width, "height": height,
            "center": actual[0],
            "distinct_offsets": len({actual[0] - value
                                     for value in actual[1][0::2]}),
            "left_right_row_pairs_sha256": hashlib.sha256(canonical(actual)).hexdigest(),
        })
    evidence = {
        "schema": SCHEMA, "dll_sha256": digest, "rva": "0x354250",
        "branches": ["filterCONTOUR=0, both dimensions<=64 but not 64x64: rectangular source extents",
                     "filterCONTOUR=5: circular-arc source extents"],
        "cases": len(checks), "rows_total": sum(item["height"] for item in checks),
        "exact_center_left_right_and_row_indices": True,
        "scope": "explicit branches in caller-seeded buffers; not vendor engine or XML",
        "checks": checks,
    }
    if args.output is not None:
        args.output.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print("OK %s cases=%d mode0_rect=%d mode5_arcs=%d exact_center_left_right_row_indices=true rva=0x354250" %
          (SCHEMA, len(checks), sum(item["mode"] == 0 for item in checks),
           sum(item["mode"] == 5 for item in checks)))


if __name__ == "__main__":
    main()
