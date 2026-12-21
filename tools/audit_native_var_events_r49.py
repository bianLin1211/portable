#!/usr/bin/env python3
"""Read-only audit of one successful Windows OnNewVar inventory (R49).

The CSV contains callback identifiers, counts and millisecond bounds only. It
contains no measurement values, histogram bins or reconstructed algorithm. A
vendor tag name returned for an integer is an identifier observation, not proof
of data dependency or causality.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from collections import defaultdict
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_EVIDENCE = ROOT / "analysis" / "native_callback_events_r49"
HEADER = ["id", "sub_id", "count", "first_ms", "last_ms", "id_tag", "sub_tag"]
FILE_PINS = {
    "native_var_events.csv": (65995, "7f9c746eb6fc126b32d281b9d0e21b0c8ca2bbec82cf9b9c9cc2bbd59b238627"),
    "native_M.xml": (715396, "7c0c4d97e3d343522784be5b4512c85f291516de78982ee04e417fb15b881ddf"),
    "native_hist_h_callback_stream.txt": (102859, "bbaf19c7a98982cb9c6b25513f7ad4d1ea22972e3aa726bb00c654d3cdcf2773"),
    "bridge.log": (777, "741b7b05bb1e66171208fad33e25075f44c7b001afd88fbbd159a76cab19c9f2"),
    "capture.json": (889, "b10dae54d8af4b0f8b791ba2d0cba89a9f76d4ff8dd396adcf744e30dab24a1d"),
    "native_callback_events_probe.cpp": (11343, "274e2ceecf1112498ad06441c05b0972474edab386d487696790af75f43d399f"),
}
DLL_PINS = {
    "ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
}
# These are invariants of the saved run, not constants asserted for all runs.
SELECTED = {
    (45, 0): ("VI_FILTER_F6_N", "SNDM_OFF", 510, 15515, 32484),
    (58, 0): ("VI_VAR_NFRAME", "SNDM_OFF", 89, 15000, 32422),
    (74, 0): ("VI_MODE_MEASURE", "SNDM_OFF", 89, 15000, 32437),
    (143, 0): ("VI_VAR_HIST_N_B0_MAX", "SNDM_OFF", 89, 15000, 32437),
    (144, 0): ("VI_VAR_HIST_N_B0_M", "SNDM_OFF", 89, 15000, 32437),
    (145, 0): ("VI_VAR_HIST_N_B0_S", "SNDM_OFF", 89, 15000, 32437),
    (191, 0): ("VI_VAR_STAT_RES_F6", "SNDM_OFF", 115, 15000, 32453),
    (10006, 0): ("VI_INFO_M_PROGRESS", "SNDM_OFF", 120, 30515, 33172),
    (10038, 146): ("VI_INFO_STAT_VAR", "VI_VAR_HIST_FFT_READY", 15021, 15000, 32922),
    (10038, 10009): ("VI_INFO_STAT_VAR", "VI_INFO_M_M", 15128, 15000, 32922),
    (10038, 10010): ("VI_INFO_STAT_VAR", "VI_INFO_M_S", 1878, 30515, 32922),
    (10009, 191): ("VI_INFO_M_M", "VI_VAR_STAT_RES_F6", 116, 15000, 32906),
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def check_pin(label: str, data: bytes, pin: tuple[int, str]) -> None:
    if (len(data), sha256_bytes(data)) != pin:
        raise ValueError(f"pin mismatch: {label}")


def read_rows(data: bytes) -> list[dict[str, Any]]:
    text = data.decode("utf-8-sig")
    lines = text.splitlines()
    if not lines or lines[0].split("\t") != HEADER:
        raise ValueError("unexpected trace header")
    rows: list[dict[str, Any]] = []
    seen: set[tuple[int, int]] = set()
    for number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        if len(fields) != len(HEADER):
            raise ValueError(f"row {number}: wrong field count")
        try:
            row = {
                "id": int(fields[0]), "sub": int(fields[1]), "count": int(fields[2]),
                "first": int(fields[3]), "last": int(fields[4]),
                "idtag": fields[5], "subtag": fields[6],
            }
        except ValueError as exc:
            raise ValueError(f"row {number}: non-integer field") from exc
        if row["id"] < 0 or not 0 <= row["sub"] <= 0xFFFFFFFF or row["count"] <= 0:
            raise ValueError(f"row {number}: invalid identifier or count")
        if row["first"] < 0 or row["last"] < row["first"]:
            raise ValueError(f"row {number}: invalid time bounds")
        key = (row["id"], row["sub"])
        if key in seen:
            raise ValueError(f"row {number}: duplicate pair {key}")
        seen.add(key)
        rows.append(row)
    return rows


def audit(evidence: Path = DEFAULT_EVIDENCE, verify_pins: bool = True) -> dict[str, Any]:
    evidence = Path(evidence).resolve()
    blobs: dict[str, bytes] = {}
    for name, pin in FILE_PINS.items():
        data = (evidence / name).read_bytes()
        if verify_pins:
            check_pin(name, data, pin)
        blobs[name] = data
    capture = json.loads(blobs["capture.json"])
    if capture["schema"] != "vibra.native-reference-capture-observed-events/v1":
        raise ValueError("unexpected capture schema")
    if verify_pins:
        for name in ("native_M.xml", "native_hist_h_callback_stream.txt", "bridge.log", "native_var_events.csv"):
            entry = capture["files"][name]
            data = blobs[name]
            if entry != {"bytes": len(data), "sha256": sha256_bytes(data)}:
                raise ValueError(f"capture manifest mismatch: {name}")
    if capture["video"] != {"name": "sxt_640x480.avi", "bytes": 45766482,
                           "sha256": "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22"}:
        raise ValueError("video pin mismatch")
    if capture["elapsed_ms"] != 33832 or capture["assertion_dialogs_dismissed"] != 6:
        raise ValueError("capture run facts mismatch")
    if verify_pins:
        for name, pin in DLL_PINS.items():
            check_pin(name, (ROOT / "Vibraimage_SDK" / "run" / name).read_bytes(), pin)

    rows = read_rows(blobs["native_var_events.csv"])
    total = sum(row["count"] for row in rows)
    ids = len({row["id"] for row in rows})
    if (len(rows), total, ids) != (1121, 104921, 208):
        raise ValueError("trace totals changed")
    if (min(row["first"] for row in rows), max(row["last"] for row in rows)) != (2406, 33203):
        raise ValueError("trace global time bounds changed")
    grouped: dict[int, list[dict[str, Any]]] = defaultdict(list)
    by_pair = {}
    for row in rows:
        grouped[row["id"]].append(row)
        by_pair[(row["id"], row["sub"])] = row
    for pair, expected in SELECTED.items():
        row = by_pair.get(pair)
        actual = None if row is None else (row["idtag"], row["subtag"], row["count"], row["first"], row["last"])
        if actual != expected:
            raise ValueError(f"selected callback {pair} changed: {actual}")
    aggregate_expectations = {
        10009: ("VI_INFO_M_M", 139, 15128, 15000, 32922),
        10010: ("VI_INFO_M_S", 107, 1878, 30515, 32922),
        10011: ("VI_INFO_M_PI", 107, 1878, 30515, 32922),
        10012: ("VI_INFO_M_BMIN", 107, 1878, 30515, 32922),
        10013: ("VI_INFO_M_CMIN", 107, 1878, 30515, 32922),
        10014: ("VI_INFO_M_BMAX", 107, 1878, 30515, 32922),
        10015: ("VI_INFO_M_CMAX", 107, 1878, 30515, 32922),
        10038: ("VI_INFO_STAT_VAR", 8, 41417, 15000, 32922),
    }
    for ident, expected in aggregate_expectations.items():
        group = grouped[ident]
        actual = (group[0]["idtag"], len(group), sum(x["count"] for x in group),
                  min(x["first"] for x in group), max(x["last"] for x in group))
        if any(x["idtag"] != expected[0] for x in group) or actual != expected:
            raise ValueError(f"notification {ident} changed: {actual}")
    for ident in (10000, 122, 123, 124, 125, 126, 127, 135, 136, 141, 142):
        if ident in grouped:
            raise ValueError(f"unexpected callback for direct histogram/bin id {ident}")
    log = blobs["bridge.log"].decode("utf-8")
    for phrase in ("[15000 ms] base Start returned 1", "[15422 ms] OpenDocument=0", "[30515 ms] action pulsed",
                   "[33140 ms] M_XML retained bytes=715396 lock=1", "[33656 ms] base Stop returned",
                   "finished polls=177 start=1 pulsed=1 session_started=1 M=715396 HIST_H_calls=1629 HIST_H_bytes=102859 elapsed_ms=33172"):
        if phrase not in log:
            raise ValueError(f"bridge milestone absent: {phrase}")
    return {
        "schema": "vibra.native-callback-events-audit/v1",
        "evidence": str(evidence.relative_to(ROOT)).replace("\\", "/"),
        "paired_rows": len(rows), "events": total, "notification_ids": ids,
        "id_tags_named": len({x["idtag"] for x in rows if x["idtag"]}),
        "sub_ids_named": len({x["subtag"] for x in rows if x["subtag"]}),
        "first_ms": 2406, "last_ms": 33203,
        "selected": [{"id": i, "sub_id": s, "id_tag": x[0], "sub_tag": x[1], "count": x[2], "first_ms": x[3], "last_ms": x[4]} for (i, s), x in SELECTED.items()],
        "notification_groups": [{"id": i, "id_tag": x[0], "distinct_sub_ids": x[1], "events": x[2], "first_ms": x[3], "last_ms": x[4]} for i, x in aggregate_expectations.items()],
        "excluded_direct_bins": [122, 123, 124, 125, 126, 127, 135, 136, 141, 142],
        "limits": [
            "Only counts and first/last callback times per (id,subID) were retained; ordering within that pair and payload values were not retained.",
            "Id2Tag(id) and Id2Tag(subID) are numeric-to-name observations. They do not prove the vendor's internal dependency graph or algorithm.",
            "subID=0 is recorded as SNDM_OFF by Id2Tag; that zero sentinel is not interpreted as an active sound mode or upstream origin.",
            "Rows 10140/10141 have high-bit packed subIDs; no decoding is assumed. One id has no name.",
            "The captured M_XML/HIST_H payloads validate a successful bridge run, not self-owned production output.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence", type=Path, default=DEFAULT_EVIDENCE)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = audit(args.evidence)
    if args.output:
        args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"OK vibra.native-callback-events-audit/v1 pairs={result['paired_rows']} events={result['events']} ids={result['notification_ids']} selected=12 direct_bins=0")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
