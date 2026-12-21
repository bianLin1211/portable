"""Differential check of the portable primary measurement XML formatter.

The frozen native M document captured in R41 supplies only input data: its
three primary groups' numeric tokens and ids. Our validator writes a minimal
document containing those groups. Its serialized groups must be byte-exact
against the corresponding native fragment, and its complete output must pass
the independently frozen basic XML contract for the observed-50-id profile.
No vendor DLL is called and no production measurement is claimed here.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "portable" / "tools"
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))
import native_basic_xml_contract  # noqa: E402

DEFAULT_NATIVE = ROOT / "analysis" / "native_report_r41" / "native_M.xml"
DEFAULT_VALIDATOR = ROOT / "portable" / "build" / "Release" / "validate_measurement_xml_export.exe"
DEFAULT_OUTPUT = ROOT / "analysis" / "measurement_xml_export_r46_compare.json"
NATIVE_SHA = "25de871dd2735b512f2e26015b259e301e4ced6eca4196bdca1c3e7fc4cb003b"
PREFIX = b'<?xml version="1.0" encoding="UTF-8"?>\r\n<stat>\n'
SUFFIX = b"</stat>\n"
FIELDS = ("M", "S", "Vi", "BMin", "CMin", "BMax", "CMax")


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def token(node: ET.Element) -> str:
    if node.text is None or not node.text.strip():
        raise ValueError(f"missing text in {node.tag}")
    return node.text.strip()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path, default=DEFAULT_NATIVE)
    parser.add_argument("--validator", type=Path, default=DEFAULT_VALIDATOR)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    native = args.native.read_bytes()
    if sha(native) != NATIVE_SHA:
        raise SystemExit("frozen native M capture hash changed")
    validator = args.validator.read_bytes()
    root = ET.fromstring(native)
    if root.tag != "stat" or not native.startswith(PREFIX):
        raise SystemExit("unexpected native M root or prefix")
    lines = ["150"]
    tokens_checked = 0
    ids: list[str] = []
    nonempty_titles: list[dict] = []
    per_group: list[dict] = []
    for group_name in ("M", "M1", "M2"):
        group = root.find(group_name)
        if group is None or len(group) != 50:
            raise SystemExit(f"native {group_name} is not fifty rows")
        for index, item in enumerate(group):
            if item.tag != "item" or [child.tag for child in item] != ["title", *FIELDS, "id"]:
                raise SystemExit(f"unexpected native child sequence in {group_name}[{index}]")
            title_node = item.find("title")
            if len(title_node) != 0:
                raise SystemExit("native title unexpectedly has child elements")
            title = title_node.text or ""
            if title == "-" or any(ch.isspace() for ch in title):
                raise SystemExit("native title is outside this fixed batch adapter")
            values = [token(item.find(field)) for field in FIELDS]
            identifier = token(item.find("id"))
            lines.append(" ".join([*values, title or "-", identifier]))
            tokens_checked += len(values)
            ids.append(identifier)
            if title:
                nonempty_titles.append({"group": group_name, "index": index, "text": title})
        per_group.append({"group": group_name, "items": len(group), "numeric_fields": len(group) * len(FIELDS)})
    native_groups_start = native.index(b"\t<M>\n")
    native_groups_end = native.index(b"\t<FH>")
    if native_groups_start != len(PREFIX) or native_groups_end <= native_groups_start:
        raise SystemExit("native primary group boundaries are unexpected")
    native_groups = native[native_groups_start:native_groups_end]
    completed = subprocess.run([str(args.validator), "--stdin-tsv-50"],
                               input=("\n".join(lines) + "\n").encode("ascii"),
                               capture_output=True, check=False)
    if completed.returncode != 0:
        print(completed.stderr.decode("utf-8", "replace"), file=sys.stderr)
        raise SystemExit(f"validator failed with exit code {completed.returncode}")
    expected_stderr = b"documents=1 items=50 numeric_fields=1050\r\n"
    if completed.stderr != expected_stderr:
        raise SystemExit(f"unexpected validator stderr: {completed.stderr!r}")
    emitted = completed.stdout
    expected_structure = PREFIX + native_groups + SUFFIX
    has_framing = emitted.startswith(PREFIX) and emitted.endswith(SUFFIX)
    emitted_groups = emitted[len(PREFIX):-len(SUFFIX)] if has_framing else b""
    groups_equal = has_framing and emitted_groups == native_groups
    try:
        profile, contract_summary = native_basic_xml_contract.inspect_m(emitted, "observed-50-id")
        contract_error = None
    except native_basic_xml_contract.ContractError as error:
        profile, contract_summary, contract_error = None, None, str(error)
    report = {
        "schema": "vibra.measurement-xml-export-compare/v1",
        "purpose": "Read-only differential of the portable primary-group _M formatter against the R41 native capture; the emitted buffer comes from our validator and is not copied from the native file.",
        "native_input": {
            "path": "analysis/native_report_r41/native_M.xml", "bytes": len(native), "sha256": sha(native),
            "root": "stat", "groups": per_group, "numeric_tokens_fed": tokens_checked,
            "ids_fed": len(ids), "ids_unique": len(set(ids)),
            "empty_titles": len(ids) - len(nonempty_titles), "nonempty_titles": nonempty_titles,
            "primary_group_bytes": len(native_groups), "primary_group_sha256": sha(native_groups),
            "auxiliary_sections_not_compared": [child.tag for child in root[3:]],
        },
        "validator": {"path": "portable/build/Release/validate_measurement_xml_export.exe",
                      "bytes": len(validator), "sha256": sha(validator)},
        "comparison": {
            "emitted_bytes": len(emitted), "emitted_sha256": sha(emitted),
            "expected_minimal_bytes": len(expected_structure), "expected_minimal_sha256": sha(expected_structure),
            "prefix_native_style": emitted.startswith(PREFIX), "suffix_minimal_stat_close": emitted.endswith(SUFFIX),
            "emitted_group_bytes": len(emitted_groups), "emitted_group_sha256": sha(emitted_groups),
            "primary_groups_byte_exact": groups_equal,
            "minimal_document_matches_constructed_expected": emitted == expected_structure,
            "whole_native_file_equal": emitted == native,
            "whole_file_difference_explained_by_omitted_auxiliary_sections": emitted == expected_structure and emitted != native,
        },
        "frozen_basic_contract": {"profile": profile, "error": contract_error, "summary": contract_summary},
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    ok = (groups_equal and emitted == expected_structure and profile == "observed-50-id" and
          contract_summary["numeric_fields_checked"] == 1050 and emitted != native)
    print(("OK " if ok else "FAIL ") +
          f"vibra.measurement-xml-export-compare/v1 items=150 numeric_fields=1050 "
          f"native_group_bytes={len(native_groups)} emitted_group_bytes={len(emitted_groups)} "
          f"groups_byte_exact={str(groups_equal).lower()} profile={profile} minimal_bytes={len(emitted)} "
          f"whole_native_equal={str(emitted == native).lower()} validator_sha256={sha(validator)}")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
