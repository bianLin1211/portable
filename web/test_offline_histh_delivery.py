"""End-to-end acceptance for the measured, offline-upload _histH.xml slice.

Runs the real portable engine through the HTTP upload production route. No
vendor SDK or vendor report value is an input to this test. Numeric checks use
independently computed binary32 summaries. Tolerances are predeclared:
  * XML six-decimal summary vs the same binary32 summary: <= 5.00001e-7;
  * metadata binary32 measurement fps vs source-derived fps: <= 1e-5;
  * time fields: <= 1e-12 s (the sidecar stores binary64 source times).
"""
from __future__ import annotations

import hashlib
import json
import math
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
import unittest
import urllib.error
import urllib.request
import uuid
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(REPO / "portable/tools"))
from histh_weighted_statistics import histh_weighted_statistics  # noqa: E402
from report_artifacts import ArtifactError, generate_artifacts, read_metrics, summarize  # noqa: E402
from server import Jobs, WorkbenchServer  # noqa: E402

SIX = re.compile(r"^(?:0|[1-9][0-9]*)\.[0-9]{6}$")
TOLERANCE_PRINTED = 5.00001e-7


def request(base: str, path: str, method: str = "GET", data: bytes | None = None,
            headers: dict[str, str] | None = None):
    req = urllib.request.Request(base + path, data=data, method=method, headers=headers or {})
    try:
        with urllib.request.urlopen(req, timeout=60) as response:
            return response.status, response.headers, response.read()
    except urllib.error.HTTPError as exc:
        return exc.code, exc.headers, exc.read()


def upload(base: str, path: Path):
    boundary = b"measured-histh-delivery-boundary"
    payload = (b"--" + boundary + b'\r\nContent-Disposition: form-data; name="video"; filename="'
               + path.name.encode("ascii") + b'"\r\nContent-Type: video/x-msvideo\r\n\r\n'
               + path.read_bytes() + b"\r\n--" + boundary + b"--\r\n")
    status, _, reply = request(base, "/api/upload", "POST", payload,
                               {"Content-Type": "multipart/form-data; boundary=" + boundary.decode()})
    return status, json.loads(reply)


def wait_job(base: str, job_id: str, timeout: float = 90.0) -> dict:
    deadline = time.monotonic() + timeout
    state = {}
    while time.monotonic() < deadline:
        status, _, reply = request(base, f"/api/jobs/{job_id}")
        if status != 200:
            raise AssertionError(f"job polling returned {status}: {reply!r}")
        state = json.loads(reply)
        if state.get("status") in ("done", "error"):
            return state
        time.sleep(0.1)
    raise AssertionError(f"job {job_id} did not finish: {state.get('status')} {state.get('phase')}")


def pe_imports(path: Path) -> list[str]:
    """Read the PE import directory with the Python standard library only."""
    data = path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not PE")
    sections = struct.unpack_from("<H", data, pe + 6)[0]
    optional_size = struct.unpack_from("<H", data, pe + 20)[0]
    optional = pe + 24
    magic = struct.unpack_from("<H", data, optional)[0]
    directories = optional + (96 if magic == 0x10B else 112)
    import_rva, import_size = struct.unpack_from("<II", data, directories + 8)
    if not import_rva or not import_size:
        return []
    table = []
    for index in range(sections):
        header = optional + optional_size + index * 40
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<IIII", data, header + 8)
        table.append((virtual_address, max(virtual_size, raw_size), raw_pointer))

    def offset(rva: int) -> int:
        for virtual_address, span, raw_pointer in table:
            if virtual_address <= rva < virtual_address + span:
                return raw_pointer + rva - virtual_address
        raise ValueError(f"RVA {rva:#x} outside sections")

    result = []
    descriptor = offset(import_rva)
    while True:
        original, timestamp, forwarder, name_rva, first = struct.unpack_from("<IIIII", data, descriptor)
        if not any((original, timestamp, forwarder, name_rva, first)):
            break
        start = offset(name_rva)
        end = data.index(b"\0", start)
        result.append(data[start:end].decode("ascii"))
        descriptor += 20
    return result


class OfflineHisthDeliveryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exe = REPO / "portable/build/Release/vibra_live_metrics.exe"
        cls.offline_exe = REPO / "portable/build/Release/vibra_offline_metrics.exe"
        cls.ffmpeg = REPO / "Vibraimage_SDK/run/ffmpeg.exe"
        cls.real_video = REPO / "portable/benchmarks/media_v1/sxt_320x240_mpeg4_10fps.avi"
        cls.offline_tool = REPO / "portable/tools/vibra_video_metrics.py"
        for item in (cls.exe, cls.offline_exe, cls.ffmpeg, cls.real_video, cls.offline_tool):
            if not item.is_file():
                raise AssertionError(f"required local build/input missing: {item}")
        # tempfile.mkdtemp applies a private-mode DACL that this Windows test
        # token cannot traverse. A regular mkdir inherits the build directory ACL.
        cls.temp = REPO / "portable/build" / ("histh-delivery-work-" + uuid.uuid4().hex[:12])
        cls.temp.mkdir()
        cls.jobs = Jobs(cls.temp / "jobs", cls.exe, cls.offline_tool)
        cls.server = WorkbenchServer(("127.0.0.1", 0), cls.jobs)
        cls.base = f"http://127.0.0.1:{cls.server.server_port}"
        cls.thread = threading.Thread(target=cls.server.serve_forever,
                                      kwargs={"poll_interval": 0.05}, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()
        cls.jobs.shutdown()
        cls.thread.join(timeout=5)
        shutil.rmtree(cls.temp, ignore_errors=True)

    def test_native_executables_have_no_vendor_sdk_dependency(self):
        forbidden = ("vibra", "vistat", "vifr", "vipro", "visys", "visdk", "vidll")
        for executable in (self.exe, self.offline_exe):
            with self.subTest(executable=executable.name):
                imports = pe_imports(executable)
                self.assertTrue(imports)
                self.assertFalse([name for name in imports if any(token in name.lower() for token in forbidden)], imports)
                self.assertTrue(all(name.lower().startswith(("kernel32.", "msvcp", "vcruntime", "api-ms-win-crt-"))
                                    for name in imports), imports)

    def test_real_upload_measures_publishes_recomputes_and_serves_histh(self):
        status, accepted = upload(self.base, self.real_video)
        self.assertEqual(status, 202, accepted)
        job_id = accepted["id"]
        state = wait_job(self.base, job_id)
        self.assertEqual(state["status"], "done", state.get("error"))
        self.assertEqual(state["mode"], "upload")
        names = [artifact["name"] for artifact in state["artifacts"]]
        self.assertEqual(names, ["metrics.tsv", "measured_factor_candidates.json",
                                 "_histH.xml", "histh_measurement.json"])

        # HTTP retrieves the exact bytes this job published, with the advertised hash.
        served = {}
        for artifact in state["artifacts"]:
            name = artifact["name"]
            code, headers, body = request(self.base, f"/api/jobs/{job_id}/artifacts/{name}")
            self.assertEqual(code, 200, name)
            self.assertEqual(headers["Content-Type"],
                             {"_histH.xml": "application/xml", "histh_measurement.json": "application/json; charset=utf-8"}.get(name, headers["Content-Type"]))
            local = (self.temp / "jobs" / job_id / name).read_bytes()
            self.assertEqual(body, local, name)
            self.assertEqual(len(body), artifact["bytes"], name)
            self.assertEqual(hashlib.sha256(body).hexdigest(), artifact["sha256"], name)
            served[name] = body
        self.assertEqual(hashlib.sha256(served["_histH.xml"]).hexdigest().lower(), state["artifacts"][2]["sha256"])

        # The existing page renders a download link for every artifact except the preview.
        code, _, page_js = request(self.base, "/app.js")
        self.assertEqual(code, 200)
        self.assertIn("/api/jobs/${job.id}/artifacts/${a.name}", page_js.decode("utf-8"))
        self.assertIn('if(a.name==="preview.png")continue', page_js.decode("utf-8"))

        rows = read_metrics(self.temp / "jobs" / job_id / "metrics.tsv")
        prov = json.loads(served["histh_measurement.json"])
        root = ET.fromstring(served["_histH.xml"])
        self.assertEqual(root.tag, "hist")
        self.assertEqual([child.tag for child in root],
                         ["VER", "mFPS", "sDATE", "eDATE", "BLOCK", "BLOCK", "ALIGNED", "UNALIGNED"])
        self.assertEqual(root.findtext("VER"), "7.0")
        self.assertFalse(prov["native_report_equivalent"])
        self.assertEqual(prov["schema"], "vibra-portable-histh-measurement/v1")
        self.assertEqual(prov["artifact"], "_histH.xml")
        self.assertIn("histh_measurement", state)
        self.assertEqual(state["histh_measurement"]["frames_measured"], 16)
        self.assertEqual(state["histh_measurement"]["source_frames_seen"], len(rows))
        self.assertEqual(state["histh_measurement"]["histh_max_fps"], 5.0)
        self.assertEqual(state["histh_measurement"]["sampling_policy"], "source_time_min_interval")
        self.assertEqual(state["histh_max_fps"], 5.0)

        # Source metadata agrees with the independently served per-frame metrics.
        measurement = prov["measurement"]
        source = prov["source"]
        clock = prov["wallclock"]
        geometry = prov["geometry"]
        self.assertEqual((geometry["width"], geometry["height"]), (state["width"], state["height"]))
        self.assertEqual((state["width"], state["height"]), (320, 240))
        self.assertEqual(state["frames_analyzed"], len(rows))
        self.assertEqual(len(rows), 32)
        self.assertEqual(measurement["accepted_frames"], 16)
        self.assertEqual(len(rows), 32)
        times = [float(row["time_s"]) for row in rows]
        lanes = [int(row["evaluated_lanes"]) for row in rows]
        sampling = prov["sampling"]
        self.assertEqual(sampling["policy"], "source_time_min_interval")
        self.assertEqual(sampling["configured_max_fps"], 5.0)
        self.assertEqual(sampling["minimum_interval_seconds"], 0.2)
        self.assertEqual(sampling["source_frames_seen"], len(rows))
        self.assertEqual(sampling["histogram_frames_selected"], 16)
        self.assertEqual(sampling["skipped_by_rate_limit"], 16)
        self.assertEqual(sampling["selection_clock"], "source timestamp supplied to DefaultStreamAnalyzer.push")
        self.assertFalse(sampling["source_frame_ordinals_retained"])
        self.assertTrue(sampling["non_histh_metrics_remain_per_source_frame"])

        # Reconstruct which source timestamps the declared minimum-interval
        # rule retains. Other metrics must remain present for every frame.
        selected = []
        for index, timestamp in enumerate(times):
            if not selected or timestamp - selected[-1][1] + max(1e-12, 0.2e-9) >= 0.2:
                selected.append((index, timestamp))
        self.assertEqual(len(selected), 16)
        self.assertEqual(source["first_time_seconds"], selected[0][1])
        self.assertEqual(source["last_time_seconds"], selected[-1][1])
        self.assertLessEqual(abs(source["duration_seconds"] - (selected[-1][1] - selected[0][1])), 1e-12)
        selected_lanes = [lanes[index] for index, _ in selected]
        self.assertEqual(measurement["total_evaluated_lanes"], sum(selected_lanes))
        self.assertEqual(selected_lanes, [measurement["evaluated_lanes_per_frame"]] * len(selected))
        expected_fps = (len(selected) - 1) / (selected[-1][1] - selected[0][1])
        self.assertLessEqual(abs(measurement["measurement_fps"] - expected_fps), 1e-5)
        self.assertEqual(measurement["c_fps"], measurement["measurement_fps"])
        self.assertLessEqual(abs(measurement["measurement_fps"] - 5.0), 1e-5)
        self.assertLess(measurement["measurement_fps"], state["fps"])
        self.assertEqual(root.findtext("mFPS"), f"{measurement['measurement_fps']:.6f}")
        self.assertEqual(root.findtext("sDATE"), clock["start_date"])
        self.assertEqual(root.findtext("eDATE"), clock["end_date"])
        self.assertRegex(root.findtext("sDATE"), r"^\d{14}$")
        self.assertRegex(root.findtext("eDATE"), r"^\d{14}$")
        self.assertRegex(clock["start_utc"], r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$")
        self.assertRegex(clock["end_utc"], r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$")
        self.assertEqual("selected_histogram_frames_single_pass", measurement["window"])
        self.assertFalse(measurement["sliding_window"])
        self.assertEqual(measurement["selected_frame_ordinal_last"] - measurement["selected_frame_ordinal_first"] + 1,
                         measurement["accepted_frames"])

        # Each named section carries its own complete 2 x 256 bins, in six decimals.
        parsed = {}
        for section in ("ALIGNED", "UNALIGNED"):
            node = root.find(section)
            self.assertIsNotNone(node)
            values = node.findall("V")
            self.assertEqual(len(values), 512, section)
            counts = {0: [None] * 256, 1: [None] * 256}
            self.assertEqual([(int(v.get("h")), int(v.get("n"))) for v in values],
                             [(h, n) for n in range(256) for h in (0, 1)], section)
            for v in values:
                text = v.text
                self.assertRegex(text, SIX, f"{section} h={v.get('h')} n={v.get('n')}")
                value = float(text)
                self.assertTrue(math.isfinite(value) and value >= 0.0 and value.is_integer())
                counts[int(v.get("h"))][int(v.get("n"))] = value
            parsed[section] = counts

        blocks = root.findall("BLOCK")
        self.assertEqual([(b.get("id"), b.get("name")) for b in blocks],
                         [("1", "VI_VAR_HIST_N_B0"), ("2", "VI_VAR_HIST_F_B0")])
        for h, (key, block) in enumerate(zip(("n_b0", "f_b0"), blocks)):
            for section in ("ALIGNED", "UNALIGNED"):
                label = section.lower()
                series = prov["series_float32"][label][key]
                counts = parsed[section][h]
                # Independently recompute all derived statistics from XML values only.
                reference = histh_weighted_statistics(counts, float(prov["series_float32"][label][key]["cFPS"]))
                self.assertEqual(sum(counts), series["raw_sample_count"], f"{section} {key} sample count")
                self.assertEqual(sum(1 for c in counts if c > 0), series["nonzero_bins"])
                self.assertEqual(reference["vMax"], series["vMax"])
                self.assertEqual(reference["vMin"], series["vMin"])
                self.assertEqual(reference["xMax"], series["xMax"])
                self.assertEqual(series["xMaxA"], series["xMax"])
                for field in ("M", "S", "D"):
                    self.assertLessEqual(abs(reference[field] - series[field]), TOLERANCE_PRINTED, f"{section} {key} {field}")
            # BLOCK statistics/header summarize the ALIGNED category, as disclosed by provenance.
            aligned = prov["series_float32"]["aligned"][key]
            self.assertEqual(float(block.findtext("cFPS")), float(aligned["cFPS"]))
            self.assertEqual(float(block.findtext("vMax")), float(aligned["vMax"]))
            self.assertEqual(float(block.findtext("vMin")), float(aligned["vMin"]))
            self.assertEqual(int(block.findtext("xMax")), aligned["xMax"])
            self.assertEqual(int(block.findtext("xMaxA")), aligned["xMaxA"])
            for field in ("M", "S", "D"):
                self.assertRegex(block.findtext(field), SIX)
                self.assertLessEqual(abs(float(block.findtext(field)) - aligned[field]), TOLERANCE_PRINTED)

        # Series are separate arrays, and strata are not forced equal.
        self.assertNotEqual(parsed["ALIGNED"][0], parsed["ALIGNED"][1])
        self.assertNotEqual(parsed["UNALIGNED"][0], parsed["UNALIGNED"][1])
        self.assertNotEqual(parsed["ALIGNED"], parsed["UNALIGNED"])
        n_a = sum(parsed["ALIGNED"][0])
        n_u = sum(parsed["UNALIGNED"][0])
        self.assertEqual(n_a + n_u, measurement["total_evaluated_lanes"])
        self.assertEqual(n_a, prov["series_float32"]["aligned"]["n_b0"]["raw_sample_count"])
        self.assertEqual(n_u, prov["series_float32"]["unaligned"]["n_b0"]["raw_sample_count"])
        for label in ("aligned", "unaligned"):
            self.assertLess(prov["series_float32"][label]["f_b0"]["raw_sample_count"],
                            prov["series_float32"][label]["n_b0"]["raw_sample_count"])
        self.assertTrue(prov["estimator"]["series_are_distinct"])

    def test_upload_upstream_unavailable_fails_and_publishes_nothing(self):
        clip = self.temp / "one-frame.avi"
        made = subprocess.run([str(self.ffmpeg), "-hide_banner", "-loglevel", "error", "-f", "lavfi",
                               "-i", "testsrc=size=160x120:rate=10", "-frames:v", "1", "-c:v", "mpeg4",
                               "-q:v", "5", "-y", str(clip)], capture_output=True, timeout=30)
        self.assertEqual(made.returncode, 0, made.stderr[-500:])
        status, accepted = upload(self.base, clip)
        self.assertEqual(status, 202, accepted)
        job_id = accepted["id"]
        state = wait_job(self.base, job_id, timeout=45)
        self.assertEqual(state["status"], "error")
        self.assertIn("histH publication failed", state.get("error", ""))
        self.assertEqual(state.get("artifacts", []), [])
        directory = self.temp / "jobs" / job_id
        for name in ("_histH.xml", "histh_measurement.json", "metrics.tsv", "measured_factor_candidates.json", "manifest.json"):
            self.assertFalse((directory / name).exists(), name)
        for name in ("_histH.xml", "histh_measurement.json"):
            code, _, _ = request(self.base, f"/api/jobs/{job_id}/artifacts/{name}")
            self.assertEqual(code, 404, name)
        self.assertFalse(list(directory.glob(".vibra-histh-*.tmp")))

        # Also exercise the production C++ entry with zero-frame stdin.
        out_xml, out_json = self.temp / "zero.xml", self.temp / "zero.json"
        empty = subprocess.run([str(self.offline_exe), "--width", "160", "--height", "120", "--fps", "10",
                                "--histh-xml", str(out_xml), "--histh-metadata-json", str(out_json)],
                               input=b"", capture_output=True, timeout=20)
        self.assertEqual(empty.returncode, 4, empty.stderr)
        self.assertIn(b"histH publication failed", empty.stderr)
        self.assertFalse(out_xml.exists() or out_json.exists())

        # A half-published pair is rejected by the artifact gate rather than listed.
        partial = self.temp / "partial-job"
        partial.mkdir()
        shutil.copy2(self.temp / "jobs" / job_id / "input.avi", partial / "input.avi")
        rows = read_metrics(self._tiny_metrics(partial))
        fake_state = {"f1x_mode": "default", "summary": summarize(rows), "status": "done"}
        (partial / "_histH.xml").write_text("<hist/>", encoding="utf-8")
        with self.assertRaises(ArtifactError):
            generate_artifacts(partial, fake_state)
        self.assertFalse((partial / "manifest.json").exists())
        self.assertNotIn("_histH.xml", [a["name"] for a in fake_state.get("artifacts", [])])

    def test_histh_rate_ceiling_is_configurable_through_upload_route(self):
        # 0 disables the ceiling; a ceiling above the 10 fps source retains
        # every frame as well, but discloses the actual positive setting.
        for rate, policy, interval in ((0.0, "every_frame", 0.0),
                                       (20.0, "source_time_min_interval", 0.05)):
            with self.subTest(histh_max_fps=rate):
                temp = REPO / "portable/build" / ("histh-rate-work-" + uuid.uuid4().hex[:12])
                temp.mkdir()
                jobs = server = None
                thread = None
                try:
                    jobs = Jobs(temp / "jobs", self.exe, self.offline_tool, histh_max_fps=rate)
                    server = WorkbenchServer(("127.0.0.1", 0), jobs)
                    base = f"http://127.0.0.1:{server.server_port}"
                    thread = threading.Thread(target=server.serve_forever,
                                              kwargs={"poll_interval": 0.05}, daemon=True)
                    thread.start()
                    status, accepted = upload(base, self.real_video)
                    self.assertEqual(status, 202, accepted)
                    job_id = accepted["id"]
                    state = wait_job(base, job_id)
                    self.assertEqual(state["status"], "done", state.get("error"))
                    self.assertEqual(state["histh_max_fps"], rate)
                    names = [artifact["name"] for artifact in state["artifacts"]]
                    self.assertEqual(names, ["metrics.tsv", "measured_factor_candidates.json",
                                             "_histH.xml", "histh_measurement.json"])
                    code, _, xml_bytes = request(base, f"/api/jobs/{job_id}/artifacts/_histH.xml")
                    self.assertEqual(code, 200)
                    self.assertEqual(xml_bytes, (temp / "jobs" / job_id / "_histH.xml").read_bytes())
                    prov = json.loads((temp / "jobs" / job_id / "histh_measurement.json").read_bytes())
                    sampling = prov["sampling"]
                    measurement = prov["measurement"]
                    rows = read_metrics(temp / "jobs" / job_id / "metrics.tsv")
                    self.assertEqual(len(rows), 32)
                    self.assertEqual(state["frames_analyzed"], 32)
                    self.assertEqual(measurement["accepted_frames"], 32)
                    self.assertEqual(sampling["configured_max_fps"], rate)
                    self.assertEqual(sampling["minimum_interval_seconds"], interval)
                    self.assertEqual(sampling["policy"], policy)
                    self.assertEqual(sampling["source_frames_seen"], 32)
                    self.assertEqual(sampling["histogram_frames_selected"], 32)
                    self.assertEqual(sampling["skipped_by_rate_limit"], 0)
                    self.assertEqual(state["histh_measurement"]["sampling_policy"], policy)
                    self.assertEqual(state["histh_measurement"]["histh_max_fps"], rate)
                    times = [float(row["time_s"]) for row in rows]
                    lanes = [int(row["evaluated_lanes"]) for row in rows]
                    self.assertEqual(measurement["total_evaluated_lanes"], sum(lanes))
                    expected_fps = (len(rows) - 1) / (times[-1] - times[0])
                    self.assertLessEqual(abs(measurement["measurement_fps"] - expected_fps), 1e-5)
                    self.assertLessEqual(abs(measurement["measurement_fps"] - state["fps"]), 1e-5)
                    root = ET.fromstring(xml_bytes)
                    self.assertEqual(root.findtext("mFPS"), f"{measurement['measurement_fps']:.6f}")
                    aligned_n = sum(float(v.text) for v in root.find("ALIGNED").findall("V") if v.get("h") == "0")
                    unaligned_n = sum(float(v.text) for v in root.find("UNALIGNED").findall("V") if v.get("h") == "0")
                    self.assertEqual(aligned_n + unaligned_n, sum(lanes))
                finally:
                    if server is not None:
                        server.shutdown()
                        server.server_close()
                    if jobs is not None:
                        jobs.shutdown()
                    if thread is not None:
                        thread.join(timeout=5)
                    shutil.rmtree(temp, ignore_errors=True)

    def test_histh_rate_ceiling_rejects_invalid_configuration(self):
        for value in (-1.0, float("nan"), float("inf"), -float("inf"), True, "5", None):
            with self.subTest(value=value):
                with self.assertRaises(ArtifactError):
                    Jobs(self.temp / "invalid-jobs", self.exe, self.offline_tool, histh_max_fps=value)
        self.assertEqual(self.jobs.histh_max_fps, 5.0)
        self.assertFalse((self.temp / "invalid-jobs").exists())

    @staticmethod
    def _tiny_metrics(directory: Path) -> Path:
        """Create one ordinary metrics row for the isolated publication-gate check."""
        from report_artifacts import COLUMNS
        row = {name: ("0" if name == "frame" else "nan") for name in COLUMNS}
        path = directory / "metrics.tsv"
        path.write_text("\t".join(COLUMNS) + "\n" + "\t".join(row[name] for name in COLUMNS) + "\n", encoding="utf-8")
        return path


if __name__ == "__main__":
    unittest.main()
