"""Audit the saved R39 summary log from an isolated native read-process oracle.

The input contains only bounded-memory summaries, not raw histogram entries.
It is evidence about changes across callbacks, not a report accumulator,
calibration, or a native XML producer. This tool never loads ViEngine.dll.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path

SCHEMA = "vibra.native-report-temporal-audit/v1"
HEX = r"0x[0-9a-fA-F]+"
HEAD = re.compile(rf"^notice=(\d+) n=(-?\d+) base=({HEX})$")
VECTOR = re.compile(r"^  vector=(\d+) (.*)$")
VECTOR_FULL = re.compile(r"begin=(0x[0-9a-fA-F]+) end=(0x[0-9a-fA-F]+) bytes=(\d+) records=(\d+)$")
ENTRY = re.compile(
    rf"^    record=(\d+) field=({HEX}) sum=(\d+) nz=(\d+) peak=(\d+) at=(-?\d+)$"
)
FIELDS = (0x168, 0x198, 0x1C8, 0x1F8, 0x348, 0x378, 0x3A8, 0x3D8)
KEY_FIELDS = (0x1C8, 0x1F8, 0x3A8, 0x3D8)
ACTIVE_RECORDS = (0, 11, 22)


class AuditError(ValueError):
    pass


def parse(text: str) -> tuple[list[str], list[dict]]:
    lines = text.splitlines()
    if len(lines) < 2 or not lines[0].startswith("start target=") or not lines[-1].startswith("finish "):
        raise AuditError("missing start/finish")
    start, finish = lines[0], lines[-1]
    m = re.fullmatch(r"finish iterations=(\d+) notices=(\d+) done=(\d+)", finish)
    if not m:
        raise AuditError("bad finish")
    notices = []
    current = None
    vector = None
    for line in lines[1:-1]:
        h = HEAD.fullmatch(line)
        if h:
            current = {"notice": int(h.group(1)), "n": int(h.group(2)),
                       "base": h.group(3), "vectors": {}}
            notices.append(current)
            vector = None
            continue
        if current is None:
            raise AuditError("line outside notice")
        v = VECTOR.fullmatch(line)
        if v:
            vector = int(v.group(1))
            if vector not in (0, 1) or vector in current["vectors"]:
                raise AuditError("bad or repeated vector")
            tail = v.group(2)
            if tail == "unreadable":
                current["vectors"][vector] = {"unreadable": True}
                continue
            full = VECTOR_FULL.fullmatch(tail)
            if not full:
                raise AuditError("bad vector header")
            begin, end, size, count = (int(x, 16) if i < 2 else int(x)
                                       for i, x in enumerate(full.groups()))
            if end - begin != size or count * 0x518 != size and size != 0 or count > 64:
                raise AuditError("inconsistent vector geometry")
            current["vectors"][vector] = {
                "begin": hex(begin), "end": hex(end), "bytes": size,
                "records": count, "arrays": {},
            }
            continue
        e = ENTRY.fullmatch(line)
        if not e or vector not in current["vectors"] or "arrays" not in current["vectors"][vector]:
            raise AuditError("bad entry")
        record, field = int(e.group(1)), int(e.group(2), 16)
        item = tuple(int(x) for x in e.groups()[2:])
        arrays = current["vectors"][vector]["arrays"]
        if field not in FIELDS or record >= current["vectors"][vector]["records"]:
            raise AuditError("unknown field or record")
        if (record, field) in arrays:
            raise AuditError("duplicate entry")
        if item[0] == 0 or item[1] <= 0 or item[2] <= 0 or not 0 <= item[3] <= 255:
            raise AuditError("impossible nonzero summary")
        if item[2] > item[0] or item[1] > item[0]:
            raise AuditError("peak/count exceeds sum")
        arrays[(record, field)] = item
    return [start, finish], notices


def audit(text: str, source_sha256: str | None = None) -> dict:
    ends, notices = parse(text)
    target = int(re.search(r"target=(\d+)", ends[0]).group(1))
    iters, count, done = map(int, re.search(r"iterations=(\d+) notices=(\d+) done=(\d+)", ends[1]).groups())
    if [x["notice"] for x in notices] != list(range(1, count + 1)):
        raise AuditError("notice numbering")
    if [x["n"] for x in notices] != [0, 0] + list(range(1, target + 1)):
        raise AuditError("callback frame sequence differs")
    if done != 1 or count != target + 2 or iters < 1:
        raise AuditError("run did not reach target")
    if len({x["base"] for x in notices}) != 1:
        raise AuditError("base changed")
    for x in notices:
        if set(x["vectors"]) != {0, 1}:
            raise AuditError("both vectors must be observed")
        v0, v1 = x["vectors"][0], x["vectors"][1]
        if "unreadable" in v0 or "unreadable" in v1:
            raise AuditError("unreadable vector")
        if v0["bytes"] != 33 * 0x518 or v0["records"] != 33:
            raise AuditError("unexpected source geometry")
        if x["n"] == 0 and v1["bytes"] != 0:
            raise AuditError("published view populated before first frame")
        if x["n"] == 0 and v1["records"] != 0:
            raise AuditError("published record count before first frame")
        if x["n"] != 0 and v1["bytes"] != 33 * 0x518:
            raise AuditError("published geometry differs after first frame")
        if x["n"] != 0 and (v1["records"] != v0["records"] or v1["bytes"] != v0["bytes"]):
            raise AuditError("published geometry differs from source")
        if v0["arrays"] != v1["arrays"]:
            raise AuditError("source/published observed summaries differ")
        if bool(v0["arrays"]) != (x["n"] >= 5):
            raise AuditError("warmup boundary differs")
        if any(r not in ACTIVE_RECORDS or f not in FIELDS for r, f in v0["arrays"]):
            raise AuditError("unexpected active record/field")
        if v0["arrays"] and len(v0["arrays"]) != 24:
            raise AuditError("expected eight fields for each of three records")
    observed = [x for x in notices if x["vectors"][0]["arrays"]]
    nz = lambda field: [x["vectors"][0]["arrays"][(0, field)][1] for x in observed]
    sums = lambda field: [x["vectors"][0]["arrays"][(0, field)][0] for x in observed]
    # These trends are specific to this fixture/run and are not generic laws.
    if any(a > b for a, b in zip(nz(0x3A8), nz(0x3A8)[1:])) or any(a > b for a, b in zip(nz(0x3D8), nz(0x3D8)[1:])):
        raise AuditError("expected nondecreasing nonzero bin support in this run")
    if not any(a > b for a, b in zip(sums(0x3A8), sums(0x3A8)[1:])):
        raise AuditError("expected this fixture's observed sum decrease")
    def key_series():
        result = {}
        for record in ACTIVE_RECORDS:
            for field in KEY_FIELDS:
                name = f"record{record}_field_0x{field:03x}"
                rows = [x["vectors"][0]["arrays"].get((record, field)) for x in observed]
                result[name] = [None if row is None else {"sum": row[0], "nonzero_bins": row[1],
                                                           "peak": row[2], "peak_bin": row[3]} for row in rows]
        return result
    return {
        "schema": SCHEMA,
        "scope": "isolated native memory summary observations; not raw XML/count proof",
        "source_log_sha256": source_sha256 or hashlib.sha256(text.encode("ascii")).hexdigest(),
        "target": target, "iterations": iters, "callbacks": count, "base_constant": True,
        "callback_frames": [x["n"] for x in notices],
        "vector_geometry": {"records": 33, "record_stride": 0x518, "bytes": 33 * 0x518},
        "published_bytes_by_frame": [x["vectors"][1]["bytes"] for x in notices],
        "observed_vector_summaries_equal_all_callbacks": True,
        "first_nonempty_frame": observed[0]["n"], "last_nonempty_frame": observed[-1]["n"],
        "active_records": list(ACTIVE_RECORDS), "fields_per_active_record": [f"0x{x:03x}" for x in FIELDS],
        "nonempty_fields_per_active_vector": 24,
        "key_series_n": [x["n"] for x in observed],
        "key_series": key_series(),
        "rec0_prefix_sums_over_nonempty_callbacks": {
            "N_B0_field_0x3a8": sum(sums(0x3A8)), "F_B0_field_0x3d8": sum(sums(0x3D8)),
        },
        "rec0_sum_decreases": {
            "N_B0_field_0x3a8": [
                {"from_n": a["n"], "from_sum": a["vectors"][0]["arrays"][(0, 0x3A8)][0],
                 "to_n": b["n"], "to_sum": b["vectors"][0]["arrays"][(0, 0x3A8)][0]}
                for a, b in zip(observed, observed[1:])
                if a["vectors"][0]["arrays"][(0, 0x3A8)][0] > b["vectors"][0]["arrays"][(0, 0x3A8)][0]
            ],
        },
        "limits": [
            "Bounded non-atomic RPM reads of this one process only; no global thread freeze.",
            "The capture stored sums, nonzero-bin counts, peak and peak bin only, not raw bins.",
            "The probe did not call GetStatHist; names cite R38's pinned-binary exact identities.",
            "Equal summaries are not an assertion of equal 256-entry arrays.",
            "Prefix sums are arithmetic over observations, not a claim of native accumulator semantics or a produced XML.",
        ],
    }


def main() -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--input", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    try:
        raw = a.input.read_bytes()
        data = audit(raw.decode("ascii"), hashlib.sha256(raw).hexdigest())
        if data["source_log_sha256"] != "8812fafeb1acbab1d59b23677d540e2c7a9d4eccc56ce01716bb0a74611d00ae":
            raise AuditError("source log hash differs from retained R39 capture")
        a.output.parent.mkdir(parents=True, exist_ok=True)
        a.output.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")
    except (OSError, ValueError, KeyError, TypeError) as exc:
        print(f"FAIL {exc}")
        return 1
    print(f"OK {SCHEMA}: callbacks={data['callbacks']} nonempty={len(data['key_series_n'])} "
          f"summaries_equal=True prefix_N={data['rec0_prefix_sums_over_nonempty_callbacks']['N_B0_field_0x3a8']} "
          f"prefix_F={data['rec0_prefix_sums_over_nonempty_callbacks']['F_B0_field_0x3d8']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
