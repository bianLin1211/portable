"""Recompute the archived R79 portable route candidates from their metrics rows.

Read-only stdlib audit. All routes use the portable pipeline and are explicitly
non-native; matching these archived outputs does not establish vendor parity.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "portable" / "web"))
from normalized_f6_candidate import normalized_f6_candidate  # noqa: E402

SCHEMA = "vibra.r79-portable-normalized-f6-delivery-audit/v1"
PINNED = {
    "http_evidence.json": "2561fab00153aebf463460408d7c2a6c8d84b722f32e9ff3e7c63195223dd947",
    "upload_metrics.tsv": "867e5d990fd10028390b70ab7fb2fc9fa5e932cf27e60314677f6b8e3980577c",
    "upload_measured_factor_candidates.json": "3963109a6fcb37162d8131d629215fb20d941bcddfab9fe5e19566d9d023ab21",
    "live_metrics.tsv": "67103b437c8132ac2d5072d63e87636ae269430ba84caa297bad6062e6be5ed5",
    "live_measured_factor_candidates.json": "74d9500cfad202b24589f5e8fd484f024ed76e4ccc0e62986274657812d34243",
    "live_preview.png": "889f94ff64f8450bde294c3d3c7d1d55db7a7a3f8ad4d22fed71f8ce13163f44",
}
EXPECTED = {"upload": ("3E21C7F1", "3C25C25D", "3D8325C5"),
            "live": ("3E422316", "3C46E944", "3D8325D1")}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def audit(where):
    where = Path(where)
    pins = {name: sha(where / name) == expected for name, expected in PINNED.items()}
    if not all(pins.values()):
        raise ValueError(f"pinned evidence mismatch: {pins}")
    evidence = json.loads((where / "http_evidence.json").read_text(encoding="utf-8"))
    if evidence["schema"] != "vibra.r79-portable-normalized-f6-delivery-evidence/v1":
        raise ValueError("evidence schema mismatch")
    routes = {}
    for route in ("upload", "live"):
        entry = evidence["route_results"][route]
        if entry["status"] != "done" or entry["native_compatible"] is not False:
            raise ValueError(f"{route}: unexpected evidence status/scope")
        if entry["frames_analyzed"] != 1903 or entry["period_published_frames"] != 422:
            raise ValueError(f"{route}: unexpected counts")
        if entry["artifact_candidate_equals_api"] is not True:
            raise ValueError(f"{route}: API/artifact candidate mismatch")
        artifact_path = where / f"{route}_measured_factor_candidates.json"
        artifact = json.loads(artifact_path.read_text(encoding="utf-8"))
        if artifact["schema"] != "vibra.measured-factor-candidates/v2":
            raise ValueError(f"{route}: measured-factor schema mismatch")
        if artifact["normalized_f6_candidate"] != entry["candidate"]:
            raise ValueError(f"{route}: archived candidate differs from API evidence")
        if entry["candidate"]["native_compatible"] is not False:
            raise ValueError(f"{route}: candidate claims native compatibility")
        with (where / f"{route}_metrics.tsv").open(encoding="utf-8", newline="") as stream:
            rows = list(csv.DictReader(stream, delimiter="\t"))
        recomputed = normalized_f6_candidate(rows)
        if recomputed != entry["candidate"]:
            raise ValueError(f"{route}: recomputed candidate differs")
        bits = tuple(entry["candidate"]["F6"][key]["binary32_bits"][2:] for key in ("M", "S", "Vi"))
        if bits != EXPECTED[route]:
            raise ValueError(f"{route}: unexpected F6 bits {bits}")
        if any(name.endswith(".xml") for name in (item["name"] for item in entry["artifacts"])):
            raise ValueError(f"{route}: unexpected XML artifact")
        for item in entry["artifacts"]:
            source = where / f"{route}_{item['name']}"
            if sha(source) != item["sha256"] or item["sha256"] != item["listed_sha256"]:
                raise ValueError(f"{route}: artifact hash mismatch {item['name']}")
        routes[route] = {
            "frames": len(rows), "prepared_samples": recomputed["prepared_samples"],
            "published": entry["period_published_frames"], "clock": entry["clock"],
            "F6_bits": bits, "candidate": entry["candidate"],
        }
    return {"schema": SCHEMA, "pins": pins, "routes": routes,
            "native_compatible": False, "xml_generated": False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=ROOT / "analysis" / "round79_normalized_f6_delivery")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = audit(args.directory)
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8")
    print(f"OK {SCHEMA}: routes={len(result['routes'])} upload={result['routes']['upload']['F6_bits']} "
          f"live={result['routes']['live']['F6_bits']} native_compatible=false xml_generated=false "
          f"json_sha256={hashlib.sha256(text.encode('utf-8')).hexdigest()}")


if __name__ == "__main__":
    main()
