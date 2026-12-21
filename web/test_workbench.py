"""End-to-end tests against the real C++ live bridge; stdlib unittest only.

Run from repository root: python -B -X utf8 -m unittest discover -s portable/web -p "test_*.py"
The optional upload test uses the bundled read-only ffmpeg to synthesize a tiny clip.
"""
from __future__ import annotations

import hashlib
import json
import math
import shutil
import struct
import subprocess
import sys
import threading
import time
import unittest
import urllib.error
import urllib.request
from pathlib import Path
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE))
from report_artifacts import COLUMNS, ArtifactError, read_metrics, summarize, write_rgba_preview  # noqa: E402
from server import Jobs, WorkbenchServer, parse_multipart  # noqa: E402
from test_support import test_workspace  # noqa: E402


def request(base, path, method="GET", data=None, headers=None):
    req = urllib.request.Request(base + path, data=data, method=method, headers=headers or {})
    try:
        with urllib.request.urlopen(req, timeout=30) as response:
            return response.status, response.headers, response.read()
    except urllib.error.HTTPError as exc:
        return exc.code, exc.headers, exc.read()


class WorkbenchTests(unittest.TestCase):
    def test_tsv_shape_and_png(self):
        with test_workspace(".workbench-art-", HERE) as td:
            target = Path(td) / "preview.png"
            rgba = bytes([10, 20, 30, 255, 40, 50, 60, 255])
            write_rgba_preview(target, rgba, 2, 1)
            self.assertEqual(target.read_bytes()[:8], b"\x89PNG\r\n\x1a\n")
            self.assertTrue(target.read_bytes().endswith(b"IEND\xaeB`\x82"))
            rows = [{name: ("0" if name == "frame" else "nan") for name in COLUMNS}]
            path = Path(td) / "metrics.tsv"
            path.write_text("\t".join(COLUMNS) + "\n" + "\t".join(rows[0][c] for c in COLUMNS) + "\n", encoding="utf-8")
            loaded = read_metrics(path)
            summary = summarize(loaded)
            self.assertEqual(len(summary), 23)
            self.assertTrue(all(item["unavailable"] for item in summary.values()))
            path.write_text("bad\n", encoding="utf-8")
            with self.assertRaises(ArtifactError):
                read_metrics(path)
        fields = parse_multipart(b'--x\r\nContent-Disposition: form-data; name="video"; filename="a.avi"\r\n\r\nabc\r\n--x--\r\n', 'multipart/form-data; boundary="x"')
        self.assertEqual(fields["video"], ("a.avi", b"abc"))
        with self.assertRaises(ArtifactError):
            parse_multipart(b"abc", "text/plain")

    def test_live_http_cpp_and_upload_http(self):
        exe = REPO / "portable/build/Release/vibra_live_metrics.exe"
        ffmpeg = REPO / "Vibraimage_SDK/run/ffmpeg.exe"
        self.assertTrue(exe.is_file(), "build the vibra_live_metrics target first")
        with test_workspace(".workbench-e2e-", REPO / "portable/build") as td:
            jobs = Jobs(Path(td) / "jobs", exe, REPO / "portable/tools/vibra_video_metrics.py")
            server = WorkbenchServer(("127.0.0.1", 0), jobs)
            base = f"http://127.0.0.1:{server.server_port}"
            thread = threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True)
            thread.start()
            try:
                status, headers, body = request(base, "/")
                self.assertEqual(status, 200)
                self.assertIn("部分覆盖预览", body.decode("utf-8"))
                self.assertIn('id="replay-start"', body.decode("utf-8"))
                self.assertIn("default-src 'self'", headers["Content-Security-Policy"])
                self.assertIn("media-src 'self' blob:", headers["Content-Security-Policy"])
                status, _, frontend = request(base, "/app.js")
                self.assertEqual(status, 200)
                self.assertIn("meta.mediaTime", frontend.decode("utf-8"))
                self.assertIn("requestVideoFrameCallback", frontend.decode("utf-8"))
                self.assertIn('clock:"media_presentation_time"', frontend.decode("utf-8"))
                self.assertIn("browser_capture_time", frontend.decode("utf-8"))
                self.assertIn("first.captureTime", frontend.decode("utf-8"))
                self.assertIn("meta[rawField]", frontend.decode("utf-8"))
                self.assertIn('rawField==="captureTime"?0.001:1', frontend.decode("utf-8"))
                self.assertIn("normalized_f6_candidate", frontend.decode("utf-8"))
                self.assertIn("规范化 F6.", frontend.decode("utf-8"))
                self.assertIn("timed_f6f9_candidates", frontend.decode("utf-8"))
                self.assertIn("分窗 F9.M", frontend.decode("utf-8"))
                self.assertIn("report_groups_candidate", frontend.decode("utf-8"))
                self.assertIn("三组 ${symbol}.${key}", frontend.decode("utf-8"))
                self.assertIn("video.classList.add(\"streaming\")", frontend.decode("utf-8"))
                self.assertIn("video.defaultPlaybackRate=0.5", frontend.decode("utf-8"))
                self.assertIn("video.playbackRate=0.5", frontend.decode("utf-8"))
                status, _, body = request(base, "/api/health")
                health = json.loads(body)
                self.assertTrue(health["engine_present"])
                self.assertFalse(health["coverage"]["native_compatible"])
                status, _, body = request(base, "/api/live/start", "POST",
                                          json.dumps({"width": 321, "height": 240, "fps": 12}).encode(), {"Content-Type": "application/json"})
                self.assertEqual(status, 400)
                self.assertIn("multiple of 8", json.loads(body)["error"])
                status, _, body = request(base, "/api/live/start", "POST",
                                          json.dumps({"width": 320, "height": 240, "fps": 12, "name": "synthetic"}).encode(), {"Content-Type": "application/json"})
                self.assertEqual(status, 201)
                job = json.loads(body)
                job_id = job["id"]
                for i in range(9):
                    stamp = 0.2 + i / 12.0
                    pixels = bytes(((k * 13 + i * 29) % 256 for k in range(320 * 240 * 3)))
                    record = struct.pack("<d", stamp) + pixels
                    status, _, reply = request(base, f"/api/live/{job_id}/frame", "POST", record,
                                               {"Content-Type": "application/octet-stream", "X-Elapsed-Seconds": repr(stamp)})
                    self.assertEqual(status, 200, reply)
                bad = struct.pack("<d", 0.01) + bytes(320 * 240 * 3)
                status, _, _ = request(base, f"/api/live/{job_id}/frame", "POST", bad,
                                       {"Content-Type": "application/octet-stream", "X-Elapsed-Seconds": "0.01"})
                self.assertEqual(status, 400)  # non-monotonic timestamp is refused
                status, _, reply = request(base, f"/api/live/{job_id}/stop", "POST", b"")
                self.assertEqual(status, 200, reply)
                state = json.loads(reply)
                self.assertEqual(state["status"], "done", state.get("error"))
                self.assertEqual(state["frames_analyzed"], 9)
                self.assertEqual(state["clock"], "browser_arrival")
                self.assertFalse(state["normalized_f6_candidate"]["native_compatible"])
                self.assertIn(state["normalized_f6_candidate"]["status"], ("available", "unavailable"))
                self.assertEqual(state["timed_f6f9_candidates"]["schema"], "vibra.portable-timed-f6f9-candidates/v1")
                self.assertFalse(state["timed_f6f9_candidates"]["native_compatible"])
                self.assertIn(state["timed_f6f9_candidates"]["status"], ("available", "unavailable"))
                self.assertEqual(state["report_groups_candidate"]["schema"], "vibra.portable-report-groups-candidate/v1")
                self.assertFalse(state["report_groups_candidate"]["native_compatible"])
                self.assertIn(state["report_groups_candidate"]["status"], ("available", "unavailable"))
                expected = ["metrics.tsv", "measured_factor_candidates.json", "preview.png"]
                self.assertEqual([a["name"] for a in state["artifacts"]], expected)
                directory = Path(td) / "jobs" / job_id
                for item in state["artifacts"]:
                    raw = (directory / item["name"]).read_bytes()
                    self.assertEqual(hashlib.sha256(raw).hexdigest(), item["sha256"])
                    self.assertEqual(len(raw), item["bytes"])
                self.assertLessEqual(state["period_published_frames"], 1)
                for retired in ("report.xml", "series.xml", "M.partial.xml", "histH.partial.xml",
                                "spectrum.xml", "fftHistogram.png", "f1xMap.xml", "f1xMap.png",
                                "report_aggregate.json", "trends.png"):
                    self.assertFalse((directory / retired).exists(), retired)
                    status, _, _ = request(base, f"/api/jobs/{job_id}/artifacts/{retired}")
                    self.assertEqual(status, 404, retired)
                manifest = json.loads((directory / "manifest.json").read_text(encoding="utf-8"))
                self.assertEqual(manifest["job"]["status"], "done")
                self.assertEqual(manifest["job"]["finished_at"], state["finished_at"])
                self.assertEqual(manifest["job"]["artifacts"], state["artifacts"])
                self.assertEqual(manifest["job"]["timed_f6f9_candidates"], state["timed_f6f9_candidates"])
                self.assertEqual(manifest["job"]["report_groups_candidate"], state["report_groups_candidate"])
                written = json.loads((directory / "measured_factor_candidates.json").read_text(encoding="utf-8"))
                self.assertEqual(written["schema"], "vibra.measured-factor-candidates/v3")
                self.assertEqual(written["report_groups_candidate"], state["report_groups_candidate"])
                status, _, body = request(base, f"/api/jobs/{job_id}")
                self.assertEqual(status, 200)
                served = json.loads(body)
                self.assertEqual(served["status"], "done")
                self.assertEqual(served["timed_f6f9_candidates"], state["timed_f6f9_candidates"])
                self.assertEqual(served["report_groups_candidate"], state["report_groups_candidate"])
                status, _, _ = request(base, f"/api/jobs/{job_id}/artifacts/../job.json")
                self.assertIn(status, (400, 404))

                if ffmpeg.is_file():
                    source = Path(td) / "tiny.avi"
                    generated = subprocess.run([str(ffmpeg), "-hide_banner", "-loglevel", "error",
                                                "-f", "lavfi", "-i", "testsrc=size=320x240:rate=12",
                                                "-t", "1.3", "-c:v", "mpeg4", "-q:v", "5", "-y", str(source)],
                                               capture_output=True, timeout=30)
                    self.assertEqual(generated.returncode, 0, generated.stderr[-500:])
                    boundary = b"workbench198boundary"
                    payload = (b"--" + boundary + b'\r\nContent-Disposition: form-data; name="video"; filename="tiny.avi"\r\nContent-Type: video/x-msvideo\r\n\r\n'
                               + source.read_bytes() + b"\r\n--" + boundary + b"--\r\n")
                    status, _, reply = request(base, "/api/upload", "POST", payload,
                                               {"Content-Type": "multipart/form-data; boundary=" + boundary.decode()})
                    self.assertEqual(status, 202, reply)
                    upload_id = json.loads(reply)["id"]
                    deadline = time.time() + 45
                    while time.time() < deadline:
                        status, _, reply = request(base, f"/api/jobs/{upload_id}")
                        state = json.loads(reply)
                        if state["status"] in ("done", "error"):
                            break
                        time.sleep(0.1)
                    self.assertEqual(state["status"], "done", state.get("error"))
                    self.assertEqual((state["width"], state["height"], state["fps"]), (320, 240, 12.0))
                    self.assertEqual(state["frames_analyzed"], 16)
                    self.assertGreater(state["spectrum_ready_frames"], 0)
                    self.assertFalse(state["normalized_f6_candidate"]["native_compatible"])
                    self.assertIn(state["normalized_f6_candidate"]["status"], ("available", "unavailable"))
                    self.assertEqual(state["timed_f6f9_candidates"]["schema"], "vibra.portable-timed-f6f9-candidates/v1")
                    self.assertFalse(state["timed_f6f9_candidates"]["native_compatible"])
                    self.assertEqual(state["report_groups_candidate"]["schema"], "vibra.portable-report-groups-candidate/v1")
                    self.assertFalse(state["report_groups_candidate"]["native_compatible"])
                    self.assertEqual([a["name"] for a in state["artifacts"]],
                                     ["metrics.tsv", "measured_factor_candidates.json",
                                      "_histH.xml", "histh_measurement.json"])
                    status, _, manifest_raw = request(base, f"/api/jobs/{upload_id}/artifacts/manifest.json")
                    self.assertEqual(status, 404)
                    self.assertEqual(len((Path(td) / "jobs" / upload_id / "metrics.tsv").read_text().splitlines()), 17)

            finally:
                server.shutdown()
                server.server_close()
                jobs.shutdown()
                thread.join(timeout=5)

    def test_history_limits_and_persisted_jobs(self):
        exe = REPO / "portable/build/Release/vibra_live_metrics.exe"
        self.assertTrue(exe.is_file(), "build the vibra_live_metrics target first")
        with test_workspace(".workbench-history-", REPO / "portable/build") as td:
            work = Path(td) / "jobs"
            work.mkdir()
            old = "a11111111111"
            recent = "b22222222222"
            fixtures = {
                old: {"status": "done", "created_at": "2026-12-18T10:00:00Z", "frames_analyzed": 9},
                recent: {"status": "error", "created_at": "2026-12-18T11:00:00Z", "frames_analyzed": 0},
            }
            for job_id, values in fixtures.items():
                directory = work / job_id
                directory.mkdir()
                state = {"id": job_id, "mode": "live", "name": job_id + ".report",
                         "finished_at": values["created_at"], "clock": "browser", "summary": {"big": [1, 2, 3]},
                         "artifacts": [{"name": "metrics.tsv"}], **values}
                (directory / "job.json").write_text(json.dumps(state), encoding="utf-8")
                (directory / "metrics.tsv").write_text("frame\tvalue\n0\t" + ("1" if job_id == old else "2") + "\n", encoding="utf-8")
            bad = {
                "c33333333333": {"id": "c33333333333", "status": "processing"},
                "d44444444444": {"id": "e55555555555", "status": "done"},
                "f66666666666": {"id": "f66666666666", "status": "done", "created_at": []},
            }
            for job_id, state in bad.items():
                directory = work / job_id
                directory.mkdir()
                (directory / "job.json").write_text(json.dumps(state), encoding="utf-8")
            (work / "g77777777777").mkdir()
            (work / "g77777777777" / "job.json").write_text("{broken", encoding="utf-8")
            (work / "not-a-job").mkdir()
            (work / "h88888888888").write_text("not a directory", encoding="utf-8")

            jobs = Jobs(work, exe, REPO / "portable/tools/vibra_video_metrics.py")
            active = jobs.new_state("upload", "active.avi")
            server = WorkbenchServer(("127.0.0.1", 0), jobs)
            base = f"http://127.0.0.1:{server.server_port}"
            thread = threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True)
            thread.start()
            try:
                status, _, body = request(base, "/api/jobs")
                self.assertEqual(status, 200)
                listed = json.loads(body)["jobs"]
                self.assertEqual({item["id"] for item in listed}, {old, recent, active["id"]})
                self.assertNotIn("summary", listed[0])
                self.assertNotIn("artifacts", listed[0])
                self.assertEqual(set(listed[0]), {"id", "mode", "name", "status", "created_at", "finished_at",
                                                  "clock", "frames_analyzed", "spectrum_ready_frames",
                                                  "period_published_frames", "f1x_mode"})
                status, _, body = request(base, "/api/jobs?limit=2")
                self.assertEqual(status, 200)
                self.assertEqual(len(json.loads(body)["jobs"]), 2)
                for value in ("0", "51", "abc", "-1", "1.5"):
                    status, _, reply = request(base, "/api/jobs?limit=" + value)
                    self.assertEqual(status, 400, value)
                    self.assertIn("1..50", json.loads(reply)["error"])
                status, _, body = request(base, f"/api/jobs/{old}/artifacts/metrics.tsv")
                self.assertEqual((status, body), (200, b"frame\tvalue\r\n0\t1\r\n"))
                status, _, _ = request(base, f"/api/jobs/{old}/artifacts/report.xml")
                self.assertEqual(status, 404)
            finally:
                server.shutdown()
                server.server_close()
                jobs.shutdown()
                thread.join(timeout=5)

            restored = Jobs(work, exe, REPO / "portable/tools/vibra_video_metrics.py")
            restored_server = WorkbenchServer(("127.0.0.1", 0), restored)
            restored_base = f"http://127.0.0.1:{restored_server.server_port}"
            restored_thread = threading.Thread(target=restored_server.serve_forever,
                                               kwargs={"poll_interval": 0.05}, daemon=True)
            restored_thread.start()
            try:
                # Simulate a process restart: completed evidence survives, while
                # transient in-memory work and malformed records are not listed.
                listed = restored.recent(50)
                self.assertEqual([item["id"] for item in listed], [recent, old])
                status, _, body = request(restored_base, "/api/jobs")
                self.assertEqual(status, 200)
                self.assertEqual([item["id"] for item in json.loads(body)["jobs"]], [recent, old])
                persisted = restored.get(old)
                self.assertEqual(persisted["summary"], {"big": [1, 2, 3]})
                self.assertIsNone(restored.get(active["id"]))
            finally:
                restored_server.shutdown()
                restored_server.server_close()
                restored.shutdown()
                restored_thread.join(timeout=5)

    def test_presented_media_clock_contract(self):
        exe = REPO / "portable/build/Release/vibra_live_metrics.exe"
        self.assertTrue(exe.is_file(), "build the vibra_live_metrics target first")
        with test_workspace(".workbench-replay-clock-", REPO / "portable/build") as td:
            jobs = Jobs(Path(td) / "jobs", exe, REPO / "portable/tools/vibra_video_metrics.py")
            server = WorkbenchServer(("127.0.0.1", 0), jobs)
            base = f"http://127.0.0.1:{server.server_port}"
            thread = threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True)
            thread.start()
            try:
                bad = {"width": 320, "height": 240, "fps": 12, "clock": "camera_pts"}
                status, _, reply = request(base, "/api/live/start", "POST", json.dumps(bad).encode(),
                                           {"Content-Type": "application/json"})
                self.assertEqual(status, 400)
                self.assertIn("browser_arrival, browser_capture_time or media_presentation_time", json.loads(reply)["error"])
                good = {"width": 320, "height": 240, "fps": 12, "name": "replay-fixture.webm",
                        "clock": "media_presentation_time"}
                status, _, reply = request(base, "/api/live/start", "POST", json.dumps(good).encode(),
                                           {"Content-Type": "application/json"})
                self.assertEqual(status, 201, reply)
                job = json.loads(reply)
                self.assertEqual(job["clock"], "media_presentation_time")
                job_id = job["id"]
                for i, stamp in enumerate((0.0, 0.25, 0.5, 0.75)):
                    pixels = bytes(((k * 17 + i * 41) % 256 for k in range(320 * 240 * 3)))
                    status, _, reply = request(base, f"/api/live/{job_id}/frame", "POST", struct.pack("<d", stamp) + pixels,
                                               {"Content-Type": "application/octet-stream", "X-Elapsed-Seconds": repr(stamp)})
                    self.assertEqual(status, 200, reply)
                status, _, reply = request(base, f"/api/live/{job_id}/stop", "POST", b"")
                self.assertEqual(status, 200, reply)
                state = json.loads(reply)
                self.assertEqual(state["status"], "done", state.get("error"))
                self.assertEqual(state["clock"], "media_presentation_time")
                # Timestamps are normalized/continuous through the real timed driver;
                # 0.0 is the first accepted frame, not a camera arrival offset.
                self.assertEqual(state["frames_analyzed"], 4)
                manifest = json.loads((Path(td) / "jobs" / job_id / "manifest.json").read_text(encoding="utf-8"))
                self.assertEqual(manifest["job"]["clock"], "media_presentation_time")
                self.assertEqual([a["name"] for a in manifest["job"]["artifacts"]],
                                 ["metrics.tsv", "measured_factor_candidates.json", "preview.png"])
                self.assertFalse((Path(td) / "jobs" / job_id / "report.xml").exists())
                capture = {"width": 320, "height": 240, "fps": 12, "name": "capture-fixture",
                           "clock": "browser_capture_time"}
                status, _, reply = request(base, "/api/live/start", "POST", json.dumps(capture).encode(),
                                           {"Content-Type": "application/json"})
                self.assertEqual(status, 201, reply)
                capture_id = json.loads(reply)["id"]
                # Browser captureTime is normalized to the first presented sample;
                # the server transports that supplied delta without re-timing it.
                for i, stamp in enumerate((0.0, 0.125, 0.25, 0.5)):
                    pixels = bytes(((k * 13 + i * 29) % 256 for k in range(320 * 240 * 3)))
                    status, _, reply = request(base, f"/api/live/{capture_id}/frame", "POST", struct.pack("<d", stamp) + pixels,
                                               {"Content-Type": "application/octet-stream", "X-Elapsed-Seconds": repr(stamp)})
                    self.assertEqual(status, 200, reply)
                status, _, reply = request(base, f"/api/live/{capture_id}/stop", "POST", b"")
                self.assertEqual(status, 200, reply)
                capture_state = json.loads(reply)
                self.assertEqual((capture_state["status"], capture_state["clock"], capture_state["frames_analyzed"]),
                                 ("done", "browser_capture_time", 4), capture_state.get("error"))
                capture_manifest = json.loads((Path(td) / "jobs" / capture_id / "manifest.json").read_text(encoding="utf-8"))
                self.assertEqual(capture_manifest["job"]["clock"], "browser_capture_time")
            finally:
                server.shutdown()
                server.server_close()
                jobs.shutdown()
                thread.join(timeout=5)


if __name__ == "__main__":
    unittest.main(verbosity=2)
