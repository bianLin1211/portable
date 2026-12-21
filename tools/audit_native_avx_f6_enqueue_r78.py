#!/usr/bin/env python3
"""Read-only audit of the R78 native F6 queue-to-report capture.

Standard library only.  The tool never loads, patches, or executes a vendor
module.  It pins the frozen diagnostic files and the original vendor inputs,
checks selected machine-code signatures, verifies every watched count event,
then replays one complete 28-record window through the recovered F6
arithmetic and compares the result with the getter trace and native M section.
This establishes one report factor in one run, not an image-to-factor or
histogram producer.
"""
from __future__ import annotations

import argparse
import collections
import csv
import hashlib
import io
import json
import math
import re
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_avx_f6_enqueue_r78"
SCHEMA = "vibra.native-avx-f6-enqueue-audit-r78/v1"

ARCHIVE_PINS = {
    "avx_scalar_watch_context.bin": "d69fad96ccc0180d0220dd1751e431821b3a39d53a568f8dbe563c326c308c8f",
    "avx_scalar_watch_events.tsv": "8dda640748599844ff1becf572c3d508697b9677d36f684a9dd86f9537c5c023",
    "avx_scalar_watch_monitor.tsv": "b4ca71001252c1ce283553600af2828a915bc2445a62ee363e2addaedbe8a125",
    "avx_scalar_writer_trace.tsv": "13a2cdbdafe46066b3d92be14593ec631174e2856d137df6a5edb3435d931a82",
    "capture.json": "1f6f7f10fb7510ffcf2cf622dec31c578629908ac2519637122f23b1ce671995",
    "exdbg_leaf_reads.tsv": "d9120e47f4e1c95d82f81120a7efdf070f04410c157753947cb8e36a4bf25a6a",
    "exdbg_leaf_snapshots.bin": "b737e23415b7050c8c8d9bf34d43696566f053f6d55a6620ac47498dbe90f474",
    "live.tsv": "e65d740b66b1f67aa71ab922fdcf63b13a8bfac9d92a481eee465cbe127c85a1",
    "native_hist_h_callback_stream.txt": "dbe9b7cf46ab022a008862f805c3e9d7b36ef113f03aacec8a34748597a9873e",
    "native_M.xml": "c72f471324bf6308de6dbfe36ad459c932acc668d64f6c51c27d13ebec0dd5f0",
    "native_var_events.csv": "5d1be50c1e7fd5fc7301a3751dd5d66c5781b37cf7e6758d4371e9e58da5bfe5",
    "probe.log": "c59e6e9a8d0e859f95a84eb5a006910bf7e200e6d0513a84844e6bd0563a3f66",
    "r78-enqueue.asm": "459d75e153026d36724660421ea191f646ecf3707e2b21b9bd8695cc034720b8",
    "r78-insert.asm": "d4ead7ebe7ba1b1fa508fd45a59a8f91becf8ad062b82e977551c1bc9e28ade8",
    "r78-probe.cpp": "b52cdfdc05f89d36dde75fb31c979b95a0c101538f0fce4b6b595795f9e6205c",
    "r78-time_helper.asm": "c9b42204b432c75cfe6ad0fba2a2af3278f4362456a5a4123e3cd7321ef43239",
}
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngineEx_dbg.dll": "9ab75190dc78884b971d61058440580014e41c4edba454f65012a57618d754c4",
    "Vibraimage_SDK/run/ViEngineEx.dll": "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba",
    "Vibraimage_SDK/run/ViEngineExAPI.dll": "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4",
    "Vibraimage_SDK/run/ViEngine.dll": "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f",
    "Vibraimage_SDK/run/ViEngineAVX.dll": "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f",
    "Vibraimage_SDK/run/ViStatHist_dbg.dll": "7fee7cdc5a936a8505b91aea5acfea9d86ef3454f0cdc8532982f0f0cf8b659e",
    "Vibraimage_SDK/run/ViStaticHist_dbg.dll": "1e02e291590ec3a3314794bfa211f0959dd5587cc0b7999933ce9b43c35c922a",
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188",
    "analysis/native_f6f9_time_windows_r58/stimulus.avi": "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f",
}

# Exact original bytes of the queue feeder and the F6 consumer that performs
# the arithmetic.  The first six bind the new producer/caller/insertion path;
# the remaining nine are the R77 report-normalizer instructions, checked here
# as well so this audit does not depend on importing the R77 audit.
SIGNATURES = {
    "caller_time_slots_zeroed": (0x1A0634, "33c04889450f488bcfe86d14e6ff4c8be8488945ff488b9f"),
    "caller_qpc_convert_two_slots": (0x1A0654, "ff15769c1400488b4da7482b8bb00800004869c140420f00489948f7bbb8080000482b476048894507"),
    "caller_getf1_float_store": (0x1A068D, "488b8fa80000004881c1500400008bd6ff159daa1400f30f11450f"),
    "caller_enqueue_stack_record": (0x1A0823, "488d4db7e80612e6ff488d4838488d55ffe8521de6ff90"),
    "insert_copy_records_links_and_count": (0x1A6C7D, "0f10060f114010f20f104e10f20f114820488b4b08488918488948084889430848890148ff4710488b5c2460"),
    "time_helper_qpc_convert": (0x18FCEF, "ff15dba51500488b442430482b83b00800004869c040420f00489948f7bbb8080000488b5c2438482b4758"),
    "window_double_sum": (0x18BE94, "f30f1040100f5ac0f20f58f8488d4c24"),
    "mean_divsd_round_store": (0x18BFD4, "660f6e7530f30fe6f6f20f5efe0f57c0f20f5ac7f30f1106"),
    "centered_f32_square_double_accumulate": (0x18C2D1, "f30f104010f30f5c060f5ac8f20f59c9f2440f58c9"),
    "sqrt_round_store_f32": (0x18C3C4, "f2440f5ece410f28c1e87dd205000f57c9f20f5ac8f30f114e08"),
    "nonzero_count_then_sort_call": (0x18C4D5, "48837e40000f86aa000000488d5630498bcfe83462e7ff"),
    "trim_front_then_back": (0x18C500, "488b4638488b08488b5108488b01488902488b11488b410848894208ba28000000e88e4be7ff48ff4e40488b4638488b4808488b5108488b01488902488b11488b410848894208ba28000000e8634be7ff48ff4e4048837e400277"),
    "middle_front_back_add_mul_store": (0x18C55C, "488d4e30e89b59e7ff488bd8488d4e30e8e986e7fff30f104310f30f584010f30f59057da60900f30f114604eb"),
    "sigma_div_normalized_mean_store_ratio": (0x18C58E, "f30f1006410f2ec07a02740bf3440f104608f3440f5ec0f3440f11460c488d4e30e8af5ae7ff"),
    "sort_pivot_load": (0x1A7BB4, "488d0c40f20f104ccf10f20f"),
}

EVENTS_HEADER = [
    "sequence", "qpc", "tid", "dr6", "rip_abs", "rip_rva", "cell_bits",
    "previous_bits", "cell_address", "avx_base", "rsp", "rax", "rbx", "rcx",
    "rdx", "rsi", "rdi", "rbp", "r8", "r9", "r10", "r11", "r12", "r13",
    "r14", "r15", "stack0", "stack1", "stack2", "stack3", "source0",
    "source1", "source2", "return58", "stack60",
]
LIVE_HEADER = ["poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready"]
LEAF_HEADER = ["sequence", "qpc", "tid", "leaf", "flag50", "bits34", "bits10"]
MONITOR_HEADER = ["sequence", "qpc", "tid", "kind", "status", "old_dr7", "new_dr7", "dr0"]
WRITER_HEADER = [
    "sequence", "qpc", "kind", "site", "tid", "value_bits", "value_f32",
    "cell_before_bits", "cell_before_f32", "cell_after_bits", "cell_after_f32",
    "rdx", "r9", "rcx", "rax", "rbx", "rdi", "cell_address", "x0_bits",
    "x1_bits", "x2_bits",
]

BASE_FROM_LOG = 140733340123136
WATCH_CELL = 1973620661000
LEAF_BASE = WATCH_CELL - 0x48
NORMALIZED_M_BITS = 0x3D91F595


class AuditError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _from_bits(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def verify_pins(root: Path | None = None, archive: Path | None = None) -> dict[str, str]:
    root = Path(root or ROOT)
    archive = Path(archive or root / "analysis" / "native_avx_f6_enqueue_r78")
    observed: dict[str, str] = {}
    for name, expected in ARCHIVE_PINS.items():
        path = archive / name
        _require(path.is_file(), f"missing archive file: {name}")
        observed[name] = _sha256(path.read_bytes())
        _require(observed[name] == expected, f"archive pin mismatch: {name}")
    for relative, expected in VENDOR_PINS.items():
        path = root / relative
        _require(path.is_file(), f"missing pinned input: {relative}")
        observed[relative] = _sha256(path.read_bytes())
        _require(observed[relative] == expected, f"vendor/input pin mismatch: {relative}")
    return observed


def _read_rva(pe: bytes, rva: int, size: int) -> bytes:
    pe_offset = struct.unpack_from("<I", pe, 0x3C)[0]
    _require(pe[pe_offset:pe_offset + 4] == b"PE\0\0", "not a PE file")
    count = struct.unpack_from("<H", pe, pe_offset + 6)[0]
    optional_size = struct.unpack_from("<H", pe, pe_offset + 20)[0]
    table = pe_offset + 24 + optional_size
    for index in range(count):
        section = table + 40 * index
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<4I", pe, section + 8)
        extent = max(virtual_size, raw_size)
        if virtual_address <= rva and rva + size <= virtual_address + extent:
            offset = raw_pointer + rva - virtual_address
            result = pe[offset:offset + size]
            _require(len(result) == size, f"short PE read at RVA 0x{rva:x}")
            return result
    raise AuditError(f"RVA outside PE sections: 0x{rva:x}")


def _audit_machine_code(pe: bytes) -> dict:
    hits = {}
    for name, (rva, expected_hex) in SIGNATURES.items():
        observed = _read_rva(pe, rva, len(bytes.fromhex(expected_hex)))
        _require(observed.hex() == expected_hex, f"machine-code signature mismatch: {name}")
        hits[name] = {"rva_hex": f"0x{rva:x}", "bytes": len(observed), "sha256": _sha256(observed)}
    half = _read_rva(pe, 0x226C00, 4)
    _require(half == struct.pack("<f", 0.5), "median multiplier is not binary32 0.5")
    thunk = _read_rva(pe, 0x1E964F, 6)
    _require(thunk.hex() == "ff2523331000", "sqrt call thunk differs")
    return {"signatures": hits, "median_multiplier_bits_hex": half.hex(), "sqrt_thunk_rva_hex": "0x1e964f"}


def _read_table(text: str, header: list[str], label: str) -> list[dict[str, str]]:
    reader = csv.DictReader(io.StringIO(text), delimiter="\t")
    _require(reader.fieldnames == header, f"{label} header differs")
    rows = list(reader)
    _require(all(None not in row for row in rows), f"{label} contains extra columns")
    return rows


def _audit_hardware(events_text: str, monitor_text: str, log: str, capture: dict) -> dict:
    rows = _read_table(events_text, EVENTS_HEADER, "watch events")
    _require(len(rows) == 58, "expected exactly 58 hardware watch events")
    match = re.search(r"module before_load ViEngineEx_dbg\.dll base=(\d+) bytes=(\d+)", log)
    _require(match is not None, "watched module base absent from log")
    base, module_bytes = map(int, match.groups())
    _require(base == BASE_FROM_LOG, "unexpected diagnostic module base")
    _require(base == capture["watched_module_base_decimal"], "capture base differs from log")
    _require(module_bytes == 3149824, "diagnostic module size differs")
    match = re.search(r"watch cell=(\d+) events=58 monitor_events=92 written=1", log)
    _require(match is not None and int(match.group(1)) == WATCH_CELL, "watch-cell log differs")
    _require(WATCH_CELL == LEAF_BASE + 0x48 == capture["watched_cell_address_decimal"], "leaf/watch-cell mapping differs")
    for phrase in (
        "Start=1", "OpenDocument=0", "M_XML retained bytes=714944 lock=1",
        "entry_trace records=42386 setter_calls=0", "leaf_reads=42386",
        "polls=6033 start=1 pulsed=1 session_started=1 M=714944 HIST_H_calls=1629 HIST_H_bytes=101014 elapsed_ms=33172",
    ):
        _require(phrase in log, f"capture log phrase absent: {phrase}")
    _require(capture["report"] == {"bytes": 714944, "historical_calls": 1629, "historical_bytes": 101014, "elapsed_ms": 33172}, "capture report counters differ")
    _require(capture["hardware_watch_events"] == 58 and capture["hardware_monitor_events"] == 92, "capture watch counters differ")

    monitor = _read_table(monitor_text, MONITOR_HEADER, "watch monitor")
    _require(len(monitor) == 92, "watch monitor row count differs")
    _require([int(row["sequence"]) for row in monitor] == list(range(92)), "watch monitor sequence differs")
    monitor_status = collections.Counter((row["kind"], row["status"]) for row in monitor)
    _require(monitor_status[("1", "0")] == 46 and monitor_status[("3", "0")] == 10 and monitor_status[("3", "87")] == 36, "watch monitor setup/restore counts differ")

    producer_bits: list[int] = []
    source0: list[int] = []
    source1: list[int] = []
    rvas: list[int] = []
    rax_nodes: list[int] = []
    previous: int | None = None
    for index, row in enumerate(rows):
        _require([int(row["sequence"])] == [index], "watch-event sequence differs")
        qpc, tid, absolute = int(row["qpc"]), int(row["tid"]), int(row["rip_abs"])
        _require(index == 0 or qpc > int(rows[index - 1]["qpc"]), "watch-event QPC not strictly increasing")
        _require(int(row["cell_address"]) == WATCH_CELL, "hardware event address differs from watched cell")
        _require(int(row["dr6"]) == 0xFFFF0FF1, "DR6 write-watch bit differs")
        rva = absolute - base
        _require(0 <= rva < module_bytes, "event RIP outside pinned Ex_dbg module")
        rvas.append(rva)
        _require(previous is None or int(row["previous_bits"]) == previous, "watched-cell previous-value chain differs")
        previous = int(row["cell_bits"])
    expected_rvas = [0x1A6CA4] * 28 + [0x1A4D29, 0x1A79C9] + [0x18C52A, 0x18C555] * 13 + [0x1A4D29, 0x190648]
    expected_counts = list(range(1, 29)) + [0, 28] + list(range(27, 1, -1)) + [0, 0]
    _require(rvas == expected_rvas, "watched-cell writer instruction path differs")
    _require([int(row["cell_bits"]) for row in rows] == expected_counts, "watched-cell count path differs")
    _require([int(row["tid"]) for row in rows[:28]] == [9924] * 28, "producer thread differs")
    _require([int(row["tid"]) for row in rows[28:]] == [42848] * 30, "post-producer thread differs")

    for index, row in enumerate(rows[:28]):
        _require(int(row["previous_bits"]) == index and int(row["cell_bits"]) == index + 1, "producer count does not increment by one")
        _require(int(row["rdi"]) == WATCH_CELL - 0x10, "insert container pointer differs from count field owner")
        _require(int(row["rsi"]) == 40106975720, "insert source-record pointer differs")
        _require(int(row["return58"]) == base + 0x1A0839, "insert return site differs")
        _require(int(row["rax"]) > 0, "allocated node pointer absent")
        s0, s1, s2 = int(row["source0"]), int(row["source1"]), int(row["source2"])
        _require(0 <= s0 < s1 < 2**63, "source metadata ordering differs")
        _require(0 < s2 < 2**32, "source measurement does not fit float32 bit pattern")
        source0.append(s0)
        source1.append(s1)
        producer_bits.append(s2)
        rax_nodes.append(int(row["rax"]))

    _require([int(row["rdi"]) for row in rows[30:56]] == [base + 2256456] * 26, "trim container pointer inconsistent")
    _require([int(row["rsi"]) for row in rows[30:56]] == [LEAF_BASE + 8] * 26, "trim report-object pointer differs from watched leaf")
    _require(int(rows[28]["rsi"]) == 0 and int(rows[56]["rsi"]) == 0 and int(rows[57]["rsi"]) == base, "clear instructions' register context differs")
    _require(source0 == sorted(source0) and source1 == sorted(source1), "source time-derived slots not increasing")
    delta_counts = collections.Counter(s1 - s0 for s0, s1 in zip(source0, source1))
    _require(delta_counts == {15456723: 27, 15456724: 1}, "source time-slot differences differ")
    _require(len(set(rax_nodes)) == 28, "allocated node addresses are not distinct")
    _require(len(set(producer_bits)) == 28, "producer measurement bits not distinct in this window")
    return {
        "exdbg_base": base,
        "watched_cell_decimal": WATCH_CELL,
        "watched_leaf_base_decimal": LEAF_BASE,
        "event_count": 58,
        "rva_path_hex": [f"0x{x:x}" for x in rvas],
        "cell_after_each_event": expected_counts,
        "producer": {
            "tid": 9924, "rva_hex": "0x1a6ca4", "count": 28,
            "increment_rva_hex": "0x1a6ca0", "rdi_equals_watch_minus_16": True,
            "source_pointer_decimal": 40106975720, "return_address_rva_hex": "0x1a0839",
            "distinct_allocated_node_addresses": len(set(rax_nodes)),
            "value_bits_hex": [f"0x{x:08x}" for x in producer_bits],
            "source0_first": source0[0], "source0_last": source0[-1],
            "source1_first": source1[0], "source1_last": source1[-1],
            "source1_minus_source0_counts": {str(k): v for k, v in sorted(delta_counts.items())},
        },
        "consumer": {
            "tid": 42848, "clear_and_restore_rvas_hex": ["0x1a4d29", "0x1a79c9"],
            "trim_rvas_hex": ["0x18c52a", "0x18c555"], "trim_pair_count": 13,
            "trim_rsi_equals_leaf_plus_8": True, "final_clear_rvas_hex": ["0x1a4d29", "0x190648"],
        },
        "monitor": {"rows": 92, "installed_ok": 46, "restored_ok": 10, "restored_status_87": 36, "note": "positive events are measured stores; restore status 87 is not absence evidence for uninstrumented threads"},
        "_producer_bits": producer_bits,
    }


def _audit_live(text: str, producer_bits: list[int]) -> tuple[dict, list[tuple[dict[str, str], int]]]:
    rows = _read_table(text, LIVE_HEADER, "live trace")
    _require(len(rows) == 66363, "live row count differs from 6033 polls x 11 targets")
    # The probe emits one fixed-width block of eleven targets per poll.
    expected_keys = [(str(p), str(i), str(s)) for p in range(6033) for i, s in ((191, 0), (192, 0), (193, 0), (194, 0), (10009, 191), (10009, 192), (10009, 193), (10009, 194), (10009, 183), (10009, 184), (10009, 185))]
    for row, (poll, ident, sub) in zip(rows, expected_keys):
        _require(row["poll"] == poll and row["id"] == ident and row["sub_id"] == sub, "live poll/target ordering differs")
        _require(row["ready"] == "1", "live poll not ready")
        _require(0 <= int(row["bits"]) < 2**32, "live bits outside uint32")

    def changes(ident: str, sub: str) -> list[tuple[dict[str, str], int]]:
        seen = 0
        result = []
        for row in rows:
            if row["id"] == ident and row["sub_id"] == sub:
                value = int(row["bits"])
                if value != seen:
                    if value != 0:
                        result.append((row, value))
                    seen = value
        return result

    direct191, direct193 = changes("191", "0"), changes("193", "0")
    group191 = changes("10009", "191")
    _require(len(direct191) == 230 and len(direct193) == 230, "direct nonzero change-run counts differ")
    _require(len(group191) == 231, "grouped F6 nonzero change-run count differs")
    _require((direct191[0][1], direct191[-1][1]) == (0x3EB75CB4, 0x3D91872B), "direct F6 change-run endpoint differs")
    _require(direct191 == changes("191", "0"), "direct F6 change-run replay differs")
    direct_values = [value for _, value in direct191]
    tail = direct_values[-28:]
    _require(tail == producer_bits, "producer records differ from final 28 direct191 nonzero changes")
    _require(direct_values.index(tail[0]) == 202, "queue tail does not start at change-run index 202")
    _require(not any(value in set(tail) for _, value in direct193), "producer values unexpectedly occur in direct193 changes")
    _require(group191[-1][1] == NORMALIZED_M_BITS, "grouped F6 final value differs from queue arithmetic")
    _require(group191[-1][0]["poll"] == "5937" and group191[-1][0]["ms"] == "32812", "grouped F6 final transition time differs")
    _require([value for _, value in group191[:-1]] == direct_values, "grouped F6 raw history differs from direct F6")
    return {
        "rows": 66363, "polls": 6033, "targets_per_poll": 11,
        "direct191_nonzero_changes": 230,
        "first_raw": {"poll": int(direct191[0][0]["poll"]), "ms": int(direct191[0][0]["ms"]), "bits_hex": f"0x{direct191[0][1]:08x}"},
        "last_raw": {"poll": int(direct191[-1][0]["poll"]), "ms": int(direct191[-1][0]["ms"]), "bits_hex": f"0x{direct191[-1][1]:08x}"},
        "producer_tail_matches": {"count": 28, "start_change_index_zero_based": 202, "exact": True},
        "direct193_matches_against_queue": 0,
        "grouped10009_191_raw_prefix_matches_direct": True,
        "grouped10009_191_final_bits_hex": f"0x{group191[-1][1]:08x}",
        "grouped10009_191_final_poll": 5937,
        "grouped10009_191_final_ms": 32812,
    }, direct191


def _audit_leaf_trace(text: str, producer_bits: list[int]) -> dict:
    rows = _read_table(text, LEAF_HEADER, "leaf-read trace")
    _require(len(rows) == 42386, "leaf-read trace row count differs")
    for index, row in enumerate(rows):
        _require(int(row["sequence"]) == index, "leaf-read sequence differs")
        _require(0 <= int(row["flag50"]) <= 1 and 0 <= int(row["bits34"]) < 2**32 and 0 <= int(row["bits10"]) < 2**32, "leaf-read state outside observed field domain")
    target = [row for row in rows if int(row["leaf"]) == LEAF_BASE]
    _require(len(target) == 6035, "watched leaf read count differs")
    _require(target[0]["sequence"] == "0" and target[0]["flag50"] == "0" and target[0]["bits34"] == "0", "watched leaf initial state differs")
    state = (0, 0)
    transitions = []
    for row in target:
        observed = (int(row["flag50"]), int(row["bits34"]))
        if observed != state:
            transitions.append((row, state, observed))
            state = observed
    _require(len(transitions) == 1, "watched leaf expected one post-initial state transition")
    row, before, after = transitions[0]
    _require(before == (0, 0) and after == (1, NORMALIZED_M_BITS), "watched leaf normalized state differs")
    _require(row["sequence"] == "41559" and row["qpc"] == "4435910435980" and row["tid"] == "35672", "watched leaf state transition provenance differs")
    _require(all((int(r["flag50"]), int(r["bits34"])) in ((0, 0), (1, NORMALIZED_M_BITS)) for r in target), "watched leaf unexpected intermediate state")
    _require(all(int(r["qpc"]) <= int(nxt["qpc"]) for r, nxt in zip(target, target[1:])), "watched leaf QPC order differs")
    # The middle pair observed by the report writer is a subset of the queue.
    expected_middle = [0x3D91F3C3, 0x3D91F767]
    _require(all(value in producer_bits for value in expected_middle), "report middle pair absent from producer window")
    last = target[-1]
    return {
        "records": 42386, "watched_leaf_read_records": len(target),
        "initial": {"sequence": 0, "qpc": int(target[0]["qpc"]), "flag50": 0, "bits34_hex": "0x00000000"},
        "transitions": [{
            "sequence": int(row["sequence"]), "qpc": int(row["qpc"]), "tid": int(row["tid"]),
            "flag50_before": before[0], "bits34_before_hex": f"0x{before[1]:08x}",
            "flag50_after": after[0], "bits34_after_hex": f"0x{after[1]:08x}",
            "bits34_after_decimal": format(_from_bits(after[1]), ".17g"),
        }],
        "final": {"sequence": int(last["sequence"]), "qpc": int(last["qpc"]), "flag50": int(last["flag50"]), "bits34_hex": f"0x{int(last['bits34']):08x}"},
        "observation_qpc_later_than_last_trim_count_store": int(row["qpc"]) > 4435910408506,
        "observation_qpc_before_final_watch_count_clear": int(row["qpc"]) < 4435914103042,
    }


def _audit_window(producer_bits: list[int]) -> dict:
    _require(len(producer_bits) == 28, "window count differs from 28")
    values = [_from_bits(value) for value in producer_bits]
    _require(all(math.isfinite(value) and value > 0.0 for value in values), "window contains a nonpositive or nonfinite sample")
    total = 0.0
    for value in values:
        total += value
    mean = _f32(total / 28.0)
    squares = 0.0
    for value in values:
        difference = _f32(value - mean)
        squares += difference * difference
    sigma = _f32(math.sqrt(squares / 28.0))
    ordered = sorted(values)
    # The native loop removes one current minimum and maximum until two remain.
    # An even window of 28 therefore retains original sorted indices 13 and 14.
    remaining_indices = [13, 14]
    middle = [ordered[index] for index in remaining_indices]
    pair_sum = _f32(middle[0] + middle[1])
    normalized = _f32(pair_sum * _f32(0.5))
    ratio = _f32(sigma / normalized)
    leaf_ratio = _f32(sigma / mean)
    _require(_bits(mean) == 0x3D92804F, "queue double-sum mean differs from observed object value")
    _require(_bits(sigma) == 0x39EF455D, "queue centered-ddof0 sigma differs")
    _require([_bits(x) for x in middle] == [0x3D91F3C3, 0x3D91F767], "sorted middle pair bits differ")
    _require(_bits(pair_sum) == 0x3E11F595, "middle-pair binary32 sum differs")
    _require(_bits(normalized) == NORMALIZED_M_BITS, "middle-pair average differs from normalized report M")
    _require(_bits(ratio) == 0x3BD1D48D, "sigma divided by normalized M differs from normalized Vi")
    return {
        "count": 28, "values_hex": [f"0x{x:08x}" for x in producer_bits],
        "double_sum": total,
        "full_mean": {"decimal": format(mean, ".17g"), "bits_hex": f"0x{_bits(mean):08x}"},
        "overall_sigma": {"decimal": format(sigma, ".17g"), "bits_hex": f"0x{_bits(sigma):08x}", "ddof": 0, "center_difference_rounding": "binary32 before binary64 square and accumulation"},
        "sorted_bits_hex": [f"0x{_bits(x):08x}" for x in ordered],
        "remaining_sorted_indices_zero_based": remaining_indices,
        "remaining_bits_hex": [f"0x{_bits(x):08x}" for x in middle],
        "middle_pair_sum": {"decimal": format(pair_sum, ".17g"), "bits_hex": f"0x{_bits(pair_sum):08x}"},
        "normalized_M": {"decimal": format(normalized, ".17g"), "bits_hex": f"0x{_bits(normalized):08x}"},
        "normalized_Vi": {"decimal": format(ratio, ".17g"), "bits_hex": f"0x{_bits(ratio):08x}"},
        "leaf_ratio_sigma_over_full_mean": {"bits_hex": f"0x{_bits(leaf_ratio):08x}"},
    }


def _audit_xml(xml: bytes, window: dict) -> dict:
    root = ET.fromstring(xml)
    section = root.find("M")
    _require(section is not None and len(section) == 50, "native M section item count differs")
    expected_normalized = [
        int(window["normalized_M"]["bits_hex"], 16),
        int(window["overall_sigma"]["bits_hex"], 16),
        int(window["normalized_Vi"]["bits_hex"], 16),
    ]
    expected_percent = [_bits(_f32(_from_bits(value) * 100.0)) for value in expected_normalized]
    for index, expected_id in ((11, "VI_VAR_STAT_RES_F6"), (32, "VI_VAR_STAT_RES_F6")):
        item = section[index]
        _require(item.tag == "item" and item.findtext("id") == expected_id, f"M item {index} is not the expected F6 entry")
    normalized = [_bits(float(section[32].findtext(key))) for key in ("M", "S", "Vi")]
    percent = [_bits(float(section[11].findtext(key))) for key in ("M", "S", "Vi")]
    _require(normalized == expected_normalized, "M F6 normalized values differ from queue arithmetic")
    _require(percent == expected_percent, "M F6 percentage values differ from binary32 scaling")
    _require(normalized[2] == _bits(_f32(_from_bits(normalized[1]) / _from_bits(normalized[0]))), "M F6 normalized Vi relation differs")
    return {
        "section": "M", "items": 50,
        "percentage_item_index_zero_based": 11, "normalized_item_index_zero_based": 32,
        "id": "VI_VAR_STAT_RES_F6",
        "normalized_bits_hex": [f"0x{x:08x}" for x in normalized],
        "percentage_bits_hex": [f"0x{x:08x}" for x in percent],
        "percentage_is_f32_100_times_normalized": True,
    }


def evaluate(root: Path | None = None, archive: Path | None = None, check_pins: bool = True) -> dict:
    root = Path(root or ROOT)
    archive = Path(archive or root / "analysis" / "native_avx_f6_enqueue_r78")
    pins = verify_pins(root, archive) if check_pins else {}
    capture = json.loads((archive / "capture.json").read_text(encoding="utf-8"))
    _require(capture["schema"] == "vibra.native-avx-f6-enqueue-capture-r78/v1" and capture["status"] == "local_read_only_diagnostic", "capture schema/status differs")
    _require(capture["exit_code"] == 0 and capture["poll_rows"] == 6033 and capture["entry_trace_records"] == 42386 and capture["leaf_read_records"] == 42386, "capture run counters differ")
    _require(capture["program_sha256"] == ARCHIVE_PINS["r78-probe.cpp"], "capture program hash differs from archive source")
    _require(capture["input_sha256"] == VENDOR_PINS["analysis/native_f6f9_time_windows_r58/stimulus.avi"], "capture stimulus hash differs from pinned input")
    for name, expected in {k: v for k, v in ARCHIVE_PINS.items() if k in capture.get("files", {})}.items():
        _require(capture["files"][name] == {"bytes": (archive / name).stat().st_size, "sha256": expected}, f"capture file entry differs: {name}")
    ex = (root / "Vibraimage_SDK/run/ViEngineEx_dbg.dll").read_bytes()
    machine = _audit_machine_code(ex)
    log = (archive / "probe.log").read_text(encoding="utf-8")
    hardware = _audit_hardware((archive / "avx_scalar_watch_events.tsv").read_text(encoding="utf-8"), (archive / "avx_scalar_watch_monitor.tsv").read_text(encoding="utf-8"), log, capture)
    producer_bits = hardware.pop("_producer_bits")
    window = _audit_window(producer_bits)
    live, _ = _audit_live((archive / "live.tsv").read_text(encoding="utf-8"), producer_bits)
    leaf = _audit_leaf_trace((archive / "exdbg_leaf_reads.tsv").read_text(encoding="utf-8"), producer_bits)
    xml = _audit_xml((archive / "native_M.xml").read_bytes(), window)
    _require(int(live["grouped10009_191_final_bits_hex"], 16) == NORMALIZED_M_BITS, "getter final value differs from cross-layer result")
    _require(int(leaf["transitions"][0]["bits34_after_hex"], 16) == NORMALIZED_M_BITS, "leaf field differs from cross-layer result")
    _require(int(xml["normalized_bits_hex"][0], 16) == NORMALIZED_M_BITS, "XML factor differs from cross-layer result")
    return {
        "schema": SCHEMA,
        "scope": "one complete 28-record F6 leaf queue window through its native M-section measurement factor; read-only local diagnostic",
        "pinned_files": len(pins), "pin_check_enabled": check_pins,
        "input": capture["input"], "machine_code": machine,
        "hardware_chain": hardware, "window_arithmetic": window,
        "live_correlation": live, "leaf_trace": leaf, "native_report": xml,
        "cross_layer_result": {
            "queue_count": 28, "normalized_M_bits_hex": f"0x{NORMALIZED_M_BITS:08x}",
            "grouped_getter_final_bits_hex": live["grouped10009_191_final_bits_hex"],
            "leaf_trace_final_bits_hex": leaf["transitions"][0]["bits34_after_hex"],
            "native_M_normalized_bits_hex": xml["normalized_bits_hex"][0],
            "all_exact": True,
        },
        "limitations": [
            "One synthetic-video run and one watched F6 leaf/window. How GetF1 forms each value from image content, why this window was selected, and other leaves/windows are not reconstructed.",
            "Only the M section's normalized and percentage F6 triple is checked here; M1/M2, F7-F9, other branches and a general multi-window report producer are not claimed.",
            "The observed result is a report factor, not a complete _M.xml producer or _histH.xml histogram producer. Native report/hist production integration remains 0/2.",
            "Hardware write events bind stores that fired in instrumented threads; status-87 cleanup/install attempts do not prove absence of accesses on uninstrumented threads.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="write audit JSON to this path")
    args = parser.parse_args()
    report = evaluate()
    encoded = (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(encoded)
    w = report["window_arithmetic"]
    print(f"OK {SCHEMA}: producer_records=28 live_tail=28/28 mean_bits={w['full_mean']['bits_hex']} sigma_bits={w['overall_sigma']['bits_hex']} normalized_M_bits={w['normalized_M']['bits_hex']} xml_M_S_Vi=3/3 leaf_trace=exact json_sha256={_sha256(encoded)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
