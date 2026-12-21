"""Record the additive R83-arithmetic candidate from the real portable routes.

This runs the portable workbench only; it does not start or modify vendor code.
The candidate is explicitly non-native and no XML report is produced.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import threading
from pathlib import Path

import verify_normalized_f6_delivery_r79 as routes

ROOT = routes.ROOT
sys_path_inserted = str(ROOT / "portable" / "web")
from server import Jobs, WorkbenchServer  # noqa: E402


def record_state(work: Path, state: dict) -> dict:
    job_dir = work / "jobs" / str(state["id"])
    candidate = state.get("report_groups_candidate")
    entry = {
        "id": state["id"], "mode": state["mode"], "status": state.get("status"),
        "clock": state.get("clock"), "frames_analyzed": state.get("frames_analyzed"),
        "period_published_frames": state.get("period_published_frames"),
        "native_compatible": state.get("coverage", {}).get("native_compatible"),
        "candidate": candidate, "artifacts": [],
    }
    for item in state.get("artifacts", []):
        path = job_dir / item["name"]
        if path.is_file():
            entry["artifacts"].append({"name": item["name"], "bytes": path.stat().st_size,
                                       "sha256": routes.digest(path), "listed_sha256": item.get("sha256")})
    artifact = job_dir / "measured_factor_candidates.json"
    if artifact.is_file():
        parsed = json.loads(artifact.read_text(encoding="utf-8"))
        entry["measured_schema"] = parsed.get("schema")
        entry["artifact_candidate_equals_api"] = parsed.get("report_groups_candidate") == candidate
        entry["normalized_f6_still_present"] = "normalized_f6_candidate" in parsed
    manifest = job_dir / "manifest.json"
    if manifest.is_file():
        parsed = json.loads(manifest.read_text(encoding="utf-8"))
        entry["manifest_candidate_equals_api"] = parsed.get("job", {}).get("report_groups_candidate") == candidate
        entry["coverage_native_compatible"] = parsed.get("coverage", {}).get("native_compatible")
        entry["xml_files_on_disk"] = sorted(p.name for p in job_dir.glob("*.xml"))
    return entry


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--video", type=Path, required=True)
    parser.add_argument("--work-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--route", choices=("upload", "live", "both"), default="both")
    parser.add_argument("--width", type=int, default=640)
    parser.add_argument("--height", type=int, default=480)
    parser.add_argument("--fps", type=float, default=25.0)
    parser.add_argument("--max-live-frames", type=int)
    parser.add_argument("--timeout", type=float, default=600.0)
    args = parser.parse_args()
    video = args.video.resolve()
    work = args.work_dir.resolve()
    work.mkdir(parents=True, exist_ok=False)
    jobs = Jobs(work / "jobs", ROOT / "portable" / "build" / "Release" / "vibra_live_metrics.exe",
                ROOT / "portable" / "tools" / "vibra_video_metrics.py")
    server = WorkbenchServer(("127.0.0.1", 0), jobs)
    base = f"http://127.0.0.1:{server.server_port}"
    thread = threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True)
    thread.start()
    result = {"schema": "vibra.r84-portable-report-groups-delivery-evidence/v1",
              "video": {"name": video.name, "bytes": video.stat().st_size, "sha256": routes.digest(video)},
              "route_results": {}}
    try:
        if args.route in ("upload", "both"):
            state = routes.run_upload(base, video, args.timeout)
            entry = record_state(work, state)
            entry["frames_sent"] = None
            status, _, served_raw = routes.request(base, f"/api/jobs/{state['id']}")
            entry["served_status"] = status
            entry["served_candidate_equals_api"] = json.loads(served_raw).get("report_groups_candidate") == state.get("report_groups_candidate")
            result["route_results"]["upload"] = entry
        if args.route in ("live", "both"):
            state = routes.run_live(base, video, args.width, args.height, args.fps, args.max_live_frames, args.timeout)
            entry = record_state(work, state)
            entry["frames_sent"] = state.pop("_frames_sent_by_replay")
            status, _, served_raw = routes.request(base, f"/api/jobs/{state['id']}")
            entry["served_status"] = status
            entry["served_candidate_equals_api"] = json.loads(served_raw).get("report_groups_candidate") == state.get("report_groups_candidate")
            result["route_results"]["live"] = entry
    finally:
        server.shutdown()
        server.server_close()
        jobs.shutdown()
        thread.join(timeout=5)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    failed = False
    for route, entry in result["route_results"].items():
        candidate = entry.get("candidate") or {}
        print(f"{route}: status={entry['status']} frames={entry['frames_analyzed']} "
              f"published={entry['period_published_frames']} candidate={candidate.get('status')} "
              f"pairs={candidate.get('prepared_sample_pairs')} reason={candidate.get('reason', '')}")
        if entry["status"] != "done" or entry.get("native_compatible") is not False:
            failed = True
        if candidate.get("status") != "available":
            failed = True
        else:
            for name, group in candidate["groups"].items():
                print(f"  {name} F6 M/S/Vi={[group['F6'][k]['binary32_bits'] for k in ('M','S','Vi')]} "
                      f"F9 M/S/Vi={[group['F9'][k]['binary32_bits'] for k in ('M','S','Vi')]}")
        flags = ("artifact_candidate_equals_api", "manifest_candidate_equals_api",
                 "served_candidate_equals_api", "normalized_f6_still_present")
        if any(entry.get(key) is not True for key in flags):
            failed = True
        if entry.get("measured_schema") != "vibra.measured-factor-candidates/v3" or entry.get("xml_files_on_disk") != []:
            failed = True
        if any(a["sha256"] != a["listed_sha256"] for a in entry.get("artifacts", [])):
            failed = True
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
