"""Read-only audit of one native F9 special-branch report-normalization capture.

The frozen fixture is a hardware-watch run against our own vendor child.  This
module never loads or patches a DLL.  It checks provenance, event provenance,
the native instruction slice, the saved F6 map value and the saved F9 object,
then compares the binary32 predictions with the retained native M report.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
import math
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = Path("analysis/native_avx_f9_report_specialization_r81")
SCHEMA = "vibra.native-avx-f9-report-specialization-audit-r81/v1"
PINS = {
    "analysis/native_avx_f9_report_specialization_r81/capture.json": "470fa7d832c5edf38f16f2df3061d53e9c968fe3f5006502dc3bbc78b808e11b",
    "analysis/native_avx_f9_report_specialization_r81/r81-probe.cpp": "87c268e414b89af8aa2c76ba181502e26d24558a4f08c0b091b82a7968d7e9b6",
    "analysis/native_avx_f9_report_specialization_r81/run_avx_scalar_watch_context.bin": "f930fee2317f15a8dd32b6215b4b8c4ca2b7c0e647e9aa8b9ebc11bf16fab6c7",
    "analysis/native_avx_f9_report_specialization_r81/run_avx_scalar_watch_events.tsv": "c338ce49644fe7aad578eb65f3ac80646562fb59e639df9e6f55112e4fb12a52",
    "analysis/native_avx_f9_report_specialization_r81/run_avx_scalar_watch_monitor.tsv": "7b27bd60eabd4d17dca3e0d2a43f2941b526d5350f09de2af47eef16820cd961",
    "analysis/native_avx_f9_report_specialization_r81/run_avx_scalar_writer_trace.tsv": "dce65ec94093bc8909b2bb946353a6d7aeedece430ea2b0a12838549c076a785",
    "analysis/native_avx_f9_report_specialization_r81/run_exdbg_leaf_reads.tsv": "a5e0cc94caed4a9de57ef9a6546009b0393c09a7ecf9269b2919895b165179c8",
    "analysis/native_avx_f9_report_specialization_r81/run_exdbg_leaf_snapshots.bin": "aa269eacdb0a1cf1d5c2fdfff06f25e6dfb35d3bf0f5d57894801edebf9fce45",
    "analysis/native_avx_f9_report_specialization_r81/run_live.tsv": "4b2e671d621252bf604e9a5bab300d9a846c3adfcce29c8ae55fb074378a68f5",
    "analysis/native_avx_f9_report_specialization_r81/run_native_M.xml": "745377448ff6886ffecec4c3253f55460330819b1f1cfc50c717dc59fb99f62b",
    "analysis/native_avx_f9_report_specialization_r81/run_native_hist_h_callback_stream.txt": "8451eabf2ac91412485c989c5eb8783ac8c8a1a0ae69081b61afcd83ff40730b",
    "analysis/native_avx_f9_report_specialization_r81/run_native_var_events.csv": "9d3ae2835249be49ada1a89205a5a1bca859e703d3b96fc1ac6ec58920b0de57",
    "analysis/native_avx_f9_report_specialization_r81/run_probe.log": "a4cb559c716a5a4a84d0bc7ef0186beacc0be9de53c43e6b3e921cd4a65f6510",
    "Vibraimage_SDK/run/ViEngineEx_dbg.dll": "9ab75190dc78884b971d61058440580014e41c4edba454f65012a57618d754c4",
    "Vibraimage_SDK/run/ViEngineAVX.dll": "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f",
    "analysis/native_f6f9_time_windows_r58/stimulus.avi": "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f",
}
EXDBG_BASE = 0x7FFF08BF0000


class AuditError(ValueError):
    pass


def need(ok: bool, message: str) -> None:
    if not ok:
        raise AuditError(message)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def bits(x: float) -> int:
    return struct.unpack("<I", struct.pack("<f", x))[0]


def at(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def hex32(value: int) -> str:
    return f"0x{value:08x}"


def rva_bytes(pe: bytes, rva: int, size: int) -> bytes:
    pe_offset = struct.unpack_from("<I", pe, 0x3C)[0]
    need(pe[pe_offset:pe_offset + 4] == b"PE\0\0", "not a PE file")
    count = struct.unpack_from("<H", pe, pe_offset + 6)[0]
    optional_size = struct.unpack_from("<H", pe, pe_offset + 20)[0]
    table = pe_offset + 24 + optional_size
    for index in range(count):
        block = table + index * 40
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<IIII", pe, block + 8)
        span = max(virtual_size, raw_size)
        if virtual_address <= rva < virtual_address + span:
            offset = raw_pointer + rva - virtual_address
            result = pe[offset:offset + size]
            need(len(result) == size, f"short RVA read at 0x{rva:x}")
            return result
    raise AuditError(f"RVA outside PE sections: 0x{rva:x}")


def audit_machine(pe: bytes) -> dict:
    signatures = [
        (0x18C44F, "c745acbf000000", "mov dword ptr [rbp-0x54],0xbf: F6 report map key"),
        (0x18C45E, "e89986e7ff", "call relative 0x4afc: mapped-report lookup"),
        (0x18C463, "f30f105808", "movss xmm3,dword ptr [rax+8]: read F6 report sigma"),
        (0x18C468, "f30f591da83f0900", "mulss xmm3,dword ptr [rip+0x93fa8]: binary32 multiply"),
        (0x18C470, "f30f5d1d440f0900", "minss xmm3,dword ptr [rip+0x90f44]: binary32 minimum"),
        (0x18C47C, "f30f115e04", "movss dword ptr [rsi+4],xmm3: normalized F9 M store"),
    ]
    for rva, encoded, meaning in signatures:
        got = rva_bytes(pe, rva, len(bytes.fromhex(encoded)))
        need(got == bytes.fromhex(encoded), f"machine signature mismatch at 0x{rva:x}: {meaning}")
    c10 = rva_bytes(pe, 0x220418, 4)
    c1 = rva_bytes(pe, 0x21D3BC, 4)
    need(c10 == struct.pack("<f", 10.0), "multiply constant is not binary32 10.0")
    need(c1 == struct.pack("<f", 1.0), "minimum constant is not binary32 1.0")
    # End of each RIP-relative instruction plus its signed displacement.
    need(0x18C470 + 0x93FA8 == 0x220418, "mulss RIP target mismatch")
    need(0x18C478 + 0x90F44 == 0x21D3BC, "minss RIP target mismatch")
    return {
        "module": "ViEngineEx_dbg.dll",
        "function_rva": "0x18b9c0..0x18c656 (inclusive range audited from entry through return in R77)",
        "signatures": [{"rva": f"0x{r:x}", "bytes": b, "meaning": m} for r, b, m in signatures],
        "constants": {"10": {"rva": "0x220418", "hex": c10.hex(), "binary32": 10.0},
                       "1": {"rva": "0x21d3bc", "hex": c1.hex(), "binary32": 1.0}},
        "store_rva": "0x18c47c", "next_instruction_trap_rva": "0x18c481",
    }


def parse_events(data: bytes) -> list[dict]:
    reader = csv.DictReader(io.StringIO(data.decode("utf-8")), delimiter="\t", quoting=csv.QUOTE_NONE)
    required = {"sequence", "qpc", "tid", "dr6", "rip_abs", "cell_bits", "previous_bits", "cell_address", "rsi", "rax", "rbx", "r8", "r15"}
    need(reader.fieldnames is not None and required.issubset(reader.fieldnames), "event TSV header mismatch")
    rows = list(reader)
    need(len(rows) == 4, f"expected four hardware events, got {len(rows)}")
    result = []
    for row in rows:
        result.append({key: int(row[key]) for key in required})
    return result


def audit_events(rows: list[dict]) -> dict:
    need([r["sequence"] for r in rows] == [0, 1, 2, 3], "event sequence mismatch")
    need(all(a["qpc"] < b["qpc"] for a, b in zip(rows, rows[1:])), "event QPC not strictly increasing")
    need([r["tid"] for r in rows] == [51044, 9096, 9096, 51044], "event thread pattern mismatch")
    need(all(r["dr6"] == 0xFFFF0FF1 for r in rows), "DR6 is not the observed B0 status")
    need(len({r["cell_address"] for r in rows}) == 1, "watch address changed within saved run")
    cell = rows[0]["cell_address"]
    want_bits = [0, 0x3B958B5A, 0, 0xDDDDDDDD]
    previous = [0, 0, 0x3B958B5A, 0]
    need([r["cell_bits"] for r in rows] == want_bits, "watched cell sequence mismatch")
    need([r["previous_bits"] for r in rows] == previous, "hardware previous-value chain mismatch")
    for index in (0, 2):
        need(rows[index]["rip_abs"] - EXDBG_BASE == 0x190658, f"event {index} cleanup RIP mismatch")
    one = rows[1]
    need(one["rip_abs"] - EXDBG_BASE == 0x18C481, "write event RIP is not instruction after F9 M store")
    need((one["rip_abs"] - EXDBG_BASE == 0x18C481 and one["cell_bits"] == 0x3B958B5A), "store value mismatch")
    need(one["rsi"] + 4 == cell, "Rsi+4 does not equal watched store cell")
    need(one["rax"] == 0x15E5046AE58 and one["r8"] == one["rax"] - 0x28, "mapped-node register relation mismatch")
    need(one["rbx"] == 0x15E5046C3A8 and one["r15"] == 0x15E4FF175E0, "event registers mismatch")
    need(rows[3]["rip_abs"] == 0x7FFF1D6A1DC6 and rows[3]["cell_bits"] == 0xDDDDDDDD, "debug-heap fill event mismatch")
    return {"rows": len(rows), "tids": [r["tid"] for r in rows], "cell_bits": [hex32(r["cell_bits"]) for r in rows],
            "previous_bits": [hex32(r["previous_bits"]) for r in rows], "cell_address": cell,
            "normalizing_event": {"index": 1, "tid": one["tid"], "qpc": one["qpc"], "trap_rip_rva": "0x18c481",
                                   "store_rva": "0x18c47c", "rax": one["rax"], "r8_node_base": one["r8"], "rsi": one["rsi"]},
            "side_effects": ["event 0/2: Ex_dbg cleanup zeros", "event 3: debug heap fill 0xdddddddd; not report arithmetic"],
            "scope": "only this instrumented process's enabled DR0 watch; cleanup and heap-fill events are not model outputs"}


def audit_context(ctx: bytes, events: dict) -> dict:
    need(len(ctx) == 239808, "context binary length mismatch")
    obj = ctx[256:512]
    node = ctx[237768:237768 + 0x88]
    need(at(node, 0x20) == 0xBF, "mapped node key is not decimal 191")
    observed = {
        "mean": at(obj, 0), "normalized": at(obj, 4), "sigma": at(obj, 8), "ratio_not_yet_written": at(obj, 12),
        "trial_count": at(obj, 0x40), "id": at(obj, 0x50),
    }
    need(observed["mean"] == 0x3B958B5A and observed["normalized"] == 0x3B958B5A, "F9 M object words mismatch")
    need(observed["sigma"] == 0x3908D9D9, "F9 own sigma object word mismatch")
    need(observed["ratio_not_yet_written"] == 0 and observed["trial_count"] == 0x1C and observed["id"] == 0xC2, "F9 object metadata mismatch")
    need(struct.unpack_from("<Q", obj, 0x58)[0] == 0x15E4FF177F0, "saved map pointer mismatch")
    bounds = {name: at(obj, off) for name, off in {"BMin": 0x14, "CMin": 0x18, "BMax": 0x1C, "CMax": 0x20}.items()}
    need(bounds == {"BMin": 0x3DCCCCCD, "CMin": 0x3B8857BE, "BMax": 0x3F000000, "CMax": 0x3B98016C}, "F9 object bounds mismatch")
    need(at(obj, 0x24) == 0x3B96636C and at(obj, 0x28) == 0x3B8930F1 and at(obj, 0x2C) == 0x3B8930F1, "F9 front/back object fields mismatch")
    mapped = {
        "mean": at(node, 0x28), "M": at(node, 0x2C), "S": at(node, 0x30), "interim_ratio": at(node, 0x34),
        "BMin": at(node, 0x3C), "CMin": at(node, 0x40), "BMax": at(node, 0x44), "CMax": at(node, 0x48),
    }
    need(mapped == {"mean": 0x3D92804F, "M": 0x3D91F595, "S": 0x39EF455D, "interim_ratio": 0x3BD10DDB,
                    "BMin": 0x3DCCCCCD, "CMin": 0x3D914552, "BMax": 0x3E800000, "CMax": 0x3D945D04}, "mapped F6 report fields mismatch")
    need(at(node, 0x38) == 0, "mapped F6 Vi word was expected to be zero at this snapshot")
    return {"object_context_offset": 256, "object_bytes": "0x00..0x57 (trailing pointer/allocator words not interpreted)",
            "mapped_node_context_offset": 237768, "mapped_node_element_bytes": 136, "node_key": 191,
            "F9_object_words": {k: hex32(v) for k, v in observed.items()},
            "F9_bounds": {k: hex32(v) for k, v in bounds.items()}, "mapped_F6_fields": {k: hex32(v) for k, v in mapped.items()}}


def audit_xml(xml: bytes) -> tuple[dict, dict, dict]:
    root = ET.fromstring(xml)
    need(root.tag == "stat", "report root is not stat")
    section = root.find("M")
    need(section is not None, "report lacks M section")
    selected = {}
    for name in ("VI_VAR_STAT_RES_F6", "VI_VAR_STAT_RES_F9"):
        # Both IDs have two M-section rows: a percentage/display row (BMin=10)
        # and the normalized row (BMin~=0.1).  The F9 percentage has M<1 too.
        hits = [item for item in section if item.findtext("id") == name and float(item.findtext("BMin")) < 1.0]
        need(len(hits) == 1, f"M has ambiguous normalized rows for {name}")
        item = hits[0]
        selected[name] = {tag: float(item.findtext(tag)) for tag in ("M", "S", "Vi", "BMin", "CMin", "BMax", "CMax")}
    need(len(list(section)) == 50 and len(list(root.find("FH"))) == 256, "native report section shape changed")
    # XML text is parsed to binary64 and then rounded to binary32 for comparison.
    return selected, {k: {t: hex32(bits(x)) for t, x in row.items()} for k, row in selected.items()}, {"M_item_count": 50, "FH_item_count": 256}


def evaluate(root: Path = ROOT, pins: dict | None = None, check_pins: bool = True) -> dict:
    root = Path(root)
    pins = PINS if pins is None else pins
    checked = []
    if check_pins:
        for relative, expected in pins.items():
            data = (root / relative).read_bytes()
            got = sha(data)
            need(got == expected, f"pin mismatch: {relative}")
            checked.append({"path": relative, "bytes": len(data), "sha256": got})
    archive = root / ARCHIVE
    pe = (root / "Vibraimage_SDK/run/ViEngineEx_dbg.dll").read_bytes()
    machine = audit_machine(pe)
    rows = parse_events((archive / "run_avx_scalar_watch_events.tsv").read_bytes())
    events = audit_events(rows)
    ctx = (archive / "run_avx_scalar_watch_context.bin").read_bytes()
    context = audit_context(ctx, events)
    xml = (archive / "run_native_M.xml").read_bytes()
    selected, xml_bits, shape = audit_xml(xml)
    f6, f9 = selected["VI_VAR_STAT_RES_F6"], selected["VI_VAR_STAT_RES_F9"]
    mapped = {k: int(v, 16) for k, v in context["mapped_F6_fields"].items()}
    obj = {k: int(v, 16) for k, v in context["F9_object_words"].items()}
    # Native F6 normalized report is mapped directly from the F6 report value.
    for field in ("M", "S", "CMin", "CMax"):
        need(bits(f6[field]) == mapped[field], f"XML F6 {field} does not match mapped report value")
    need(bits(f6["BMin"]) == mapped["BMin"] and bits(f6["BMax"]) == mapped["BMax"], "XML F6 bounds do not match map")
    need(bits(f6["S"]) == mapped["S"] and math.isfinite(f6["S"]) and f6["S"] > 0, "F6 sigma invalid")
    f6_vi = bits(f32(f6["S"]) / f32(f6["M"]))
    need(bits(f6["Vi"]) == f6_vi, "XML F6 Vi is not binary32 F6S/F6M")
    mean_bits = mapped["mean"]
    interim = bits(f32(f6["S"]) / f32(struct.unpack("<f", struct.pack("<I", mean_bits))[0]))
    need(mapped["interim_ratio"] == interim and mapped["interim_ratio"] != bits(f6["Vi"]), "F6 interim ratio distinction lost")
    # The special branch: mapped F6 sigma -> binary32 multiply by 10 -> min with 1 -> F9 M.
    product = f32(f32(struct.unpack("<f", struct.pack("<I", mapped["S"]))[0]) * f32(10.0))
    predicted_m = bits(min(product, f32(1.0)))
    need(predicted_m == obj["normalized"] == obj["mean"] == rows[1]["cell_bits"], "F9 M chain from F6 sigma mismatch")
    for name, word in (("M", obj["normalized"]), ("S", obj["sigma"]), ("BMin", at(ctx, 256 + 0x14)), ("CMin", at(ctx, 256 + 0x18)),
                       ("BMax", at(ctx, 256 + 0x1C)), ("CMax", at(ctx, 256 + 0x20))):
        need(bits(f9[name]) == word, f"XML F9 {name} does not match F9 report object")
    own_sigma = struct.unpack("<f", struct.pack("<I", obj["sigma"]))[0]
    normalized_m = struct.unpack("<f", struct.pack("<I", obj["normalized"]))[0]
    predicted_vi = bits(f32(own_sigma / normalized_m))
    need(bits(f9["Vi"]) == predicted_vi, "XML F9 Vi is not binary32 ownSigma/normalizedM")
    log = (archive / "run_probe.log").read_text(encoding="utf-8")
    for marker in ("entry_trace=exdbg_base=140733340123136 leaf_site=1638741/original=00000080", "M_XML retained bytes=713534 lock=1", "watch cell=1504585368444 events=4 monitor_events=92 written=1", "finished polls=5973 start=1 pulsed=1 session_started=1 M=713534 HIST_H_calls=1629 HIST_H_bytes=100883 elapsed_ms=33219"):
        need(marker in log, f"probe log marker missing: {marker}")
    monitor = list(csv.DictReader(io.StringIO((archive / "run_avx_scalar_watch_monitor.tsv").read_text(encoding="utf-8")), delimiter="\t", quoting=csv.QUOTE_NONE))
    need(len(monitor) == 92 and monitor[0]["kind"] == "1" and int(monitor[0]["dr0"]) == events["cell_address"] and monitor[-1]["kind"] == "3", "watch monitor shape mismatch")
    return {
        "schema": SCHEMA, "status": "ok", "pins_verified": len(checked), "machine": machine, "events": events, "context": context,
        "native_xml": {"section": "M", "shape": shape, "normalized_rows": selected, "binary32_words": xml_bits},
        "derived": {"F6_sigma_bits": hex32(mapped["S"]), "F6_sigma_times_10_binary32_bits": hex32(bits(product)),
                    "F9_M_bits": hex32(predicted_m), "F9_own_sigma_bits": hex32(obj["sigma"]), "F9_Vi_bits": hex32(predicted_vi),
                    "F6_intermediate_ratio_bits": hex32(mapped["interim_ratio"]), "F6_reported_Vi_bits": hex32(f6_vi)},
        "watch_monitor_rows": len(monitor), "probe_log_markers": 4,
        "limits": ["one captured F9 normalization event; the observed value is below 1 so only minss instruction proves the clamp, not a >1 runtime branch",
                   "own F9 sigma is observed in the native report object and cross-checked in XML; its raw-queue values/formula are not recomputed here",
                   "F6 Vi is downstream sigma/normalizedM; the saved interim leaf ratio sigma/fullMean is different and must not be reported as Vi",
                   "only normalized M-section F6/F9 rows are audited; percentage rows, M1/M2 timing windows, other IDs and histogram accumulation are not generalized"],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        report = evaluate()
    except (AuditError, KeyError, OSError, ValueError, ET.ParseError) as exc:
        print(f"FAIL {exc}", file=sys.stderr)
        return 1
    encoded = (json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(encoded)
    print(f"OK {SCHEMA}: pins={report['pins_verified']} hardware_events={report['events']['rows']} F6_S={report['derived']['F6_sigma_bits']} F9_M={report['derived']['F9_M_bits']} F9_S={report['derived']['F9_own_sigma_bits']} F9_Vi={report['derived']['F9_Vi_bits']} xml_groups=2 json_sha256={sha(encoded)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
