"""Local stdlib-only workbench: upload video or push browser camera frames.

The browser is a capture client only. Measurement runs in the portable C++
kernels. Produced reports are explicitly partial portable artifacts, not
byte- or schema-compatible reconstructions of the vendor's desktop report.
"""
from __future__ import annotations

import argparse
import atexit
from datetime import datetime, timezone
import json
import math
import re
import struct
import subprocess
import sys
import tempfile
import threading
import traceback
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlsplit
import uuid

from report_artifacts import (COLUMNS, COVERAGE, ArtifactError, SCHEMA_MANIFEST,
                              generate_artifacts, write_rgba_preview)

WEB = Path(__file__).resolve().parent
REPO = WEB.parent.parent
STATIC = {"index.html": "text/html; charset=utf-8", "app.js": "text/javascript; charset=utf-8",
          "style.css": "text/css; charset=utf-8"}
ARTIFACTS = {"metrics.tsv", "preview.png", "measured_factor_candidates.json",
             "_histH.xml", "histh_measurement.json"}
ARTIFACT_RE = re.compile(r"/api/jobs/([a-f0-9]{12})/artifacts/([A-Za-z0-9_.-]+)\Z")
JOB_RE = re.compile(r"/api/jobs/([a-f0-9]{12})\Z")
LIVE_RE = re.compile(r"/api/live/([a-f0-9]{12})/(frame|stop)\Z")
BOUNDARY_RE = re.compile(r'boundary=(?:"([^"]+)"|([^;]+))', re.IGNORECASE)
MAX_UPLOAD = 256 * 1024 * 1024
MAX_FRAME = 8 + 1920 * 1080 * 3


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="seconds").replace("+00:00", "Z")


def atomic_json(path: Path, value: object) -> None:
    temp = path.with_name(path.name + ".tmp")
    temp.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    temp.replace(path)


def parse_multipart(body: bytes, content_type: str) -> dict[str, tuple[str, bytes]]:
    found = BOUNDARY_RE.search(content_type)
    if not content_type.lower().startswith("multipart/form-data") or not found:
        raise ArtifactError("upload must be multipart/form-data with a boundary")
    boundary = (found.group(1) or found.group(2)).encode("latin1")
    if not boundary or len(boundary) > 70:
        raise ArtifactError("invalid multipart boundary")
    fields: dict[str, tuple[str, bytes]] = {}
    for part in body.split(b"--" + boundary)[1:]:
        if part.startswith(b"--"):
            break
        if part.startswith(b"\r\n"):
            part = part[2:]
        if part.endswith(b"\r\n"):
            part = part[:-2]
        if b"\r\n\r\n" not in part:
            raise ArtifactError("malformed multipart part")
        header, payload = part.split(b"\r\n\r\n", 1)
        disposition = ""
        for line in header.split(b"\r\n"):
            if line.lower().startswith(b"content-disposition:"):
                disposition = line.split(b":", 1)[1].decode("utf-8", "replace")
        name = re.search(r'name="([^"]+)"', disposition)
        if not name:
            raise ArtifactError("multipart part has no field name")
        filename = re.search(r'filename="([^"]*)"', disposition)
        fields[name.group(1)] = (filename.group(1) if filename else "", payload)
    return fields


F1X_MODES = ("default",)
LIVE_CLOCKS = ("browser_arrival", "browser_capture_time", "media_presentation_time")


def validate_f1x_mode(value: object) -> str:
    if not isinstance(value, str) or value not in F1X_MODES:
        raise ArtifactError("f1x_mode must be default")
    return value


def validate_f1x_tuning(f1x_mode: str, values: object = None) -> None:
    """The retained default pipeline has no tunable F1X scalar experiment."""
    if values not in (None, {}):
        raise ArtifactError("F1X tuning is no longer supported")
    return None


def validate_histh_max_fps(value: object) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ArtifactError("histh_max_fps must be a finite nonnegative number")
    result = float(value)
    if not math.isfinite(result) or result < 0.0:
        raise ArtifactError("histh_max_fps must be a finite nonnegative number")
    return result


def resolve_exe(explicit: str | None) -> Path:
    if explicit:
        return Path(explicit).expanduser().resolve()
    for candidate in (REPO / "portable/build/Release/vibra_live_metrics.exe",
                      REPO / "portable/build/vibra_live_metrics.exe",
                      REPO / "portable/build/vibra_live_metrics"):
        if candidate.is_file():
            return candidate.resolve()
    return (REPO / "portable/build/Release/vibra_live_metrics.exe").resolve()


class Jobs:
    def __init__(self, work: Path, exe: Path, offline_tool: Path, histh_max_fps: float = 5.0):
        self.work = work.resolve()
        self.exe = exe
        self.offline_tool = offline_tool
        self.histh_max_fps = validate_histh_max_fps(histh_max_fps)
        self.lock = threading.RLock()
        self.states: dict[str, dict[str, object]] = {}
        self.live: dict[str, dict[str, object]] = {}
        self.work.mkdir(parents=True, exist_ok=True)
        atexit.register(self.shutdown)

    def directory(self, job_id: str) -> Path:
        return self.work / job_id

    def update(self, job_id: str, **fields: object) -> dict[str, object]:
        with self.lock:
            state = self.states[job_id]
            state.update(fields)
            return dict(state)

    def get(self, job_id: str) -> dict[str, object] | None:
        if not re.fullmatch(r"[a-f0-9]{12}", job_id):
            return None
        with self.lock:
            if job_id in self.states:
                state = dict(self.states[job_id])
                if state.get("mode") == "upload" and state.get("status") == "processing":
                    progress = self._upload_progress(job_id, state)
                    if progress is not None:
                        state["frames_submitted"] = progress
                return state
        path = self.directory(job_id) / "job.json"
        try:
            return json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return None

    def _upload_progress(self, job_id: str, state: dict[str, object]) -> int | None:
        """Read validated advisory frame count written by our offline adapter."""
        try:
            data = json.loads((self.directory(job_id) / "upload_progress.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return None
        frames = data.get("frames_submitted") if isinstance(data, dict) else None
        if (data.get("schema") != "vibra.offline-progress/v1"
                or data.get("phase") not in {"starting", "analyzing", "completed"}
                or data.get("clock") != "source_pts"
                or data.get("f1x_mode") != state.get("f1x_mode", "default")
                or not isinstance(frames, int) or isinstance(frames, bool)
                or frames < 0 or frames > 1_000_000_000):
            return None
        return frames

    def recent(self, limit: int = 12) -> list[dict[str, object]]:
        """Return bounded summaries for live and previously completed local jobs."""
        with self.lock:
            candidates = {job_id: dict(state) for job_id, state in self.states.items()}
        for directory in self.work.iterdir():
            job_id = directory.name
            if not re.fullmatch(r"[a-f0-9]{12}", job_id) or job_id in candidates or not directory.is_dir():
                continue
            try:
                state = json.loads((directory / "job.json").read_text(encoding="utf-8"))
            except (OSError, ValueError):
                continue
            # Persisted jobs are immutable finished results. Refuse malformed or
            # path-confused records, and do not revive stale intermediate states.
            if (not isinstance(state, dict) or state.get("id") != job_id
                    or state.get("status") not in ("done", "error")
                    or not isinstance(state.get("created_at"), str)):
                continue
            candidates[job_id] = state
        fields = ("id", "mode", "name", "status", "created_at", "finished_at", "clock",
                  "f1x_mode", "frames_analyzed", "spectrum_ready_frames", "period_published_frames")
        ordered = sorted(candidates.values(), key=lambda item: str(item.get("created_at", "")), reverse=True)
        return [{key: item.get(key) for key in fields} for item in ordered[:limit]]

    def new_state(self, mode: str, name: str, width: object = None, height: object = None,
                  fps: object = None, f1x_mode: str = "default",
                  f1x_tuning: object = None) -> dict[str, object]:
        f1x_mode = validate_f1x_mode(f1x_mode)
        f1x_tuning = validate_f1x_tuning(f1x_mode, f1x_tuning)
        job_id = uuid.uuid4().hex[:12]
        directory = self.directory(job_id)
        directory.mkdir(parents=True, exist_ok=False)
        state: dict[str, object] = {
            "id": job_id, "mode": mode, "name": name or f"{mode}-input", "status": "queued",
            "created_at": utc_now(), "width": width, "height": height, "fps": fps,
            "f1x_mode": f1x_mode,
            "f1x_tuning": f1x_tuning,
            "histh_max_fps": self.histh_max_fps if mode == "upload" else None,
            "frames_submitted": 0, "frames_analyzed": 0, "spectrum_ready_frames": 0,
            "period_published_frames": 0, "coverage": COVERAGE, "artifacts": [],
        }
        with self.lock:
            self.states[job_id] = state
        return dict(state)

    def start_upload(self, job_id: str, filename: str, payload: bytes) -> None:
        thread = threading.Thread(target=self._upload_worker, args=(job_id, filename, payload), daemon=True)
        thread.start()

    def _upload_worker(self, job_id: str, filename: str, payload: bytes) -> None:
        directory = self.directory(job_id)
        try:
            suffix = Path(filename).suffix.lower()
            if suffix not in {".avi", ".mp4", ".mov", ".mkv", ".webm", ".m4v", ".mjpeg", ".mjpg"}:
                suffix = ".bin"
            video = directory / ("input" + suffix)
            video.write_bytes(payload)
            current = self.get(job_id)
            f1x_mode = validate_f1x_mode(current.get("f1x_mode", "default"))
            tuning = validate_f1x_tuning(f1x_mode, current.get("f1x_tuning"))
            tuning_args: list[str] = []
            if tuning is not None:
                tuning_args = [
                    "--f1x-threshold", format(tuning["threshold"], ".9g"),
                    "--f1x-gain", format(tuning["gain"], ".9g"),
                    "--f1x-excess-scale", format(tuning["excess_scale"], ".9g"),
                ]
            self.update(job_id, status="processing", phase="decoding_video_and_running_portable_kernels")
            completed = subprocess.run(
                [sys.executable, "-B", str(self.offline_tool), "--video", str(video),
                 "--output", str(directory / "metrics.tsv"),
                 "--histh-xml", str(directory / "_histH.xml"),
                 "--histh-metadata-json", str(directory / "histh_measurement.json"),
                 "--progress-json", str(directory / "upload_progress.json"),
                 "--clock", "source_pts", "--histh-max-fps", format(self.histh_max_fps, ".17g")] + tuning_args,
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=900, check=False)
            text = (completed.stdout + b"\n" + completed.stderr).decode("utf-8", "replace")[-6000:]
            if completed.returncode != 0:
                raise RuntimeError(f"offline driver exited {completed.returncode}: {text}")
            state = self.get(job_id)
            if state is None:
                return
            width = re.search(r"\bwidth=(\d+)", text)
            height = re.search(r"\bheight=(\d+)", text)
            fps = re.search(r"\bfps=(\d+(?:\.\d+)?)", text, re.IGNORECASE)
            clock = re.search(r"\bclock=([a-z_]+)", text)
            reported_mode = re.search(r"\bf1x_mode=([a-z-]+)", text)
            local = dict(state)
            if width and height:
                local["width"], local["height"] = int(width.group(1)), int(height.group(1))
            if fps:
                local["fps"] = float(fps.group(1))
            if clock:
                local["clock"] = clock.group(1)
            if reported_mode and reported_mode.group(1) != f1x_mode:
                raise RuntimeError(
                    f"F1X variant mismatch: requested {f1x_mode}, driver reported {reported_mode.group(1)}")
            if tuning is not None:
                reported_tuning: dict[str, float] = {}
                for key, flag in (("threshold", "f1x_threshold"),
                                  ("gain", "f1x_gain"),
                                  ("excess_scale", "f1x_excess_scale")):
                    match_value = re.search(r"\b" + flag + r"=([0-9.eE+-]+)", text)
                    if match_value is not None:
                        try:
                            # The native summary uses a nine-significant-digit
                            # float32 spelling, not a round-trip binary64 value.
                            reported_value = struct.unpack("<f", struct.pack("<f", float(match_value.group(1))))[0]
                        except (OverflowError, ValueError):
                            reported_value = math.nan
                    else:
                        reported_value = math.nan
                    if not math.isfinite(reported_value) or reported_value != tuning[key]:
                        raise RuntimeError(f"F1X numeric tuning mismatch for {flag}")
                    reported_tuning[key] = tuning[key]
                local["f1x_tuning"] = reported_tuning
            local.update(status="done", phase="portable_report_generated", finished_at=utc_now(),
                         driver_log_tail=text)
            # Finalize the state before serializing reports so their embedded
            # status and timestamps describe the same completed job.
            generate_artifacts(directory, local)
            with self.lock:
                self.states[job_id] = local
            atomic_json(directory / "job.json", local)
        except Exception as exc:
            message = f"{type(exc).__name__}: {exc}"
            observed = self.get(job_id)
            with self.lock:
                self.states[job_id]["status"] = "error"
                self.states[job_id]["error"] = message[:7000]
                if observed is not None:
                    self.states[job_id]["frames_submitted"] = observed.get("frames_submitted", 0)
                self.states[job_id]["finished_at"] = utc_now()

    def start_live(self, width: int, height: int, fps: float, name: str,
                   clock: str = "browser_arrival", f1x_mode: str = "default",
                   f1x_tuning: object = None) -> dict[str, object]:
        if not self.exe.is_file():
            raise ArtifactError(f"live engine not built: {self.exe}")
        if clock not in LIVE_CLOCKS:
            raise ArtifactError("clock must be browser_arrival, browser_capture_time or media_presentation_time")
        f1x_mode = validate_f1x_mode(f1x_mode)
        tuning = validate_f1x_tuning(f1x_mode, f1x_tuning)
        state = self.new_state("live", name, width, height, fps, f1x_mode, tuning)
        self.update(str(state["id"]), clock=clock)
        job_id = str(state["id"])
        directory = self.directory(job_id)
        try:
            tuning_args: list[str] = []
            if tuning is not None:
                tuning_args = [
                    "--f1x-threshold", format(tuning["threshold"], ".9g"),
                    "--f1x-gain", format(tuning["gain"], ".9g"),
                    "--f1x-excess-scale", format(tuning["excess_scale"], ".9g"),
                ]
            process = subprocess.Popen([str(self.exe), "--width", str(width), "--height", str(height),
                                        "--spectrum-output", str(directory / "spectrum.bin"),
                                        "--map-output", str(directory / "f1xMap.bin"),
               ] + tuning_args,
                                       stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                       bufsize=0)
        except OSError as exc:
            self.update(job_id, status="error", error=str(exc))
            raise ArtifactError(f"cannot start live engine: {exc}") from exc
        record: dict[str, object] = {"proc": process, "last_time": -math.inf, "rows": 0, "reader_error": None}
        with self.lock:
            self.states[job_id]["status"] = "streaming"
            self.live[job_id] = record
        thread = threading.Thread(target=self._read_live, args=(job_id, record), daemon=True)
        record["reader"] = thread
        thread.start()
        return self.get(job_id) or state

    def _read_live(self, job_id: str, record: dict[str, object]) -> None:
        process = record["proc"]
        directory = self.directory(job_id)
        try:
            with (directory / "metrics.tsv").open("wb") as out:
                first = process.stdout.readline()
                if not first:
                    raise RuntimeError("live engine closed stdout before header: " +
                                       process.stderr.read(1200).decode("utf-8", "replace"))
                if tuple(first.decode("utf-8").rstrip("\r\n").split("\t")) != COLUMNS:
                    raise RuntimeError("live engine returned an unexpected TSV header")
                out.write(first)
                out.flush()
                frames = 0
                while True:
                    line = process.stdout.readline()
                    if not line:
                        break
                    if not line.endswith(b"\n"):
                        raise RuntimeError("live engine returned an incomplete row")
                    fields = line.decode("utf-8").rstrip("\r\n").split("\t")
                    if len(fields) != len(COLUMNS) or fields[0] != str(frames):
                        raise RuntimeError("live engine returned an invalid row shape/order")
                    out.write(line)
                    out.flush()
                    frames += 1
                    with self.lock:
                        record["rows"] = frames
                        self.states[job_id]["frames_analyzed"] = frames
                        self.states[job_id]["frames_submitted"] = frames
                        self.states[job_id]["last_time_s"] = fields[1]
                        status = fields[16] == "1"
                        self.states[job_id]["spectrum_ready_frames"] = int(self.states[job_id]["spectrum_ready_frames"]) + int(status)
                        self.states[job_id]["period_published_frames"] = int(self.states[job_id]["period_published_frames"]) + int(fields[19] == "1")
        except Exception as exc:
            record["reader_error"] = str(exc)

    def push_live(self, job_id: str, body: bytes, elapsed: float) -> None:
        with self.lock:
            record = self.live.get(job_id)
            if record is None:
                raise ArtifactError("unknown live job")
            if self.states[job_id]["status"] != "streaming":
                raise ArtifactError("live job is no longer accepting frames")
            width, height = int(self.states[job_id]["width"]), int(self.states[job_id]["height"])
            if len(body) != 8 + width * height * 3:
                raise ArtifactError("live record size or timestamp encoding is invalid")
            stamp = struct.unpack("<d", body[:8])[0]
            if not math.isfinite(stamp) or (stamp <= float(record["last_time"])) or not math.isfinite(elapsed) or stamp != elapsed:
                raise ArtifactError("live timestamp must be finite and strictly increasing")
            record["last_time"] = stamp
            try:
                record["proc"].stdin.write(body)
                if not record.get("preview_saved"):
                    bgr = body[8:]
                    rgba = bytearray(width * height * 4)
                    rgba[0::4], rgba[1::4], rgba[2::4], rgba[3::4] = bgr[2::3], bgr[1::3], bgr[0::3], bytes([255]) * (width * height)
                    write_rgba_preview(self.directory(job_id) / "preview.png", bytes(rgba), width, height)
                    record["preview_saved"] = True
            except (OSError, ValueError) as exc:
                self.states[job_id]["status"] = "error"
                self.states[job_id]["error"] = f"live engine pipe failed: {exc}"
                raise ArtifactError(str(exc)) from exc

    def stop_live(self, job_id: str) -> dict[str, object]:
        with self.lock:
            record = self.live.get(job_id)
            if record is None:
                state = self.get(job_id)
                if state is None:
                    raise ArtifactError("unknown live job")
                return state
            state = self.states[job_id]
            if state["status"] in {"done", "error", "finishing"}:
                return dict(state)
            state["status"] = "finishing"
        process = record["proc"]
        try:
            if process.stdin:
                process.stdin.close()
        except OSError:
            pass
        try:
            returncode = process.wait(timeout=12)
        except subprocess.TimeoutExpired:
            process.kill()
            returncode = process.wait(timeout=5)
        record["reader"].join(timeout=12)
        directory = self.directory(job_id)
        try:
            if record["reader_error"]:
                raise RuntimeError(record["reader_error"])
            if returncode != 0:
                detail = process.stderr.read().decode("utf-8", "replace")[-2000:]
                raise RuntimeError(f"live engine exited {returncode}: {detail}")
            rows = int(record["rows"])
            if rows == 0:
                raise RuntimeError("no frames were analyzed; report generation was skipped")
            local = self.get(job_id)
            assert local is not None
            local["frames_submitted"] = rows
            local.update(status="done", phase="portable_report_generated", finished_at=utc_now())
            # See upload: do not publish a completed job whose report still
            # says "finishing" or whose manifest says "processing".
            generate_artifacts(directory, local)
            with self.lock:
                self.states[job_id] = local
            atomic_json(directory / "job.json", local)
            return dict(local)
        except Exception as exc:
            message = f"{type(exc).__name__}: {exc}"
            with self.lock:
                self.states[job_id]["status"] = "error"
                self.states[job_id]["error"] = message[:4000]
                self.states[job_id]["finished_at"] = utc_now()
            return dict(self.states[job_id])

    def shutdown(self) -> None:
        with self.lock:
            records = list(self.live.values())
        for record in records:
            process = record["proc"]
            if process.poll() is None:
                try:
                    process.stdin.close()
                except OSError:
                    pass
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    process.kill()


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "VibraPortableWorkbench/1"
    @property
    def jobs(self) -> Jobs:
        return self.server.jobs  # type: ignore[attr-defined]

    def log_message(self, fmt: str, *args: object) -> None:
        sys.stderr.write("[web] " + fmt % args + "\n")

    def _send(self, status: int, body: bytes, media: str, extra: dict[str, str] | None = None) -> None:
        self.send_response(status)
        self.send_header("Content-Type", media)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("Content-Security-Policy", "default-src 'self'; img-src 'self' blob: data:; connect-src 'self'; media-src 'self' blob:; style-src 'self'; script-src 'self'; object-src 'none'; base-uri 'none'")
        for key, value in (extra or {}).items():
            self.send_header(key, value)
        self.end_headers()
        if body:
            self.wfile.write(body)

    def _json(self, status: int, value: object) -> None:
        self._send(status, json.dumps(value, ensure_ascii=False).encode("utf-8"), "application/json; charset=utf-8")

    def _body(self, limit: int) -> bytes:
        raw = self.headers.get("Content-Length", "")
        if not raw.isdigit() or len(raw) > 12:
            raise ArtifactError("Content-Length must be a decimal integer")
        size = int(raw)
        if size > limit:
            raise ArtifactError(f"request body exceeds {limit} bytes")
        body = self.rfile.read(size)
        if len(body) != size:
            raise ArtifactError("incomplete request body")
        return body

    def do_GET(self) -> None:  # noqa: N802
        try:
            path = urlsplit(self.path).path
            if path in ("/", "/index.html"):
                path = "/index.html"
            if path.lstrip("/") in STATIC:
                name = path.lstrip("/")
                self._send(200, (WEB / name).read_bytes(), STATIC[name])
                return
            if path == "/api/health":
                self._json(200, {"ok": True, "engine": str(self.jobs.exe), "engine_present": self.jobs.exe.is_file(),
                                 "offline_driver_present": (REPO / "portable/build/Release/vibra_offline_metrics.exe").is_file() or (REPO / "portable/build/vibra_offline_metrics.exe").is_file(),
                                 "coverage": COVERAGE, "max_upload_bytes": MAX_UPLOAD})
                return
            if path == "/api/jobs":
                raw_limit = parse_qs(urlsplit(self.path).query).get("limit", ["12"])[0]
                if not raw_limit.isdigit() or not 1 <= int(raw_limit) <= 50:
                    raise ArtifactError("history limit must be an integer in 1..50")
                self._json(200, {"jobs": self.jobs.recent(int(raw_limit))})
                return
            match = JOB_RE.fullmatch(path)
            if match:
                state = self.jobs.get(match.group(1))
                self._json(200, state) if state is not None else self._json(404, {"error": "job not found"})
                return
            match = ARTIFACT_RE.fullmatch(path)
            if match:
                job_id, name = match.groups()
                if name not in ARTIFACTS:
                    self._json(404, {"error": "artifact not found"})
                    return
                path = self.jobs.directory(job_id) / name
                try:
                    if not path.is_file():
                        raise FileNotFoundError
                    prefix = (self.jobs.work / job_id).resolve()
                    if not path.resolve().is_relative_to(prefix):
                        raise FileNotFoundError
                    media = dict((n, t) for n, t in (("xml", "application/xml"), ("png", "image/png"), ("json", "application/json; charset=utf-8"), ("tsv", "text/tab-separated-values; charset=utf-8")))[name.rsplit(".", 1)[1]]
                    if name == "manifest.json":
                        self._json(200, json.loads(path.read_text(encoding="utf-8")))
                    else:
                        self._send(200, path.read_bytes(), media)
                except (OSError, ValueError, KeyError):
                    self._json(404, {"error": "artifact not found"})
                return
            self._json(404, {"error": "not found"})
        except (ArtifactError, OSError, ValueError) as exc:
            self._json(400, {"error": str(exc)})

    def do_POST(self) -> None:  # noqa: N802
        try:
            path = urlsplit(self.path).path
            if path == "/api/upload":
                body = self._body(MAX_UPLOAD)
                fields = parse_multipart(body, self.headers.get("Content-Type", ""))
                if "video" not in fields or not fields["video"][1]:
                    raise ArtifactError("multipart file field 'video' is required")
                filename, payload = fields["video"]
                f1x_mode = "default"
                if "f1x_mode" in fields:
                    try:
                        f1x_mode = fields["f1x_mode"][1].decode("utf-8")
                    except UnicodeDecodeError as exc:
                        raise ArtifactError("f1x_mode must be UTF-8") from exc
                f1x_mode = validate_f1x_mode(f1x_mode)
                raw_tuning: dict[str, float] = {}
                tuning_keys = {"f1x_threshold": "threshold", "f1x_gain": "gain", "f1x_excess_scale": "excess_scale"}
                for field, key in tuning_keys.items():
                    if field not in fields:
                        continue
                    try:
                        raw_tuning[key] = float(fields[field][1].decode("utf-8"))
                    except (UnicodeDecodeError, ValueError) as exc:
                        raise ArtifactError(f"{field} must be a finite number") from exc
                f1x_tuning = validate_f1x_tuning(f1x_mode, raw_tuning or None)
                state = self.jobs.new_state("upload", filename or "uploaded-video", f1x_mode=f1x_mode,
                                            f1x_tuning=f1x_tuning)
                self.jobs.start_upload(str(state["id"]), filename, payload)
                self._json(202, state)
                return
            if path == "/api/live/start":
                if int(self.headers.get("Content-Length", "0") or 0) > 65536:
                    raise ArtifactError("live start body is too large")
                data = json.loads(self._body(65536).decode("utf-8"))
                if not isinstance(data, dict):
                    raise ArtifactError("live start expects an object")
                width, height, fps = data.get("width"), data.get("height"), data.get("fps", 12.0)
                name = str(data.get("name", "browser-camera"))[:160]
                if isinstance(width, bool) or isinstance(height, bool) or not isinstance(width, int) or not isinstance(height, int) or not (16 <= width <= 1920 and 16 <= height <= 1080 and width % 8 == 0):
                    raise ArtifactError("width must be a multiple of 8 in 16..1920; height an integer in 16..1080")
                if isinstance(fps, bool) or not isinstance(fps, (int, float)) or not math.isfinite(fps) or not 1 <= fps <= 120:
                    raise ArtifactError("fps must be finite and in 1..120")
                clock = data.get("clock", "browser_arrival")
                if clock not in LIVE_CLOCKS:
                    raise ArtifactError("clock must be browser_arrival, browser_capture_time or media_presentation_time")
                f1x_mode = validate_f1x_mode(data.get("f1x_mode", "default"))
                tuning_keys = {"f1x_threshold": "threshold", "f1x_gain": "gain", "f1x_excess_scale": "excess_scale"}
                raw_tuning = {key: data[field] for field, key in tuning_keys.items() if field in data}
                f1x_tuning = validate_f1x_tuning(f1x_mode, raw_tuning or None)
                self._json(201, self.jobs.start_live(width, height, float(fps), name, clock, f1x_mode, f1x_tuning))
                return
            match = LIVE_RE.fullmatch(path)
            if match:
                job_id, action = match.groups()
                if action == "frame":
                    elapsed_header = self.headers.get("X-Elapsed-Seconds", "")
                    try:
                        elapsed = float(elapsed_header)
                    except ValueError as exc:
                        raise ArtifactError("X-Elapsed-Seconds must be a finite number") from exc
                    if not math.isfinite(elapsed):
                        raise ArtifactError("elapsed timestamp must be finite")
                    self.jobs.push_live(job_id, self._body(MAX_FRAME), elapsed)
                    self._json(200, {"accepted": True})
                else:
                    self._body(0)
                    state = self.jobs.stop_live(job_id)
                    self._json(200, state)
                return
            self._json(404, {"error": "not found"})
        except (ArtifactError, OSError, ValueError, json.JSONDecodeError) as exc:
            self._json(400, {"error": str(exc)})
        except Exception as exc:
            traceback.print_exc()
            self._json(500, {"error": f"{type(exc).__name__}: {exc}"})


class WorkbenchServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True
    def __init__(self, address: tuple[str, int], jobs: Jobs):
        self.jobs = jobs
        super().__init__(address, Handler)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--work-dir", type=Path, default=REPO / "report_runtime/web_jobs")
    parser.add_argument("--exe", help="vibra_live_metrics executable")
    parser.add_argument("--offline-tool", type=Path, default=REPO / "portable/tools/vibra_video_metrics.py")
    parser.add_argument("--histh-max-fps", type=validate_histh_max_fps, default=5.0,
                        help="histH-only source-time sampling ceiling for offline uploads (default: 5; 0=unlimited)")
    args = parser.parse_args(argv)
    exe = resolve_exe(args.exe)
    jobs = Jobs(args.work_dir, exe, args.offline_tool.resolve(), args.histh_max_fps)
    server = WorkbenchServer((args.host, args.port), jobs)
    print(f"VibraImage portable workbench: http://{args.host}:{server.server_port}/", flush=True)
    print(f"live engine: {exe}", flush=True)
    print("coverage: partial default-stream F1X/F5X/procDT report artifacts; not full native report", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        jobs.shutdown()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
