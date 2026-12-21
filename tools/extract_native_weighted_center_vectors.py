#!/usr/bin/env python3
"""Independently replay the captured weighted-index-center leaf and freeze vectors.

The input is the oracle's five-column TSV.  Python binary32 storage supplies
nearest-even rounding after each arithmetic operation; all other semantics are
written here independently of the portable C++ implementation.
"""
import hashlib
import math
import struct
import sys
from pathlib import Path

HEADER = "case\tcount\tinitial\titerations\tresult_le_hex\tinput_le_hex"
INT_MIN = -(1 << 31)


def f32(value):
    try:
        return struct.unpack("<f", struct.pack("<f", value))[0]
    except OverflowError:
        return math.copysign(math.inf, value)


def int_to_f32(value):
    return f32(float(value))


def trunc_div2(value):
    return value // 2 if value >= 0 else -((-value) // 2)


def cvtt(bits):
    value = struct.unpack("<f", struct.pack("<I", bits))[0]
    if not math.isfinite(value) or value < -2147483648.0 or value >= 2147483648.0:
        return INT_MIN
    return int(value)


def add0(value):
    return struct.unpack("<f", struct.pack("<f", value + f32(0.5)))[0]


def encode_word(value):
    return struct.pack("<i", value).hex()


def center(values, count, initial, iteration, prefix_cache=None):
    """Evaluate one call, including its two blind children when relaxing."""
    if iteration > 10:
        return initial
    if initial < 0:
        if prefix_cache is not None and count in prefix_cache:
            computed = prefix_cache[count]
        else:
            total = f32(0.0)
            weighted = f32(0.0)
            if prefix_cache is not None:
                for i, value in enumerate(values[:count]):
                    total = f32(total + value)
                    term = f32(int_to_f32(i) * value)
                    weighted = f32(weighted + term)
                    prefix_cache[i + 1] = (total, weighted)
            else:
                for i in range(count):
                    value = values[i]
                    total = f32(total + value)
                    term = f32(int_to_f32(i) * value)
                    weighted = f32(weighted + term)
            computed = total, weighted
        total, weighted = computed
        if total == 0.0:
            initial = trunc_div2(count)
        else:
            centroid = int_to_f32(0)
            # The oracle uses binary32 division and addition, not binary64.
            quotient = f32(weighted / total)
            initial = cvtt(struct.unpack("<I", struct.pack("<f", add0(quotient)))[0])
        if iteration < 0:
            return initial
        iteration += 1
        if iteration > 10:
            return initial

    while True:
        left = center(values, initial, -1, -1, prefix_cache)
        right_values = values[initial:count]
        if prefix_cache is not None:
            # A suffix has a different local index origin.  Cache these separately.
            suffix_cache = prefix_cache.setdefault("suffix", {})
            if initial in suffix_cache:
                right = suffix_cache[initial]
            else:
                t = f32(0.0)
                w = f32(0.0)
                for j, value in enumerate(right_values):
                    t = f32(t + value)
                    w = f32(w + f32(int_to_f32(j) * value))
                right = trunc_div2(len(right_values)) if t == 0.0 else cvtt(struct.unpack("<I", struct.pack("<f", add0(f32(w / t))))[0])
                suffix_cache[initial] = right
        else:
            right = center(right_values, count - initial, -1, -1)
        total_bits = (right + 1 + left + initial) & 0xFFFFFFFF
        total = total_bits - (1 << 32) if total_bits & 0x80000000 else total_bits
        new_index = trunc_div2(total)
        if new_index == initial:
            return initial
        initial = new_index
        iteration += 1
        if iteration > 10:
            return initial


def decode_le_words(text, count):
    if not text:
        raise ValueError("empty input field")
    raw = bytes.fromhex(text)
    if len(raw) != count * 4:
        raise ValueError("input word count mismatch")
    return list(struct.unpack("<" + "f" * count, raw))


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: extract_native_weighted_center_vectors.py NATIVE_RAW_TSV FROZEN_TSV")
    source, destination = map(Path, sys.argv[1:])
    raw = source.read_bytes()
    text = raw.decode("ascii").replace("\r\n", "\n")
    rows = text.splitlines()
    if not rows or rows[0] != HEADER:
        raise ValueError("unexpected TSV header")
    seen = set()
    frozen = [HEADER]
    input_words = changed = finite = infinite_indefinite = negative_initial = 0
    max_count = 0
    for line in rows[1:]:
        case, count_text, initial_text, iteration_text, result_hex, input_hex = line.split("\t")
        if case in seen:
            raise ValueError("duplicate case")
        seen.add(case)
        count = int(count_text, 10)
        initial = int(initial_text, 10)
        iteration = int(iteration_text, 10)
        if count < 0 or count > 0x7FFFFFFF or not -0x80000000 <= initial <= 0x7FFFFFFF or not -0x80000000 <= iteration <= 0x7FFFFFFF:
            raise ValueError("invalid captured parameter")
        input_shape_ok = (input_hex == "-") if count == 0 else len(input_hex) == count * 8
        if result_hex != result_hex.lower() or len(result_hex) != 8 or not input_shape_ok or (input_hex != input_hex.lower() and input_hex != "-"):
            raise ValueError("invalid word encoding")
        values = decode_le_words(input_hex, count) if count else []
        cache = {} if count <= 2048 else None
        result = center(values, count, initial, iteration, cache)
        expected_hex = encode_word(result)
        if expected_hex != result_hex:
            raise AssertionError("independent mismatch for " + case + ": expected=" + expected_hex + " captured=" + result_hex)
        if count:
            canonical_input = struct.pack("<" + "f" * count, *values).hex()
            if canonical_input != input_hex:
                raise ValueError("noncanonical captured input bits")
        frozen.append("\t".join((case, count_text, initial_text, iteration_text, expected_hex, input_hex)))
        input_words += count
        max_count = max(max_count, count)
        if result != 0:
            changed += 1
        if result == INT_MIN:
            infinite_indefinite += 1
        else:
            finite += 1
        if initial < 0:
            negative_initial += 1
    output = ("\n".join(frozen) + "\n").encode("ascii")
    destination.write_bytes(output)
    print("native_rows=%d input_words=%d negative_initial_requests=%d finite_results=%d indefinite_results=%d nonzero_results=%d max_count=%d raw_bytes=%d frozen_bytes=%d sha256=%s" % (
        len(frozen) - 1, input_words, negative_initial, finite, infinite_indefinite, changed, max_count, len(raw), len(output), hashlib.sha256(output).hexdigest()))
    assert hashlib.sha256(destination.read_bytes()).digest() == hashlib.sha256(output).digest()


if __name__ == "__main__":
    main()
