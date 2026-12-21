"""Windows-only differential check for native contour mode-3 mask bounds.

The native target is RVA 0x354250 with filterCONTOUR=3 and slot zero, which
reaches RVA 0x356790. Masks are supplied by the caller in row-major signed
16-bit layout. This checks a bounds leaf, not segmentation quality, the
vendor engine, agreement with report XML, or all contour configurations.
"""

import argparse
import ctypes
import hashlib
import json
import random
import subprocess
import tempfile
from array import array
from collections import Counter
from pathlib import Path

SCHEMA = "vibra.native-contour-mode3-compare/v1"
DLL_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
RVA = 0x354250
GENERATOR_RVA = 0x356790


def structured_height(width):
    return (width + 4) if width >= 2 else 4


def make_cases():
    cases = [(width, structured_height(width), "scan_boundaries", "structured")
             for width in range(1, 130)]
    widths = [2, 3, 4, 5, 6, 7, 8, 9, 15, 16, 31, 32, 47, 63, 64, 65, 95,
              127, 128, 129, 191, 255, 256, 257, 320, 321, 639, 640, 641]
    for width in widths:
        for height in (1, 2, 7, 23):
            cases.append((width, height, "dense_random",
                          "vibra.mode3.random.%dx%d" % (width, height)))
    for width, height in ((320, 240), (640, 480), (1280, 720), (1920, 1080)):
        cases.append((width, height, "sparse_typical",
                      "vibra.mode3.typical.%dx%d" % (width, height)))
    return cases


def make_mask(width, height, group, pattern):
    if group == "scan_boundaries":
        rows = [([], 0), (list(range(width)), -32768), ([0], 32767)]
        if width >= 2:
            rows.append(([1], -32768))
        for column in range(width):
            rows.append(([column], 32767 if column % 2 == 0 else -32768))
        mask = array("h", [0]) * (width * height)
        if len(rows) != height:
            raise RuntimeError("structured mask height mismatch")
        for row, (positions, value) in enumerate(rows):
            for column in positions:
                mask[row * width + column] = value
        return mask
    count = width * height
    if group == "dense_random":
        rng = random.Random(pattern)
        choices = (0, 0, 0, 1, -1, 3, -7, 32767, -32768)
        return array("h", (rng.choice(choices) for _ in range(count)))
    if group == "sparse_typical":
        rng = random.Random(pattern)
        mask = array("h", [0]) * count
        for position in rng.sample(range(count), max(1, count // 16)):
            mask[position] = rng.choice((1, -1, 12345, -23456, 32767, -32768))
        return mask
    raise RuntimeError("unknown mask group: " + group)


def put32(buffer, offset, value):
    ctypes.c_int32.from_address(ctypes.addressof(buffer) + offset).value = value


def put64(buffer, offset, value):
    ctypes.c_uint64.from_address(ctypes.addressof(buffer) + offset).value = value


def canonical(value):
    return json.dumps(value, separators=(",", ":")).encode()


def portable_results(validator, cases, mask_digests):
    with tempfile.TemporaryFile(mode="w+", encoding="utf-8") as source:
        for index, (width, height, group, pattern) in enumerate(cases):
            mask = make_mask(width, height, group, pattern)
            mask_digests.append(hashlib.sha256(mask.tobytes()).hexdigest())
            source.write("%d %d %s\n" %
                         (width, height, " ".join(str(value) for value in mask)))
        source.seek(0)
        completed = subprocess.run(
            [str(validator), "--batch-mode3"], stdin=source, text=True,
            capture_output=True, check=False)
    if completed.returncode != 0:
        raise RuntimeError("portable mode3 validator failed: " + completed.stderr.strip())
    results = []
    for line, (_, height, _, _) in zip(completed.stdout.splitlines(), cases, strict=True):
        tokens = line.split()
        if not tokens or tokens[0] != "OK" or len(tokens) != 2 + 4 * height:
            raise RuntimeError("unexpected portable mode3 output: " + line[:120])
        values = [int(value) for value in tokens[1:]]
        results.append((values[0], tuple(values[1:1 + 2 * height]),
                        tuple(values[1 + 2 * height:])))
    if len(results) != len(cases):
        raise RuntimeError("wrong number of portable mode3 results")
    return results


def native_results(dll, cases):
    lib = ctypes.WinDLL(str(dll.resolve()))
    function = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p,
                                ctypes.c_int, ctypes.c_int)(
        ctypes.c_void_p(lib._handle).value + RVA)
    engine = ctypes.create_string_buffer(0x2000)
    config = ctypes.create_string_buffer(0x16000)
    frame = ctypes.create_string_buffer(0x1000)
    raw = ctypes.create_string_buffer(0x20000)
    raw_address = ctypes.addressof(raw)
    put64(engine, 0x3f8, ctypes.addressof(config))
    put32(config, 0x1526c, 3)
    results = []
    for width, height, group, pattern in cases:
        mask = make_mask(width, height, group, pattern)
        mask_buffer = (ctypes.c_int16 * len(mask)).from_buffer(mask)
        ctypes.memset(frame, 0, ctypes.sizeof(frame))
        left = (ctypes.c_int32 * (2 * height))()
        right = (ctypes.c_int32 * (2 * height))()
        put64(frame, 8, ctypes.addressof(engine))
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
        function(ctypes.addressof(frame), ctypes.addressof(mask_buffer), width, height)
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
    cases = make_cases()
    mask_digests = []
    expected = portable_results(args.validator, cases, mask_digests)
    actual = native_results(args.dll, cases)
    checks = []
    for index, ((width, height, group, pattern), mask_sha, portable, native) in enumerate(
            zip(cases, mask_digests, expected, actual, strict=True)):
        if portable != native:
            for row in range(height):
                if portable[1][2 * row:2 * row + 2] != native[1][2 * row:2 * row + 2] or \
                        portable[2][2 * row:2 * row + 2] != native[2][2 * row:2 * row + 2]:
                    raise RuntimeError(
                        "case %d %dx%d center expected=%r native=%r differs at row %d: "
                        "portable=%r/%r native=%r/%r" %
                        (index, width, height, portable[0], native[0], row,
                         portable[1][2 * row:2 * row + 2],
                         portable[2][2 * row:2 * row + 2],
                         native[1][2 * row:2 * row + 2],
                         native[2][2 * row:2 * row + 2]))
            raise RuntimeError("case %d %dx%d differs" % (index, width, height))
        checks.append({
            "index": index, "width": width, "height": height, "group": group,
            "mask_spec": pattern, "mask_sha256": mask_sha, "center": native[0],
            "both_at_center_rows": sum(
                native[1][2 * row] == native[0] and native[2][2 * row] == native[0]
                for row in range(height)),
            "right_equals_width_rows": sum(
                native[2][2 * row] == width for row in range(height)),
            "result_sha256": hashlib.sha256(canonical(native)).hexdigest(),
        })
    groups = Counter(item["group"] for item in checks)
    evidence = {
        "schema": SCHEMA, "dll_sha256": digest, "rva": hex(RVA),
        "generator_rva": hex(GENERATOR_RVA), "filter_contour": 3, "slot": 0,
        "cases": len(checks), "rows_total": sum(item["height"] for item in checks),
        "groups": dict(sorted(groups.items())),
        "exact_center_left_right_row_indices": True,
        "scope": "caller-supplied signed 16-bit masks in seeded buffers; not vendor engine initialization, segmentation quality, or XML",
        "checks": checks,
    }
    if args.output is not None:
        args.output.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print("OK %s cases=%d rows_total=%d structured=%d dense_random=%d sparse_typical=%d "
          "exact_center_left_right_row_indices=true mode=3 slot=0 rva=0x354250,0x356790" %
          (SCHEMA, len(checks), evidence["rows_total"], groups["scan_boundaries"],
           groups["dense_random"], groups["sparse_typical"]))


if __name__ == "__main__":
    main()
