"""Validated adapter telemetry for offline workbench jobs."""
from __future__ import annotations

import json
from pathlib import Path
import shutil
import sys
import unittest


WEB = Path(__file__).resolve().parent
if str(WEB) not in sys.path:
    sys.path.insert(0, str(WEB))
from server import Jobs  # noqa: E402
from test_support import make_test_workspace  # noqa: E402


class UploadProgressTests(unittest.TestCase):
    def setUp(self) -> None:
        root = make_test_workspace(prefix=".round77-progress-test-", parent=WEB.parent / "build")
        self.addCleanup(shutil.rmtree, root, ignore_errors=True)
        self.jobs = Jobs(root / "jobs", root / "dummy-live.exe", root / "dummy-offline.py")
        self.addCleanup(self.jobs.shutdown)
        self.state = self.jobs.new_state("upload", "clip.avi")
        self.job_id = str(self.state["id"])
        self.directory = self.jobs.directory(self.job_id)
        self.jobs.update(self.job_id, status="processing")
        self.progress = self.directory / "upload_progress.json"

    def publish(self, **changes: object) -> None:
        payload: dict[str, object] = {
            "schema": "vibra.offline-progress/v1", "phase": "analyzing",
            "frames_submitted": 7, "clock": "source_pts", "f1x_mode": "default",
        }
        payload.update(changes)
        self.progress.write_text(json.dumps(payload), encoding="utf-8")

    def test_processing_job_publishes_validated_adapter_count(self) -> None:
        self.assertIsNone(self.progress.exists() or None)
        self.assertEqual(self.jobs.get(self.job_id)["frames_submitted"], 0)
        for phase, frames in (("starting", 0), ("analyzing", 7), ("analyzing", 19), ("completed", 29)):
            self.publish(phase=phase, frames_submitted=frames)
            observed = self.jobs.get(self.job_id)
            self.assertEqual(observed["frames_submitted"], frames)
            self.assertEqual(observed["status"], "processing")
            self.assertEqual(observed["frames_analyzed"], 0)
        # Reading telemetry is an overlay and must not prematurely finish or
        # persist a job; completion still comes from the kernel artifacts.
        self.assertFalse((self.directory / "job.json").exists())
        self.assertEqual(self.jobs.states[self.job_id]["frames_submitted"], 0)

    def test_malformed_or_mismatched_telemetry_is_ignored(self) -> None:
        for changes in (
            {"schema": "other/v1"}, {"phase": "failed"}, {"clock": "browser_arrival"},
            {"f1x_mode": "threshold-scale"}, {"frames_submitted": True},
            {"frames_submitted": -1}, {"frames_submitted": "7"},
            {"frames_submitted": 1_000_000_001}, {"frames_submitted": 7.5},
        ):
            with self.subTest(changes=changes):
                payload: dict[str, object] = {"frames_submitted": 11}
                payload.update(changes)
                self.publish(**payload)
                self.assertEqual(self.jobs.get(self.job_id)["frames_submitted"], 0)
        self.progress.write_text("{not json", encoding="utf-8")
        self.assertEqual(self.jobs.get(self.job_id)["frames_submitted"], 0)
        self.progress.unlink()
        self.assertEqual(self.jobs.get(self.job_id)["frames_submitted"], 0)

    def test_non_upload_or_finished_job_is_not_overlaid(self) -> None:
        self.publish(frames_submitted=23)
        self.jobs.update(self.job_id, status="done", frames_analyzed=31)
        finished = self.jobs.get(self.job_id)
        self.assertEqual(finished["frames_submitted"], 0)
        self.assertEqual(finished["frames_analyzed"], 31)
        live = self.jobs.new_state("live", "camera")
        live_id = str(live["id"])
        self.jobs.update(live_id, status="processing")
        (self.jobs.directory(live_id) / "upload_progress.json").write_bytes(self.progress.read_bytes())
        self.assertEqual(self.jobs.get(live_id)["frames_submitted"], 0)

    def test_frontend_names_submitted_not_analyzed_during_processing(self) -> None:
        app = (WEB / "app.js").read_text(encoding="utf-8")
        self.assertIn('job.status==="processing"?`已送入 ${job.frames_submitted||0} 帧解码数据', app)
        self.assertIn("驱动可能仍在计算，完成后显示实际分析帧数", app)


if __name__ == "__main__":
    unittest.main(verbosity=2)
