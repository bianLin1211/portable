#!/usr/bin/env python3
"""Verify and canonicalize the direct native threshold-mask observation table."""
from pathlib import Path
import hashlib
import sys

HEADER = (
    "case\tcolumns\trows\tthreshold_bits\tpointer_offset\tinput_hex\toutput_hex\t"
    "native_tail_extension_hex\tprefix_guard_hex\tsuffix_guard_hex"
)
GUARD = 0xA5A5A55A
MASK_VALUE = 0x437F0000


def words_from_hex(text: str, count: int) -> list[int]:
    if count == 0:
        assert text == "-", "empty word sequence must be '-'"
        return []
    assert len(text) == count * 8, "unexpected word hex length"
    assert text == text.lower() and all(c in "0123456789abcdef" for c in text)
    return [int.from_bytes(bytes.fromhex(text[i * 8:i * 8 + 8]), "little")
            for i in range(count)]


def hex_of_words(words: list[int]) -> str:
    return "".join(word.to_bytes(4, "little").hex() for word in words)


def is_nan(bits: int) -> bool:
    return (bits & 0x7F800000) == 0x7F800000 and (bits & 0x007FFFFF) != 0


def ordered_key(bits: int) -> int:
    if (bits & 0x7FFFFFFF) == 0:
        bits = 0
    if bits & 0x80000000:
        return (~bits) & 0xFFFFFFFF
    return bits ^ 0x80000000


def comparison_mask(word: int, threshold: int) -> int:
    if is_nan(word) or is_nan(threshold):
        return 0
    return MASK_VALUE if ordered_key(word) > ordered_key(threshold) else 0


def native_in_place(original: list[int], threshold: int) -> tuple[list[int], list[int]]:
    # Each 256-bit iteration steps by four words. Later iterations therefore see
    # values already masked by earlier overlapping windows, and the last one
    # also masks four observation words beyond the logical payload.
    buffer = original + [GUARD] * 4
    for offset in range(0, len(original), 4):
        for lane in range(offset, offset + 8):
            buffer[lane] = comparison_mask(buffer[lane], threshold)
    return buffer[:len(original)], buffer[len(original):]


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: extract_native_float_threshold_mask_vectors.py RAW_TSV OUT_TSV")
        return 64
    source = Path(sys.argv[1]).read_text(encoding="utf-8-sig").splitlines()
    assert source and source[0] == HEADER, "header mismatch"
    rows, seen = [], set()
    native_words = 0
    pos_calls = 0
    tail_words = 0
    null_calls = 0
    empty_calls = 0
    for line in source[1:]:
        fields = line.split("\t")
        assert len(fields) == 10, "column count"
        name, cols_s, rows_s, threshold_s, offset_s, input_s, output_s, tail_s, prefix_s, suffix_s = fields
        assert name and name not in seen
        seen.add(name)
        cols, native_rows = int(cols_s), int(rows_s)
        assert cols >= 0 and native_rows >= 0 and cols <= 0x7FFFFFFF and native_rows <= 0x7FFFFFFF
        product = cols * native_rows
        assert product <= 0x7FFFFFFF
        assert len(threshold_s) == 8 and threshold_s == threshold_s.lower()
        threshold = int.from_bytes(bytes.fromhex(threshold_s), "little")
        if offset_s == "null":
            assert product == 0
            assert all(field == "-" for field in fields[5:])
            null_calls += 1
            rows.append("\t".join(fields))
            continue
        offset = int(offset_s)
        assert 0 <= offset <= 7
        original = words_from_hex(input_s, product)
        observed = words_from_hex(output_s, product)
        tail = words_from_hex(tail_s, 4)
        prefix = words_from_hex(prefix_s, 8)
        suffix = words_from_hex(suffix_s, 8)
        assert prefix == [GUARD] * 8 and suffix == [GUARD] * 8, "protected guard changed"
        expected, expected_tail = native_in_place(original, threshold)
        assert observed == expected, f"independent output mismatch in {name}"
        assert tail == expected_tail, f"tail-extension mismatch in {name}"
        if product == 0:
            assert tail == [GUARD] * 4, "zero-count tail must remain untouched"
            empty_calls += 1
        else:
            assert product % 4 == 0
            pos_calls += 1
            tail_words += 4
        native_words += product
        rows.append("\t".join(fields))
    assert pos_calls > 0 and null_calls == 2 and empty_calls == 3
    canonical = (HEADER + "\n" + "\n".join(rows) + "\n").encode("utf-8")
    Path(sys.argv[2]).write_bytes(canonical)
    print(f"rows={len(rows)} positive_calls={pos_calls} null_calls={null_calls} "
          f"empty_nonnull_calls={empty_calls} logical_words={native_words} "
          f"tail_words_verified={tail_words} protected_guards_verified={(pos_calls + empty_calls) * 16} "
          f"bytes={len(canonical)} sha256={hashlib.sha256(canonical).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
