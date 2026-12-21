"""Compare the portable ProcDT quantizer with pinned native code, read-only.

The native call uses only caller-owned buffers. It does not invoke engine
detection, alter the vendor DLL, or claim that a ProcDT series has been
reconstructed. Run with --dll and --validator (the compiled validator).
"""
import argparse
import ctypes
import hashlib
import math
import random
import struct
import subprocess
from pathlib import Path

PINNED_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
RVA = 0x383AE0


def f32_bits(value):
    return struct.unpack("<I", struct.pack("<f", value))[0]


def bits_f32(bits):
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def vectors():
    cases = [[], [0x00000000], [0x80000000], [f32_bits(1e-4)],
             [f32_bits(1e-3)], [f32_bits(0.01)], [f32_bits(0.1)],
             [f32_bits(0.49)], [f32_bits(0.5)], [f32_bits(1.0)],
             [f32_bits(2.0)], [f32_bits(1e-30)], [f32_bits(1e-9)],
             [0x7F7FFFFF], [0xFF7FFFFF], [0x7FC00000], [0x7F800000],
             [0xFF800000], [0x00000001], [0x00800000]]
    edge = [0x00000000, 0x80000000, 0x7F7FFFFF, 0xFF7FFFFF, 0x7FC00000,
            0x7F800000, 0xFF800000, f32_bits(1.0), f32_bits(128.0),
            f32_bits(127.5), f32_bits(0.5), f32_bits(-1.0)]
    cases += [edge, [f32_bits(255.0)], [f32_bits(1023.0)],
              [f32_bits(1024.0)], [f32_bits(65504.0)],
              [f32_bits(1e20)], [f32_bits(-3.0e38)]]
    cases += [[f32_bits(x) for x in seq] for seq in (
        [1, 2, 3, 4, 5], [0.0001, 0.25, 0.5, 0.75, 1.0],
        [10, 20, 20, 20, 100, 200, 201], [1e-9, 2e-9, 1e-4],
    )]
    rng = random.Random(20261219)
    for _ in range(32):
        n = rng.randrange(1, 160)
        seq = []
        for _ in range(n):
            x = rng.uniform(0, 1) * (10.0 ** rng.uniform(-10, 13))
            if rng.random() < 0.035:
                x = -x
            seq.append(f32_bits(x))
        cases.append(seq)
    return cases


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dll", required=True, type=Path)
    parser.add_argument("--validator", required=True, type=Path)
    args = parser.parse_args()
    digest = hashlib.sha256(args.dll.read_bytes()).hexdigest()
    if digest != PINNED_SHA256:
        raise SystemExit("pinned DLL SHA-256 mismatch: " + digest)
    # WinDLL keeps the read-only mapping alive while the typed address is used.
    dll = ctypes.WinDLL(str(args.dll.resolve()))
    prototype = ctypes.WINFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p,
                                   ctypes.c_void_p, ctypes.c_void_p,
                                   ctypes.c_void_p, ctypes.c_int)
    native = prototype(dll._handle + RVA)
    cases = vectors()
    text = "".join(str(len(seq)) + (" " + " ".join(f"{x:08x}" for x in seq)
                                    if seq else "") + "\n" for seq in cases)
    run = subprocess.run([str(args.validator), "--batch"], input=text,
                         capture_output=True, text=True, check=True)
    lines = run.stdout.splitlines()
    if len(lines) != len(cases):
        raise SystemExit("validator output count mismatch")
    for case_index, (seq, line) in enumerate(zip(cases, lines)):
        result = ctypes.create_string_buffer(0x30)
        storage = (ctypes.c_uint32 * len(seq))(*seq) if seq else None
        if storage is not None:
            ctypes.c_void_p.from_buffer(result, 0x20).value = ctypes.addressof(storage)
        ctypes.c_uint32.from_buffer(result, 0x28).value = len(seq)
        counts = (ctypes.c_uint32 * 256)()
        scale = ctypes.c_float()
        slot = case_index % 16
        owner = ctypes.create_string_buffer(16 * 0x118 + 0xdc)
        marker_offset = slot * 0x118 + 0xd8
        ctypes.c_uint32.from_buffer(owner, marker_offset).value = 0x51A7C0DE
        returned = native(ctypes.addressof(owner), ctypes.addressof(counts),
                          ctypes.addressof(scale), ctypes.addressof(result), slot)
        if returned != 0x51A7C0DE:
            raise SystemExit(f"case {case_index}: unexpected native return")
        expected = [f32_bits(scale.value)] + list(counts)
        actual = [int(x, 16) for x in line.split()]
        if actual != expected:
            diff = [i for i, (a, b) in enumerate(zip(actual, expected)) if a != b]
            raise SystemExit(f"case {case_index}: mismatch at {diff[:8]}; "
                             f"portable={[actual[i] for i in diff[:4]]} "
                             f"native={[expected[i] for i in diff[:4]]}")
    print(f"OK vibra.procdt-histogram-native-compare/v1 cases={len(cases)} "
          f"scale_bits_and_256_bins=exact rva=0x{RVA:x} dll_sha256={digest}")


if __name__ == "__main__":
    main()
