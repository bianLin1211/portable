"""Measured portable artifacts, with no legacy report projections or diagnostics.

Public files include the exact 24-column metrics.tsv, measured portable
_histH.xml (offline upload route), its provenance JSON, and, for an accepted
live camera frame, a raw RGB preview. Vendor M.xml is not produced.
"""
from __future__ import annotations

import csv
import hashlib
import json
import math
import struct
import zlib
from pathlib import Path

from measured_factors import SCHEMA as FACTOR_SCHEMA
from measured_factors import FactorInputError, measured_factor_candidates

SCHEMA_MANIFEST = "vibra-portable-web-manifest/v1"
COLUMNS = (
    "frame", "time_s", "sum_current", "sum_respond", "sum_alive",
    "sum_central", "sum_peripheral", "central_vectors", "peripheral_vectors",
    "respond_lanes", "evaluated_lanes", "f1x_ratio", "f1x_delta",
    "mean_current", "mean_respond", "f1x_history_releases", "spectrum_ready",
    "f5x", "high_to_low_ratio", "period_published", "f6", "f7", "f8", "f9",
)
METRIC_COLUMNS = tuple(c for c in COLUMNS if c != "frame")
COVERAGE = {
    "state": "partial_portable_default_stream",
    "native_compatible": False,
    "available": [
        "default F1X -> ratio/history",
        "128-point FFT -> 64 exposed normalized magnitudes, F5X/high_to_low_ratio and 256-entry frequency histogram",
        "ProcDT -> F6/F7/F8/F9 when period_published=1",
        "compatibility-only coarse F6.S/F9.M and timed F6/F9 candidates with R81's binary32 multiply and 1.0 F9.M upper bound; a non-native normalized F6 M/S/Vi candidate from the last fourteen positive published F6 changes; and a separate non-native F6/F9 three-group candidate (M latest 28 pairs, M1 oldest 14, M2 latest 14) applying R83 arithmetic to this stream's paired published values; portable raw streams are not native-equivalent",
        "measured per-frame numeric table metrics.tsv and the latest raw camera preview when supplied",
        "independently measured portable _histH.xml and histh_measurement.json from the offline upload route: N and F histograms are accumulated from each evaluated F1X lane's binary32 input luminance (rounded to nearest even) and its contrast-weighted processed response (positive half-up quantization) respectively; this is a measured portable report, not evidence of vendor-equivalent ALIGNED semantics",
    ],
    "not_yet_ported_or_exposed": [
        "complete upstream frame/Aura pipeline and other native modes",
        "vendor M.xml item catalogue and vendor-equivalent images; offline _histH.xml is a portable measured report, and the live route does not yet publish it",
        "native-compatible normalized F6/F9, most native report factors, FH/FT series and either required histogram; normalized F6 and timed-window outputs are explicit non-native candidates because portable raw streams differed from native direct values, so their arithmetic does not make the upstream native-equivalent",
        "full native result.xml sections, PDF report and calibration/camera lifecycle",
    ],
    "retired_outputs": "document-derived report projections, aggregate scores, trend/FFT/map images and legacy-shaped XML are not generated",
    "images_are": "the latest raw camera preview only; no document diagnostic graphics",
}
RETIRED_OUTPUTS = (
    "report.xml", "series.xml", "M.partial.xml", "histH.partial.xml",
    "spectrum.xml", "fftHistogram.png", "f1xMap.xml", "f1xMap.png",
    "report_aggregate.json", "trends.png",
)


class ArtifactError(ValueError):
    pass


def finite_float(text: str) -> float | None:
    try:
        value = float(text)
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def read_metrics(path: Path) -> list[dict[str, str]]:
    with path.open("r", encoding="utf-8", newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t")
        if tuple(reader.fieldnames or ()) != COLUMNS:
            raise ArtifactError("metrics.tsv does not have the exact 24-column header")
        rows = []
        for expected, row in enumerate(reader):
            if None in row or any(v is None for v in row.values()):
                raise ArtifactError(f"metrics.tsv row {expected} has a wrong column count")
            if int(row["frame"]) != expected:
                raise ArtifactError(f"metrics.tsv row {expected} has a non-sequential frame index")
            rows.append(row)
    if not rows:
        raise ArtifactError("metrics.tsv contains no analyzed frames")
    return rows


def summarize(rows: list[dict[str, str]]) -> dict[str, dict[str, object]]:
    result: dict[str, dict[str, object]] = {}
    for name in METRIC_COLUMNS:
        raw_values = [row[name] for row in rows]
        values = [v for v in (finite_float(x) for x in raw_values) if v is not None]
        result[name] = {
            "valid": len(values),
            "unavailable": len(values) == 0,
            "min": min(values) if values else None,
            "max": max(values) if values else None,
            "mean": (math.fsum(values) / len(values)) if values else None,
            "last": finite_float(raw_values[-1]),
        }
    return result


def _atomic_write(path: Path, data: bytes) -> None:
    temp = path.with_name(path.name + ".tmp")
    temp.write_bytes(data)
    temp.replace(path)


def _png_chunk(kind: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def _write_rgb_png(path: Path, rgb: bytes | bytearray, width: int, height: int) -> None:
    if len(rgb) != width * height * 3:
        raise ArtifactError("RGB buffer does not match PNG dimensions")
    stride = width * 3
    raw = bytearray()
    for y in range(height):
        raw.append(0)
        raw.extend(rgb[y * stride:(y + 1) * stride])
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = (b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", header)
           + _png_chunk(b"IDAT", zlib.compress(bytes(raw), 7)) + _png_chunk(b"IEND", b""))
    _atomic_write(path, png)


def write_rgba_preview(path: Path, rgba: bytes, width: int, height: int) -> None:
    if len(rgba) != width * height * 4:
        raise ArtifactError("RGBA frame does not match preview dimensions")
    rgb = bytearray(width * height * 3)
    rgb[0::3], rgb[1::3], rgb[2::3] = rgba[0::4], rgba[1::4], rgba[2::4]
    _write_rgb_png(path, rgb, width, height)


def _require_default_stream(state: dict[str, object]) -> None:
    if state.get("f1x_mode", "default") != "default" or state.get("f1x_tuning") is not None:
        raise ArtifactError("artifacts require the default detection stream; experimental F1X modes are retired")


def file_identity(path: Path) -> dict[str, object]:
    data = path.read_bytes()
    media = {".png": "image/png", ".tsv": "text/tab-separated-values",
             ".xml": "application/xml", ".json": "application/json"}.get(path.suffix, "application/octet-stream")
    return {"name": path.name, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(), "media_type": media}


def generate_artifacts(directory: Path, state: dict[str, object]) -> None:
    directory = Path(directory)
    _require_default_stream(state)
    rows = read_metrics(directory / "metrics.tsv")
    histh_xml = directory / "_histH.xml"
    histh_provenance = directory / "histh_measurement.json"
    if histh_xml.is_file() != histh_provenance.is_file():
        raise ArtifactError("incomplete histH publication: XML and provenance must be published together")
    try:
        factors = measured_factor_candidates(rows)
    except FactorInputError as exc:
        raise ArtifactError(f"cannot evaluate measured report factors: {exc}") from exc
    _atomic_write(directory / "measured_factor_candidates.json",
                  (json.dumps(factors, ensure_ascii=False, indent=2) + "\n").encode("utf-8"))
    state["normalized_f6_candidate"] = factors.get("normalized_f6_candidate")
    # Carry the already-public bounded candidate in the job state as well as
    # in its downloadable artifact. The page can therefore render the observed
    # F9.M ceiling without fetching or parsing a second response. This remains
    # a non-native projection of this route's own measurements.
    state["timed_f6f9_candidates"] = factors.get("timed_window_candidates")
    state["report_groups_candidate"] = factors.get("report_groups_candidate")
    state["summary"] = summarize(rows)
    state["frames_analyzed"] = len(rows)
    state["spectrum_ready_frames"] = sum(row["spectrum_ready"] == "1" for row in rows)
    state["period_published_frames"] = sum(row["period_published"] == "1" for row in rows)
    # Remove outputs left by an older worker when it regenerates the same job.
    for retired in RETIRED_OUTPUTS:
        stale = directory / retired
        if stale.is_file():
            stale.unlink()
    names = ["metrics.tsv"]
    if factors.get("schema") == FACTOR_SCHEMA:
        names.append("measured_factor_candidates.json")
    if (directory / "preview.png").is_file():
        names.append("preview.png")
    if histh_xml.is_file():
        try:
            provenance = json.loads(histh_provenance.read_text(encoding="utf-8"))
        except (OSError, ValueError) as exc:
            raise ArtifactError(f"invalid histH provenance: {exc}") from exc
        if provenance.get("schema") != "vibra-portable-histh-measurement/v1":
            raise ArtifactError("unsupported histH provenance schema")
        names.extend(["_histH.xml", "histh_measurement.json"])
        state["histh_measurement"] = {
            "schema": provenance["schema"],
            "producer": provenance.get("producer"),
            "frames_measured": provenance.get("measurement", {}).get("accepted_frames"),
            "source_frames_seen": provenance.get("sampling", {}).get("source_frames_seen"),
            "histh_max_fps": provenance.get("sampling", {}).get("configured_max_fps"),
            "sampling_policy": provenance.get("sampling", {}).get("policy"),
            "native_report_equivalent": provenance.get("native_report_equivalent"),
            "unresolved": provenance.get("unresolved"),
        }
    state["artifacts"] = [file_identity(directory / name) for name in names]
    manifest = {"schema": SCHEMA_MANIFEST, "coverage": COVERAGE, "job": state}
    _atomic_write(directory / "manifest.json", (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode("utf-8"))
