#!/usr/bin/env python3
"""Read-only audit of three native AVX runs linking F6 admission to its table.

Run A watches the F6 queue count, but only after a late first getter hit.
Run B watches the native report-table float slot with DR0 and also records the
GetF1 caller return.  Run C adds a software probe at the observer tail target
and records the two direct-caller return addresses.  Static signatures bind
the observations to the native AVX binary; this tool does not turn the probe
into a production implementation and does not inspect the entire program.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
from collections import Counter
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_avx_f6_table_publisher_r79"
SCHEMA = "vibra.native-avx-f6-table-publisher-audit-r79/v1"

EX_BASE = 140733340123136
AVX_BASE = 140733098426368
DR6_DR0 = 0xD0001
DR7_SLOT = 0xD0001
SLOT_FROM_TABLE = 0x15B64
VI_GETTER_RETURN = EX_BASE + 0x190184
FEEDER_RETURN = EX_BASE + 0x1A06A3
PRODUCER_CALL_RETURN = AVX_BASE + 0x383517
ZERO_LOOP_RETURN = AVX_BASE + 0x3620A5
WRAPPER_ENTRY = 0x3603C0

ARCHIVE_PINS = {
    "diagnostic_runner.py": "655b7d953a01009c3d75625e25112b3e07585fa3b509b81edf1d455498020ef6",
    "r79-probe.cpp": "6af722123e81f89e4285bb719e94cb7c82f3218849463ae283aeb0d25ef384a7",
    "r80-probe.cpp": "cb8b3b2536d3fff8b73fe4ee4407a890e841a1080de0c88dcae9cd42a1ea0a73",
    "r81-probe.cpp": "314ecfc8d936a4e37e5bebda22a6048d013b3e698474a3a6b91791b8ab6eff01",
    "r81-verified.asm": "c8d516e8d1c5a59db91c757b6a3c06bb08700190959ad86762b0a970be718123",
    "run_a_getf1_queue/avx_scalar_watch_context.bin": "d69fad96ccc0180d0220dd1751e431821b3a39d53a568f8dbe563c326c308c8f",
    "run_a_getf1_queue/avx_scalar_watch_events.tsv": "7f97b073ba4e2748e76f6412e810845b15ff46b089e2ce6dd07d3485d4f78669",
    "run_a_getf1_queue/avx_scalar_watch_monitor.tsv": "1157b210a266a9401f60f688f3b2023d7582740b3a193928d3df423eb31883b7",
    "run_a_getf1_queue/avx_scalar_writer_trace.tsv": "6f8037dd75a4a5ba64bdc72f88779ffcac0d55c8a972a9526cd05cb5c3004c31",
    "run_a_getf1_queue/exdbg_leaf_reads.tsv": "7728396865c491ece4dd0ddc448410d7343b4ef592b8cf0b3f560be9e5edee37",
    "run_a_getf1_queue/exdbg_leaf_snapshots.bin": "0f8e58d4dcbb1abf69f0dcd4b673078ef05dece8954b212351275b2fc0bc4985",
    "run_a_getf1_queue/live.tsv": "1a4e7ab170f30ce35241267214be0cc6cc8eff4376d878686c2044a46184fc64",
    "run_a_getf1_queue/native_hist_h_callback_stream.txt": "13891f29190f13491a82ccc0b7ccd60eb9573dbe42c194ae905c967bd8eefdb1",
    "run_a_getf1_queue/native_M.xml": "3cd127d904ef01fee785315eaf3b78608e667bf2384f8de5b69c998e6c1d8f5d",
    "run_a_getf1_queue/native_var_events.csv": "28baa728f36e2d43ca11d1a3702128b96b5b28c71ecbd6381b5284a6f3a09dd0",
    "run_a_getf1_queue/probe.log": "b195cab5c9b7e70d6f98df064f6d26abec72efa9754a7df3230ca9f89007218b",
    "run_a_getf1_queue/vi_getf1_191_calls.tsv": "a1c460e4fe86c5e5b1c408523c92de0c5bcaa18df987857099c994cec684cd6a",
    "run_b_publisher_slot/avx_scalar_watch_context.bin": "d69fad96ccc0180d0220dd1751e431821b3a39d53a568f8dbe563c326c308c8f",
    "run_b_publisher_slot/avx_scalar_watch_events.tsv": "64eee64e8c8a475317b477a25ebe6f3633bf78b4913fa3aa5615a2e69075b7df",
    "run_b_publisher_slot/avx_scalar_watch_monitor.tsv": "495fb8995453a05a59de8a275967d4a16140b4c509319cfc04b76ff0f601c280",
    "run_b_publisher_slot/avx_scalar_writer_trace.tsv": "1578ec7ba7194ceac13ee1c0cf4f8817884c6accb6b6295c1e432e9ab7b3de31",
    "run_b_publisher_slot/exdbg_leaf_reads.tsv": "121c0c372901fec804ee9b315b7b677a2903b238ba28db1c16b3149e17fda37f",
    "run_b_publisher_slot/exdbg_leaf_snapshots.bin": "eeb239e6167d72c7616cf970a37928671abdd500e17ecbb066462e1852acc8a7",
    "run_b_publisher_slot/live.tsv": "89fe19d8a88315a91a7dc8c3b017626bb9484b45a829dd8e20cb3be6dd2969b3",
    "run_b_publisher_slot/native_hist_h_callback_stream.txt": "1b91d234ed4c5939d432dd5db6ff3172eb968700168ecf8ef9c93120f41349a4",
    "run_b_publisher_slot/native_M.xml": "8c1da43bceb10566e4f128457fec8ef4f74d98e145ef7d5aa46dee5fcfa9b8b7",
    "run_b_publisher_slot/native_var_events.csv": "8a1b4f2390eda14c04683989863be15ed0aedc28fa74d72ccef210d6a99f5dae",
    "run_b_publisher_slot/probe.log": "cba0872941980f5b57c2351b17c90a46a5aa91397a0e17c36633ed8fec0ef71d",
    "run_b_publisher_slot/vi_getf1_191_calls.tsv": "f44970164dda256092eebf3990fa4b7226848cc930364edc53d156e5d6f2dc01",
    "run_c_callback_chain/avx_scalar_watch_context.bin": "d69fad96ccc0180d0220dd1751e431821b3a39d53a568f8dbe563c326c308c8f",
    "run_c_callback_chain/avx_scalar_watch_events.tsv": "894809cc5ec60a592e6d2703ab4f49e495f5d3e5ef02f02483bb51e0d38a3565",
    "run_c_callback_chain/avx_scalar_watch_monitor.tsv": "f9a143526ee45be238a0c4ced7f1ef4b97cc76c2461114b1ae9e642c991cd406",
    "run_c_callback_chain/avx_scalar_writer_trace.tsv": "7914aa72f9437d209268d671c5e93f96d78745c9841b273ce18e56e15934731a",
    "run_c_callback_chain/exdbg_leaf_reads.tsv": "bdfb73cdff77cf9099e7153bda883861fb591761cd00fdba51603f3b8b33fe1a",
    "run_c_callback_chain/exdbg_leaf_snapshots.bin": "fb9b1172dae8c00db96b015525489440ab022790e06e59b4ba4661a48fba7e58",
    "run_c_callback_chain/live.tsv": "439e0217c7ee78569b291582a65cefa94296bfff578f3d66589c7aa1fdbbe2aa",
    "run_c_callback_chain/native_hist_h_callback_stream.txt": "6c1c0f422f34af1f86ba455c047340e8b859f44c3bc39df983333d2ee861a599",
    "run_c_callback_chain/native_M.xml": "ef63638791ef285710852a2ba60b0b717b14bb8dcf0ab468d381c5c445973874",
    "run_c_callback_chain/native_var_events.csv": "9d2b138f9df78ab9c9956e6506d176a3c9bc96de1bfab9dbaa47c0a922cd6e80",
    "run_c_callback_chain/probe.log": "3a22b66b51c416e24548869e9a4748a98426c310ca42c07dc47603921b3be2b4",
    "run_c_callback_chain/vi_getf1_191_calls.tsv": "0a23051e4e1dafff16167747faf986319a31612f194fafec3cc2950328e50577",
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
    "report_video/sxt_640x480.avi": "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22",
}

# Machine-code bytes read with PE section mapping, not raw RVA-as-file-offset.
SIGNATURES = {
    "producer_ring_calls": (0x383476, "c4c15b59cac578294c2440c56358c9c5b35cc5c57b5ac0c4c17828d0e8d9040000458bce488d9610010000c5f828d0488bcdc5f828f8"),
    "producer_second_bank": (0x3834AC, "e8bf040000488d8ee0000000e8a3020000488d8e10010000c5f828f0"),
    "producer_publish_f6": (0x383501, "458bce8b5508c5f828d7488b89f8030000e8e9e7feff"),
    "setter_store": (0x371D94, "c5fa1184fb744f0100c5fa11bcfb784f0100"),
    "setter_tail": (0x371E16, "ff44b310458bce488b8bb0db02004533c08bd6488b01488b5c2458488b6c2460488b742468c5f8287424304883c440415e48ffa020010000"),
    "callback_entry": (0x3603C0, "85d20f84200100004889"),
    "zero_loop": (0x362090, "488b8ff80300004533c9c5e857d28bd3e85bfc0000ff"),
}

GETF1_HEADER = "sequence qpc tid id table slot xmm0_bits slot_bits return_address rsp rax rbx rcx".split()
EVENT_HEADER = (
    "sequence qpc tid dr6 rip_abs rip_rva cell_bits previous_bits cell_address avx_base "
    "rsp rax rbx rcx rdx rsi rdi rbp r8 r9 r10 r11 r12 r13 r14 r15 "
    "stack0 stack1 stack2 stack3 source0 source1 source2 return58 stack60"
).split()
WRITER_HEADER = (
    "sequence qpc kind site tid value_bits value_f32 cell_before_bits cell_before_f32 "
    "cell_after_bits cell_after_f32 rdx r9 rcx rax rbx rdi cell_address x0_bits x1_bits x2_bits"
).split()
MONITOR_HEADER = "sequence qpc tid kind status old_dr7 new_dr7 dr0".split()


class AuditError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def verify_pins(root: Path | None = None, archive: Path | None = None) -> int:
    root = ROOT if root is None else root
    archive = ARCHIVE if archive is None else archive
    for relative, expected in VENDOR_PINS.items():
        path = root / relative
        _require(path.is_file() and _sha(path.read_bytes()) == expected, f"vendor/input pin mismatch: {relative}")
    for relative, expected in ARCHIVE_PINS.items():
        path = archive / relative
        _require(path.is_file() and _sha(path.read_bytes()) == expected, f"archive pin mismatch: {relative}")
    return len(VENDOR_PINS) + len(ARCHIVE_PINS)


def _tsv(text: str, header: list[str], label: str) -> list[dict[str, str]]:
    lines = text.splitlines()
    _require(bool(lines) and lines[0].split("\t") == header, f"{label}: header mismatch")
    result = []
    for index, line in enumerate(lines[1:]):
        fields = line.split("\t")
        _require(len(fields) == len(header), f"{label}: row width at {index}")
        result.append(dict(zip(header, fields)))
    return result


def _read_rva(pe: bytes, rva: int, size: int) -> bytes:
    pe_offset = struct.unpack_from("<I", pe, 0x3C)[0]
    _require(pe[pe_offset:pe_offset + 4] == b"PE\0\0", "not a PE file")
    count = struct.unpack_from("<H", pe, pe_offset + 6)[0]
    optional_size = struct.unpack_from("<H", pe, pe_offset + 20)[0]
    table = pe_offset + 24 + optional_size
    for index in range(count):
        section = table + 40 * index
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<4I", pe, section + 8)
        if virtual_address <= rva and rva + size <= virtual_address + max(virtual_size, raw_size):
            offset = raw_pointer + rva - virtual_address
            value = pe[offset:offset + size]
            _require(len(value) == size, f"short PE read at RVA 0x{rva:x}")
            return value
    raise AuditError(f"RVA outside PE sections: 0x{rva:x}")


def _audit_machine_code(pe: bytes) -> dict[str, Any]:
    hits = {}
    for name, (rva, expected_hex) in SIGNATURES.items():
        raw = _read_rva(pe, rva, len(bytes.fromhex(expected_hex)))
        _require(raw.hex() == expected_hex, f"machine-code signature mismatch: {name}")
        hits[name] = {"rva_hex": f"0x{rva:x}", "bytes": len(raw), "sha256": _sha(raw)}
    return hits


def _log_meta(text: str, label: str) -> tuple[int, dict[str, Any]]:
    entry = re.search(r"entry_trace=exdbg_base=(\d+) .*?vi_base=(\d+)", text)
    _require(entry is not None, f"{label}: entry line missing")
    _require(int(entry.group(1)) == EX_BASE, f"{label}: unexpected Ex_dbg base")
    attrs = {
        "retained": re.search(r"M_XML retained bytes=(\d+) lock=1", text),
        "finished": re.search(
            r"finished polls=(\d+) start=(\d+) pulsed=(\d+) session_started=(\d+) "
            r"M=(\d+) HIST_H_calls=(\d+) HIST_H_bytes=(\d+) elapsed_ms=(\d+)", text
        ),
        "getf1": re.search(r"getf1_191_records=(\d+) getf1_191_dropped=(\d+)", text),
    }
    _require(all(item is not None for item in attrs.values()), f"{label}: retained/finished/getf1 line missing")
    retained = int(attrs["retained"].group(1))
    fin = [int(x) for x in attrs["finished"].groups()]
    gf = [int(x) for x in attrs["getf1"].groups()]
    _require(fin[0] > 0 and fin[1:4] == [1, 1, 1], f"{label}: run did not reach started/pulsed")
    _require(fin[4] == retained and fin[6] > 0 and fin[7] > 0 and gf[1] == 0, f"{label}: inconsistent finished counters")
    return int(entry.group(2)), {
        "polls": fin[0], "retained_M_bytes": retained, "hist_h_callbacks": fin[5],
        "hist_h_bytes": fin[6], "getf1_rows": gf[0], "getf1_dropped": gf[1],
    }


def _audit_monitor(rows: list[dict[str, str]], events: list[dict[str, str]], slot: int, counts: dict[tuple[str, str], int]) -> dict[str, Any]:
    _require([int(x["sequence"]) for x in rows] == list(range(len(rows))), "monitor: sequence discontinuity")
    observed = Counter((x["kind"], x["status"]) for x in rows)
    _require(dict(observed) == counts, "monitor: kind/status counts differ from frozen run")
    installed = set()
    for row in rows:
        if row["kind"] == "1" and row["status"] == "0":
            _require(int(row["new_dr7"]) == DR7_SLOT and int(row["dr0"]) == slot, "monitor: installed DR7/DR0 differs")
            installed.add(row["tid"])
    _require(all(x["tid"] in installed for x in events), "hardware event from a thread without recorded successful DR install")
    return {
        "rows": len(rows),
        "kind_status_counts": {f"{kind}/{status}": value for (kind, status), value in sorted(observed.items())},
        "successful_install_unique_threads": len(installed),
        "all_event_threads_in_successful_install_set": True,
        "limit": "Inaccessible/exited threads and failed installs cannot prove absence of other writes.",
    }


def _common_reads(rows: list[dict[str, str]], count: int, table: int, slot: int) -> dict[str, Any]:
    _require([int(x["sequence"]) for x in rows] == list(range(count)), "GetF1: sequence/row count mismatch")
    _require(all(x["id"] == "191" for x in rows), "GetF1: non-F6 id")
    _require(all(int(x["table"]) == table and int(x["slot"]) == slot for x in rows), "GetF1: table/slot changed")
    _require(slot - table == SLOT_FROM_TABLE, "GetF1: slot is not table+0x15b64")
    _require(all(x["xmm0_bits"] == x["slot_bits"] for x in rows), "GetF1: return XMM0 differs from report table slot")
    bits = [int(x["xmm0_bits"]) for x in rows]
    nonzero = [x for x in bits if x != 0]
    returns = Counter(hex(int(x["return_address"]) - EX_BASE) for x in rows)
    return {
        "rows": count,
        "all_xmm0_equal_slot_bits": True,
        "nonzero_reads": len(nonzero),
        "distinct_nonzero_read_bits": len(set(nonzero)),
        "return_site_counts": {key: returns[key] for key in sorted(returns)},
        "bits": bits,
    }


def _audit_run_a(reads: list[dict[str, str]], events: list[dict[str, str]], monitor: list[dict[str, str]], log: str) -> dict[str, Any]:
    table, slot = 2692303384496, 2692303473428
    count_cell = 2692307338008
    _, meta = _log_meta(log, "run A")
    _require(meta == {"polls": 5799, "retained_M_bytes": 710460, "hist_h_callbacks": 1629, "hist_h_bytes": 102863, "getf1_rows": 5304, "getf1_dropped": 0}, "run A: log metrics differ")
    read = _common_reads(reads, 5304, table, slot)
    bits = read.pop("bits")
    _require(read["nonzero_reads"] == 5091 and read["distinct_nonzero_read_bits"] == 109, "run A: GetF1 nonzero cardinality differs")
    _require(read["return_site_counts"] == {"0x190184": 5190, "0x1a06a3": 114}, "run A: GetF1 return sites differ")
    _require(bits.index(next(x for x in bits if x)) == 213, "run A: first nonzero GetF1 index differs")
    monitoring = _audit_monitor(monitor, events, count_cell, {("1", "0"): 45, ("2", "87"): 1, ("3", "0"): 10, ("3", "87"): 35})
    _require(len(events) == 31 and [int(x["sequence"]) for x in events] == list(range(31)), "run A: hardware event sequence differs")
    _require(all(int(x["cell_address"]) == count_cell for x in events), "run A: hardware watch address differs")
    _require(all(int(events[i]["previous_bits"]) == int(events[i - 1]["cell_bits"]) for i in range(1, 31)) and events[0]["previous_bits"] == "0", "run A: watched count value chain broken")
    feeder = [x for x in reads if int(x["return_address"]) == FEEDER_RETURN]
    feather_nonzero = [int(x["xmm0_bits"]) for x in feeder if int(x["xmm0_bits"]) != 0]
    _require(len(feeder) == 114 and len(feather_nonzero) == 109 and len(set(feather_nonzero)) == 109, "run A: feeder return cardinality differs")
    stores = [x for x in events if int(x["rip_rva"]) == 0xE826CA4]
    _require(len(stores) == 13 and all(x["tid"] == "56776" for x in stores), "run A: monitored count-store count/thread differs")
    _require([int(x["cell_bits"]) for x in stores] == list(range(1, 14)), "run A: monitored count values differ")
    hardware_raw = [int(x["source2"]) for x in stores]
    _require(hardware_raw == feather_nonzero[-13:], "run A: feeder nonzero tail differs from count stores' first terminal source")
    by_value = {int(x["xmm0_bits"]): int(x["qpc"]) for x in feeder if int(x["xmm0_bits"]) != 0}
    deltas = [int(x["qpc"]) - by_value[int(x["source2"])] for x in stores]
    _require(all(x > 0 for x in deltas), "run A: count store did not follow matching feeder return trace")
    return {
        "getf1": read,
        "feeder_calls": len(feeder), "feeder_nonzero_calls": len(feather_nonzero),
        "monitor": monitoring,
        "hardware_events": 31,
        "monitored_count_stores": 13,
        "monitored_count_cell_values": [int(x["cell_bits"]) for x in stores],
        "monitored_first_terminal_source_bits": hardware_raw,
        "monitored_source_matches_feeder_nonzero_tail": True,
        "store_minus_feeder_qpc_ticks": [min(deltas), max(deltas)],
        "scope": "DR0 installed only late; the 13 stores are a tail, not the total admitted count.",
        "log": meta,
    }


def _audit_run_b(reads: list[dict[str, str]], events: list[dict[str, str]], monitor: list[dict[str, str]], log: str) -> dict[str, Any]:
    table, slot = 1398142427776, 1398142516708
    _, meta = _log_meta(log, "run B")
    _require(meta == {"polls": 5949, "retained_M_bytes": 708930, "hist_h_callbacks": 1629, "hist_h_bytes": 102859, "getf1_rows": 5513, "getf1_dropped": 0}, "run B: log metrics differ")
    read = _common_reads(reads, 5513, table, slot)
    bits = read.pop("bits")
    _require(read["nonzero_reads"] == 5286 and read["distinct_nonzero_read_bits"] == 109, "run B: GetF1 nonzero cardinality differs")
    _require(read["return_site_counts"] == {"0x190184": 5399, "0x1a06a3": 114}, "run B: GetF1 return sites differ")
    monitoring = _audit_monitor(monitor, events, slot, {("1", "0"): 44, ("2", "87"): 6, ("3", "0"): 10, ("3", "87"): 34})
    feeder = [x for x in reads if int(x["return_address"]) == FEEDER_RETURN]
    feeder_nonzero = [int(x["xmm0_bits"]) for x in feeder if int(x["xmm0_bits"]) != 0]
    _require(len(feeder) == 114 and len(feeder_nonzero) == 109 and len(set(feeder_nonzero)) == 109, "run B: feeder return cardinality differs")
    _require(len(events) == 111 and [int(x["sequence"]) for x in events] == list(range(111)), "run B: hardware event sequence differs")
    _require(all(int(x["rbx"]) == table and int(x["cell_address"]) == slot for x in events), "run B: table/cell register evidence differs")
    _require(all(int(x["rip_abs"]) == AVX_BASE + 0x371D9D and int(x["rip_rva"]) == 0x371D9D and int(x["dr6"]) == 0xFFFF0FF1 for x in events), "run B: hardware RIP/DR6 differs")
    _require(all(x["tid"] == "9356" for x in events), "run B: hardware write thread differs")
    values = [int(x["cell_bits"]) for x in events]
    _require(values[:2] == [0, 0] and values[2:] == feeder_nonzero, "run B: hardware stores differ from ordered nonzero feeder returns")
    _require(all(int(events[i]["previous_bits"]) == values[i - 1] for i in range(1, len(events))) and events[0]["previous_bits"] == "0", "run B: watched cell value chain broken")
    _require(set(feeder_nonzero) == {x for x in bits if x != 0} == set(x for x in values if x != 0), "run B: read and write nonzero value sets differ")
    return {
        "getf1": read,
        "feeder_calls": len(feeder), "feeder_nonzero_calls": len(feeder_nonzero),
        "ordered_feeder_nonzero_equals_hardware_stores": True,
        "monitor": monitoring,
        "hardware_events": 111,
        "initial_zero_stores": 2,
        "nonzero_stores": 109,
        "store_values_hex_first_last": [f"0x{values[2]:08x}", f"0x{values[-1]:08x}"],
        "log": meta,
    }


def _audit_run_c(reads: list[dict[str, str]], events: list[dict[str, str]], monitor: list[dict[str, str]], writers: list[dict[str, str]], log: str) -> dict[str, Any]:
    table, slot = 1818147187184, 1818147276116
    _, meta = _log_meta(log, "run C")
    _require(meta == {"polls": 5930, "retained_M_bytes": 707714, "hist_h_callbacks": 1629, "hist_h_bytes": 102859, "getf1_rows": 5529, "getf1_dropped": 0}, "run C: log metrics differ")
    read = _common_reads(reads, 5529, table, slot)
    bits = read.pop("bits")
    _require(read["nonzero_reads"] == 5287 and read["distinct_nonzero_read_bits"] == 108, "run C: GetF1 nonzero cardinality differs")
    _require(read["return_site_counts"] == {"0x190184": 5418, "0x1a06a3": 111}, "run C: GetF1 return sites differ")
    monitoring = _audit_monitor(monitor, events, slot, {("1", "0"): 44, ("2", "5"): 1, ("2", "87"): 6, ("3", "0"): 10, ("3", "87"): 34})
    feeder = [x for x in reads if int(x["return_address"]) == FEEDER_RETURN]
    feeder_nonzero = [int(x["xmm0_bits"]) for x in feeder if int(x["xmm0_bits"]) != 0]
    _require(len(feeder) == 111 and len(feeder_nonzero) == 106 and len(set(feeder_nonzero)) == 106, "run C: feeder return cardinality differs")
    _require(len(events) == 110 and [int(x["sequence"]) for x in events] == list(range(110)), "run C: hardware event sequence differs")
    _require(all(int(x["rbx"]) == table and int(x["cell_address"]) == slot for x in events), "run C: table/cell register evidence differs")
    _require(all(int(x["rip_abs"]) == AVX_BASE + 0x371D9D and int(x["rip_rva"]) == 0x371D9D and int(x["dr6"]) == 0xFFFF0FF1 for x in events), "run C: hardware RIP/DR6 differs")
    _require(all(x["tid"] == "57144" for x in events), "run C: hardware write thread differs")
    values = [int(x["cell_bits"]) for x in events]
    _require(values[:2] == [0, 0] and len([v for v in values if v]) == 108, "run C: hardware zero/nonzero split differs")
    _require(all(int(events[i]["previous_bits"]) == values[i - 1] for i in range(1, len(events))) and events[0]["previous_bits"] == "0", "run C: watched cell value chain broken")
    _require(set(v for v in values if v) == set(v for v in bits if v), "run C: all-read nonzero set differs from hardware writes")
    _require([int(x["sequence"]) for x in writers] == list(range(41783)), "run C: writer trace sequence differs")
    counts = Counter((x["site"], x["kind"]) for x in writers)
    _require(dict(counts) == {("2", "2"): 41668, ("0", "0"): 115}, "run C: writer site/kind counts differ")
    wrapper = [x for x in writers if x["site"] == "0"]
    _require(all((x["rdx"], x["r9"], x["rcx"]) == ("191", "0", "1818149284000") for x in wrapper), "run C: wrapper entry id/context argument differs")
    _require(all(x["x0_bits"] == x["x1_bits"] == x["x2_bits"] == x["value_bits"] for x in wrapper), "run C: wrapper entry XMM/value bits differ")
    nonzero_wrapper = [x for x in wrapper if int(x["x2_bits"]) != 0]
    nonzero_events = [x for x in events if int(x["cell_bits"]) != 0]
    _require(len(nonzero_wrapper) == 108 and [int(x["x2_bits"]) for x in nonzero_wrapper] == [int(x["cell_bits"]) for x in nonzero_events], "run C: wrapper nonzero XMM2 sequence differs from hardware stores")
    _require(Counter(x["rax"] for x in nonzero_wrapper) == {str(PRODUCER_CALL_RETURN): 108}, "run C: wrapper nonzero stack-top RVA differs")
    zeros = [x for x in wrapper if int(x["x2_bits"]) == 0]
    _require(len(zeros) == 7 and Counter(x["rax"] for x in zeros) == {str(ZERO_LOOP_RETURN): 7}, "run C: wrapper zero stack-top RVA differs")
    deltas = [int(x["qpc"]) - int(y["qpc"]) for x, y in zip(nonzero_wrapper, nonzero_events)]
    _require(all(d > 0 for d in deltas), "run C: wrapper QPC did not follow matching hardware store")
    return {
        "getf1": read,
        "feeder_calls": len(feeder), "feeder_nonzero_calls": len(feeder_nonzero),
        "feeder_nonzero_not_recorded_by_return_breakpoint": len({v for v in values if v} - set(feeder_nonzero)),
        "all_read_distinct_nonzero_equals_hardware_write_set": True,
        "monitor": monitoring,
        "hardware_events": 110,
        "initial_zero_stores": 2,
        "nonzero_stores": 108,
        "store_values_hex_first_last": [f"0x{values[2]:08x}", f"0x{values[-1]:08x}"],
        "writer_trace_rows": len(writers),
        "wrapper_entries_for_id191_context0": 115,
        "wrapper_nonzero_xmm2_sequence_equals_hardware_stores": True,
        "wrapper_nonzero_stack_top_rva": "0x383517",
        "wrapper_zero_stack_top_rva": "0x3620a5",
        "wrapper_entries_zero": 7,
        "wrapper_minus_store_qpc_ticks": [min(deltas), max(deltas)],
        "log": meta,
    }


def evaluate(root: Path | None = None, archive: Path | None = None) -> dict[str, Any]:
    root = ROOT if root is None else root
    archive = ARCHIVE if archive is None else archive
    pinned = verify_pins(root, archive)
    pe = (root / "Vibraimage_SDK/run/ViEngineAVX.dll").read_bytes()
    signatures = _audit_machine_code(pe)
    base = archive
    def text(run: str, name: str) -> str:
        return (base / run / name).read_text(encoding="utf-8")
    def parse(run: str, name: str, header: list[str]) -> list[dict[str, str]]:
        return _tsv(text(run, name), header, f"{run}/{name}")
    run_a = _audit_run_a(
        parse("run_a_getf1_queue", "vi_getf1_191_calls.tsv", GETF1_HEADER),
        parse("run_a_getf1_queue", "avx_scalar_watch_events.tsv", EVENT_HEADER),
        parse("run_a_getf1_queue", "avx_scalar_watch_monitor.tsv", MONITOR_HEADER),
        text("run_a_getf1_queue", "probe.log"),
    )
    run_b = _audit_run_b(
        parse("run_b_publisher_slot", "vi_getf1_191_calls.tsv", GETF1_HEADER),
        parse("run_b_publisher_slot", "avx_scalar_watch_events.tsv", EVENT_HEADER),
        parse("run_b_publisher_slot", "avx_scalar_watch_monitor.tsv", MONITOR_HEADER),
        text("run_b_publisher_slot", "probe.log"),
    )
    run_c = _audit_run_c(
        parse("run_c_callback_chain", "vi_getf1_191_calls.tsv", GETF1_HEADER),
        parse("run_c_callback_chain", "avx_scalar_watch_events.tsv", EVENT_HEADER),
        parse("run_c_callback_chain", "avx_scalar_watch_monitor.tsv", MONITOR_HEADER),
        parse("run_c_callback_chain", "avx_scalar_writer_trace.tsv", WRITER_HEADER),
        text("run_c_callback_chain", "probe.log"),
    )
    return {
        "schema": SCHEMA,
        "pinned_files": pinned,
        "vendor_avx_sha256": _sha(pe),
        "machine_code_signatures": signatures,
        "run_a": run_a,
        "run_b": run_b,
        "run_c": run_c,
        "static_interpretation": {
            "producer_rva": "0x383455..0x383575",
            "first_mean_call_rva": "0x383492",
            "mean_return_copied_to_xmm7_rva": "0x3834a8",
            "f6_value_load_from_xmm7_rva": "0x383507",
            "f6_setter_call_rva": "0x383512",
            "saved_return_rva": "0x383517",
            "setter_target_store_rva": "0x371d94",
            "next_instruction_where_DR0_traps_rva": "0x371d9d",
            "setter_tail_indirect_jump_rva": "0x371e47",
            "observed_wrapper_rva": "0x3603c0",
            "arithmetic_downstream_of_mean": "The first 0x383970 return is copied to XMM7, then passed as XMM2 to the setter. The earlier moving-mean reconstruction is prior-round evidence; this audit verifies the handoff and runtime value identity, not a new full window replay.",
        },
        "limits": [
            "Three local synthetic-video runs; dynamic addresses, windows and write counts are run-specific.",
            "DR0 observes only threads with recorded successful installation. Failed or exited thread installs do not exclude other writes.",
            "Run A monitors only a 13-store tail after late installation; Run C software feeder-return trace misses two nonzero stores that remain present in the all-GetF1 read set and hardware events.",
            "This is native factor provenance, not production integration or a histogram/XML producer; overall production remains 0/2.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = evaluate()
    encoded = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output is not None:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(encoded.encode("utf-8"))
    a, b, c = result["run_a"], result["run_b"], result["run_c"]
    print(
        f"OK {SCHEMA}: pinned={result['pinned_files']} signatures={len(result['machine_code_signatures'])} "
        f"A_getf1={a['getf1']['rows']}/{a['getf1']['rows']} tail={a['monitored_count_stores']} "
        f"B_writes={b['hardware_events']} ordered_feeder={b['nonzero_stores']}/{b['nonzero_stores']} "
        f"C_writes={c['hardware_events']} wrapper_nonzero={c['nonzero_stores']}/{c['nonzero_stores']} "
        f"json_sha256={_sha(encoded.encode('utf-8'))}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
