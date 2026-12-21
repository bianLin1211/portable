#!/usr/bin/env python3
"""Decode an offline video and write per-frame portable numeric metrics.

This integration adapter invokes an external FFmpeg executable and the
independent C++17 offline driver. It does not call the native Visual SDK DLL.
The output is a TSV of numeric streams, not an Aura image or a complete
detection report. The default driver assumes tightly packed BGR24 frames at
constant frame rate and synthesizes uniform engine timestamps. With
``--clock source_pts``, decoded frame presentation times from FFmpeg's
showinfo filter are forwarded through the existing timed C++ bridge instead.
See portable/README.md for the exact scope.
"""

from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time


def positive_int(text: str) -> int:
    value = int(text, 10)
    if value <= 0:
        raise argparse.ArgumentTypeError("must be a positive integer")
    return value


def positive_float(text: str) -> float:
    value = float(text)
    if not (value > 0.0) or value == float("inf"):
        raise argparse.ArgumentTypeError("must be positive and finite")
    return value


def nonnegative_float(text: str) -> float:
    value = float(text)
    if not math.isfinite(value) or value < 0.0:
        raise argparse.ArgumentTypeError("must be nonnegative and finite")
    return value


def resolve_program(explicit: str | None, default: Path | None, fallback: str) -> Path:
    if explicit:
        candidate = Path(explicit)
        if candidate.is_file():
            return candidate.resolve()
        found = shutil.which(explicit)
        if found:
            return Path(found).resolve()
        raise RuntimeError(f"executable not found: {explicit}")
    if default is not None and default.is_file():
        return default.resolve()
    found = shutil.which(fallback)
    if found:
        return Path(found).resolve()
    raise RuntimeError(f"{fallback} not found; pass its path explicitly")


def probe_video(ffmpeg: Path, video: Path) -> tuple[int, int, float]:
    """Read the first video stream's dimensions and nominal fps from ffmpeg -i."""
    try:
        result = subprocess.run(
            [str(ffmpeg), "-hide_banner", "-nostdin", "-i", str(video)],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=30,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as error:
        raise RuntimeError(f"cannot probe video metadata: {error}") from error
    text = result.stdout.decode("utf-8", errors="replace")
    for line in text.splitlines():
        if "Stream #" not in line or "Video:" not in line:
            continue
        size = re.search(r"(?<![0-9A-Za-z])(\d{2,6})x(\d{2,6})(?![0-9A-Za-z])", line)
        fps = re.search(r"(\d+(?:\.\d+)?)\s+fps\b", line)
        if size and fps:
            rate = float(fps.group(1))
            if rate > 0.0 and rate != float("inf"):
                return int(size.group(1)), int(size.group(2)), rate
    raise RuntimeError(
        "could not determine video size and nominal fps; "
        "pass --width, --height and --fps explicitly"
    )


def read_diagnostic(handle) -> str:
    handle.seek(0)
    return handle.read().decode("utf-8", errors="replace").strip()


class ProgressWriter:
    """Publish optional adapter progress without touching the result files.

    ``frames_submitted`` counts decoded frames handed to the portable input
    bridge (source_pts) or complete metric rows copied from the driver
    (uniform_synthetic). It is deliberately not named frames_analyzed.
    """

    def __init__(self, path: Path, clock: str, f1x_mode: str) -> None:
        self.path = path
        self.clock = clock
        self.f1x_mode = f1x_mode
        self.frames = 0
        self.phase = ""
        self.last_write = -1.0e9
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self._write("starting", 0, force=True)

    def _write(self, phase: str, frames: int, *, force: bool = False) -> None:
        now = time.monotonic()
        if not force and now - self.last_write < 0.15:
            return
        payload = {
            "schema": "vibra.offline-progress/v1",
            "phase": phase,
            "frames_submitted": int(frames),
            "clock": self.clock,
            "f1x_mode": self.f1x_mode,
        }
        temporary = self.path.with_name(f"{self.path.name}.{os.getpid()}.tmp")
        try:
            temporary.write_text(json.dumps(payload, ensure_ascii=True) + "\n", encoding="utf-8")
            os.replace(temporary, self.path)
        except OSError:
            # Progress is advisory telemetry. A transient sharing/rename error
            # must never fail a kernel run or damage its result publication.
            try:
                temporary.unlink()
            except OSError:
                pass
            return
        self.last_write = now
        self.phase = phase
        self.frames = int(frames)

    def update(self, frames: int) -> None:
        self._write("analyzing", frames)

    def finish(self, phase: str, frames: int) -> None:
        if self.phase not in ("completed", "failed"):
            self._write(phase, frames, force=True)


_SHOWINFO_FRAME = re.compile(
    rb"\[Parsed_showinfo[^\]]*\].*?\bn:\s*(\d+)\s+pts:\s*(-?\d+)\s+pts_time:([^\s]+)"
)
_SHOWINFO_TIME_BASE = re.compile(
    rb"\[Parsed_showinfo[^\]]*\].*?\bconfig in time_base:\s*(\d+)/(\d+)"
)


def _read_exact(stream, count: int) -> tuple[bytes, bool]:
    """Read one decoded frame, distinguishing clean EOF from a partial tail."""
    buffer = bytearray(count)
    view = memoryview(buffer)
    filled = 0
    while filled < count:
        got = stream.readinto(view[filled:])
        if not got:
            if filled == 0:
                return b"", False
            raise RuntimeError(f"decoder returned a partial frame ({filled}/{count} bytes)")
        filled += got
    return bytes(buffer), True


def _run_source_pts(driver_cmd: list[str], ffmpeg_cmd: list[str], *, frame_bytes: int,
                    destination, driver_errors, on_frame=None) -> int:
    """Feed decoded frame PTS and BGR24 bytes to the timed stdin/stdout bridge.

    FFmpeg emits showinfo records on stderr in decoded-frame order. A dedicated
    reader drains stderr and publishes integer PTS ticks by frame number while
    retaining the fixed input time base. The feeder writes one binary record
    (little-endian float64 elapsed seconds + tightly packed BGR24) per decoded
    frame. Timestamps are shifted so the first decoded frame is zero; later
    spacing is not resampled.
    """
    assert frame_bytes > 0
    decoder = subprocess.Popen(
        ffmpeg_cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        bufsize=frame_bytes,
    )
    assert decoder.stdout is not None and decoder.stderr is not None
    condition = threading.Condition()
    timestamps: dict[int, int] = {}
    reader_state: dict[str, object] = {"eof": False, "error": None, "time_base": None}
    diagnostic_tail = bytearray()

    def read_timestamps() -> None:
        try:
            for raw in iter(decoder.stderr.readline, b""):
                match = _SHOWINFO_FRAME.search(raw)
                if match is not None:
                    index = int(match.group(1))
                    ticks = int(match.group(2))
                    with condition:
                        if index in timestamps:
                            raise RuntimeError(f"duplicate showinfo frame index {index}")
                        timestamps[index] = ticks
                        condition.notify_all()
                else:
                    time_base = _SHOWINFO_TIME_BASE.search(raw)
                    if time_base is not None:
                        numerator, denominator = int(time_base.group(1)), int(time_base.group(2))
                        if numerator <= 0 or denominator <= 0:
                            raise RuntimeError(f"invalid showinfo time base {numerator}/{denominator}")
                        with condition:
                            if reader_state["time_base"] is None:
                                reader_state["time_base"] = (numerator, denominator)
                            elif reader_state["time_base"] != (numerator, denominator):
                                raise RuntimeError(
                                    f"showinfo time base changed from {reader_state['time_base']} "
                                    f"to {(numerator, denominator)}; source_pts requires a fixed time base"
                                )
                            condition.notify_all()
                    elif not raw.startswith(b"[Parsed_showinfo"):
                        # Preserve decoder errors/info without flooding the tail
                        # with one very long line per decoded frame.
                        diagnostic_tail.extend(raw)
                        if len(diagnostic_tail) > 16000:
                            del diagnostic_tail[:-16000]
        except BaseException as error:
            with condition:
                reader_state["error"] = str(error)
        finally:
            with condition:
                reader_state["eof"] = True
                condition.notify_all()
            decoder.stderr.close()

    reader = threading.Thread(target=read_timestamps, name="ffmpeg-showinfo-pts", daemon=True)
    reader.start()
    driver = None
    try:
        driver = subprocess.Popen(
            driver_cmd, stdin=subprocess.PIPE, stdout=destination, stderr=driver_errors,
            bufsize=frame_bytes,
        )
        assert driver.stdin is not None
        count = 0
        first_ticks: int | None = None
        previous_elapsed: float | None = None
        while True:
            frame, present = _read_exact(decoder.stdout, frame_bytes)
            if not present:
                break
            with condition:
                while count not in timestamps or reader_state["time_base"] is None:
                    if reader_state["error"] is not None:
                        raise RuntimeError(str(reader_state["error"]))
                    if reader_state["eof"]:
                        raise RuntimeError(
                            f"showinfo PTS/time_base missing for decoded frame {count}"
                        )
                    condition.wait(timeout=0.5)
                ticks = timestamps.pop(count)
                tb_numerator, tb_denominator = reader_state["time_base"]
            if first_ticks is None:
                first_ticks = ticks
            elapsed = (ticks - first_ticks) * tb_numerator / tb_denominator
            if not math.isfinite(elapsed) or elapsed < 0.0:
                raise RuntimeError(f"invalid normalized PTS at frame {count}: {elapsed}")
            if previous_elapsed is not None and not elapsed > previous_elapsed:
                raise RuntimeError(
                    f"decoded PTS is not strictly increasing at frame {count}: "
                    f"{elapsed:.17g} ticks={ticks} after elapsed {previous_elapsed:.17g}; "
                    "use the default uniform_synthetic clock for this input"
                )
            driver.stdin.write(struct.pack("<d", elapsed))
            driver.stdin.write(frame)
            previous_elapsed = elapsed
            count += 1
            if on_frame is not None:
                on_frame(count)
        driver.stdin.close()
        driver_rc = driver.wait()
        decoder_rc = decoder.wait()
        reader.join(timeout=5.0)
        ffmpeg_text = bytes(diagnostic_tail).decode("utf-8", errors="replace").strip()
        driver_text = read_diagnostic(driver_errors)
        if reader_state["error"] is not None:
            raise RuntimeError(str(reader_state["error"]))
        if decoder_rc != 0 or driver_rc != 0:
            if ffmpeg_text:
                print(f"ffmpeg exit={decoder_rc}: {ffmpeg_text}", file=sys.stderr)
            if driver_text:
                print(f"driver exit={driver_rc}: {driver_text}", file=sys.stderr)
            raise RuntimeError(f"pipeline failed (ffmpeg={decoder_rc}, driver={driver_rc})")
        if driver_text:
            print(driver_text)
    except BaseException:
        if driver is not None and driver.stdin is not None:
            try:
                driver.stdin.close()
            except OSError:
                pass
        for child in tuple(x for x in (driver, decoder) if x is not None):
            if child.poll() is None:
                child.kill()
            child.wait()
        reader.join(timeout=5.0)
        raise
    finally:
        decoder.stdout.close()
    return count


def _copy_counted(source, destination, on_frame=None) -> int:
    """Copy driver TSV bytes, counting data rows after the column header."""
    newlines = 0
    while True:
        chunk = source.read(1024 * 1024)
        if not chunk:
            return max(0, newlines - 1)
        destination.write(chunk)
        newlines += chunk.count(b"\n")
        count = max(0, newlines - 1)
        if on_frame is not None:
            on_frame(count)


def main(argv: list[str] | None = None) -> int:
    repo = Path(__file__).resolve().parents[2]
    executable_name = "vibra_offline_metrics.exe" if os.name == "nt" else "vibra_offline_metrics"
    release_exe = repo / "portable" / "build" / "Release" / executable_name
    bundled_exe = release_exe if release_exe.is_file() else repo / "portable" / "build" / executable_name
    bundled_ffmpeg = repo / "Vibraimage_SDK" / "run" / "ffmpeg.exe" if os.name == "nt" else None
    parser = argparse.ArgumentParser(
        description="Decode a video with FFmpeg and emit portable per-frame numeric metrics as TSV.",
    )
    parser.add_argument("--video", required=True, type=Path, help="offline input video file")
    parser.add_argument("--output", required=True, type=Path, help="TSV destination")
    parser.add_argument("--exe", help=f"offline C++ driver (default: {bundled_exe})")
    parser.add_argument("--ffmpeg", help="FFmpeg executable (default: bundled on Windows or PATH)")
    parser.add_argument("--width", type=positive_int, help="decode width; default: probe video")
    parser.add_argument("--height", type=positive_int, help="decode height; default: probe video")
    parser.add_argument("--fps", type=positive_float, help="nominal constant fps for synthetic timestamps; default: probe video")
    parser.add_argument("--max-frames", type=positive_int, help="decode only the first N frames")
    parser.add_argument(
        "--clock", choices=("uniform_synthetic", "source_pts"), default="uniform_synthetic",
        help="timestamps: preserve default synthetic clock, or forward decoded frame PTS through vibra_live_metrics",
    )
    parser.add_argument(
        "--live-exe",
        help="timed C++ bridge for --clock source_pts (default: vibra_live_metrics next to --exe)",
    )
    parser.add_argument(
        "--spectrum-output",
        type=Path,
        help="optional binary diagnostic: normalized FFT magnitudes and frequency histogram for analyzed spectrum-ready frames",
    )
    parser.add_argument(
        "--map-output",
        type=Path,
        help="optional bounded binary diagnostic: last accepted selected-path F1X mapped respond/alive arrays using a caller identity LUT",
    )
    parser.add_argument(
        "--progress-json",
        type=Path,
        help="optional advisory atomically replaced progress sidecar; never a result artifact",
    )
    parser.add_argument(
        "--histh-xml", type=Path,
        help="optional measured _histH.xml destination; requires --histh-metadata-json",
    )
    parser.add_argument(
        "--histh-metadata-json", type=Path,
        help="optional histH measurement provenance JSON; requires --histh-xml",
    )
    parser.add_argument(
        "--histh-max-fps", type=nonnegative_float, default=5.0,
        help="histH-only source-time sampling ceiling (default: 5; 0 observes every frame)",
    )
    args = parser.parse_args(argv)
    # Retain the default task marker for the existing progress/report schema;
    # no experimental analyzer option is accepted by this CLI.
    args.f1x_mode = "default"
    tuning_args: list[str] = []
    tuning_summary = ""

    temporary_name: str | None = None
    spectrum_output: Path | None = None
    spectrum_temporary: str | None = None
    map_output: Path | None = None
    map_temporary: str | None = None
    progress: ProgressWriter | None = None
    histh_xml: Path | None = None
    histh_xml_temporary: str | None = None
    histh_metadata: Path | None = None
    histh_metadata_temporary: str | None = None
    submitted = 0
    try:
        video = args.video.resolve()
        if not video.is_file():
            raise RuntimeError(f"video file not found: {video}")
        exe = resolve_program(args.exe, bundled_exe, "vibra_offline_metrics")
        ffmpeg = resolve_program(args.ffmpeg, bundled_ffmpeg, "ffmpeg")
        live_exe: Path | None = None
        if args.clock == "source_pts":
            live_name = "vibra_live_metrics.exe" if os.name == "nt" else "vibra_live_metrics"
            live_exe = resolve_program(args.live_exe, exe.with_name(live_name), live_name)

        width, height, fps = args.width, args.height, args.fps
        if width is None or height is None or fps is None:
            probed_width, probed_height, probed_fps = probe_video(ffmpeg, video)
            width = probed_width if width is None else width
            height = probed_height if height is None else height
            fps = probed_fps if fps is None else fps
        assert width is not None and height is not None and fps is not None

        output = args.output.resolve()
        output.parent.mkdir(parents=True, exist_ok=True)
        if args.progress_json is not None:
            progress_path = args.progress_json.resolve()
            if progress_path == video:
                raise RuntimeError("--progress-json must differ from --video")
            reserved = [output, Path(args.spectrum_output).resolve() if args.spectrum_output is not None else None,
                        Path(args.map_output).resolve() if args.map_output is not None else None,
                        Path(args.histh_xml).resolve() if args.histh_xml is not None else None,
                        Path(args.histh_metadata_json).resolve() if args.histh_metadata_json is not None else None]
            if progress_path in reserved:
                raise RuntimeError("--progress-json must differ from --output, --spectrum-output and --map-output")
            progress = ProgressWriter(progress_path, args.clock, args.f1x_mode)
        if args.spectrum_output is not None:
            spectrum_output = args.spectrum_output.resolve()
            if spectrum_output == output:
                raise RuntimeError("--spectrum-output must differ from --output")
            spectrum_output.parent.mkdir(parents=True, exist_ok=True)
            spectrum_fd, spectrum_temporary = tempfile.mkstemp(
                prefix=".vibra-spectrum-", suffix=".bin.tmp", dir=str(spectrum_output.parent)
            )
            os.close(spectrum_fd)
        if args.map_output is not None:
            map_output = args.map_output.resolve()
            if map_output in (output, spectrum_output):
                raise RuntimeError("--map-output must differ from --output and --spectrum-output")
            map_output.parent.mkdir(parents=True, exist_ok=True)
            map_fd, map_temporary = tempfile.mkstemp(
                prefix=".vibra-map-", suffix=".bin.tmp", dir=str(map_output.parent)
            )
            os.close(map_fd)
        if (args.histh_xml is None) != (args.histh_metadata_json is None):
            raise RuntimeError("--histh-xml and --histh-metadata-json must be supplied together")
        if args.histh_xml is not None:
            histh_xml = args.histh_xml.resolve()
            histh_metadata = args.histh_metadata_json.resolve()
            if len({histh_xml, histh_metadata}) != 2 or histh_xml.suffix.lower() != ".xml" or histh_metadata.suffix.lower() != ".json":
                raise RuntimeError("histH destinations must be distinct .xml and .json files")
            if histh_xml in (video, output, spectrum_output, map_output) or histh_metadata in (video, output, spectrum_output, map_output):
                raise RuntimeError("histH destinations must differ from input and other outputs")
            histh_xml.parent.mkdir(parents=True, exist_ok=True)
            histh_metadata.parent.mkdir(parents=True, exist_ok=True)
            fd, histh_xml_temporary = tempfile.mkstemp(prefix=".vibra-histh-", suffix=".xml.tmp", dir=str(histh_xml.parent))
            os.close(fd)
            fd, histh_metadata_temporary = tempfile.mkstemp(prefix=".vibra-histh-", suffix=".json.tmp", dir=str(histh_metadata.parent))
            os.close(fd)
        effective_exe = live_exe if live_exe is not None else exe
        print(
            f"video={video} exe={effective_exe} width={width} height={height} fps={format(fps, '.17g')} "
            f"clock={args.clock} f1x_mode={args.f1x_mode}{tuning_summary} "
            f"histh_max_fps={format(args.histh_max_fps, '.17g')} scope=f1x_frequency_period_only",
            flush=True,
        )
        fd, temporary_name = tempfile.mkstemp(
            prefix=".vibra-offline-", suffix=".tsv.tmp", dir=str(output.parent)
        )
        try:
            with os.fdopen(fd, "wb") as destination:
                driver_cmd = [
                    str(exe), "--width", str(width), "--height", str(height),
                    "--fps", format(fps, ".17g"),
                ] + tuning_args
                if spectrum_temporary is not None:
                    driver_cmd.extend(["--spectrum-output", spectrum_temporary])
                if map_temporary is not None:
                    driver_cmd.extend(["--map-output", map_temporary])
                if histh_xml_temporary is not None:
                    driver_cmd.extend(["--histh-xml", histh_xml_temporary,
                                       "--histh-metadata-json", histh_metadata_temporary,
                                       "--histh-max-fps", format(args.histh_max_fps, ".17g")])
                ffmpeg_cmd = [
                    str(ffmpeg), "-hide_banner", "-loglevel",
                    "info" if args.clock == "source_pts" else "error", "-nostdin",
                    "-i", str(video), "-map", "0:v:0", "-an", "-sn", "-dn",
                ]
                if args.max_frames is not None:
                    ffmpeg_cmd.extend(["-frames:v", str(args.max_frames)])
                ffmpeg_cmd.extend(["-f", "rawvideo", "-pix_fmt", "bgr24", "pipe:1"])
                with tempfile.TemporaryFile() as ffmpeg_errors, tempfile.TemporaryFile() as driver_errors:
                    if args.clock == "source_pts":
                        assert live_exe is not None
                        timed_cmd = [str(live_exe), "--width", str(width), "--height", str(height)] + tuning_args
                        if spectrum_temporary is not None:
                            timed_cmd.extend(["--spectrum-output", spectrum_temporary])
                        if map_temporary is not None:
                            timed_cmd.extend(["--map-output", map_temporary])
                        if histh_xml_temporary is not None:
                            timed_cmd.extend(["--histh-xml", histh_xml_temporary,
                                              "--histh-metadata-json", histh_metadata_temporary,
                                              "--histh-max-fps", format(args.histh_max_fps, ".17g")])
                        # showinfo must precede the rawvideo output options.
                        # Keep exactly one raw frame per decoded PTS; the muxer's
                        # default constant-rate duplication would break the
                        # one-to-one showinfo/frame correspondence.
                        ffmpeg_cmd[-5:-5] = ["-vf", "showinfo", "-vsync", "0"]
                        submitted = _run_source_pts(
                            timed_cmd, ffmpeg_cmd, frame_bytes=width * height * 3,
                            destination=destination, driver_errors=driver_errors,
                            on_frame=progress.update if progress is not None else None,
                        )
                    else:
                        decoder = subprocess.Popen(
                            ffmpeg_cmd, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=ffmpeg_errors,
                        )
                        assert decoder.stdout is not None
                        try:
                            driver = subprocess.Popen(
                                driver_cmd, stdin=decoder.stdout,
                                stdout=subprocess.PIPE, stderr=driver_errors,
                            )
                        except BaseException:
                            decoder.stdout.close()
                            decoder.kill()
                            decoder.wait()
                            raise
                        assert driver.stdout is not None
                        decoder.stdout.close()
                        try:
                            submitted = _copy_counted(
                                driver.stdout, destination,
                                on_frame=progress.update if progress is not None else None,
                            )
                            driver.stdout.close()
                            driver_rc = driver.wait()
                            decoder_rc = decoder.wait()
                        except BaseException:
                            # A local disk/write failure must not leave either child
                            # process waiting on a pipe that this process abandoned.
                            for child in (driver, decoder):
                                if child.poll() is None:
                                    child.kill()
                            driver.wait()
                            decoder.wait()
                            raise
                        ffmpeg_text = read_diagnostic(ffmpeg_errors)
                        driver_text = read_diagnostic(driver_errors)
                        if decoder_rc != 0 or driver_rc != 0:
                            if ffmpeg_text:
                                print(f"ffmpeg exit={decoder_rc}: {ffmpeg_text}", file=sys.stderr)
                            if driver_text:
                                print(f"driver exit={driver_rc}: {driver_text}", file=sys.stderr)
                            raise RuntimeError(
                                f"pipeline failed (ffmpeg={decoder_rc}, driver={driver_rc})"
                            )
                        if driver_text:
                            print(driver_text)
            os.replace(temporary_name, output)
            temporary_name = None
            if spectrum_output is not None:
                assert spectrum_temporary is not None
                os.replace(spectrum_temporary, spectrum_output)
                spectrum_temporary = None
                print(f"wrote spectrum {spectrum_output}")
            if map_output is not None:
                assert map_temporary is not None
                os.replace(map_temporary, map_output)
                map_temporary = None
                print(f"wrote map {map_output}")
            if histh_xml is not None:
                assert histh_metadata is not None
                assert histh_xml_temporary is not None and histh_metadata_temporary is not None
                os.replace(histh_xml_temporary, histh_xml)
                histh_xml_temporary = None
                os.replace(histh_metadata_temporary, histh_metadata)
                histh_metadata_temporary = None
                print(f"wrote histH {histh_xml} provenance {histh_metadata}")
            if progress is not None:
                progress.finish("completed", submitted)
            print(f"wrote {output}")
            return 0
        finally:
            for pending in (temporary_name, spectrum_temporary, map_temporary,
                            histh_xml_temporary, histh_metadata_temporary):
                if pending is not None:
                    try:
                        os.unlink(pending)
                    except FileNotFoundError:
                        pass
    except (OSError, RuntimeError) as error:
        if progress is not None:
            progress.finish("failed", progress.frames)
        print(f"error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
