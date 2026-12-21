#!/usr/bin/env python3
"""Validate the R11.1 frozen benchmark-input selection using only the stdlib."""
from __future__ import annotations
import argparse
import copy
import hashlib
import json
import re
import sys
from pathlib import Path

SCHEMA = "vibra-benchmark-corpus-v1"
VERSION = "1.0.0"
EXPECTED_COUNTS = {"offline_video": 4, "derived_media_variants": 4, "frozen_native_frames": 4, "stateful_raw_sequence": 30, "numeric_boundary_arrays": 7}
TOP_KEYS = {"schema", "version", "scope", "asset_root", "assets", "counts", "configs", "selection_limits"}
ASSET_KEYS = {"id", "group", "path", "bytes", "sha256", "properties"}
CONFIG_KEYS = {"id", "input_groups", "input_format", "path", "parameters", "verified_scope", "evidence"}
HEX = re.compile(r"^[0-9a-f]{64}$")

class CorpusError(ValueError):
    pass

def need(condition: bool, code: str, detail: str = "") -> None:
    if not condition:
        raise CorpusError(f"{code} {detail}".rstrip())

def validate_document(doc: object) -> list[str]:
    need(isinstance(doc, dict), "DOCUMENT_TYPE")
    need(set(doc) == TOP_KEYS, "TOP_KEYS")
    for key, value in (("schema", SCHEMA), ("version", VERSION), ("asset_root", "repository root")):
        need(doc[key] == value, "TOP_VALUE", key)
    for key in ("scope", "selection_limits"):
        need(isinstance(doc[key], (str, list)) and bool(doc[key]), "TOP_EMPTY", key)
    need(isinstance(doc["selection_limits"], list) and len(doc["selection_limits"]) >= 4, "LIMITS")
    assets = doc["assets"]
    need(isinstance(assets, list), "ASSETS_TYPE")
    ids, paths = set(), set()
    counts = {k: 0 for k in EXPECTED_COUNTS}
    for idx, a in enumerate(assets):
        need(isinstance(a, dict) and set(a) == ASSET_KEYS, "ASSET_SHAPE", str(idx))
        need(isinstance(a["id"], str) and re.fullmatch(r"[a-z0-9_.]+", a["id"]) is not None, "ASSET_ID", str(idx))
        need(a["id"] not in ids, "DUPLICATE_ID", a["id"])
        ids.add(a["id"])
        need(isinstance(a["path"], str) and "/" in a["path"] and "\\" not in a["path"], "ASSET_PATH", str(idx))
        p = Path(a["path"])
        need(not p.is_absolute() and ".." not in p.parts and "." not in p.parts and p.as_posix() == a["path"], "UNSAFE_PATH", str(idx))
        need(a["path"] not in paths, "DUPLICATE_PATH", a["path"])
        paths.add(a["path"])
        need(a["group"] in counts, "GROUP", str(a["group"]))
        need(isinstance(a["bytes"], int) and not isinstance(a["bytes"], bool) and a["bytes"] > 0, "BYTES", a["id"])
        need(isinstance(a["sha256"], str) and HEX.fullmatch(a["sha256"]) is not None, "SHA_FORMAT", a["id"])
        need(isinstance(a["properties"], dict) and bool(a["properties"]), "PROPERTIES", a["id"])
        counts[a["group"]] += 1
        prop = a["properties"]
        if a["group"] == "offline_video":
            need(a["path"].startswith("report_video/") and a["path"].endswith(".avi"), "VIDEO_PATH", a["id"])
            need(all(prop.get(k) == v for k, v in {"codec":"mjpeg", "width":640, "height":480, "fps_num":30, "fps_den":1, "pixel_format":"yuvj420p", "decoded_frame_bytes":921600}.items()), "VIDEO_FORMAT", a["id"])
            need(isinstance(prop.get("decoded_frames_observed_by_doc"), int) and prop["decoded_frames_observed_by_doc"] > 1700, "VIDEO_FRAMES", a["id"])
        elif a["group"] == "derived_media_variants":
            need(a["path"].startswith("portable/benchmarks/media_v1/"), "DERIVED_PATH", a["id"])
            need(prop.get("derived") is True and prop.get("role_tag") == "controlled_derived_not_native_capture" and isinstance(prop.get("derivation_recipe"), str) and prop["derivation_recipe"], "DERIVED_MARKING", a["id"])
            expected = {"sxt_1280x720_mjpeg_15fps.avi": ("mjpeg", 1280, 720, 15, "yuvj420p", 1382400, 16), "sxt_160x120_h264_25fps.mp4": ("h264", 160, 120, 25, "yuv420p", 28800, 50), "sxt_320x240_gray8_rawvideo_5fps.avi": ("rawvideo", 320, 240, 5, "gray", 76800, 8), "sxt_320x240_mpeg4_10fps.avi": ("mpeg4", 320, 240, 10, "yuv420p", 115200, 32)}
            name = a["path"].rsplit("/", 1)[-1]
            need(name in expected and tuple(prop.get(k) for k in ("codec", "width", "height", "fps_num", "pixel_format", "decoded_frame_bytes", "decoded_frames")) == expected[name], "DERIVED_METADATA", a["id"])
            need(prop.get("fps_den") == 1 and prop["width"] * prop["height"] * 3 <= 1280 * 720 * 3, "DERIVED_GEOMETRY", a["id"])
        elif a["group"] == "frozen_native_frames":
            need(a["path"].startswith("portable/testdata/") and a["bytes"] == 921600 and prop.get("frame_bytes") == 921600, "RAW_FRAME", a["id"])
        elif a["group"] == "stateful_raw_sequence":
            n = len([x for x in assets if x["group"] == "stateful_raw_sequence"])
            need(n == 30 and a["bytes"] == 921600 and prop.get("sequence_length") == 30 and isinstance(prop.get("sequence_index"), int) and 0 <= prop["sequence_index"] < 30, "SEQUENCE", a["id"])
        else:
            need(a["path"].startswith("portable/testdata/") and a["bytes"] == 1024 and prop.get("count") == 256 and prop.get("endian") == "little", "NUMERIC_ARRAY", a["id"])
    need(counts == EXPECTED_COUNTS, "GROUP_COUNTS")
    need(doc["counts"] == counts, "COUNTS_MIRROR")
    need(len(ids) == 49, "ASSET_TOTAL")
    need(len({a["sha256"] for a in assets}) == 46, "DIGEST_ALIASES")
    configs = doc["configs"]
    need(isinstance(configs, list) and len(configs) == 5, "CONFIGS")
    config_ids, referenced = set(), set()
    for i, c in enumerate(configs):
        need(isinstance(c, dict) and set(c) == CONFIG_KEYS, "CONFIG_SHAPE", str(i))
        need(isinstance(c["id"], str) and c["id"] not in config_ids and "." in c["id"], "CONFIG_ID", str(i))
        config_ids.add(c["id"])
        need(isinstance(c["input_groups"], list) and c["input_groups"] and len(c["input_groups"]) == len(set(c["input_groups"])), "CONFIG_GROUPS", c["id"])
        need(set(c["input_groups"]) <= set(counts), "CONFIG_UNKNOWN_GROUP", c["id"])
        referenced.update(c["input_groups"])
        for key in ("input_format", "path", "verified_scope"):
            need(isinstance(c[key], str) and bool(c[key]), "CONFIG_TEXT", c["id"] + "." + key)
        need(isinstance(c["parameters"], dict) and bool(c["parameters"]), "CONFIG_PARAMETERS", c["id"])
        need(isinstance(c["evidence"], list) and c["evidence"] and all(isinstance(x, str) and x for x in c["evidence"]), "CONFIG_EVIDENCE", c["id"])
    need(referenced == set(counts), "UNREFERENCED_GROUP")
    for idx, a in enumerate(assets):
        if a["group"] == "stateful_raw_sequence":
            need(a["properties"].get("sequence_index") == len([x for x in assets[:idx] if x["group"] == "stateful_raw_sequence"]), "SEQUENCE_ORDER", a["id"])
    return [f"{g}={counts[g]}" for g in EXPECTED_COUNTS]

def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def check_files(root: Path, doc: dict) -> tuple[int, list[str]]:
    total, errors = 0, []
    for a in doc["assets"]:
        p = root / a["path"]
        try:
            if not p.is_file():
                errors.append(f"MISSING_ASSET {a['id']} {a['path']}")
                continue
            size = p.stat().st_size
            if size != a["bytes"]:
                errors.append(f"BYTE_MISMATCH {a['id']} expected={a['bytes']} actual={size}")
                continue
            digest = sha256_file(p)
            if digest != a["sha256"]:
                errors.append(f"SHA_MISMATCH {a['id']} expected={a['sha256']} actual={digest}")
                continue
            total += size
        except OSError as exc:
            errors.append(f"READ_ERROR {a['id']} {type(exc).__name__}")
    return total, errors

def selftest() -> int:
    base = {"schema": SCHEMA, "version": VERSION, "scope": "self-test document", "asset_root": "repository root", "selection_limits": ["a", "b", "c", "d"], "assets": [], "counts": {}, "configs": []}
    def asset(id_, group, idx, size, digest):
        return {"id": id_, "group": group, "path": ("report_video/"+id_+".avi") if group=="offline_video" else (("portable/testdata/x/"+id_+".bgr") if group=="stateful_raw_sequence" else ("portable/testdata/"+id_+( ".f32" if group=="numeric_boundary_arrays" else ".bgr"))), "bytes":size, "sha256":digest, "properties":{}}
    for i in range(4):
        p={"codec":"mjpeg","width":640,"height":480,"fps_num":30,"fps_den":1,"pixel_format":"yuvj420p","decoded_frame_bytes":921600,"decoded_frames_observed_by_doc":1800+i}; base["assets"].append(asset(f"video.v{i}","offline_video",i,10,hashlib.sha256(bytes([100+i])).hexdigest())); base["assets"][-1]["properties"]=p
    for i in range(4):
        base["assets"].append(asset(f"raw.r{i}","frozen_native_frames",i,921600,hashlib.sha256(bytes([200+i])).hexdigest())); base["assets"][-1]["properties"]={"frame_bytes":921600}
    for i in range(30):
        base["assets"].append(asset(f"stream.f{i}","stateful_raw_sequence",i,921600,hashlib.sha256(bytes([10+i%20])) if i<20 else hashlib.sha256(bytes([10+i-20,20+i-20,30+i-20])).hexdigest())); base["assets"][-1]["properties"]={"sequence_index":i,"sequence_length":30,"frame_bytes":921600}; base["assets"][-1]["path"]="portable/testdata/x/f%d.bgr"%i
    # Digests above need uniqueness except exactly two intentional aliases: construct explicitly.
    seen=[]
    for i,a in enumerate(base["assets"]):
        if a["group"]=="numeric_boundary_arrays": continue
        h=hashlib.sha256(f"asset-token-{i}".encode()).hexdigest()
        if i in (5,6): h=seen[1]
        if i==9: h=seen[3]
        a["sha256"]=h; seen.append(h)
    for i in range(7):
        base["assets"].append(asset(f"numeric.n{i}","numeric_boundary_arrays",i,1024,hashlib.sha256(f"numeric-token-{i}".encode()).hexdigest())); base["assets"][-1]["properties"]={"count":256,"endian":"little"}
    derived = [("sxt_1280x720_mjpeg_15fps.avi", "mjpeg", 1280, 720, 15, "yuvj420p", 1382400, 16), ("sxt_160x120_h264_25fps.mp4", "h264", 160, 120, 25, "yuv420p", 28800, 50), ("sxt_320x240_gray8_rawvideo_5fps.avi", "rawvideo", 320, 240, 5, "gray", 76800, 8), ("sxt_320x240_mpeg4_10fps.avi", "mpeg4", 320, 240, 10, "yuv420p", 115200, 32)]
    for i, (name, codec, w, h, fps, pix, frame_bytes, frames) in enumerate(derived):
        base["assets"].append(asset(f"derived.c{i}", "derived_media_variants", i, 100+i, hashlib.sha256(f"derived-token-{i}".encode()).hexdigest()))
        base["assets"][-1]["path"] = "portable/benchmarks/media_v1/" + name
        base["assets"][-1]["properties"] = {"derived": True, "role_tag": "controlled_derived_not_native_capture", "derivation_recipe": "selftest", "codec": codec, "width": w, "height": h, "fps_num": fps, "fps_den": 1, "pixel_format": pix, "decoded_frame_bytes": frame_bytes, "decoded_frames": frames}
    base["counts"]=dict(EXPECTED_COUNTS)
    for name, groups in [("offline",["offline_video"]),("raw",["frozen_native_frames","stateful_raw_sequence"]),("numeric",["numeric_boundary_arrays"]),("derived",["derived_media_variants"]),("timed",["frozen_native_frames","stateful_raw_sequence"])]:
        base["configs"].append({"id":"selftest."+name,"input_groups":groups,"input_format":"synthetic","path":"synthetic","parameters":{"k":"v"},"verified_scope":"selftest only","evidence":["x"]})
    validate_document(base)
    rejects=0
    def rejected(label, fn):
        nonlocal rejects
        d=copy.deepcopy(base); fn(d)
        try: validate_document(d)
        except CorpusError: rejects+=1
        else: raise AssertionError("accepted mutation "+label)
    rejected("duplicate id",lambda d:d["assets"][1].update(id=d["assets"][0]["id"]))
    rejected("duplicate path",lambda d:d["assets"][1].update(path=d["assets"][0]["path"]))
    rejected("bad digest",lambda d:d["assets"][0].update(sha256="0"*63))
    rejected("wrong count",lambda d:d["counts"].update(offline_video=3))
    rejected("removed asset",lambda d:d["assets"].pop(0))
    rejected("unsafe path",lambda d:d["assets"][0].update(path="../outside.avi"))
    rejected("unknown group",lambda d:d["configs"][0]["input_groups"].append("made_up"))
    rejected("sequence order",lambda d:d["assets"][10]["properties"].update(sequence_index=7))
    rejected("numeric length",lambda d:d["assets"][38]["properties"].update(count=255))
    rejected("extra top key",lambda d:d.update(extra=1))
    rejected("derived loses marking",lambda d:next(a for a in d["assets"] if a["group"]=="derived_media_variants")["properties"].pop("derived"))
    rejected("derived wrong fps",lambda d:next(a for a in d["assets"] if a["group"]=="derived_media_variants")["properties"].update(fps_num=20))
    print(f"BENCHMARK_CORPUS_SELFTEST_OK unchanged_accepted=true rejected_mutations={rejects}")
    return 0

def main() -> int:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root",type=Path,default=Path(__file__).resolve().parents[2])
    parser.add_argument("--manifest",type=Path,default=None)
    parser.add_argument("--selftest",action="store_true")
    args=parser.parse_args()
    if args.selftest:
        try: return selftest()
        except Exception as exc:
            print("BENCHMARK_CORPUS_SELFTEST_ERROR "+str(exc)); return 1
    root=args.root.resolve(); manifest=(args.manifest or (root/"portable/benchmarks/corpus_v1.json")).resolve()
    try:
        raw=manifest.read_bytes(); doc=json.loads(raw.decode("utf-8"))
        counts_text=validate_document(doc)
    except (OSError,UnicodeError,json.JSONDecodeError,CorpusError,AssertionError) as exc:
        print("BENCHMARK_CORPUS_INPUT_ERROR "+str(exc)); return 2
    total, errors=check_files(root,doc)
    for e in errors: print("BENCHMARK_CORPUS_DIFF "+e)
    if errors:
        print(f"BENCHMARK_CORPUS_FAIL differences={len(errors)}"); return 1
    print(f"BENCHMARK_CORPUS_OK version={VERSION} assets={len(doc['assets'])} unique_sha256={len({a['sha256'] for a in doc['assets']})} configs={len(doc['configs'])} bytes={total} groups={';'.join(counts_text)} manifest_sha256={hashlib.sha256(raw).hexdigest()}")
    return 0

if __name__=="__main__":
    sys.exit(main())
