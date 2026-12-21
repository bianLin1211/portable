#!/usr/bin/env python3
"""Read-only audit of the two R73 captures from the shipped AVX engine."""
from __future__ import annotations
import argparse
import hashlib
import json
import statistics
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis"
SCHEMA = "vibra.native-avx-scalar-writer-audit-r73/v1"
TRACE_HEADER = "\t".join(("sequence qpc kind site tid value_bits value_f32 cell_before_bits "
                         "cell_before_f32 cell_after_bits cell_after_f32 rdx r9 rcx rax rbx "
                         "rdi cell_address x0_bits x1_bits x2_bits").split())
LIVE_HEADER = "poll\tms\tid\tsub_id\tbits\tf32\ttime\tprogress\tnframe\tready"
PREFIX_A = "native_avx_scalar_writer_r73_run_a/"
PREFIX_B = "native_avx_scalar_writer_r73_run_b/"
PINS = {
    PREFIX_A+"avx_scalar_writer_trace.tsv": "3403716f0bf67da56899e983e7b47156816e6fb79a0adf310d05b6a65ef90191",
    PREFIX_A+"native_scalar_writer_probe.cpp": "efa473226eb29aa96b4ccc45f776d5576d371201df0a4fbeafcd7fcbed28fc2a",
    PREFIX_A+"live.tsv": "2c2b9e450a2686d0396e510ca2d4d7d19806d5756de898adb4a39317e574469b",
    PREFIX_A+"native_M.xml": "8bbc7f281ab9987b905d85e8f7a6caff3fbf85ce93c0141af28134151afc4b0f",
    PREFIX_A+"native_hist_h_callback_stream.txt": "a7529d27b775c1da70c6d9905b8f8aef86be2c30b08ce0058a68273bfa46394c",
    PREFIX_A+"native_var_events.csv": "38e21163800877e9d11fdb0f8d3a1f7982d7e0b73a238fe1ce11b2b80501cd0b",
    PREFIX_A+"probe.log": "963cdd144312a97c042ac5f28b129133e896487cf02811d73c4e2c6db3898d59",
    PREFIX_B+"avx_scalar_writer_trace.tsv": "31d250f83e030ae15619154472f842e1dcc4374c4e1cc23635f3351da742890a",
    PREFIX_B+"native_scalar_writer_full_probe.cpp": "f8c8953d17e50ca6f7de7bd7c4710aa1b7c4b937749a27202268410f5b9652af",
    PREFIX_B+"live.tsv": "864cefd9749ab557897f01432f64f1cb68eb51ece9d43435ec47fb54b03af287",
    PREFIX_B+"native_M.xml": "af31b6b5148e512cc46243386639aeafeb77b60690df84e63fe808074fe0773d",
    PREFIX_B+"native_hist_h_callback_stream.txt": "bf88a74d6480e85a48fa7db0f5ae28919516bcee30cf8bd4ada98a8d02056372",
    PREFIX_B+"native_var_events.csv": "ff60471264a27f38d2272854e5af4bab55b346fb90661ba8c8fde908e02445bf",
    PREFIX_B+"probe.log": "16cef41d865a62337193d072bedce03e3f88d57b6002dea75090fe492c968c75",
}
DLL_REL = "Vibraimage_SDK/run/ViEngineAVX.dll"
DLL_SHA = "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f"
CERT = {
    "setter_store_371d90": "c5f828c6c5fa1184fb744f0100",
    "reset_loop_362080": "bba30000006666660f1f840000000000488b8ff80300004533c9c5e857d28bd3e85bfc0000ffc381fb2701",
    "reader_382536": "c5fa10b40ae45a0100c5fa105354bab7",
    "call_382544": "bab7000000e8b2f7feff",
    "call_360a4b": "e8b0120100",
    "call_38285d": "e89ef4feff",
}

class AuditError(ValueError):
    pass

def need(ok: bool, message: str) -> None:
    if not ok:
        raise AuditError(message)

def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()

def verify_pins(root: Path, archive: Path) -> None:
    for rel, expected in PINS.items():
        path = archive / rel
        need(path.is_file(), f"missing pinned file: {rel}")
        need(sha(path.read_bytes()) == expected, f"pin mismatch: {rel}")
    need(sha((root / DLL_REL).read_bytes()) == DLL_SHA, "vendor AVX pin mismatch")

def read_lines(path: Path) -> list[str]:
    raw = path.read_bytes()
    need(raw.endswith(b"\r\n") and b"\n" not in raw.replace(b"\r\n", b""),
         f"not strict CRLF with final newline: {path.name}")
    return raw.decode("utf-8").split("\r\n")[:-1]

def read_trace(path: Path) -> list[dict[str, str]]:
    lines = read_lines(path)
    need(lines[0] == TRACE_HEADER, "trace header mismatch")
    rows = []
    for i, line in enumerate(lines[1:]):
        cols = line.split("\t")
        need(len(cols) == 21, f"trace row {i}: column count")
        row = dict(zip(lines[0].split("\t"), cols))
        for key in ("sequence", "qpc", "kind", "site", "tid", "value_bits",
                    "cell_before_bits", "rdx", "r9", "rcx", "rax", "rbx", "rdi",
                    "cell_address", "x0_bits", "x1_bits", "x2_bits"):
            need(row[key].isdigit(), f"trace row {i}: bad integer {key}")
            row[key] = int(row[key])
        need(row["sequence"] == i, "trace sequence not contiguous")
        need(row["kind"] in (0, 1) and row["site"] in (0, 1, 2), "trace kind/site")
        need(0 <= row["value_bits"] <= 0xffffffff and 0 <= row["cell_before_bits"] <= 0xffffffff,
             "trace bits outside uint32")
        rows.append(row)
    need(len(rows) > 0 and all(a["qpc"] < b["qpc"] for a, b in zip(rows, rows[1:])),
         "QPC not strictly increasing")
    return rows

def read_live(path: Path) -> list[tuple[int, int, int, int]]:
    lines = read_lines(path)
    need(lines[0] == LIVE_HEADER, "live header mismatch")
    out = []
    last_poll = -1
    for i, line in enumerate(lines[1:]):
        cols = line.split("\t")
        need(len(cols) == 10, f"live row {i}: column count")
        poll, _, ident, sub, bits = int(cols[0]), cols[1], int(cols[2]), int(cols[3]), int(cols[4])
        need(poll >= last_poll and 0 <= bits <= 0xffffffff, "live poll/bits")
        out.append((poll, ident, sub, bits))
        last_poll = poll
    need(len(out) % 11 == 0, "live rows not 11 targets per poll")
    return out

def distinct(values):
    out = []
    for value in values:
        if not out or value != out[-1]:
            out.append(value)
    return out

def static_certificate(root: Path) -> dict:
    data = (root / DLL_REL).read_bytes()
    need(sha(data) == DLL_SHA and len(data) == 5110784, "certificate vendor identity")
    for name, expected in CERT.items():
        rva = int(name.rsplit("_", 1)[1], 16)
        off = rva - 0x1000 + 0x400  # pinned PE: .text RVA 0x1000, raw pointer 0x400
        need(data[off:off+len(bytes.fromhex(expected))].hex() == expected,
             f"vendor instruction bytes changed: {name}")
    return {"dll_sha256": DLL_SHA, "instructions": CERT,
            "note": "Pinned bytes; this is not a general PE disassembler."}

def evaluate(root: Path = ROOT, archive: Path = ARCHIVE, check_pins: bool = True) -> dict:
    if check_pins:
        verify_pins(root, archive)
    cert = static_certificate(root)
    ta = read_trace(archive / (PREFIX_A+"avx_scalar_writer_trace.tsv"))
    tb = read_trace(archive / (PREFIX_B+"avx_scalar_writer_trace.tsv"))
    need(len(ta) == 509 and len(tb) == 1025, "trace lengths")
    need(all(r["kind"] == 1 and r["site"] == 1 and r["rdx"] == 183 and r["r9"] == 0 for r in ta),
         "run_a not single literal publisher id183 context0")
    need(sum(r["kind"] == 0 for r in tb) == 516 and sum(r["kind"] == 1 for r in tb) == 509,
         "wide kind totals")
    for rows in (ta, tb):
        need(len({r["cell_address"] for r in rows}) == 1, "cell address changed")
    need(ta[0]["cell_address"] - ta[0]["rcx"] == 0x15ae4, "run_a table/cell offset")
    need(tb[0]["cell_address"] - tb[0]["rcx"] == 0x15ae4, "run_b setter table/cell offset")
    need(len({r["tid"] for r in ta}) == 1 and len({r["tid"] for r in tb}) == 2, "thread sets")
    setter = [r for r in tb if r["kind"] == 0]
    outer = [r for r in tb if r["kind"] == 1]
    need(all(r["rdx"] == 183 and r["r9"] == 0 for r in setter), "wide setter filter/context")
    need(all(r["tid"] == outer[0]["tid"] and r["cell_before_bits"] == r["value_bits"]
             and r["rdx"] == 45 and r["r9"] == 0 for r in outer), "outer observation")
    arg_a = [r["value_bits"] for r in ta]
    nonzero = [r["value_bits"] for r in setter if r["value_bits"]]
    need(len(nonzero) == 509 and nonzero == arg_a, "run_a args != run_b nonzero setter args")
    need(len(set(nonzero)) == 182 and all(a != b for a, b in zip(nonzero, nonzero[1:])),
         "nonzero unique / no adjacent repeats")
    # State continuity through all setter entries, including clear-to-zero writes.
    state = 0
    for i, row in enumerate(setter):
        need(row["cell_before_bits"] == state, f"setter {i}: old cell != preceding write")
        state = row["value_bits"]
    zero_rows = [r for r in setter if r["value_bits"] == 0]
    need([r["sequence"] for r in zero_rows] == [0, 1, 2, 3, 12, 1023, 1024], "zero events")
    need([r["cell_before_bits"] for r in zero_rows] == [0, 0, 0, 0, 1013805572, 1020312030, 0],
         "zero event previous values")
    # The narrow run observed only the normal publisher. Its one discontinuity is a clear.
    gaps = []
    for i in range(1, len(ta)):
        expected = ta[i-1]["value_bits"]
        if ta[i]["cell_before_bits"] != expected:
            gaps.append({"before_index": i-1, "at_index": i, "expected": expected,
                         "observed": ta[i]["cell_before_bits"]})
    need(gaps == [{"before_index": 3, "at_index": 4, "expected": 1013805572, "observed": 0}],
         "narrow run continuity exception")
    # Each executed nonzero setter is immediately followed by its matching outer observation.
    pairs = []
    for i, row in enumerate(tb):
        if row["kind"] == 0 and row["value_bits"]:
            need(i+1 < len(tb), "missing paired outer entry")
            nxt = tb[i+1]
            need(nxt["kind"] == 1 and nxt["tid"] == row["tid"]
                 and nxt["value_bits"] == row["value_bits"]
                 and nxt["cell_before_bits"] == row["value_bits"]
                 and nxt["cell_address"] == row["cell_address"], "setter/outer mismatch")
            pairs.append({"setter_sequence": row["sequence"], "outer_sequence": nxt["sequence"],
                          "bits": row["value_bits"], "cell_read": nxt["cell_before_bits"],
                          "qpc_delta_ticks": nxt["qpc"] - row["qpc"]})
    need(len(pairs) == 509 and all(p["qpc_delta_ticks"] > 0 for p in pairs), "pair count/order")
    deltas = [p["qpc_delta_ticks"] for p in pairs]
    tid_counts = {str(t): {"setter": sum(r["tid"] == t for r in setter),
                           "outer": sum(r["tid"] == t for r in outer)}
                  for t in sorted({r["tid"] for r in tb})}
    expected_tids = {str(outer[0]["tid"]): {"setter": 511, "outer": 509}}
    expected_tids.update({str(t): {"setter": 5, "outer": 0}
                          for t in sorted({r["tid"] for r in setter}) if t != outer[0]["tid"]})
    need(tid_counts == expected_tids, "thread event counts")
    log_a = (archive / (PREFIX_A+"probe.log")).read_text(encoding="utf-8", errors="replace")
    log_b = (archive / (PREFIX_B+"probe.log")).read_text(encoding="utf-8", errors="replace")
    for line in ("entry_trace records=509", "finished polls=6028", "M=715000", "HIST_H_calls=1629",
                 "HIST_H_bytes=100883", "elapsed_ms=32875"):
        need(line in log_a, f"run_a log missing {line}")
    for line in ("entry_trace records=1025 setter_calls=16318", "finished polls=6047", "M=715103",
                 "HIST_H_calls=1629", "HIST_H_bytes=101014", "elapsed_ms=32984"):
        need(line in log_b, f"run_b log missing {line}")
    live_a = read_live(archive / (PREFIX_A+"live.tsv"))
    live_b = read_live(archive / (PREFIX_B+"live.tsv"))
    need(len(live_a) == 6028*11 and len(live_b) == 6047*11, "live poll counts")
    raw_a = distinct([bits for _, ident, sub, bits in live_a if (ident, sub) == (10009, 183)])
    raw_b = distinct([bits for _, ident, sub, bits in live_b if (ident, sub) == (10009, 183)])
    need(raw_a == raw_b and len(raw_a) == 512, "R73 raw183 run sequences differ")
    need(raw_a[:1] == [0] and raw_a[5] == 0, "raw initial/mid zeros")
    raw_nonzero = [x for x in raw_a if x]
    need(len(raw_nonzero) == 510 and raw_nonzero[:509] == nonzero
         and raw_nonzero[509] == 0x3c85c4a0 and raw_nonzero[509] not in nonzero,
         "raw183 does not equal setter stream plus recorded unexplained tail")
    direct = {}
    for ident in (191, 192, 193, 194):
        values = [bits for _, i, sub, bits in live_b if (i, sub) == (ident, 0)]
        need(len(values) == 6047, "direct target missing")
        runs = distinct(values)
        need(runs[0] == 0 and all(x != 0 for x in runs[1:]), "direct initial/changes")
        direct[str(ident)] = {"samples": len(values), "runs": len(runs),
                              "nonzero_runs": len(runs)-1, "first_nonzero_hex": f"{runs[1]:08x}",
                              "last_hex": f"{runs[-1]:08x}"}
    need([direct[str(i)]["nonzero_runs"] for i in (191, 192, 193, 194)] == [230, 229, 230, 229],
         "direct nonzero run counts")
    return {
        "schema": SCHEMA, "scope": "pinned shipped AVX DLL + two archived R73 captures; no vendor execution",
        "static_certificate": cert, "pinned_files": len(PINS)+1,
        "run_a": {"records": len(ta), "kind1_literal_publisher": len(ta), "unique_nonzero": 182,
                  "first_hex": f"{arg_a[0]:08x}", "last_hex": f"{arg_a[-1]:08x}",
                  "cell_before_zero_indices": [i for i, r in enumerate(ta) if r["cell_before_bits"] == 0],
                  "inferred_unlogged_clear_gaps": gaps},
        "run_b": {"records": len(tb), "setter_id183_entries": len(setter), "nonzero_args": len(nonzero),
                  "zero_args": len(zero_rows), "outer_entries": len(outer),
                  "all_setter_calls_reported_by_log": 16318, "tid_counts": tid_counts,
                  "setter_old_cell_matches_preceding_write": len(setter),
                  "paired_setter_then_outer": len(pairs),
                  "qpc_ticks": {"min": min(deltas), "median": statistics.median(deltas), "max": max(deltas),
                                "frequency_hz": 10000000},
                  "paired_observations": pairs},
        "zero_events": [{"sequence": r["sequence"], "tid": r["tid"], "before_bits": r["cell_before_bits"]}
                        for r in zero_rows],
        "polled_group_10009_sub_183": {"polls_each_run": [6028, 6047], "identical_distinct_runs": len(raw_a),
                                       "zero_run_indices": [0, 5], "nonzero_values": 510,
                                       "first_509_nonzero_equal_setter_args": 509,
                                       "first_hex": f"{raw_nonzero[0]:08x}", "last_setter_hex": f"{nonzero[-1]:08x}",
                                       "unexplained_final_hex": f"{raw_nonzero[509]:08x}",
                                       "unexplained_final_value_decimal": raw_nonzero[509]},
        "direct_observed": direct,
        "limits": [
            "Observed instruction sites are path evidence, not proof for other CPU variants or configurations.",
            "The seven zero writes are clear events; the wide trace has no caller-return column.",
            "Raw183 has one extra nonzero value not among the 509 normal setter arguments; its writer is unknown.",
            "Sub183 is a numeric grouped report channel. These data do not name it F6 or a histogram bin.",
            "No production source was changed or certified against native XML by this tool."
        ],
    }

def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = evaluate()
    data = (json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
    if args.output:
        args.output.write_bytes(data)
    b = report["run_b"]
    print(f"OK {SCHEMA}: setter183={b['setter_id183_entries']} nonzero={b['nonzero_args']} "
          f"zeros={b['zero_args']} paired={b['paired_setter_then_outer']} raw_prefix=509/510 "
          f"json_sha256={sha(data)}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
