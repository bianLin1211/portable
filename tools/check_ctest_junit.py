#!/usr/bin/env python3
"""Fail closed when CTest's JUnit report does not contain the expected passing suite."""

from __future__ import annotations

import argparse
from pathlib import Path
import sys
import xml.etree.ElementTree as ET


def check_report(junit: Path, expected: int) -> dict[str, int]:
    if expected < 1:
        raise ValueError("expected test count must be positive")
    root = ET.parse(junit).getroot()
    if root.tag != "testsuite":
        raise ValueError("JUnit root must be a CTest testsuite")
    try:
        tests = int(root.attrib["tests"])
        failures = int(root.attrib["failures"])
        # CTest's JUnit writer records failures, disabled and skipped counts;
        # unlike many JUnit producers it does not emit an "errors" attribute.
        errors = int(root.attrib.get("errors", "0"))
        disabled = int(root.attrib.get("disabled", "0"))
        skipped = int(root.attrib.get("skipped", "0"))
    except (KeyError, ValueError) as exc:
        raise ValueError("JUnit report lacks valid CTest counters") from exc
    if (tests != expected or failures != 0 or errors != 0 or disabled != 0
            or skipped != 0):
        raise ValueError(
            f"unexpected CTest result: tests={tests} expected={expected} "
            f"failures={failures} errors={errors} disabled={disabled} "
            f"skipped={skipped}"
        )
    cases = root.findall("testcase")
    if len(cases) != expected:
        raise ValueError(f"JUnit testcase count {len(cases)} differs from {expected}")
    names: set[str] = set()
    for case in cases:
        name = case.attrib.get("name", "")
        if (not name or name in names or case.attrib.get("status") != "run"
                or any(case.find(tag) is not None for tag in ("failure", "error", "skipped"))):
            raise ValueError("JUnit contains a duplicate, unnamed, non-running, failed, errored, or skipped case")
        names.add(name)
    return {"tests": tests, "failures": failures, "errors": errors,
            "disabled": disabled, "skipped": skipped}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--junit", type=Path, required=True)
    parser.add_argument("--expected", type=int, required=True)
    args = parser.parse_args(argv)
    try:
        counts = check_report(args.junit, args.expected)
    except (OSError, ET.ParseError, ValueError) as exc:
        print(f"CI_JUNIT_ERROR {exc}", file=sys.stderr)
        return 1
    print(
        "CI_JUNIT_OK "
        f"tests={counts['tests']} failures={counts['failures']} "
        f"errors={counts['errors']} disabled={counts['disabled']} "
        f"skipped={counts['skipped']}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
