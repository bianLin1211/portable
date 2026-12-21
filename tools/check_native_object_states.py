#!/usr/bin/env python3
"""Build and verify per-object evidence states for the fixed native inventory."""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1].parent
INVENTORY = ROOT / "portable/native_inventory/viengine_x64_v2.json"
REGISTRY = ROOT / "portable/coverage/native_object_evidence_v2.json"
STATES = ROOT / "portable/native_inventory/object_states_v2.json"
SCHEMA = "vibra-native-object-states-v2"
INPUT_SCHEMA = "vibra-native-object-evidence-input-v2"
INVENTORY_SCHEMA = "vibra-native-inventory-v2"
INVENTORY_SHA256 = "211038f564aec14ad8b00bd27565f304d8c78b3f878feeef282a9dd68938bda2"
STATUS_LABELS = {"verified": "已验证", "partial": "部分验证", "not_started": "未开始", "excluded": "明确排除"}
RULE_BASES = (
    "R-PARTIAL-DOMAIN",
    "R-NOT-STARTED-FUNCTION",
    "R-NOT-STARTED-DATA",
    "R-EXCLUDED-THUNK",
    "R-EXCLUDED-VTABLE",
    "R-EXCLUDED-CODE-LABEL",
    "R-EXCLUDED-METADATA",
    "R-EXCLUDED-FNPTR-SLOT",
)
METADATA_REGIONS = ("Headers", "tdb", ".rsrc", ".pdata", ".reloc")


class StateError(ValueError):
    pass


def need(ok, message):
    if not ok:
        raise StateError(message)


def encoded(doc):
    return (json.dumps(doc, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode("utf-8")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def load_inventory(path):
    data = Path(path).read_bytes()
    need(sha(data) == INVENTORY_SHA256, "inventory raw-byte SHA-256 is not the pinned v2")
    doc = json.loads(data.decode("utf-8"))
    need(doc.get("schema") == INVENTORY_SCHEMA, "inventory schema mismatch")
    return doc


def indexed(inventory):
    return ({item["id"]: item for item in inventory["functions"]},
            {item["id"]: item for item in inventory["address_entities"]},
            {item["id"]: item for item in inventory["function_pointer_slots"]})


def validate_rule_table(doc):
    table = doc.get("rule_definitions")
    need(isinstance(table, dict) and set(table) == set(RULE_BASES), "rule definitions differ from supported set")
    for basis, rule in table.items():
        need(rule.get("status") in STATUS_LABELS, f"{basis}: invalid status")
        need(isinstance(rule.get("reason"), str) and rule["reason"].strip(), f"{basis}: missing reason")
        need(isinstance(rule.get("evidence"), list) and rule["evidence"], f"{basis}: missing evidence")
    need(table["R-PARTIAL-DOMAIN"]["status"] == "partial", "partial rule has wrong status")
    need(table["R-NOT-STARTED-FUNCTION"]["status"] == "not_started", "function rule has wrong status")
    need(table["R-NOT-STARTED-DATA"]["status"] == "not_started", "data rule has wrong status")
    for basis in RULE_BASES[3:]:
        need(table[basis]["status"] == "excluded", f"{basis}: exclusion status expected")


def select_basis(kind, obj):
    if kind == "function":
        return "R-EXCLUDED-THUNK" if obj["thunk"] else "R-NOT-STARTED-FUNCTION"
    if kind == "address_entity":
        if "vftable_label" in obj["tags"] or "vftable_meta_ptr_label" in obj["tags"] or "vtable_named" in obj["tags"]:
            return "R-EXCLUDED-VTABLE"
        if obj["in_executable_block"]:
            return "R-EXCLUDED-CODE-LABEL"
        if obj["region"] in METADATA_REGIONS:
            return "R-EXCLUDED-METADATA"
        return "R-NOT-STARTED-DATA"
    if kind == "function_pointer_slot":
        return "R-EXCLUDED-FNPTR-SLOT"
    raise StateError(f"unknown object kind: {kind}")


def check_paths(root, paths, label):
    need(isinstance(paths, list) and paths, f"{label}: evidence must be nonempty")
    for value in paths:
        need(isinstance(value, str) and value and "\\" not in value and ":" not in value and ".." not in value.split("/"),
             f"{label}: unsafe evidence path")
        need((root / value).is_file(), f"{label}: evidence does not exist: {value}")


def build(inventory, registry, root=ROOT):
    need(registry.get("schema") == INPUT_SCHEMA, "registry schema mismatch")
    need(registry.get("inventory_sha256") == INVENTORY_SHA256, "registry inventory hash mismatch")
    need(registry.get("status_labels") == STATUS_LABELS, "registry status vocabulary mismatch")
    validate_rule_table(registry)
    for basis, rule in registry["rule_definitions"].items():
        check_paths(root, rule["evidence"], basis)
    functions, entities, slots = indexed(inventory)
    need(not set(functions) & set(entities) and not set(functions) & set(slots) and not set(entities) & set(slots), "inventory ID collision")
    partial = registry.get("partial")
    need(isinstance(partial, list), "registry partial must be a list")
    overrides = {}
    for item in partial:
        ident = item.get("id")
        need(isinstance(ident, str) and ident not in overrides, "partial: missing or duplicate object id")
        if ident in functions:
            actual = functions[ident]
            need(actual["rva"] == item.get("rva") and not actual["thunk"], f"{ident}: partial function mismatch")
        elif ident in entities:
            actual = entities[ident]
            need(actual["rva"] == item.get("rva") and actual["in_executable_block"], f"{ident}: partial entity mismatch")
        else:
            raise StateError(f"{ident}: partial object not in inventory")
        need(isinstance(item.get("mapped_to"), str) and item["mapped_to"].strip(), f"{ident}: missing mapped_to")
        check_paths(root, item.get("evidence"), ident)
        override = {
            "status": "partial", "basis": "R-PARTIAL-DOMAIN", "mapped_to": item["mapped_to"],
            "evidence": sorted(set(registry["rule_definitions"]["R-PARTIAL-DOMAIN"]["evidence"] + item["evidence"])),
        }
        if actual.get("ghidra_defined") is False:
            bound = actual.get("evidence")
            need(isinstance(bound, list) and bound, f"{ident}: oracle anchor missing bound evidence")
            check_paths(root, [row["path"] for row in bound], ident + " oracle anchor")
            override["evidence"] = sorted(set(override["evidence"]) | {row["path"] for row in bound})
            override["native_provenance"] = actual["provenance"]
            override["native_anchor_evidence"] = bound
        overrides[ident] = override
    objects = []
    for kind, mapping in (("function", functions), ("address_entity", entities), ("function_pointer_slot", slots)):
        for ident in sorted(mapping):
            if ident in overrides:
                row = {"id": ident, **overrides[ident]}
            else:
                basis = select_basis(kind, mapping[ident])
                row = {"id": ident, "status": registry["rule_definitions"][basis]["status"], "basis": basis}
            row["kind"] = kind
            objects.append(row)
    objects.sort(key=lambda row: row["id"])
    need(len(objects) == len(functions) + len(entities) + len(slots), "object count mismatch")
    unanchored = registry.get("unanchored_native_evidence")
    need(isinstance(unanchored, list), "unanchored evidence must be a list")
    seen_missing = set()
    for item in unanchored:
        rva = item.get("rva")
        need(isinstance(rva, str) and rva.startswith("0x") and rva not in seen_missing, "unanchored: duplicate/invalid RVA")
        seen_missing.add(rva)
        target = int(rva, 16)
        need(all(int(o["rva"], 16) != target for o in functions.values()), f"{rva}: already a function object")
        need(all(int(o["rva"], 16) != target for o in entities.values()), f"{rva}: already an address object")
        need(isinstance(item.get("mapped_to"), str) and item["mapped_to"].strip(), f"{rva}: missing mapped_to")
        need(isinstance(item.get("finding"), str) and item["finding"].strip(), f"{rva}: missing finding")
        check_paths(root, item.get("evidence"), rva)
    counts = {status: sum(o["status"] == status for o in objects) for status in STATUS_LABELS}
    return {
        "schema": SCHEMA, "inventory_schema": INVENTORY_SCHEMA, "inventory_sha256": INVENTORY_SHA256,
        "status_labels": STATUS_LABELS, "rule_definitions": registry["rule_definitions"],
        "summary": {"objects": len(objects), **counts, "unanchored_evidence_sites": len(unanchored)},
        "objects": objects, "unanchored_native_evidence": sorted(unanchored, key=lambda x: int(x["rva"], 16)),
    }


def check_document(states, expected):
    need(isinstance(states, dict) and states.get("schema") == SCHEMA, "states schema mismatch")
    need(states.get("inventory_sha256") == INVENTORY_SHA256, "states inventory hash mismatch")
    lines = []
    if states != expected:
        left = {o.get("id"): o for o in states.get("objects", []) if isinstance(o, dict)}
        right = {o["id"]: o for o in expected["objects"]}
        if states.get("objects") and len(left) != len(states["objects"]):
            lines.append("OBJECT_ID_DUPLICATE_OR_INVALID")
        for ident in sorted(right.keys() - left.keys()):
            lines.append("OBJECT_STATE_MISSING " + ident)
        for ident in sorted(left.keys() - right.keys()):
            lines.append("OBJECT_STATE_EXTRA " + ident)
        for ident in sorted(left.keys() & right.keys()):
            if left[ident] != right[ident]:
                lines.append("OBJECT_STATE_CHANGED " + ident)
        for key in states.keys() | expected.keys():
            if key != "objects" and states.get(key) != expected.get(key):
                lines.append("STATE_METADATA_CHANGED " + key)
        if not lines:
            lines.append("STATE_CANONICAL_MISMATCH")
    return lines


def selftest():
    root = Path(__file__).resolve().parent
    inv = {"schema": INVENTORY_SCHEMA,
           "functions": [{"id": "viengine-x64.fn.0x10", "rva": "0x10", "thunk": False},
                         {"id": "viengine-x64.fn.0x18", "rva": "0x18", "thunk": False},
                         {"id": "viengine-x64.fn.0x20", "rva": "0x20", "thunk": True}],
           "address_entities": [{"id": "viengine-x64.addr.0x100", "rva": "0x100", "tags": ["vftable_label"], "in_executable_block": False, "region": ".rdata"},
                                {"id": "viengine-x64.addr.0x200", "rva": "0x200", "tags": [], "in_executable_block": True, "region": ".text"}],
           "function_pointer_slots": [{"id": "viengine-x64.fnptr.0x300", "rva": "0x300"}]}
    # Synthetic registry uses the real documentation file only as an existing evidence path.
    rules = {"R-PARTIAL-DOMAIN": {"status": "partial", "reason": "bounded evidence", "evidence": ["portable/NATIVE_INVENTORY.md"]},
             "R-NOT-STARTED-FUNCTION": {"status": "not_started", "reason": "not assessed", "evidence": ["portable/NATIVE_INVENTORY.md"]},
             "R-NOT-STARTED-DATA": {"status": "not_started", "reason": "not assessed", "evidence": ["portable/NATIVE_INVENTORY.md"]},
             "R-EXCLUDED-THUNK": {"status": "excluded", "reason": "thunk", "evidence": ["portable/NATIVE_INVENTORY.md"]},
             "R-EXCLUDED-VTABLE": {"status": "excluded", "reason": "vftable", "evidence": ["portable/NATIVE_INVENTORY.md"]},
             "R-EXCLUDED-CODE-LABEL": {"status": "excluded", "reason": "label", "evidence": ["portable/NATIVE_INVENTORY.md"]},
             "R-EXCLUDED-METADATA": {"status": "excluded", "reason": "metadata", "evidence": ["portable/NATIVE_INVENTORY.md"]},
             "R-EXCLUDED-FNPTR-SLOT": {"status": "excluded", "reason": "dispatch slot", "evidence": ["portable/NATIVE_INVENTORY.md"]}}
    reg = {"schema": INPUT_SCHEMA, "inventory_sha256": INVENTORY_SHA256, "status_labels": STATUS_LABELS, "rule_definitions": rules,
           "partial": [{"id": "viengine-x64.fn.0x10", "rva": "0x10", "mapped_to": "leaf", "evidence": ["portable/NATIVE_INVENTORY.md"]}],
           "unanchored_native_evidence": [{"rva": "0x30", "mapped_to": "reported leaf", "finding": "not in synthetic inventory", "evidence": ["portable/NATIVE_INVENTORY.md"]}]}
    doc = build(inv, reg, root.parent.parent)
    need(doc["summary"] == {"objects": 6, "verified": 0, "partial": 1, "not_started": 1, "excluded": 4, "unanchored_evidence_sites": 1}, "selftest: counts wrong")
    need(check_document(copy.deepcopy(doc), doc) == [], "selftest: unchanged rejected")
    bad_cases = []
    partial_row = next(o for o in doc["objects"] if o["status"] == "partial")
    plain_row = next(o for o in doc["objects"] if o["status"] == "not_started")
    for label, mutate in (
        ("missing", lambda d: d["objects"].pop(0)),
        ("extra", lambda d: d["objects"].append({"id": "viengine-x64.fn.0x999", "kind": "function", "status": "not_started", "basis": "R-NOT-STARTED-FUNCTION"})),
        ("duplicate", lambda d: d["objects"].append(copy.deepcopy(d["objects"][0]))),
        ("status", lambda d: next(o for o in d["objects"] if o["id"] == partial_row["id"]).update(status="verified")),
        ("evidence", lambda d: next(o for o in d["objects"] if o["id"] == partial_row["id"])["evidence"].append("portable/does-not-exist.txt")),
        ("basis", lambda d: next(o for o in d["objects"] if o["id"] == plain_row["id"]).update(basis="R-NOT-STARTED-DATA")),
        ("unanchored", lambda d: d["unanchored_native_evidence"].clear()),
    ):
        bad = copy.deepcopy(doc)
        mutate(bad)
        need(check_document(bad, doc), f"selftest {label}: mutation accepted")
        bad_cases.append(label)
    try:
        check_paths(root.parent.parent, ["portable/does-not-exist.txt"], "selftest")
    except StateError:
        pass
    else:
        raise StateError("selftest: nonexistent evidence accepted")
    need(len(bad_cases) == 7, "selftest: case count")
    print(f"NATIVE_OBJECT_STATES_SELFTEST_OK unchanged_accepted=true rejected_mutations={len(bad_cases)} status_vocabulary=4 invalid_status_rejected=true")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inventory", type=Path, default=INVENTORY)
    parser.add_argument("--registry", type=Path, default=REGISTRY)
    parser.add_argument("--states", type=Path, default=STATES)
    parser.add_argument("--write", action="store_true", help="regenerate --states from inventory and registry")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    try:
        if args.selftest:
            selftest()
            return 0
        inventory = load_inventory(args.inventory)
        registry = json.loads(args.registry.read_text(encoding="utf-8"))
        expected = build(inventory, registry)
        data = encoded(expected)
        if args.write:
            need(args.states.resolve() not in (args.inventory.resolve(), args.registry.resolve()), "output would overwrite an input")
            args.states.write_bytes(data)
            action = "WRITTEN"
        else:
            actual_data = args.states.read_bytes()
            actual = json.loads(actual_data.decode("utf-8"))
            differences = check_document(actual, expected)
            if differences or actual_data != data:
                for item in differences or ["STATES_FILE_NOT_CANONICAL"]:
                    print("NATIVE_OBJECT_STATES_DIFF " + item)
                print(f"NATIVE_OBJECT_STATES_FAIL differences={len(differences) if differences else 1}")
                return 1
            action = "OK"
        s = expected["summary"]
        print(f"NATIVE_OBJECT_STATES_{action} objects={s['objects']} verified={s['verified']} partial={s['partial']} not_started={s['not_started']} excluded={s['excluded']} unanchored_evidence={s['unanchored_evidence_sites']} sha256={sha(data)}")
        return 0
    except (StateError, OSError, json.JSONDecodeError, UnicodeDecodeError) as exc:
        print(f"NATIVE_OBJECT_STATES_ERROR {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
