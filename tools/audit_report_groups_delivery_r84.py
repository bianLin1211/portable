#!/usr/bin/env python3
"""Read-only audit of R84 portable paired F6/F9 delivery (not native XML)."""
import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REL = "analysis/report_groups_delivery_r84"
PINS = {
    REL + "/cpp_evidence.json": "d7e469bd317b3699cb55592fc40337165015ad9ef82c5e6626f888e9d29952c6",
    REL + "/http_evidence.json": "5796707e3bff88a3fa7fe92ec2100d742c35451ff0bcbe010bade74ef7b972aa",
    REL + "/http_live_job.json": "f216894e7cfaa760c16356451250db125d12c0e359ee063e363ae68226131281",
    REL + "/http_live_manifest.json": "14132449761f0d6d41477489fadad8778cfdaa67d70b892860686f38174ea88f",
    REL + "/http_upload_job.json": "1b74545acdd6bb7ec2b15be8729e94a878a0b1ee0c24e6d2c145570b41f7be01",
    REL + "/http_upload_manifest.json": "e502c6e787a6beb67033daf2ab55befb095cb12745d5cf105a6e0f8d585b3373",
    REL + "/live_groups.json": "85ecfbdd4e3a0f17cceb2640a82fa76e4c08c83d84f293dcad3ba31f54181beb",
    REL + "/live_measured_factor_candidates.json": "57b725e44d0093145064bd2d962fe75ec70a547fb3114b2c011e390f933e9b95",
    REL + "/live_metrics.tsv": "67103b437c8132ac2d5072d63e87636ae269430ba84caa297bad6062e6be5ed5",
    REL + "/live_normalized_f6.json": "a463e0432602180b578aed4aa78943b91fb8d20b8c9cff99c6d34a14da6444f8",
    REL + "/live_preview.png": "889f94ff64f8450bde294c3d3c7d1d55db7a7a3f8ad4d22fed71f8ce13163f44",
    REL + "/live_stderr.txt": "b9746ac5699f76d95a419970289d4df93621542d615afd27614c34ddb15ae5f8",
    REL + "/offline_groups.json": "85ecfbdd4e3a0f17cceb2640a82fa76e4c08c83d84f293dcad3ba31f54181beb",
    REL + "/offline_metrics.tsv": "ec4f22550f4f904cf49ed0afb8a77e68671b99ba49379d9046ac072000439f1d",
    REL + "/offline_normalized_f6.json": "a463e0432602180b578aed4aa78943b91fb8d20b8c9cff99c6d34a14da6444f8",
    REL + "/offline_stderr.txt": "579c37721e8c0df3a5e525fd6b570bacf445c0f2922930300cdf259163b888eb",
    REL + "/upload_measured_factor_candidates.json": "1364de71924539649f00b410f81956b60108bb56a8f031c8ae5a267c4b0a80de",
    REL + "/upload_metrics.tsv": "867e5d990fd10028390b70ab7fb2fc9fa5e932cf27e60314677f6b8e3980577c",
    "portable/include/vibra/f6f9_report_groups_candidate.hpp": "84fa687a13682b40138b0af608ab01fd9a09a58baf021bece3903b0a56a36527",
    "portable/src/f6f9_report_groups_candidate.cpp": "da98c21bbd19670c45f8b610dd7e9271db02cd76c464a255fcc311cbb4f6c560",
    "portable/tests/validate_report_groups_candidate.cpp": "2609ef2420a68c2e7f8fa6bd2a382b3d2da7e08c756342e45479a982fa1db00a",
    "portable/tools/vibra_live_metrics.cpp": "52c381d67b5b51e37a13bafecf520adb17d98203bc65b7be2be9fd8bc5237c70",
    "portable/tools/vibra_offline_metrics.cpp": "31cb0466e86ad797fde67e794cc88e30f0cfbe00d1e9b4ed9aa55d1abf6d48b1",
    "portable/CMakeLists.txt": "2e0fc92fee44f3e51033de4cc0ab7d369c4454bb22e4455b2014d4412c4b6de0",
    "portable/web/report_groups_candidate.py": "ee4b52c18357c67ff68fa19aafe573d0e98c580f79d4c065e0403f82943b3b0b",
    "portable/web/measured_factors.py": "364adaf1b1bbfcf98505676f86629067ad585e7d664d91bf0151b5867a611680",
    "portable/web/report_artifacts.py": "617c075953eb570328a6208a53e3eab77b559ef5592e92a9c50a0e4bd452a04f",
    "portable/web/app.js": "0fcd72c98851ee6fbad3027cd1d363dc88b1daf17d6559a50eab3894297ce56e",
    "portable/web/test_report_groups_candidate.py": "f5f09e98cd082277f990db4c8de0de42d0f35113e1ba134626a892a495911296",
    "portable/web/test_normalized_f6_candidate.py": "f26659b657c0725f6260bcdf9ee154976ecea2bad24821d15f2e9ff24efc23a9",
    "portable/web/test_workbench.py": "a1cde2be53705dac0eaa5c91108d79787d52f9c798b24c4dc3e6a675ec8250f9",
    "portable/OFFLINE_METRICS.md": "146107f20d897adbd7993e292888b58adca67a9f067749d7e165d402cc2001a8",
    "portable/build/Release/vibra_live_metrics.exe": "1219da01db8dc1a46597b71e18cfdbe4cf0452a12992785570837f23f3758f4f",
    "portable/build/Release/vibra_offline_metrics.exe": "0c7fb21378ead3603c16a122e809e6a6db16295aef2deadf5378c8d132e10b73",
    "portable/build/Release/validate_report_groups_candidate.exe": "f103afa8b074c5abf661e323239e49da031710bb94b3c4147649e7b25a211b0c",
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def rows_at(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    header = lines[0].split("\t")
    return [dict(zip(header, line.split("\t"))) for line in lines[1:]]


def bits_map(groups):
    return {g: {kind: {stat: group[kind][stat]["binary32_bits"].upper().replace("0X", "0x")
                        for stat in ("M", "S", "Vi")} for kind in ("F6", "F9")}
                for g, group in groups.items()}


def audit(root=None, archive=None, check_pins=True):
    root = Path(root or ROOT)
    archive = Path(archive or root / REL)
    mismatches = []
    if check_pins:
        for rel, expected in PINS.items():
            path = archive / Path(rel).name if rel.startswith(REL + "/") else root / rel
            actual = sha(path.read_bytes()) if path.is_file() else "missing"
            if actual != expected:
                mismatches.append({"path": rel, "expected": expected, "actual": actual})
        if mismatches:
            raise ValueError("pin mismatch: " + json.dumps(mismatches[:3]))
    sys.path.insert(0, str(root / "portable" / "web"))
    sys.dont_write_bytecode = True
    from report_groups_candidate import report_groups_candidate
    from normalized_f6_candidate import normalized_f6_candidate
    import measured_factors

    def read(name):
        return json.loads((archive / name).read_text(encoding="utf-8"))

    expected = {
        "upload": bits_map(read("upload_measured_factor_candidates.json")["report_groups_candidate"]["groups"]),
        "live": bits_map(read("live_groups.json")["groups"]),
        "offline": bits_map(read("offline_groups.json")["groups"]),
    }
    # Freeze all twelve normalized raw/F6/F9 triples, independently of the
    # generated JSON and the C++ evidence file.
    frozen = {
        "upload": {
            "M": {"F6": ["3E18179C", "3C16A88C", "3D7D962A"], "F9": ["3DBC52AF", "3CB135FB", "3E70E501"]},
            "M1": {"F6": ["3E1701FA", "3BF22558", "3D4D4092"], "F9": ["3D975757", "3C5BE189", "3E39F811"]},
            "M2": {"F6": ["3E21C7F1", "3C25C25D", "3D8325C5"], "F9": ["3DCF32F4", "3CA27D38", "3E48C27C"]},
        },
        "live": {
            "M": {"F6": ["3E3682B2", "3C34CA44", "3D7D963A"], "F9": ["3DE1FCD5", "3CD4A734", "3E70E506"]},
            "M1": {"F6": ["3E35358A", "3C11499C", "3D4D409D"], "F9": ["3DB59C03", "3C83EDBE", "3E39F818"]},
            "M2": {"F6": ["3E422316", "3C46E944", "3D8325D1"], "F9": ["3DF8A395", "3CC2FCA5", "3E48C270"]},
        },
    }
    frozen["offline"] = json.loads(json.dumps(frozen["live"]))
    compact = {route: {g: {kind: [value.removeprefix("0x") for value in stats.values()]
                            for kind, stats in kinds.items()}
                       for g, kinds in groups.items()} for route, groups in expected.items()}
    if compact != frozen:
        raise AssertionError("generated bits differ from frozen delivery constants")
    report = {"schema": "vibra.r84-report-groups-delivery-audit/v1", "pins": len(PINS), "routes": {}}
    http = read("http_evidence.json")
    if http["schema"] != "vibra.r84-portable-report-groups-delivery-evidence/v1":
        raise AssertionError("HTTP evidence schema")
    if http["video"]["sha256"] != "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22":
        raise AssertionError("input video identity")
    for mode in ("upload", "live"):
        rows = rows_at(archive / f"{mode}_metrics.tsv")
        measured = read(f"{mode}_measured_factor_candidates.json")
        job = read(f"http_{mode}_job.json")
        manifest = read(f"http_{mode}_manifest.json")
        e = http["route_results"][mode]
        if measured["schema"] != "vibra.measured-factor-candidates/v3" or measured["native_compatible"]:
            raise AssertionError("measured schema/native boundary")
        if manifest["job"] != job or e["id"] != job["id"]:
            raise AssertionError("job/manifest/evidence identity differs")
        if job["status"] != "done" or job["frames_analyzed"] != 1903 or job["period_published_frames"] != 422:
            raise AssertionError("HTTP completion/count")
        cand = measured["report_groups_candidate"]
        if cand != report_groups_candidate(rows) or cand != job["report_groups_candidate"] or cand != e["candidate"]:
            raise AssertionError("paired recomputation / artifact / API mismatch")
        if cand != manifest["job"]["report_groups_candidate"]:
            raise AssertionError("manifest paired result mismatch")
        old = measured["normalized_f6_candidate"]
        if old != normalized_f6_candidate(rows) or old != job["normalized_f6_candidate"] or old["status"] != "available":
            raise AssertionError("prior normalized F6 delivery mismatch")
        if cand["status"] != "available" or cand["native_compatible"] or cand["window_pairs_required"] != 28:
            raise AssertionError("paired availability/boundary")
        if (cand["prepared_sample_pairs"] != 421 or not cand["groups"]
                or len(cand["selected_binary32_bits"]["f6"]) != 28
                or len(cand["selected_binary32_bits"]["f9"]) != 28):
            raise AssertionError("paired preparation/tail")
        if job["coverage"]["native_compatible"] or e["xml_files_on_disk"]:
            raise AssertionError("native-coverage/XML boundary")
        if not all(e[k] is True for k in ("artifact_candidate_equals_api", "manifest_candidate_equals_api",
                                          "served_candidate_equals_api", "normalized_f6_still_present")):
            raise AssertionError("HTTP equality flags")
        if e["frames_analyzed"] != 1903 or e["period_published_frames"] != 422 or e["served_status"] != 200:
            raise AssertionError("HTTP evidence counts")
        names = {"metrics.tsv": f"{mode}_metrics.tsv", "measured_factor_candidates.json": f"{mode}_measured_factor_candidates.json"}
        if mode == "live":
            names["preview.png"] = "live_preview.png"
        artifacts = job["artifacts"]
        if len(artifacts) != len(names) or {x["name"] for x in artifacts} != set(names):
            raise AssertionError("artifact allow-list")
        for artifact in artifacts:
            blob = (archive / names[artifact["name"]]).read_bytes()
            if len(blob) != artifact["bytes"] or sha(blob) != artifact["sha256"]:
                raise AssertionError("artifact identity")
        if any(p.suffix.lower() == ".xml" for p in archive.iterdir()):
            raise AssertionError("unexpected XML in delivery archive")
        report["routes"][mode] = {"bits": expected[mode], "frames": 1903, "published": 422,
                                   "prepared_pairs": 421, "native_compatible": False, "xml": False}
    cpp = read("cpp_evidence.json")
    if cpp["schema"] != "vibra.r84-portable-cpp-report-groups-evidence/v1":
        raise AssertionError("C++ evidence schema")
    for mode in ("offline", "live"):
        rows = rows_at(archive / f"{mode}_metrics.tsv")
        tsv_blob = (archive / f"{mode}_metrics.tsv").read_bytes()
        cand = read(f"{mode}_groups.json")
        old = read(f"{mode}_normalized_f6.json")
        e = cpp["routes"][mode]
        if e["frames_sent"] != 1903 or e["tsv_sha256"] != sha(tsv_blob):
            raise AssertionError("direct C++ frame/TSV identity")
        if cand != report_groups_candidate(rows) or cand != e["candidate"]:
            raise AssertionError("direct C++ paired result differs")
        py_old = normalized_f6_candidate(rows)
        # R82 later clarified only Python's explanatory warning text. The
        # previously rebuilt C++ executable retains its older non-native
        # warning; compare every arithmetic/status field, but do not conceal
        # that wording difference or treat it as native equivalence.
        old_without_warning = {k: v for k, v in old.items() if k != "warning"}
        py_without_warning = {k: v for k, v in py_old.items() if k != "warning"}
        if old_without_warning != py_without_warning or sha((archive / f"{mode}_groups.json").read_bytes()) != e["groups_sha256"]:
            raise AssertionError("direct C++ legacy/old arithmetic identity")
        if sha((archive / f"{mode}_normalized_f6.json").read_bytes()) != e["old_sha256"]:
            raise AssertionError("direct C++ normalized file identity")
        if cand["status"] != "available" or cand["native_compatible"] or cand["prepared_sample_pairs"] != 421:
            raise AssertionError("direct C++ paired contract")
        report["routes"][mode + "_cpp"] = {"bits": expected[mode], "frames": 1903, "published": 422,
                                           "prepared_pairs": 421, "native_compatible": False, "xml": False}
    # Both job artifact pins and the direct replay pin this same TSV hash;
    # the HTTP live and independently replayed direct live results also agree.
    if read("live_groups.json") != read("live_measured_factor_candidates.json")["report_groups_candidate"]:
        raise AssertionError("HTTP live versus direct live paired result differs")
    report["direct_cpp_legacy_warning_text_matches_current_python"] = False
    return report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--output")
    a = ap.parse_args()
    report = audit()
    text = json.dumps(report, indent=2, ensure_ascii=True) + "\n"
    if a.output:
        Path(a.output).write_text(text, encoding="utf-8")
    print("OK pins", report["pins"], "routes", ",".join(report["routes"]),
          "native_compatible=false xml=false json_sha256=" + sha(text.encode()))


if __name__ == "__main__":
    main()
