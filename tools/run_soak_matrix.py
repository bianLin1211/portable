"""Run and audit the bounded same-instance Windows soak experiment."""
from __future__ import annotations
import argparse, hashlib, json, subprocess, sys, time
from pathlib import Path

CONDITIONS = ((640, 480, 512, 30), (160, 120, 1024, 20))

def audit(raw: bytes, w: int, h: int, f: int, c: int) -> dict:
    if raw.startswith((b"\xff\xfe", b"\xfe\xff")):
        raise ValueError("UTF-16 trace")
    text = raw.decode("ascii").replace("\r\n", "\n")
    lines = text.splitlines()
    rows = [dict(kv.split("=", 1) for kv in line.split()[1:])
            for line in lines if line.startswith("R14_SOAK cycle=")]
    if len(rows) != c or len(lines) != c + 2:
        raise ValueError("row count")
    if any(r["both_reset"] != "1" or r["accepted_stream_frames"] != str(2 * f) for r in rows):
        raise ValueError("cycle acceptance")
    if {r["live_blocks_delta"] for r in rows} != {"2"}:
        raise ValueError("live blocks after reset")
    # Handles and threads are diagnostics, not pass/fail criteria: both are
    # process-wide snapshots and may change with runtime activity.
    if int(rows[-1]["allocation_calls"]) != c * 4 * f + 2 or int(rows[-1]["release_calls"]) != c * 4 * f:
        raise ValueError("allocation accounting")
    last = lines[-1]
    # The executable still reports sampled handle delta, but the driver does
    # not promote that snapshot to an acceptance gate.
    required = ("R14_SOAK_ALLOC_OK ", "returned_live_blocks_delta=0",
                "sampled_resources_not_acceptance_criteria=true")
    if not all(item in last for item in required):
        raise ValueError("terminal contract")
    terminal = dict(item.split("=", 1) for item in last.split()[1:])
    if (terminal["accepted_cycles"] != str(c)
            or terminal["returned_live_blocks_delta"] != "0"
            or terminal["allocation_calls"] != rows[-1]["allocation_calls"]
            or terminal["release_calls"] != terminal["allocation_calls"]):
        raise ValueError("terminal accounting")
    return {"cycles": c, "accepted_stream_frames": 2 * f * c,
            "allocation_calls": int(rows[-1]["allocation_calls"]),
            "requested_bytes": int(rows[-1]["requested_bytes"]),
            "observed_thread_samples": sorted({int(r["threads"]) for r in rows}),
            "observed_handle_samples": sorted({int(r["handles"]) for r in rows}),
            "working_set_min": min(int(r["working_set_bytes"]) for r in rows),
            "working_set_max": max(int(r["working_set_bytes"]) for r in rows),
            "log_sha256": hashlib.sha256(text.encode("utf-8")).hexdigest()}

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True, type=Path)
    ap.add_argument("--log-dir", required=True, type=Path)
    ap.add_argument("--report", required=True, type=Path)
    ap.add_argument("--timeout", type=float, default=180.0)
    a = ap.parse_args()
    if not 0 < a.timeout <= 3600 or not a.exe.resolve().is_file():
        return 2
    a.log_dir.mkdir(parents=True, exist_ok=True)
    started = time.perf_counter()
    results = []
    for w, h, f, c in CONDITIONS:
        try:
            p = subprocess.run([str(a.exe.resolve()), str(w), str(h), str(f), str(c)],
                               capture_output=True, timeout=a.timeout, check=False)
            if p.returncode != 0 or p.stderr:
                raise ValueError(f"rc={p.returncode} stderr_bytes={len(p.stderr)}")
            raw = p.stdout
            item = audit(raw, w, h, f, c)
            item.update(geometry=f"{w}x{h}", frames_per_stream=f)
            (a.log_dir / f"soak_{w}x{h}.log").write_bytes(raw.decode("ascii").replace("\r\n", "\n").encode("utf-8"))
            results.append(item)
        except (OSError, subprocess.TimeoutExpired, UnicodeDecodeError, ValueError, KeyError) as exc:
            print(f"SOAK_MATRIX_ERROR geometry={w}x{h} {type(exc).__name__}: {exc}", file=sys.stderr)
            return 1
    elapsed = time.perf_counter() - started
    report = {"schema": "vibra-portable.soak-matrix.v2", "status": "passed",
              "scope": "same_process_same_instances_windows_static_alloc_only",
              "elapsed_seconds": round(elapsed, 3), "timeout_seconds": a.timeout,
              "tool_sha256": hashlib.sha256(a.exe.resolve().read_bytes()).hexdigest(),
              "conditions": results}
    a.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
    print("SOAK_MATRIX_OK conditions={} cycles={} accepted_stream_frames={} allocations={} failures=0 elapsed_s={:.3f}".format(
        len(results), sum(x["cycles"] for x in results), sum(x["accepted_stream_frames"] for x in results),
        sum(x["allocation_calls"] for x in results), elapsed))
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
