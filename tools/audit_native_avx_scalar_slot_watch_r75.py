#!/usr/bin/env python3
"""Read-only audit of one R75 hardware-write-watch capture.

The watch covers one scalar cell in this process only.  It distinguishes
stores actually landing in that cell from values later returned by a grouped
getter.  It is diagnostic evidence, not a production measurement algorithm.
"""
from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis"
RUN = "native_avx_scalar_slot_watch_r75/"
SCHEMA = "vibra.native-avx-scalar-slot-watch-audit-r75/v1"
AVX = "Vibraimage_SDK/run/ViEngineAVX.dll"
STIMULUS = "report_video/sxt_640x480.avi"
QPC_HZ = 10_000_000  # QueryPerformanceFrequency in the recorded Windows run.
MAPPING = {
    183: ("VI_VAR_STAT_RES_F1X", "F1X"), 184: ("VI_VAR_STAT_RES_F1D", "F1D"),
    185: ("VI_VAR_STAT_RES_F1", "F1"), 186: ("VI_VAR_STAT_RES_F2", "F2"),
    187: ("VI_VAR_STAT_RES_F3", "F3"), 188: ("VI_VAR_STAT_RES_F4", "F4"),
    189: ("VI_VAR_STAT_RES_F5X", "F5X"), 190: ("VI_VAR_STAT_RES_F5", "F5"),
    191: ("VI_VAR_STAT_RES_F6", "F6"), 192: ("VI_VAR_STAT_RES_F7", "F7"),
    193: ("VI_VAR_STAT_RES_F8", "F8"), 194: ("VI_VAR_STAT_RES_F9", "F9"),
}
PINS = {
    RUN+"native_scalar_slot_watch_probe.cpp": "5b2bb4c842fcde2d33f9d07c5e6323f46e1b35625a240d4afe978cef68727941",
    RUN+"avx_scalar_watch_events.tsv": "6f56add945f4aa29c5ce7eb1f441ef16770fd090186a1365133149a75b9d2577",
    RUN+"avx_scalar_writer_trace.tsv": "aba18db1db9f0059cbd394087b2e583a9a407a65140961f19d3bcd8263d066ae",
    RUN+"avx_scalar_watch_monitor.tsv": "6d87cc98a3530b69dd08c7333311157d31dc3bd1e70dd305ca6e41a957d40fa4",
    RUN+"live.tsv": "53a4ff88ad925fffcc5c30c98d142faa5d46465e06a95e5f3b613db007e739dc",
    RUN+"native_M.xml": "fd39a7fb8d3509a15cd3ad9e0f0d94b1ffab8f30bd2ffda9b35f8b6875d137be",
    RUN+"native_hist_h_callback_stream.txt": "136526b996bf6196c813f5310abf25a109b79fa9b2d42990ae898430f6a44589",
    RUN+"native_var_events.csv": "379a72607715d294dd6e7da30906a0ad848a5b95c12b2486530d18e6ae0c7140",
    RUN+"probe.log": "fae26619bd47b4bb55a65d0d22c35cccfe4ea24591e965e5c0ce82512bb0f8fd",
    AVX: "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f",
    STIMULUS: "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22",
}


class AuditError(ValueError):
    pass


def need(ok: bool, message: str) -> None:
    if not ok:
        raise AuditError(message)


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def show(bits: int) -> dict:
    need(0 <= bits <= 0xffffffff, "binary32 bits out of range")
    return {"bits": bits, "bits_hex": f"{bits:08x}",
            "f32": struct.unpack("<f", bits.to_bytes(4, "little"))[0]}


def f32bits(text: str | None) -> int:
    need(text is not None, "missing numeric report text")
    return struct.unpack("<I", struct.pack("<f", float(text)))[0]


def verify_pins(root: Path, archive: Path) -> None:
    for rel, expected in PINS.items():
        path = archive / rel if rel.startswith(RUN) else root / rel
        need(path.is_file(), "missing pinned evidence: " + rel)
        need(digest(path.read_bytes()) == expected, "pin mismatch: " + rel)


def rva_offset(image: bytes, rva: int) -> int:
    pe = int.from_bytes(image[0x3c:0x40], "little")
    need(image[pe:pe+4] == b"PE\0\0", "invalid PE signature")
    sections = int.from_bytes(image[pe+6:pe+8], "little")
    optional_size = int.from_bytes(image[pe+20:pe+22], "little")
    table = pe + 24 + optional_size
    for index in range(sections):
        at = table + index * 40
        virtual_size, virtual_address, raw_size, raw_at = [
            int.from_bytes(image[at + off:at + off + 4], "little")
            for off in (8, 12, 16, 20)
        ]
        if virtual_address <= rva < virtual_address + max(virtual_size, raw_size):
            delta = rva - virtual_address
            need(delta < raw_size, "RVA has no backed bytes")
            return raw_at + delta
    raise AuditError("RVA not in a PE section")


def audit_static(root: Path) -> dict:
    image = (root / AVX).read_bytes()
    off, after = rva_offset(image, 0x371d94), rva_offset(image, 0x371d9d)
    store = image[off:off+9]
    following = image[after:after+9]
    need(store.hex() == "c5fa1184fb744f0100", "unexpected slot store bytes")
    need(following.hex() == "c5fa11bcfb784f0100", "unexpected following store bytes")
    return {
        "vendor_sha256": digest(image),
        "target_cell_store": {"rva": "0x371d94", "bytes_hex": store.hex(),
                              "instruction": "vmovss dword ptr [rbx+rdi*8+0x14f74],xmm0"},
        "trap_reported_at_next_instruction": {"rva": "0x371d9d", "bytes_hex": following.hex(),
                                               "instruction": "vmovss dword ptr [rbx+rdi*8+0x14f78],xmm7"},
        "note": "A data-breakpoint trap is taken after the target store; the recorded RIP is the following instruction.",
    }


WATCH_HEADER = [
    "sequence", "qpc", "tid", "dr6", "rip_abs", "rip_rva", "cell_bits", "previous_bits",
    "cell_address", "avx_base", "rsp", "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp",
    "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "stack0", "stack1", "stack2", "stack3",
]
MONITOR_HEADER = ["sequence", "qpc", "tid", "kind", "status", "old_dr7", "new_dr7", "dr0"]
WRITER_HEADER = [
    "sequence", "qpc", "kind", "site", "tid", "value_bits", "value_f32", "cell_before_bits",
    "cell_before_f32", "cell_after_bits", "cell_after_f32", "rdx", "r9", "rcx", "rax", "rbx",
    "rdi", "cell_address", "x0_bits", "x1_bits", "x2_bits",
]


def table(path: Path, header: list[str]) -> list[dict[str, str]]:
    lines = path.read_text(encoding="utf-8").splitlines()
    need(bool(lines) and lines[0].split("\t") == header, "TSV header mismatch: " + path.name)
    rows = []
    for line in lines[1:]:
        cells = line.split("\t")
        need(len(cells) == len(header), "TSV column count: " + path.name)
        rows.append(dict(zip(header, cells)))
    return rows


def audit_watch(run: Path) -> tuple[dict, dict]:
    events = table(run / "avx_scalar_watch_events.tsv", WATCH_HEADER)
    need(len(events) == 512, "watch event count")
    need([int(e["sequence"]) for e in events] == list(range(512)), "watch event sequence")
    previous = 0
    qpcs = []
    for event in events:
        need(int(event["dr6"]) == 0xffff0ff1 and (int(event["dr6"]) & 1), "watch DR6")
        need(int(event["rip_rva"]) == 0x371d9d, "watch RIP RVA")
        need(int(event["avx_base"]) == 140733098426368, "watch module base")
        need(int(event["rip_abs"]) == int(event["avx_base"]) + 0x371d9d, "watch RIP absolute")
        need(int(event["cell_address"]) == 1773556243796, "watched cell address")
        need(int(event["previous_bits"]) == previous, "watch old-value chain")
        bits = int(event["cell_bits"])
        need(0 <= bits <= 0xffffffff, "watch cell bits")
        previous = bits
        qpcs.append(int(event["qpc"]))
    need(all(a < b for a, b in zip(qpcs, qpcs[1:])), "watch QPC not strictly increasing")
    tids = Counter(int(e["tid"]) for e in events)
    need(tids == {47596: 510, 50444: 2}, "watch thread distribution")
    values = [int(e["cell_bits"]) for e in events]
    nonzero = [v for v in values if v]
    need(len(nonzero) == 492 and len(set(vals for vals in nonzero)) == 450, "watch value diversity")
    need(values[-2:] == [0, 0], "watch final resets")
    need(int(events[-3]["cell_bits"]) == 984357329, "watch final raw value")
    need(int(events[0]["cell_bits"]) == 1065186953, "watch first observed value")
    summary = {
        "events": len(events), "all_same_rip_after_store_rva": "0x371d9d",
        "threads": {str(k): v for k, v in sorted(tids.items())},
        "distinct_values_including_zero": len(set(values)), "distinct_nonzero_values": len(set(nonzero)),
        "nonzero_stores": len(nonzero), "zero_stores": len(values) - len(nonzero),
        "first_qpc": qpcs[0], "last_qpc": qpcs[-1],
        "first_observed": show(values[0]), "last_nonzero": show(nonzero[-1]),
        "final_two_stores": [show(v) for v in values[-2:]],
    }
    monitor = table(run / "avx_scalar_watch_monitor.tsv", MONITOR_HEADER)
    need(len(monitor) == 99 and [int(e["sequence"]) for e in monitor] == list(range(99)), "monitor rows")
    need(Counter((e["kind"], e["status"]) for e in monitor) ==
         {("1", "0"): 49, ("3", "87"): 39, ("3", "0"): 10, ("2", "87"): 1}, "monitor outcome counts")
    installed = {}
    for tid in (47596, 50444):
        hits = [e for e in monitor if int(e["tid"]) == tid and e["kind"] == "1"]
        need(len(hits) == 1, "monitor install per observed writer")
        event = hits[0]
        need(event["status"] == "0" and int(event["old_dr7"]) == 0 and int(event["new_dr7"]) == 851969, "DR setup")
        need(int(event["dr0"]) == 1773556243796, "DR0 watched address")
        installed[tid] = int(event["qpc"])
    need(installed[50444] < qpcs[0] and installed[47596] < qpcs[0], "watch installed before first event")
    restored = [e for e in monitor if int(e["tid"]) == 50444 and e["kind"] == "3"]
    need(len(restored) == 1 and restored[0]["status"] == "0", "control-thread DR restoration")
    summary["monitor"] = {
        "successful_installs": 49, "failed_installs": 1, "restored_successfully": 10,
        "restore_open_or_context_failures": 39, "failure_status": 87,
        "installed_at_qpc": {str(k): v for k, v in installed.items()},
        "note": "Only threads with successful local DR0 installation are instrumented; absence of events on uninstrumented threads is not proved.",
    }
    return summary, {"events": events, "qpcs": qpcs, "installed": installed}


def audit_writer(run: Path, observed: dict) -> dict:
    writer = table(run / "avx_scalar_writer_trace.tsv", WRITER_HEADER)
    need(len(writer) == 1025, "writer row count")
    need([int(r["sequence"]) for r in writer] == list(range(1025)), "writer sequence")
    site0 = [r for r in writer if r["kind"] == "0"]
    site1 = [r for r in writer if r["kind"] == "1"]
    need(len(site0) == 516 and len(site1) == 509, "writer kind counts")
    need(Counter((r["tid"], r["rdx"]) for r in site0) == {("47596", "183"): 511, ("50444", "183"): 5}, "site0 identities")
    need(all(r["tid"] == "47596" and r["rdx"] == "45" for r in site1), "site1 identities")
    need(all(int(r["cell_address"]) == 1773556243796 for r in site0), "publisher cell addresses")
    events = observed["events"]
    for offset, event in enumerate(events):
        entered = site0[offset + 4]
        need(int(event["qpc"]) > int(entered["qpc"]), "store must occur after publisher entry")
        need(int(entered["tid"]) == int(event["tid"]), "observed store and publisher thread")
        need(int(entered["value_bits"]) == int(event["cell_bits"]), "stored value differs from publisher xmm0")
        need(int(entered["cell_before_bits"]) == int(event["previous_bits"]), "stored previous value differs")
    return {
        "publisher_entries_for_183_context0": len(site0), "publisher_entries_other_id45": len(site1),
        "entry_calls_before_watch_armed": 4, "actual_stores_observed_after_arming": len(events),
        "exact_suffix_match": "writer[4:] == hardware events for tid, old bits, new bits",
        "publisher_entries_before_worker_installation_qpc": int(site0[3]["qpc"]) < observed["installed"][47596],
        "first_observed_store_after_installation_qpc": int(events[0]["qpc"]) > observed["installed"][47596],
    }


def read_report(path: Path) -> tuple[dict, dict]:
    root = ET.parse(path).getroot()
    out, counts = {}, {}
    for top in ("M", "M1", "M2"):
        entries = {}
        children = list(root.find(top))
        counts[top] = len(children)
        for item in children:
            ident = item.findtext("id")
            # Explicitly keep the later normalized occurrence of duplicate ids.
            entries[ident] = {key: f32bits(item.findtext(key)) for key in ("M", "S", "Vi")}
        out[top] = entries
    need(counts == {"M": 50, "M1": 50, "M2": 50}, "native report item count")
    return out, counts


def read_live(path: Path) -> dict[tuple[int, int], list[tuple[int, int, int]]]:
    lines = path.read_text(encoding="utf-8").splitlines()
    need(lines[0].split("\t") == ["poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready"], "live header")
    values = {}
    for line in lines[1:]:
        c = line.split("\t")
        need(len(c) == 10, "live column count")
        poll, ms, bits = int(c[0]), int(c[1]), int(c[4])
        need(0 <= bits <= 0xffffffff, "live bits range")
        values.setdefault((int(c[2]), int(c[3])), []).append((poll, ms, bits))
    return values


def audit_overlap(run: Path, observed_summary: dict, observed: dict) -> dict:
    reports, item_counts = read_report(run / "native_M.xml")
    live = read_live(run / "live.tsv")
    expected_keys = {(191, 0), (192, 0), (193, 0), (194, 0),
                     (10009, 191), (10009, 192), (10009, 193), (10009, 194),
                     (10009, 183), (10009, 184), (10009, 185)}
    need(set(live) == expected_keys and all(len(v) == 6072 for v in live.values()), "live target coverage")
    for samples in live.values():
        need([p for p, _, _ in samples] == list(range(6072)), "live poll sequence")
        need(all(a[1] <= b[1] for a, b in zip(samples, samples[1:])), "live ms not monotone")
    groups = []
    first_ms = []
    for sub in (183, 184, 185, 191, 192, 193, 194):
        samples = live[(10009, sub)]
        terminal = samples[-1][2]
        start = len(samples) - 1
        while start > 0 and samples[start-1][2] == terminal:
            start -= 1
        need(samples[start-1][2] != terminal, "terminal segment boundary")
        ident, factor = MAPPING[sub]
        expected = reports["M"][ident]["M"]
        need(terminal == expected, "group terminal differs from normalized native M")
        groups.append({"sub": sub, "factor": factor, "id": ident, "terminal": show(terminal),
                       "first_poll": samples[start][0], "first_ms": samples[start][1],
                       "consecutive_samples": len(samples) - start, "matches_M": True})
        first_ms.append(samples[start][1])
    need(all(x["first_poll"] == 5989 and x["first_ms"] == 32875 and x["consecutive_samples"] == 83 for x in groups), "terminal common boundary")
    direct = []
    for direct_id, group_sub in ((191, 191), (192, 192), (193, 193), (194, 194)):
        last = live[(direct_id, 0)][-1][2]
        grouped = live[(10009, group_sub)][-1][2]
        need(last != grouped, "direct and grouped terminal unexpectedly equal")
        direct.append({"direct_id": direct_id, "last_live": show(last), "group_terminal": show(grouped)})
    raw183 = live[(10009, 183)]
    raw_values = [bits for _, _, bits in raw183]
    need(observed_summary["last_nonzero"]["bits"] in raw_values and raw_values[-1] == groups[0]["terminal"]["bits"], "raw vs terminal group values")
    watch_values = {int(e["cell_bits"]) for e in observed["events"]}
    need(groups[0]["terminal"]["bits"] not in watch_values, "normalized terminal was observed written into scalar cell")
    preceding_raw = next(v for v in reversed(raw_values) if v != groups[0]["terminal"]["bits"])
    need(preceding_raw == observed_summary["last_nonzero"]["bits"], "last raw poll differs from last nonzero cell store")
    first_live_ms = next(ms for _, ms, bits in raw183 if bits == observed_summary["first_observed"]["bits"])
    need(first_live_ms == 15454, "first observed store / live correlation")
    def mapped(qpc: int) -> float:
        return round(first_live_ms + (qpc - observed["qpcs"][0]) * 1000.0 / QPC_HZ, 3)
    last_nonzero_qpc = int(observed["events"][-3]["qpc"])
    raw_zero_qpc = int(observed["events"][-2]["qpc"])
    mapped_last_raw, mapped_first_zero = mapped(last_nonzero_qpc), mapped(raw_zero_qpc)
    mapped_last_zero = mapped(observed["qpcs"][-1])
    need(mapped_last_raw < groups[0]["first_ms"] < mapped_first_zero, "raw->zero store interval does not bracket terminal getter")
    need(groups[0]["first_ms"] <= 33172, "M callback precedes terminal getter")
    need(mapped_first_zero > raw183[-1][1], "reset not after the final terminal getter sample")
    log = (run / "probe.log").read_text(encoding="utf-8")
    for phrase in [
        "[33172 ms] M_XML retained bytes=715476 lock=1",
        "[33719 ms] base Stop returned",
        "[33735 ms] watch cell=1773556243796 events=512 monitor_events=99 written=1",
        "[33735 ms] finished polls=6072 start=1 pulsed=1 session_started=1 M=715476 HIST_H_calls=1629 HIST_H_bytes=102859 elapsed_ms=33204",
    ]:
        need(phrase in log, "missing capture lifecycle line: " + phrase)
    return {
        "new_capture_group_vs_M": groups, "new_capture_matches": "7/7",
        "native_item_counts": item_counts,
        "direct_last_live_vs_group_terminal": direct,
        "scalar_cell_183": {
            "terminal_value_ever_observed_as_store": False,
            "preceding_raw_poll_value": show(preceding_raw),
            "terminal_group_first_poll": groups[0]["first_poll"],
            "terminal_group_first_ms": groups[0]["first_ms"],
            "terminal_group_consecutive_samples": groups[0]["consecutive_samples"],
            "terminal_group_last_ms": raw183[-1][1],
            "native_M_callback_ms": 33172,
            "first_watch_bits_first_live_ms": first_live_ms,
            "qpc_hz": QPC_HZ,
            "mapped_last_nonzero_store_ms_approx": mapped_last_raw,
            "mapped_first_zero_store_ms_approx": mapped_first_zero,
            "mapped_last_zero_store_ms_approx": mapped_last_zero,
            "bracket_note": "The QPC wall mapping is anchored to the first matching live sample and can lag a store by the polling interval; the measured zero stores occur about 58 ms after the last terminal getter sample.",
        },
    }


def evaluate(root: Path = ROOT, archive: Path = ARCHIVE, check_pins: bool = True) -> dict:
    if check_pins:
        verify_pins(root, archive)
    run = archive / RUN
    static = audit_static(root)
    observed_summary, observed = audit_watch(run)
    writer = audit_writer(run, observed)
    overlap = audit_overlap(run, observed_summary, observed)
    return {
        "schema": SCHEMA,
        "scope": "Bounded read-only Windows diagnostic on one captured run; not production and not a histogram or report-normalization derivation.",
        "static": static, "hardware_watch": observed_summary,
        "publisher_crosscheck": writer, "overlap": overlap,
        "limits": [
            "Only the single 4-byte cell at the recorded address was watched, only on successfully instrumented threads in this process.",
            "The first four publisher entries preceded instrumentation; the 512 observed stores match publisher entries [4:] exactly.",
            "RIP is after the target store. The following instruction stores to the adjacent cell, not the watched cell.",
            "No store containing the normalized M value was observed in the watched cell; this does not locate the report-backed grouped getter or its writer.",
            "No formula for normalized M/S/Vi, no other factor values beyond the seven checked, and no histH accumulation rule were recovered.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--archive", type=Path, default=ARCHIVE)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        result = evaluate(args.root.resolve(), args.archive.resolve())
    except (AuditError, OSError, ValueError, KeyError, ET.ParseError) as exc:
        print("AUDIT FAILED: " + str(exc))
        return 1
    data = (json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    if args.output:
        args.output.write_bytes(data)
    print("OK " + SCHEMA + ": stores=512 raw_value=0x3aac19d1 terminal_stored=0 new_capture=7/7 json_sha256=" + digest(data))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
