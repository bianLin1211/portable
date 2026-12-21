"""Exercise the real portable HTTP upload and live-frame routes and record results.

This launches the local workbench in-process with a caller-selected evidence
work directory, uploads a video through /api/upload, and optionally replays
decoded BGR frames through /api/live/*/frame. It checks the normalised F6
candidate exposed by the real running service. It never invokes the vendor
engine and never calls this candidate native-compatible.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "portable" / "web"))
from server import Jobs, WorkbenchServer  # noqa: E402


def request(base, path, method="GET", data=None, headers=None, timeout=30):
    req = urllib.request.Request(base + path, data=data, method=method, headers=headers or {})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as response:
            return response.status, response.headers, response.read()
    except urllib.error.HTTPError as exc:
        return exc.code, exc.headers, exc.read()


def decoded(raw):
    try:
        return json.loads(raw)
    except json.JSONDecodeError:
        return raw.decode("utf-8", "replace")


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def record_state(work, state):
    """Save the API-returned state and identify the real generated artifacts."""
    job = work / "jobs" / str(state["id"])
    normalized = state.get("normalized_f6_candidate")
    evidence = {
        "id": state["id"], "mode": state["mode"], "status": state["status"],
        "clock": state.get("clock"), "frames_analyzed": state.get("frames_analyzed"),
        "period_published_frames": state.get("period_published_frames"),
        "native_compatible": state.get("coverage", {}).get("native_compatible"),
        "candidate": normalized,
        "artifacts": [],
    }
    for item in state.get("artifacts", []):
        path = job / item["name"]
        if path.is_file():
            evidence["artifacts"].append({"name": item["name"], "bytes": path.stat().st_size,
                                          "sha256": digest(path), "listed_sha256": item.get("sha256")})
    candidate = job / "measured_factor_candidates.json"
    if candidate.is_file():
        parsed = json.loads(candidate.read_text(encoding="utf-8"))
        evidence["artifact_candidate_equals_api"] = parsed.get("normalized_f6_candidate") == normalized
    return evidence


def run_upload(base, video, timeout):
    boundary = b"vibra-r79-upload-boundary"
    payload = (b"--" + boundary + b"\r\nContent-Disposition: form-data; name=\"video\"; filename=\""
               + video.name.encode("utf-8") + b"\"\r\nContent-Type: video/x-msvideo\r\n\r\n"
               + video.read_bytes() + b"\r\n--" + boundary + b"--\r\n")
    status, _, reply = request(base, "/api/upload", "POST", payload,
                               {"Content-Type": "multipart/form-data; boundary=" + boundary.decode()},
                               timeout=90)
    if status != 202:
        raise RuntimeError(f"upload returned {status}: {reply[:500]!r}")
    job_id = json.loads(reply)["id"]
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        status, _, reply = request(base, f"/api/jobs/{job_id}")
        state = json.loads(reply)
        if state["status"] in ("done", "error"):
            return state
        time.sleep(0.25)
    raise TimeoutError(f"upload job {job_id} still running after {timeout}s")


def run_live(base, video, width, height, fps, max_frames, timeout):
    status, _, reply = request(base, "/api/live/start", "POST",
                               json.dumps({"width": width, "height": height, "fps": fps,
                                           "name": video.name, "clock": "browser_arrival"}).encode(),
                               {"Content-Type": "application/json"})
    if status != 201:
        raise RuntimeError(f"live start returned {status}: {reply[:500]!r}")
    job_id = json.loads(reply)["id"]
    command = [str(ROOT / "Vibraimage_SDK" / "run" / "ffmpeg.exe"), "-hide_banner", "-loglevel", "error",
               "-i", str(video), "-an", "-f", "rawvideo", "-pix_fmt", "bgr24"]
    if max_frames is not None:
        command += ["-frames:v", str(max_frames)]
    command += ["pipe:1"]
    frame_bytes = width * height * 3
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    sent = 0
    try:
        while True:
            pixels = process.stdout.read(frame_bytes)
            if len(pixels) != frame_bytes:
                if pixels:
                    raise RuntimeError(f"short decoded frame: {len(pixels)}")
                break
            stamp = 0.2 + sent / fps
            record = struct.pack("<d", stamp) + pixels
            status, _, reply = request(base, f"/api/live/{job_id}/frame", "POST", record,
                                       {"Content-Type": "application/octet-stream",
                                        "X-Elapsed-Seconds": repr(stamp)}, timeout=60)
            if status != 200:
                raise RuntimeError(f"frame {sent} returned {status}: {reply[:500]!r}")
            sent += 1
    finally:
        process.stdout.close()
        diagnose = process.stderr.read()
        process.stderr.close()
        returncode = process.wait(timeout=30)
    if returncode != 0:
        raise RuntimeError(f"ffmpeg decode exited {returncode}: {diagnose[-500:]!r}")
    status, _, reply = request(base, f"/api/live/{job_id}/stop", "POST", b"", timeout=60)
    if status != 200:
        raise RuntimeError(f"live stop returned {status}: {reply[:500]!r}")
    state = json.loads(reply)
    state["_frames_sent_by_replay"] = sent
    return state


def main():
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
    result = {"schema": "vibra.r79-portable-normalized-f6-delivery-evidence/v1",
              "video": {"name": video.name, "bytes": video.stat().st_size, "sha256": digest(video)},
              "route_results": {}}
    try:
        if args.route in ("upload", "both"):
            state = run_upload(base, video, args.timeout)
            entry = record_state(work, state)
            entry["frames_sent"] = None
            result["route_results"]["upload"] = entry
        if args.route in ("live", "both"):
            state = run_live(base, video, args.width, args.height, args.fps, args.max_live_frames, args.timeout)
            entry = record_state(work, state)
            entry["frames_sent"] = state.pop("_frames_sent_by_replay")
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
              f"reason={candidate.get('reason', '')}")
        if entry["status"] != "done" or entry.get("native_compatible") is not False:
            failed = True
        if candidate.get("status") == "available":
            print(f"  F6 M={candidate['F6']['M']} S={candidate['F6']['S']} Vi={candidate['F6']['Vi']}")
        if entry.get("artifacts") and any(a["sha256"] != a["listed_sha256"] for a in entry["artifacts"]):
            failed = True
        if entry.get("artifact_candidate_equals_api") is not True:
            failed = True
    if set(result["route_results"]) != ({"upload", "live"} if args.route == "both" else {args.route}):
        failed = True
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
