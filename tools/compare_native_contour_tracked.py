"""Differential check for the native tracked-rectangle contour generator.

Uses caller-owned buffers and a synthetic eleven-slot tracker snapshot. The
mutex is initialized in situ in that buffer so the fixed vendor DLL can run its
own gate/rectangle helpers. This is an isolated bounds leaf at RVA 0x356bd0,
not a detector, not a vendor-engine session, and not XML production/validation.
"""

import argparse
import ctypes
import hashlib
import json
import os
import random
import struct
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

SCHEMA = "vibra.native-contour-tracked-compare/v1"
DLL_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
GENERATOR_RVA = 0x356BD0
GATE_RVA = 0x37BCB0
SELECTOR_RVA = 0x37A890
SLOTS = 11
RECORD_STRIDE = 0x458
RECORD_RECT = 0x290
RECORD_FLAG = 0x6E1
MUTEX_OFFSET = 0x3368
MAX_EXTENT = 32768


def make_targeted():
    cases = []
    zero = [(0, 0, 0, 0)] * SLOTS

    def add(label, width, height, mode, slot, active, rects):
        cases.append({"group": "targeted", "label": label, "width": width,
                      "height": height, "mode": mode, "slot": slot,
                      "active": list(active), "rectangles": [list(r) for r in rects]})

    add("empty snapshot, mode 2", 127, 3, 2, 0, [0] * SLOTS, zero)
    add("empty snapshot, mode 4 nonzero slot", 128, 5, 4, 3, [0] * SLOTS, zero)
    r = list(zero)
    r[0] = (10, 2, 26, 12)
    active = [0] * SLOTS
    active[0] = 255
    add("mode 2 rounded ellipse", 40, 16, 2, 0, active, r)
    add("mode 4 upper-right clamp only", 24, 16, 4, 0, active, r)
    add("mode 2 nonzero slot forces fallback", 127, 4, 2, 3, active, r)
    r_inactive = list(r)
    r_inactive[1] = (-100, -200, 3000, 4000)
    add("mode 4 inactive own slot returns zeros", 127, 4, 4, 1, active, r_inactive)
    r = list(zero)
    r[0] = (200, 0, 400, 80)
    active = [0] * SLOTS
    active[0] = 7
    active[3] = 2
    r[3] = (40, 20, 80, 40)
    add("left may exceed frame, right clamps", 16, 3, 4, 0, active, r)
    add("mode 2 selects largest positive area", 100, 1, 2, 0, active, r)
    r = list(zero)
    r[0] = (0, 0, 20, 10)
    r[3] = (40, 20, 60, 30)
    add("mode 2 positive-area tie keeps first active", 100, 1, 2, 0, active, r)
    r = list(zero)
    r[0] = (40, 0, 20, 10)
    r[1] = (100, 0, 80, 10)
    active = [0] * SLOTS
    active[0] = 1
    active[1] = 3
    add("mode 2 later negative area replaces", 128, 1, 2, 0, active, r)
    r = list(zero)
    r[0] = (100, 0, 50, 40)
    r[1] = (20, 0, 30, 10)
    add("mode 2 positive replaces prior negative", 128, 16, 2, 0, active, r)
    r = list(zero)
    r[0] = (20, 0, 30, 10)
    r[1] = (100, 0, 50, 40)
    add("mode 2 positive retains over later negative", 128, 16, 2, 0, active, r)
    r = list(zero)
    r[0] = (10, 20, 110, 100)
    r[3] = (200, 0, 400, 80)
    active = [0] * SLOTS
    active[0] = 1
    active[3] = 1
    add("mode 4 reads its own slot despite larger other", 128, 16, 4, 0, active, r)
    r = list(zero)
    r[0] = (32767, 32767, 0, 0)
    active[0] = 1
    active[3] = 0
    add("negative horizontal radius means no geometry", 129, 17, 2, 0, active, r)
    r = list(zero)
    r[0] = (100, 0, 100, 80)
    active[0] = 1
    add("zero horizontal radius", 129, 17, 4, 0, active, r)
    r = list(zero)
    r[10] = (0, 0, 32767, 32767)
    active = [0] * SLOTS
    active[10] = 128
    add("maximum extents and last tracker slot", 32768, 32768, 4, 10, active, r)
    add("maximum extents mode 2 negative radius", 32768, 32768, 2, 0,
        [1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
        [(32767, 32767, 0, 0)] * 1 + [(0, 0, 0, 0)] * 10)
    return cases


def make_random(count=160, seed="vibra-contour-tracked-r33"):
    rng = random.Random(seed)
    dimensions = [(1, 1), (2, 3), (5, 4), (16, 16), (31, 17), (64, 64),
                  (127, 9), (128, 16), (129, 33), (320, 240), (640, 17),
                  (641, 257), (1920, 64), (4096, 17), (7680, 16)]
    cases = []
    for index in range(count):
        width, height = dimensions[index % len(dimensions)]
        mode = 2 if rng.randrange(2) == 0 else 4
        slot = 0 if mode == 2 and rng.randrange(2) == 0 else rng.randrange(SLOTS)
        active = [0] * SLOTS
        active_count = rng.randrange(5)
        for chosen in rng.sample(range(SLOTS), active_count):
            active[chosen] = rng.choice((1, 2, 7, 127, 255))
        rectangles = []
        for chosen in range(SLOTS):
            if active[chosen]:
                if rng.randrange(2):
                    x0 = rng.randrange(min(width, 32767) + 1)
                    x1 = rng.randrange(x0, 32768)
                    y0 = rng.randrange(min(height, 32767) + 1)
                    y1 = rng.randrange(y0, 32768)
                else:
                    x0, y0, x1, y1 = (rng.randrange(32768) for _ in range(4))
                rectangles.append([x0, y0, x1, y1])
            else:
                rectangles.append([rng.randint(-2147483648, 2147483647)
                                   for _ in range(4)])
        cases.append({"group": "random", "label": "random-%03d" % index,
                      "width": width, "height": height, "mode": mode,
                      "slot": slot, "active": active, "rectangles": rectangles})
    return cases


def portable_results(validator, cases):
    lines = []
    for case in cases:
        fields = [case["width"], case["height"], case["mode"], case["slot"]]
        fields.extend(case["active"])
        for rect in case["rectangles"]:
            fields.extend(rect)
        lines.append(" ".join(str(value) for value in fields) + "\n")
    with tempfile.TemporaryFile(mode="w+", encoding="utf-8") as source:
        source.writelines(lines)
        source.seek(0)
        completed = subprocess.run(
            [str(validator), "--batch-tracked"], stdin=source, text=True,
            capture_output=True, check=False)
    if completed.returncode != 0:
        raise RuntimeError("portable tracked validator failed: " + completed.stderr.strip())
    results = []
    for line, case in zip(completed.stdout.splitlines(), cases, strict=True):
        tokens = line.split()
        height = case["height"]
        if len(tokens) != 2 + 4 * height or tokens[0] != "OK":
            raise RuntimeError("invalid portable output for " + case["label"])
        values = [int(token) for token in tokens[1:]]
        results.append((values[0], values[1:1 + 2 * height],
                        values[1 + 2 * height:]))
    return results


def native_results(dll_path, cases):
    run_dir = dll_path.parent.resolve()
    cookie = os.add_dll_directory(str(run_dir))
    try:
        dll = ctypes.WinDLL(str(run_dir / dll_path.name))
        crt = ctypes.WinDLL("MSVCP140.dll")
    finally:
        cookie.close()
    base = dll._handle
    init = crt._Mtx_init_in_situ
    init.argtypes = [ctypes.c_void_p, ctypes.c_int]
    init.restype = None
    destroy = crt._Mtx_destroy_in_situ
    destroy.argtypes = [ctypes.c_void_p]
    destroy.restype = None
    generate = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int)(
        base + GENERATOR_RVA)
    engine = ctypes.create_string_buffer(0xA0000)
    engine_address = ctypes.addressof(engine)
    results = []
    for case in cases:
        height = case["height"]
        width = case["width"]
        slot = case["slot"]
        tracker = ctypes.create_string_buffer(0x4000)
        tracker_address = ctypes.addressof(tracker)
        mutex = tracker_address + MUTEX_OFFSET
        init(mutex, 0)
        try:
            for index in range(SLOTS):
                ctypes.c_uint8.from_address(
                    tracker_address + index * RECORD_STRIDE + RECORD_FLAG
                ).value = case["active"][index]
                struct.pack_into("<iiii", tracker,
                                 index * RECORD_STRIDE + RECORD_RECT,
                                 *case["rectangles"][index])
            ctypes.c_void_p.from_address(engine_address + 0x9EDE8).value = tracker_address
            frame = ctypes.create_string_buffer(0x1000)
            frame_address = ctypes.addressof(frame)
            ctypes.c_void_p.from_address(frame_address + 8).value = engine_address
            ctypes.c_int32.from_address(frame_address + 0x50).value = width
            ctypes.c_int32.from_address(frame_address + 0x54).value = height
            ctypes.c_int32.from_address(frame_address + 0x58).value = slot
            outputs = []
            for offset in (0x1E8, 0x200):
                buffer = ctypes.create_string_buffer(height * 8)
                outputs.append(buffer)
                pointer = ctypes.addressof(buffer)
                ctypes.c_void_p.from_address(frame_address + offset).value = pointer
                ctypes.c_void_p.from_address(frame_address + offset + 8).value = pointer
                ctypes.c_void_p.from_address(frame_address + offset + 16).value = (
                    pointer + height * 8)
            generate(frame, 1 if case["mode"] == 2 else 10)
            center = ctypes.c_int32.from_address(frame_address + 0x60).value
            left = list(struct.unpack("<%di" % (2 * height), outputs[0].raw))
            right = list(struct.unpack("<%di" % (2 * height), outputs[1].raw))
            results.append((center, left, right))
        finally:
            destroy(mutex)
    return results


def digest(values):
    return hashlib.sha256(b"".join(
        struct.pack("<i", value) for value in values)).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dll", required=True, type=Path)
    parser.add_argument("--validator", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    actual_sha = hashlib.sha256(args.dll.read_bytes()).hexdigest()
    if actual_sha != DLL_SHA256:
        raise SystemExit("unexpected DLL SHA-256: " + actual_sha)
    cases = make_targeted() + make_random()
    portable = portable_results(args.validator, cases)
    native = native_results(args.dll, cases)
    checks = []
    rows_total = 0
    for case, expected, actual in zip(cases, portable, native, strict=True):
        rows_total += case["height"]
        if expected != actual:
            center_equal = expected[0] == actual[0]
            left_equal = expected[1] == actual[1]
            right_equal = expected[2] == actual[2]
            raise RuntimeError(
                "mismatch %s: center=%s left=%s right=%s" %
                (case["label"], center_equal, left_equal, right_equal))
        left, right = actual[1], actual[2]
        center = actual[0]
        rows_departing_from_center = sum(
            left[2 * row] != center or right[2 * row] != center
            for row in range(case["height"]))
        rows_right_at_frame_edge = sum(
            right[2 * row] == case["width"] - 1 for row in range(case["height"]))
        rows_left_past_frame_edge = sum(
            left[2 * row] > case["width"] - 1 for row in range(case["height"]))
        checks.append({
            "label": case["label"], "group": case["group"],
            "width": case["width"], "height": case["height"],
            "mode": case["mode"], "slot": case["slot"],
            "active": case["active"], "rectangles": case["rectangles"],
            "center": center,
            "left_sha256": digest(left), "right_sha256": digest(right),
            "first_row": [left[0], left[1], right[0], right[1]],
            "last_row": [left[-2], left[-1], right[-2], right[-1]],
            "rows_departing_from_center": rows_departing_from_center,
            "rows_right_at_width_minus_one": rows_right_at_frame_edge,
            "rows_left_above_width_minus_one": rows_left_past_frame_edge,
        })
    evidence = {
        "schema": SCHEMA,
        "dll_sha256": actual_sha,
        "rvas": {"generator": "0x356bd0", "gate": "0x37bcb0", "selector": "0x37a890"},
        "cases": len(cases),
        "rows_total": rows_total,
        "groups": dict(Counter(case["group"] for case in cases)),
        "coord_domain": [0, 32767],
        "extent_domain": [1, MAX_EXTENT],
        "scope": "isolated generator with caller-owned buffers and synthetic tracker snapshot; no vendor engine session or XML",
        "runtime": "Windows MSVCP140 _Mtx_init_in_situ/_Mtx_destroy_in_situ for caller-owned mutex",
        "exact_center_left_right_row_indices": True,
        "checks": checks,
    }
    if args.output:
        args.output.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
    print("OK %s cases=%d rows_total=%d exact_center_left_right_row_indices=true "
          "rvas=0x356bd0,0x37bcb0,0x37a890" %
          (SCHEMA, len(cases), rows_total))


if __name__ == "__main__":
    main()
