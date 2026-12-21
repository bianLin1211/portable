#!/usr/bin/env python3
"""Normalize/diff fixed ViEngine.dll facts; v2 adds hash-bound direct-oracle anchors."""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import sys
from pathlib import Path

SCHEMA_V1 = "vibra-native-inventory-v1"
SCHEMA_V2 = "vibra-native-inventory-v2"
SCHEMA = SCHEMA_V2
ACCEPTED_SCHEMAS = (SCHEMA_V1, SCHEMA_V2)
RAW_SCHEMA = "vibra-native-raw-v1"
ANCHOR_SCHEMA = "vibra-native-oracle-anchors-v1"
MODULE_ID = "viengine-x64"


class InventoryError(ValueError):
    pass


def require(ok, message):
    if not ok:
        raise InventoryError(message)


def read_tsv(path, header):
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except OSError as exc:
        raise InventoryError(f"cannot read {path}: {exc}") from exc
    require(lines and lines[0].split("\t") == header, f"{path.name}: bad header")
    rows = []
    for number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        require(len(fields) == len(header), f"{path.name}:{number}: expected {len(header)} fields")
        require(all(field != "" for field in fields), f"{path.name}:{number}: empty field")
        rows.append(fields)
    return rows


def parse_hex(text, label):
    require(text.startswith("0x") and len(text) > 2 and text == text.lower(), f"{label}: non-canonical hex")
    try:
        return int(text[2:], 16)
    except ValueError as exc:
        raise InventoryError(f"{label}: invalid hex") from exc


def hx(number):
    return f"0x{number:x}"


def bool_text(text, label):
    require(text in ("true", "false"), f"{label}: invalid boolean")
    return text == "true"


def canonical_bytes(document):
    return (json.dumps(document, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode("utf-8")


def fingerprint(document):
    return hashlib.sha256(canonical_bytes(document)).hexdigest()


def load_oracle_anchors(path, binary_sha):
    try:
        document = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise InventoryError(f"cannot read anchors {path}: {exc}") from exc
    require(document.get("schema") == ANCHOR_SCHEMA, "anchors: unexpected schema")
    require(document.get("module") == {"id": MODULE_ID, "sha256": binary_sha, "image_base": "0x180000000"},
            "anchors: module mismatch")
    anchors = document.get("anchors")
    require(isinstance(anchors, list) and len(anchors) > 0, "anchors: expected nonempty list")
    workspace = Path(__file__).resolve().parents[2]
    seen_ids, seen_names = set(), set()
    for a in anchors:
        require(isinstance(a, dict) and set(a) == {"id", "rva", "name", "provenance", "evidence"}, "anchors: bad fields")
        rva = parse_hex(a["rva"], "anchor.rva")
        require(a["id"] == f"{MODULE_ID}.fn.{hx(rva)}", "anchors: id/RVA mismatch")
        require(a["id"] not in seen_ids and a["name"] not in seen_names, "anchors: duplicate id or name")
        require(bool(a["name"].strip()) and bool(a["provenance"].strip()), "anchors: empty name or provenance")
        require(isinstance(a["evidence"], list) and len(a["evidence"]) >= 2, "anchors: expected test and vector evidence")
        seen_ids.add(a["id"]); seen_names.add(a["name"])
        for item in a["evidence"]:
            require(isinstance(item, dict) and set(item) == {"path", "size_bytes", "sha256"}, "anchors: bad evidence")
            relative = item["path"]
            require(isinstance(relative, str) and not Path(relative).is_absolute() and ".." not in Path(relative).parts,
                    "anchors: evidence path must be relative")
            source = workspace / relative
            require(source.is_file(), f"anchors: missing evidence {relative}")
            data = source.read_bytes()
            require(len(data) == item["size_bytes"] and hashlib.sha256(data).hexdigest() == item["sha256"],
                    f"anchors: evidence fingerprint mismatch {relative}")
    return document


def normalize(raw, binary, anchor_path=None):
    require(raw.is_dir(), f"raw directory not found: {raw}")
    require(binary.is_file(), f"native binary not found: {binary}")
    binary_bytes = binary.read_bytes()
    binary_md5 = hashlib.md5(binary_bytes, usedforsecurity=False).hexdigest()
    binary_sha = hashlib.sha256(binary_bytes).hexdigest()
    meta_rows = read_tsv(raw / "meta.tsv", ["key", "value"])
    meta = {key: value for key, value in meta_rows}
    require(len(meta) == len(meta_rows), "meta: duplicate key")
    require(meta.get("schema") == RAW_SCHEMA, "meta: unexpected raw schema")
    require(meta.get("program_name") == binary.name, "meta: program name differs from binary")
    require(meta.get("executable_md5") == binary_md5, "meta: Ghidra MD5 differs from binary")
    require(meta.get("executable_format") == "Portable Executable (PE)", "meta: unexpected executable format")
    require(meta.get("language") == "x86:LE:64:default", "meta: unexpected language")
    base = int(meta.get("image_base", ""), 16)
    require(base == 0x180000000, "meta: unexpected image base")

    blocks = []
    for row in read_tsv(raw / "memory_blocks.tsv",
                        ["start", "size", "name", "type", "initialized", "read", "write", "execute", "volatile"]):
        start = int(row[0], 16)
        size = int(row[1])
        require(start >= base and size > 0, "memory block outside image or empty")
        blocks.append({
            "name": row[2], "type": row[3], "rva": hx(start - base), "size_bytes": size,
            "initialized": bool_text(row[4], "block.initialized"), "read": bool_text(row[5], "block.read"),
            "write": bool_text(row[6], "block.write"), "execute": bool_text(row[7], "block.execute"),
            "volatile": bool_text(row[8], "block.volatile"),
        })
    require(len({b["rva"] for b in blocks}) == len(blocks), "memory blocks: duplicate start")
    blocks.sort(key=lambda b: parse_hex(b["rva"], "block.rva"))

    symbols_by_addr = {}
    raw_symbols = read_tsv(raw / "symbols.tsv",
                           ["address", "address_rva", "name", "type", "primary", "entrypoint", "flag_external", "source"])
    for row in raw_symbols:
        address = int(row[0], 16)
        require(int(row[1]) == address - base, "symbol: inconsistent RVA")
        require(row[3] in ("Function", "Label"), "symbol: unexpected type")
        require(not bool_text(row[6], "symbol.external"), "symbol: unexpected external flag")
        symbols_by_addr.setdefault(address, []).append({
            "name": row[2], "type": row[3], "primary": bool_text(row[4], "symbol.primary"),
            "entrypoint": bool_text(row[5], "symbol.entrypoint"), "source": row[7],
        })

    functions = []
    entries = set()
    for row in read_tsv(raw / "functions.tsv",
                        ["entry", "entry_rva", "name", "prototype", "external", "thunk",
                         "noreturn", "body_bytes", "thunk_target"]):
        entry = int(row[0], 16)
        rva = int(row[1])
        body = int(row[7])
        require(entry >= base and rva == entry - base and body > 0, "function: invalid address or body")
        require(entry not in entries, "function: duplicate entry")
        require(not bool_text(row[4], "function.external"), "function: unexpected external")
        entries.add(entry)
        names = symbols_by_addr.get(entry, [])
        function_symbols = [s for s in names if s["type"] == "Function"]
        require(len(function_symbols) == 1, "function: expected exactly one Function symbol at entry")
        all_names = sorted({s["name"] for s in names})
        require(row[2] in all_names, "function: primary name missing from symbols")
        target = None if row[8] == "-" else int(row[8], 16)
        functions.append({
            "id": f"{MODULE_ID}.fn.{hx(rva)}", "rva": hx(rva), "entry_va": hx(entry),
            "name": row[2], "prototype": row[3], "names": all_names,
            "entrypoint_aliases": sorted({s["name"] for s in names if s["entrypoint"]}),
            "public_decorated_exports": sorted({s["name"] for s in names if s["entrypoint"] and s["name"].startswith("?")}),
            "is_entrypoint_flagged": any(s["entrypoint"] for s in names),
            "method_named": any("::" in n for n in all_names),
            "thunk": bool_text(row[5], "function.thunk"), "thunk_target_va": None if target is None or target not in entries else hx(target),
            "external_thunk_target": None if target is None or target in entries else hx(target),
            "no_return": bool_text(row[6], "function.noreturn"), "body_bytes": body,
        })
    functions.sort(key=lambda f: parse_hex(f["rva"], "function.rva"))
    require(len(functions) == int(meta["function_count"]), "meta: function count mismatch")
    ghidra_function_count = len(functions)
    ghidra_entries = set(entries)
    for f in functions:
        require(((int(f["thunk_target_va"] is not None) + int(f["external_thunk_target"] is not None)) == 1) == f["thunk"],
                "function: thunk metadata mismatch")

    def block_at(address):
        for block in blocks:
            start = base + parse_hex(block["rva"], "block.rva")
            if start <= address < start + block["size_bytes"]:
                return block
        raise InventoryError(f"address {hx(address)} is outside recorded memory blocks")

    grouped = {address: items for address, items in symbols_by_addr.items() if address not in entries}
    entities = []
    for address in sorted(grouped):
        items = grouped[address]
        names = sorted({s["name"] for s in items})
        lower = [n.lower() for n in names]
        block = block_at(address)
        tags = []
        if any(n.endswith("::vftable") for n in lower):
            tags.append("vftable_label")
        if any(n.endswith("::vftable_meta_ptr") for n in lower):
            tags.append("vftable_meta_ptr_label")
        if any("vtable" in n for n in lower):
            tags.append("vtable_named")
        entities.append({
            "id": f"{MODULE_ID}.addr.{hx(address - base)}", "rva": hx(address - base), "address_va": hx(address),
            "names": names, "tags": tags, "region": block["name"], "in_executable_block": block["execute"],
            "entrypoint_flagged": any(s["entrypoint"] for s in items),
            "primary_names": sorted({s["name"] for s in items if s["primary"]}),
            "symbol_types": sorted({s["type"] for s in items}), "sources": sorted({s["source"] for s in items}),
        })
    require(sum(len(v) for v in grouped.values()) + sum(len(symbols_by_addr.get(a, [])) for a in entries) == len(raw_symbols),
            "symbols: accounting mismatch")

    slots = []
    seen_sites = set()
    for row in read_tsv(raw / "function_pointer_slots.tsv",
                        ["site", "site_rva", "value", "value_rva", "slot_index"]):
        site = int(row[0], 16)
        value = int(row[2], 16)
        require(site >= base and int(row[1]) == site - base and site not in seen_sites, "slot: bad or duplicate site")
        require(value in entries and int(row[3]) == value - base and int(row[4]) == value - base, "slot: bad target")
        block = block_at(site)
        require(not block["execute"] and block["initialized"], "slot: site is not initialized non-executable memory")
        seen_sites.add(site)
        slots.append({
            "id": f"{MODULE_ID}.fnptr.{hx(site - base)}", "rva": hx(site - base), "site_va": hx(site),
            "target_function_id": f"{MODULE_ID}.fn.{hx(value - base)}", "target_va": hx(value),
            "target_rva": hx(value - base), "region": block["name"],
        })
    slots.sort(key=lambda s: parse_hex(s["rva"], "slot.rva"))
    require(len(slots) == int(meta["function_pointer_slot_count"]), "meta: pointer slot count mismatch")

    anchor_records = []
    if anchor_path is not None:
        anchors = load_oracle_anchors(Path(anchor_path), binary_sha)
        for a in anchors["anchors"]:
            rva = parse_hex(a["rva"], "anchor.rva")
            entry = base + rva
            block = block_at(entry)
            require(block["execute"] and block["initialized"] and block["read"], "anchor: not initialized executable code")
            require(entry not in entries and entry not in grouped, "anchor: address already represented")
            require(not any(base + int(f["rva"], 16) <= entry < base + int(f["rva"], 16) + f["body_bytes"]
                            for f in functions), "anchor: inside an existing Ghidra function body")
            anchor_records.append({
                "id": a["id"], "rva": a["rva"], "entry_va": hx(entry), "name": a["name"],
                "prototype": None, "names": [a["name"]], "entrypoint_aliases": [], "public_decorated_exports": [],
                "is_entrypoint_flagged": False, "method_named": False, "thunk": False,
                "thunk_target_va": None, "external_thunk_target": None, "no_return": False,
                "body_bytes": None, "provenance": a["provenance"], "ghidra_defined": False,
                "evidence": a["evidence"],
            })
        functions.extend(anchor_records)
        functions.sort(key=lambda f: parse_hex(f["rva"], "function.rva"))

    document = {
        "schema": SCHEMA_V2 if anchor_path is not None else SCHEMA_V1,
        "module": {"id": MODULE_ID, "name": binary.name, "size_bytes": len(binary_bytes), "sha256": binary_sha,
                   "md5_ghidra": binary_md5, "format": meta["executable_format"], "language": meta["language"],
                   "image_base": hx(base)},
        "memory_blocks": blocks, "functions": functions, "address_entities": entities, "function_pointer_slots": slots,
    }
    document["summary"] = {
        "memory_blocks": len(blocks), "symbols": len(raw_symbols), "functions": len(functions),
        "thunk_functions": sum(f["thunk"] for f in functions),
        "thunks_to_inventory_functions": sum(f["thunk_target_va"] is not None for f in functions),
        "thunks_to_external_targets": sum(f["external_thunk_target"] is not None for f in functions),
        "entrypoint_flagged_functions": sum(f["is_entrypoint_flagged"] for f in functions),
        "public_decorated_exports": sum(len(f["public_decorated_exports"]) for f in functions),
        "method_named_functions": sum(f["method_named"] for f in functions),
        "address_entities": len(entities),
        "vftable_labels": sum("vftable_label" in e["tags"] for e in entities),
        "vftable_meta_ptr_labels": sum("vftable_meta_ptr_label" in e["tags"] for e in entities),
        "data_section_entities": sum(not e["in_executable_block"] for e in entities),
        "executable_section_nonentry_entities": sum(e["in_executable_block"] for e in entities),
        "function_pointer_slots": len(slots), "distinct_pointer_targets": len({s["target_function_id"] for s in slots}),
    }
    if anchor_path is not None:
        document["oracle_anchor_schema"] = ANCHOR_SCHEMA
        document["summary"].update({"ghidra_functions": ghidra_function_count,
                                    "oracle_anchored_functions": len(anchor_records)})
    return document


def diff_documents(before, after):
    changes = []
    require(before.get("schema") in ACCEPTED_SCHEMAS and after.get("schema") in ACCEPTED_SCHEMAS, "diff: unsupported schema")
    require(before.get("schema") == after.get("schema"), "diff: schemas differ")
    if before.get("module") != after.get("module"):
        changes.append({"code": "MODULE_CHANGED", "category": "module", "id": MODULE_ID})
    if before.get("summary") != after.get("summary"):
        changes.append({"code": "SUMMARY_CHANGED", "category": "summary", "id": MODULE_ID})
    if before.get("memory_blocks") != after.get("memory_blocks"):
        changes.append({"code": "MEMORY_BLOCKS_CHANGED", "category": "memory_blocks", "id": MODULE_ID})
    for key, prefix, category in (("functions", "FN", "function"), ("address_entities", "ADDR", "address_entity"),
                                  ("function_pointer_slots", "FNPTR", "function_pointer_slot")):
        left = {item["id"]: item for item in before.get(key, [])}
        right = {item["id"]: item for item in after.get(key, [])}
        require(len(left) == len(before.get(key, [])) and len(right) == len(after.get(key, [])), f"diff: duplicate {key} id")
        for ident in sorted(right.keys() - left.keys()):
            changes.append({"code": f"{prefix}_ADDED", "category": category, "id": ident})
        for ident in sorted(left.keys() - right.keys()):
            changes.append({"code": f"{prefix}_REMOVED", "category": category, "id": ident})
        for ident in sorted(left.keys() & right.keys()):
            if left[ident] != right[ident]:
                fields = sorted(k for k in left[ident].keys() | right[ident].keys() if left[ident].get(k) != right[ident].get(k))
                changes.append({"code": f"{prefix}_CHANGED", "category": category, "id": ident, "fields": fields})
    return changes


def load_manifest(path):
    try:
        value = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise InventoryError(f"cannot read manifest {path}: {exc}") from exc
    require(isinstance(value, dict) and value.get("schema") in ACCEPTED_SCHEMAS, "manifest: unsupported schema")
    for key in ("functions", "address_entities", "function_pointer_slots"):
        require(isinstance(value.get(key), list) and all(isinstance(i, dict) and "id" in i for i in value[key]), f"manifest: invalid {key}")
    return value


def emit_changes(changes, prefix):
    for item in changes:
        detail = item["id"] + (" fields=" + ",".join(item["fields"]) if "fields" in item else "")
        print(f"{prefix} {item['code']} {item['category']} {detail}")


def command_snapshot(args):
    doc = normalize(Path(args.raw), Path(args.binary), args.anchors)
    target = Path(args.output)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(canonical_bytes(doc))
    summary = doc["summary"]
    print("NATIVE_INVENTORY_SNAPSHOT_OK functions={} address_entities={} pointer_slots={} sha256={}".format(
        summary["functions"], summary["address_entities"], summary["function_pointer_slots"], fingerprint(doc)))
    return 0


def command_verify(args):
    baseline = load_manifest(args.baseline)
    candidate = normalize(Path(args.raw), Path(args.binary), args.anchors)
    changes = diff_documents(baseline, candidate)
    if args.report:
        report = {"schema": "vibra-native-inventory-diff-v1", "compatible": not changes,
                  "baseline_sha256": fingerprint(baseline), "candidate_sha256": fingerprint(candidate),
                  "difference_count": len(changes), "differences": changes}
        Path(args.report).write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    if changes:
        emit_changes(changes, "NATIVE_INVENTORY_DIFF")
        print(f"NATIVE_INVENTORY_FAIL differences={len(changes)}")
        return 1
    summary = candidate["summary"]
    print("NATIVE_INVENTORY_OK functions={} address_entities={} pointer_slots={} sha256={}".format(
        summary["functions"], summary["address_entities"], summary["function_pointer_slots"], fingerprint(candidate)))
    return 0


def command_diff(args):
    before = load_manifest(args.before)
    after = load_manifest(args.after)
    changes = diff_documents(before, after)
    if args.report:
        report = {"schema": "vibra-native-inventory-diff-v1", "compatible": not changes,
                  "baseline_sha256": fingerprint(before), "candidate_sha256": fingerprint(after),
                  "difference_count": len(changes), "differences": changes}
        Path(args.report).write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    if changes:
        emit_changes(changes, "NATIVE_INVENTORY_DIFF")
        print(f"NATIVE_INVENTORY_FAIL differences={len(changes)}")
        return 1
    print("NATIVE_INVENTORY_IDENTICAL sha256=" + fingerprint(before))
    return 0


def command_selftest(_args):
    base = {"schema": SCHEMA, "module": {"id": MODULE_ID}, "summary": {"functions": 1}, "memory_blocks": [],
            "functions": [{"id": "viengine-x64.fn.0x10", "prototype": "int f(void)", "body_bytes": 8}],
            "address_entities": [{"id": "viengine-x64.addr.0x100", "names": ["data"]}],
            "function_pointer_slots": [{"id": "viengine-x64.fnptr.0x200", "target_function_id": "viengine-x64.fn.0x10"}]}
    require(diff_documents(base, copy.deepcopy(base)) == [], "selftest: unchanged rejected")
    expected = {
        "FN_ADDED": lambda d: d["functions"].append({"id": "viengine-x64.fn.0x20"}),
        "FN_REMOVED": lambda d: d["functions"].pop(),
        "FN_CHANGED": lambda d: d["functions"][0].update(prototype="void f(void)"),
        "ADDR_ADDED": lambda d: d["address_entities"].append({"id": "viengine-x64.addr.0x101"}),
        "ADDR_REMOVED": lambda d: d["address_entities"].clear(),
        "ADDR_CHANGED": lambda d: d["address_entities"][0]["names"].append("alias"),
        "FNPTR_ADDED": lambda d: d["function_pointer_slots"].append({"id": "viengine-x64.fnptr.0x208"}),
        "FNPTR_REMOVED": lambda d: d["function_pointer_slots"].clear(),
        "FNPTR_CHANGED": lambda d: d["function_pointer_slots"][0].update(target_function_id="viengine-x64.fn.0x30"),
    }
    for code, mutate in expected.items():
        candidate = copy.deepcopy(base)
        mutate(candidate)
        codes = [c["code"] for c in diff_documents(base, candidate)]
        require(code in codes, f"selftest: {code} not reported")
    bad = copy.deepcopy(base)
    bad["functions"].append(copy.deepcopy(bad["functions"][0]))
    try:
        diff_documents(base, bad)
    except InventoryError:
        pass
    else:
        raise InventoryError("selftest: duplicate ID accepted")
    print(f"NATIVE_INVENTORY_SELFTEST_OK unchanged_accepted=true mutation_kinds={len(expected)} duplicate_id_rejected=true")
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("snapshot")
    p.add_argument("--raw", required=True)
    p.add_argument("--binary", required=True)
    p.add_argument("--output", required=True)
    p.add_argument("--anchors", help="optional oracle anchor JSON; produces v2")
    p.set_defaults(func=command_snapshot)
    p = sub.add_parser("verify")
    p.add_argument("--raw", required=True)
    p.add_argument("--binary", required=True)
    p.add_argument("--baseline", required=True)
    p.add_argument("--report")
    p.add_argument("--anchors", help="optional oracle anchor JSON for v2 verification")
    p.set_defaults(func=command_verify)
    p = sub.add_parser("diff")
    p.add_argument("--before", required=True)
    p.add_argument("--after", required=True)
    p.add_argument("--report")
    p.set_defaults(func=command_diff)
    p = sub.add_parser("selftest")
    p.set_defaults(func=command_selftest)
    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except (InventoryError, OSError) as exc:
        print(f"NATIVE_INVENTORY_ERROR {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
