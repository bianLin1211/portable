#!/usr/bin/env python3
"""Replay one video through both portable C++ tools and cross-check R84 JSON.

This invokes only the portable analyzers and ffmpeg as a decoder. It does not
run, instrument, or modify any installed vendor program.
"""
import argparse
import hashlib
import json
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "web"))
from report_groups_candidate import report_groups_candidate


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def rows_at(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    header = lines[0].split("\t")
    return [dict(zip(header, line.split("\t"))) for line in lines[1:]]


def run(mode, video, ffmpeg, work, frames, width, height, fps):
    exe = HERE.parent / "build" / "Release" / (
        "vibra_offline_metrics.exe" if mode == "offline" else "vibra_live_metrics.exe"
    )
    tsv = work / f"{mode}_metrics.tsv"
    old = work / f"{mode}_normalized_f6.json"
    groups = work / f"{mode}_groups.json"
    err = work / f"{mode}_stderr.txt"
    args = [str(exe), "--width", str(width), "--height", str(height)]
    if mode == "offline":
        args += ["--fps", str(fps)]
    args += ["--report-candidate-json", str(old), "--report-groups-candidate-json", str(groups)]
    decode = [str(ffmpeg), "-v", "error", "-i", str(video), "-frames:v", str(frames),
              "-f", "rawvideo", "-pix_fmt", "bgr24", "-"]
    size = width * height * 3
    with tsv.open("wb") as out, err.open("wb") as errors:
        proc = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=out, stderr=errors)
        dec = subprocess.Popen(decode, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        sent = 0
        try:
            for n in range(frames):
                raw = dec.stdout.read(size)
                if len(raw) != size:
                    raise RuntimeError(f"decoder produced {len(raw)} bytes at frame {n}")
                if mode == "live":
                    proc.stdin.write(struct.pack("<d", 0.2 + n / fps))
                proc.stdin.write(raw)
                sent += 1
        finally:
            proc.stdin.close()
            dec.stdout.close()
        rejected = dec.stderr.read()
        if dec.wait() != 0 or rejected:
            raise RuntimeError(f"ffmpeg failed or reported errors: {rejected!r}")
        if proc.wait() != 0:
            raise RuntimeError(f"{mode} analyzer exit {proc.returncode}: {err.read_text(errors='replace')}")
    pydata = report_groups_candidate(rows_at(tsv))
    cppdata = json.loads(groups.read_text(encoding="utf-8"))
    if pydata != cppdata:
        raise AssertionError(f"{mode}: C++ JSON differs from independent Python calculation")
    olddata = json.loads(old.read_text(encoding="utf-8"))
    if not (olddata.get("status") == "available" and olddata.get("native_compatible") is False):
        raise AssertionError(f"{mode}: normalized F6 JSON contract failed")
    if not (cppdata.get("status") == "available" and cppdata.get("native_compatible") is False):
        raise AssertionError(f"{mode}: paired JSON contract failed")
    return {"frames_sent": sent, "tsv_bytes": tsv.stat().st_size, "tsv_sha256": sha(tsv),
            "groups_sha256": sha(groups), "old_sha256": sha(old), "candidate": cppdata}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--video", required=True)
    ap.add_argument("--ffmpeg", default="Vibraimage_SDK/run/ffmpeg.exe")
    ap.add_argument("--work", required=True)
    ap.add_argument("--output", required=True)
    ap.add_argument("--frames", type=int, default=1903)
    a = ap.parse_args()
    work = Path(a.work)
    work.mkdir(parents=True, exist_ok=True)
    results = {"schema": "vibra.r84-portable-cpp-report-groups-evidence/v1",
               "video": {"name": Path(a.video).name, "bytes": Path(a.video).stat().st_size, "sha256": sha(Path(a.video))},
               "ffmpeg_sha256": sha(Path(a.ffmpeg)), "routes": {}}
    for mode in ("offline", "live"):
        results["routes"][mode] = run(mode, a.video, a.ffmpeg, work, a.frames, 640, 480, 25.0)
    Path(a.output).write_text(json.dumps(results, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    for mode, r in results["routes"].items():
        c = r["candidate"]
        print(mode, "frames", r["frames_sent"], "tsv", r["tsv_sha256"], "pairs", c["prepared_sample_pairs"])
        for name, g in c["groups"].items():
            print(" ", name, {k: [v["binary32_bits"] for v in g[k].values()] for k in ("F6", "F9")})


if __name__ == "__main__":
    main()
