#!/usr/bin/env python3
"""Integration checks for forwarding real decoded video PTS to the portable kernel."""

from __future__ import annotations

import csv
import json
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[2]
TOOL = REPO / "portable/tools/vibra_video_metrics.py"
EXE_SUFFIX = ".exe" if sys.platform == "win32" else ""
FFMPEG = (REPO / "Vibraimage_SDK/run" / ("ffmpeg.exe" if sys.platform == "win32" else "ffmpeg")
          if sys.platform == "win32" else Path(shutil.which("ffmpeg") or "ffmpeg"))


class SourcePtsClockTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        if not FFMPEG.is_file():
            raise unittest.SkipTest(f"FFmpeg fixture encoder unavailable: {FFMPEG}")
        for name in ("Release/vibra_offline_metrics", "Release/vibra_live_metrics",
                     "vibra_offline_metrics", "vibra_live_metrics"):
            if (REPO / "portable/build" / (name + EXE_SUFFIX)).is_file():
                return
        raise unittest.SkipTest("portable metric executables have not been built")

    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix=".round68-source-pts-test-", dir=REPO / "portable/build")
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        self.video = self.directory / "gap.avi"
        # Output PTS in the AVI time base: 0, 1.5, 2.5, 3.5, 4.5 s.
        subprocess.run([
            str(FFMPEG), "-hide_banner", "-loglevel", "error", "-nostdin",
            "-f", "lavfi", "-i", "testsrc2=size=32x24:rate=10:duration=0.5",
            "-vf", "setpts='(N+if(gte(N,1),0.5,0.0))/TB'", "-vsync", "0",
            "-c:v", "mjpeg", "-q:v", "2", "-y", str(self.video),
        ], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=30)

    def invoke(self, *extra: str) -> subprocess.CompletedProcess[bytes]:
        return subprocess.run([
            sys.executable, "-B", "-X", "utf8", str(TOOL), "--video", str(self.video),
            "--ffmpeg", str(FFMPEG), *extra,
        ], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30, check=False)

    def test_real_gaps_are_not_resampled(self) -> None:
        output = self.directory / "metrics.tsv"
        spectrum = self.directory / "spectrum.bin"
        result = self.invoke("--output", str(output), "--spectrum-output", str(spectrum),
                             "--clock", "source_pts")
        self.assertEqual(result.returncode, 0, result.stderr.decode("utf-8", "replace"))
        log = (result.stdout + result.stderr).decode("ascii")
        self.assertIn("clock=source_pts", log)
        self.assertIn("clock=caller_elapsed_seconds", log)
        with output.open(newline="", encoding="ascii") as stream:
            rows = list(csv.DictReader(stream, delimiter="\t"))
        self.assertEqual([int(row["frame"]) for row in rows], list(range(5)))
        self.assertEqual([float(row["time_s"]) for row in rows], [0.0, 1.5, 2.5, 3.5, 4.5])
        self.assertEqual([int(row["spectrum_ready"]) for row in rows], [0, 1, 1, 1, 1])
        self.assertTrue(all(math.isfinite(float(row["f1x_ratio"])) for row in rows))
        self.assertGreater(spectrum.stat().st_size, 24)
        self.assertEqual((spectrum.stat().st_size - 24) % 2312, 0)
        self.assertEqual((spectrum.stat().st_size - 24) // 2312, 4)

    def test_default_synthetic_clock_remains_available(self) -> None:
        output = self.directory / "uniform.tsv"
        result = self.invoke("--output", str(output), "--max-frames", "5")
        self.assertEqual(result.returncode, 0, result.stderr.decode("utf-8", "replace"))
        self.assertIn("clock=uniform_synthetic", result.stdout.decode("ascii"))
        with output.open(newline="", encoding="ascii") as stream:
            rows = list(csv.DictReader(stream, delimiter="\t"))
        self.assertEqual([float(row["time_s"]) for row in rows], [0.1, 0.2, 0.3, 0.4, 0.5])

    def test_map_sidecar_on_both_clocks_and_same_path_rejection(self) -> None:
        for clock in ("uniform_synthetic", "source_pts"):
            with self.subTest(clock=clock):
                output = self.directory / (clock + ".tsv")
                mapped = self.directory / (clock + ".bin")
                result = self.invoke("--output", str(output), "--clock", clock,
                                     "--max-frames", "5", "--map-output", str(mapped))
                self.assertEqual(result.returncode, 0, result.stderr.decode("utf-8", "replace"))
                self.assertIn("wrote map", result.stdout.decode("ascii", "replace"))
                data = mapped.read_bytes()
                self.assertEqual(len(data), 1060 + 2 * 32 * 24 * 4)
                self.assertEqual(struct.unpack_from("<8sIIIIQI", data),
                                 (b"VIBMAPP1", 1, 32, 24, 768, 4, 1))
                self.assertEqual(struct.unpack_from("<256I", data, 36), tuple(range(256)))
                self.assertEqual(list(self.directory.glob(".vibra-map-*")), [])
        output = self.directory / "collision.tsv"
        result = self.invoke("--output", str(output), "--map-output", str(output))
        self.assertEqual(result.returncode, 1)
        self.assertIn("must differ", result.stderr.decode("utf-8", "replace"))
        self.assertFalse(output.exists())

    def test_missing_timed_bridge_does_not_publish_output(self) -> None:
        output = self.directory / "missing.tsv"
        result = self.invoke("--output", str(output), "--clock", "source_pts",
                             "--live-exe", str(self.directory / "absent.exe"))
        self.assertEqual(result.returncode, 1)
        self.assertIn("executable not found", result.stderr.decode("utf-8", "replace"))
        self.assertFalse(output.exists())

    def test_progress_sidecar_is_advisory_on_both_clocks(self) -> None:
        for clock in ("source_pts", "uniform_synthetic"):
            with self.subTest(clock=clock):
                output = self.directory / (clock + ".tsv")
                progress = self.directory / (clock + ".progress.json")
                result = self.invoke("--output", str(output), "--clock", clock,
                                     "--max-frames", "5", "--progress-json", str(progress))
                self.assertEqual(result.returncode, 0, result.stderr.decode("utf-8", "replace"))
                self.assertEqual(json.loads(progress.read_text(encoding="utf-8")), {
                    "schema": "vibra.offline-progress/v1", "phase": "completed",
                    "frames_submitted": 5, "clock": clock, "f1x_mode": "default",
                })
                with output.open(newline="", encoding="ascii") as stream:
                    rows = list(csv.DictReader(stream, delimiter="\t"))
                self.assertEqual(len(rows), 5)
                self.assertTrue(all(math.isfinite(float(row["f1x_ratio"])) for row in rows))
                self.assertEqual(list(self.directory.glob("*.tmp")), [])
        collision = self.directory / "progress-collision.tsv"
        result = self.invoke("--output", str(collision), "--progress-json", str(collision))
        self.assertEqual(result.returncode, 1)
        self.assertIn("must differ", result.stderr.decode("utf-8", "replace"))
        self.assertFalse(collision.exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
