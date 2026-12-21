#!/usr/bin/env python3
"""Local and hosted-CI entry point for the portable library's compile gate.

Only the Python standard library is used.  The Windows profile starts from
empty build directories, compiles library and numeric validators with warnings
as errors, and requires CTest to run the expected number of tests.  It does
not load the vendor DLL, execute QEMU, or publish a release package.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
from typing import Any


STATIC_CTEST_COUNT = 63
SHARED_CTEST_COUNT = 59
LIBRARY_SOURCE_COUNT = 35
VALIDATOR_COUNT = 63
HEADER_COUNT = 36
STANDARD_HEADERS = {
    "algorithm", "array", "cfloat", "climits", "cmath", "cstddef",
    "cstdint", "cstdlib", "cstring", "limits", "memory", "new", "optional",
    "stdexcept", "utility", "vector", "stddef.h", "stdint.h",
}


class GateFailure(RuntimeError):
    """A required build, static check, or numerical regression failed."""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def source_policy(portable: Path) -> dict[str, Any]:
    """Check manifest completeness and the library's include boundary."""
    cmake_path = portable / "CMakeLists.txt"
    cmake = cmake_path.read_text(encoding="utf-8")
    lib_match = re.search(
        r"add_library\s*\(\s*vibra_portable\s+(?:STATIC\s+)?((?:\s*src/[A-Za-z0-9_]+\.cpp)+)\s*\)",
        cmake,
        re.S,
    )
    if not lib_match:
        raise GateFailure("cannot parse the vibra_portable source manifest")
    listed = re.findall(r"src/[A-Za-z0-9_]+\.cpp", lib_match.group(1))
    actual = sorted("src/" + path.name for path in (portable / "src").glob("*.cpp"))
    if len(listed) != len(set(listed)):
        raise GateFailure("duplicate library source in CMakeLists.txt")
    if sorted(listed) != actual:
        raise GateFailure("CMakeLists.txt library sources differ from portable/src")
    if len(actual) != LIBRARY_SOURCE_COUNT:
        raise GateFailure(f"library source count {len(actual)} != {LIBRARY_SOURCE_COUNT}")
    if re.search(r"target_link_libraries\s*\(\s*vibra_portable\b", cmake):
        raise GateFailure("vibra_portable must not acquire an external link dependency")

    validator_pairs = re.findall(
        r"add_executable\s*\(\s*(validate_[A-Za-z0-9_]+)\s+(tests/[A-Za-z0-9_]+\.cpp)\s*\)",
        cmake,
    )
    targets = [name for name, _ in validator_pairs]
    if len(targets) != len(set(targets)) or len(targets) != VALIDATOR_COUNT:
        raise GateFailure(f"validator target manifest count is not {VALIDATOR_COUNT}")
    validator_sources = {source for _, source in validator_pairs}
    actual_validators = sorted("tests/" + path.name for path in (portable / "tests").glob("validate_*.cpp"))
    if sorted(validator_sources) != actual_validators:
        raise GateFailure("CMakeLists.txt validator sources differ from portable/tests")

    registrations = re.findall(
        r"add_test\s*\(\s*NAME\s+([A-Za-z0-9_]+)\s+COMMAND\s+(validate_[A-Za-z0-9_]+)",
        cmake,
        re.S,
    )
    test_names = [name for name, _ in registrations]
    registered_targets = {target for _, target in registrations}
    if len(test_names) != len(set(test_names)):
        raise GateFailure("duplicate CTest name in CMakeLists.txt")
    if len(registrations) != VALIDATOR_COUNT or registered_targets != set(targets):
        raise GateFailure("CTest/validator registration is incomplete")

    headers = sorted((portable / "include" / "vibra").glob("*.hpp"))
    headers += sorted((portable / "include" / "vibra").glob("*.h"))
    if len(headers) != HEADER_COUNT:
        raise GateFailure(f"public header count {len(headers)} != {HEADER_COUNT}")
    library_files = [portable / source for source in actual]
    library_files += [portable / "src" / path.name for path in sorted((portable / "src").glob("*.hpp"))]
    library_files += headers
    includes: set[str] = set()
    for path in sorted(set(library_files)):
        text = path.read_text(encoding="utf-8")
        for include in re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', text, re.M):
            includes.add(include)
            if include.startswith("vibra/"):
                if include.removeprefix("vibra/") not in {header.name for header in headers}:
                    raise GateFailure(f"missing internal header {include} in {path.name}")
            elif include in STANDARD_HEADERS:
                continue
            elif path.name == "platform_clock.cpp" and include in {"Windows.h", "time.h"}:
                continue
            else:
                raise GateFailure(f"disallowed library include {include} in {path.name}")
        if re.search(r"#\s*pragma\s+comment\s*\(\s*lib\b", text, re.I):
            raise GateFailure(f"compiler auto-link directive in {path.name}")

    files = [cmake_path] + [portable / source for source in actual] + headers
    return {
        "schema": "vibra_portable.ci-source-policy.v1",
        "library_sources": len(actual),
        "public_headers": len(headers),
        "validators": len(targets),
        "registered_tests": len(registrations),
        "includes": sorted(includes),
        "cmake_sha256": sha256_file(cmake_path),
        "source_and_header_manifest_sha256": hashlib.sha256(
            "".join(f"{sha256_file(path)}  {path.relative_to(portable).as_posix()}\n" for path in files).encode("utf-8")
        ).hexdigest(),
        "policy": [
            "complete CMake source/validator/test registration",
            "standard C++ and vibra includes only; Windows.h/time.h only in platform_clock.cpp",
            "no target_link_libraries on vibra_portable and no #pragma comment(lib)",
        ],
    }


def ctest_result(output: str) -> tuple[int, int, int]:
    """Extract (percent, failed, total) and reject absent/contradictory summaries."""
    found = re.findall(r"(\d+)% tests passed,\s*(\d+) tests failed out of\s*(\d+)", output)
    if len(found) != 1:
        raise GateFailure(f"expected one CTest summary, found {len(found)}")
    percent, failed, total = map(int, found[0])
    if not (0 <= percent <= 100 and 0 <= failed <= total):
        raise GateFailure("invalid CTest summary values")
    return percent, failed, total


class Journal:
    def __init__(self, output: Path) -> None:
        self.output = output
        self.log_dir = output / "logs"
        self.log_dir.mkdir(parents=True, exist_ok=True)
        self.stages: list[dict[str, Any]] = []

    def run(self, name: str, argv: list[str], timeout: int) -> tuple[int, str]:
        started = time.monotonic()
        env = os.environ.copy()
        env["VSLANG"] = "1033"
        env["PYTHONIOENCODING"] = "utf-8"
        try:
            proc = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  timeout=timeout, env=env, check=False)
            exit_code = proc.returncode
            output = proc.stdout.decode("utf-8", "replace")
        except (OSError, subprocess.TimeoutExpired) as exc:
            exit_code = 124 if isinstance(exc, subprocess.TimeoutExpired) else 127
            output = f"CI_EXECUTION_ERROR {type(exc).__name__}: {exc}\n"
        elapsed = round(time.monotonic() - started, 3)
        (self.log_dir / f"{name}.log").write_text(output, encoding="utf-8", newline="\n")
        record = {"name": name, "argv": argv, "exit_code": exit_code, "seconds": elapsed}
        self.stages.append(record)
        print(f"CI_STAGE name={name} exit_code={exit_code} seconds={elapsed}", flush=True)
        return exit_code, output


def selftest() -> None:
    sample_ok = "100% tests passed, 0 tests failed out of 59\n"
    sample_bad = "98% tests passed, 1 tests failed out of 59\n"
    assert ctest_result(sample_ok) == (100, 0, 59)
    assert ctest_result(sample_bad)[1:] == (1, 59)
    for invalid in ("", sample_ok + sample_ok, "100% tests passed, 1 tests failed out of 0"):
        try:
            ctest_result(invalid)
        except GateFailure:
            pass
        else:
            raise AssertionError("invalid CTest result was accepted")
    # Keep self-test scratch beside the project: some Windows execution
    # environments expose an unwritable system temp directory.
    temporary = Path(__file__).resolve().parents[1] / f".ci-selftest-{os.getpid()}-{time.time_ns()}"
    temporary.mkdir()
    try:
        journal = Journal(temporary)
        ok, _ = journal.run("ok", [sys.executable, "-c", "print('ok')"], 10)
        failed, _ = journal.run("expected-failure", [sys.executable, "-c", "raise SystemExit(7)"], 10)
        assert ok == 0 and failed == 7
        assert (Path(temporary) / "logs" / "expected-failure.log").read_text(encoding="utf-8") == ""
        assert any(stage["exit_code"] != 0 for stage in journal.stages)
        assert not all(stage["exit_code"] == 0 for stage in journal.stages)
    finally:
        shutil.rmtree(temporary, ignore_errors=False)
    print("CI_GATE_SELFTEST_OK success=0 failure=7 invalid_summaries_rejected=true")


def windows_matrix(args: argparse.Namespace) -> int:
    portable = Path(__file__).resolve().parents[1]
    output = args.output.resolve()
    if output.exists():
        print(f"CI_GATE_ERROR output already exists: {output}", file=sys.stderr)
        return 2
    cmake_name = args.cmake or os.environ.get("VIBRA_CMAKE") or shutil.which("cmake")
    if not cmake_name:
        print("CI_GATE_ERROR pass --cmake or set VIBRA_CMAKE", file=sys.stderr)
        return 2
    cmake = shutil.which(cmake_name) or (str(Path(cmake_name).resolve()) if Path(cmake_name).is_file() else None)
    if not cmake:
        print(f"CI_GATE_ERROR CMake not found: {cmake_name}", file=sys.stderr)
        return 2
    ctest = Path(cmake).with_name("ctest.exe" if os.name == "nt" else "ctest")
    if not ctest.is_file():
        ctest = shutil.which("ctest")
    if not ctest:
        print("CI_GATE_ERROR ctest not found next to cmake or on PATH", file=sys.stderr)
        return 2

    output.mkdir(parents=True)
    journal = Journal(output)
    summary: dict[str, Any] = {
        "schema": "vibra_portable.ci-windows-msvc.v1",
        "platform": sys.platform,
        "cmake": str(cmake),
        "ctest": str(ctest),
        "linkages": {},
        "stages": journal.stages,
        "passed": False,
    }
    exit_code = 1
    try:
        policy = source_policy(portable)
        summary["source_policy"] = policy
        (output / "source-policy.json").write_text(
            json.dumps(policy, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n"
        )
        print(f"CI_SOURCE_POLICY_OK sources={policy['library_sources']} headers={policy['public_headers']} "
              f"validators={policy['validators']} tests={policy['registered_tests']}", flush=True)
        version, _ = journal.run("cmake-version", [cmake, "--version"], 30)
        if version != 0:
            raise GateFailure("cmake --version failed")
        for label, shared, expected in (
            ("static", "OFF", args.expected_static),
            ("shared", "ON", args.expected_shared),
        ):
            build = output / f"build-{label}"
            args_configure = [cmake, "-S", str(portable), "-B", str(build),
                              "-G", "Visual Studio 17 2022", "-A", "x64",
                              "-DCMAKE_BUILD_TYPE=Release", f"-DBUILD_SHARED_LIBS={shared}",
                              "-DVIBRA_REPRODUCIBLE_BUILD=ON",
                              "-DCMAKE_CXX_FLAGS=/W4 /WX /permissive- /EHsc"]
            record: dict[str, Any] = {"shared": shared == "ON", "expected_tests": expected}
            summary["linkages"][label] = record
            rc, _ = journal.run(f"{label}-configure", args_configure, args.timeout)
            if rc != 0:
                raise GateFailure(f"{label} configure failed with exit {rc}")
            rc, _ = journal.run(f"{label}-build",
                                [cmake, "--build", str(build), "--config", "Release", "--parallel", str(args.jobs)],
                                args.timeout)
            if rc != 0:
                raise GateFailure(f"{label} build failed with exit {rc}")
            rc, text = journal.run(f"{label}-ctest",
                                   [str(ctest), "--test-dir", str(build), "-C", "Release", "--output-on-failure",
                                    "--timeout", str(args.test_timeout)], args.timeout)
            percent, failed, total = ctest_result(text)
            record.update({"percent": percent, "failed": failed, "total": total})
            if rc != 0 or percent != 100 or failed != 0 or total != expected:
                raise GateFailure(f"{label} CTest rc={rc} percent={percent} failed={failed} total={total} expected={expected}")
            print(f"CI_MATRIX_OK linkage={label} ctest={total}/{total} warnings_as_errors=true", flush=True)
        exit_code = 0
        summary["passed"] = True
    except GateFailure as exc:
        summary["failure"] = str(exc)
        print(f"CI_GATE_FAIL {exc}", file=sys.stderr, flush=True)
    finally:
        (output / "summary.json").write_text(
            json.dumps(summary, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n"
        )
    print(f"CI_GATE_{'PASS' if exit_code == 0 else 'FAIL'} exit_code={exit_code} summary={output / 'summary.json'}", flush=True)
    return exit_code


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    policy = commands.add_parser("source-policy", help="check manifest and include boundary")
    policy.add_argument("--json", type=Path, help="optional JSON output path")
    commands.add_parser("selftest", help="check summary parsing and nonzero failure propagation")
    windows = commands.add_parser("windows-msvc", help="fresh static/shared MSVC build and CTest gate")
    windows.add_argument("--cmake", help="cmake executable, or use VIBRA_CMAKE")
    windows.add_argument("--output", type=Path, required=True, help="new directory for logs and builds")
    # Serial MSBuild avoids a host-specific silent parallel-node exit observed
    # during the reproducible-build audit; hosted runners use the same default.
    windows.add_argument("--jobs", type=int, default=1)
    windows.add_argument("--timeout", type=int, default=1200)
    windows.add_argument("--test-timeout", type=int, default=180)
    windows.add_argument("--expected-static", type=int, default=STATIC_CTEST_COUNT)
    windows.add_argument("--expected-shared", type=int, default=SHARED_CTEST_COUNT)
    args = parser.parse_args()
    if args.command == "selftest":
        selftest()
        return 0
    if args.command == "source-policy":
        try:
            policy = source_policy(Path(__file__).resolve().parents[1])
        except (GateFailure, OSError, UnicodeError) as exc:
            print(f"CI_SOURCE_POLICY_FAIL {exc}", file=sys.stderr)
            return 1
        rendered = json.dumps(policy, indent=2, sort_keys=True) + "\n"
        if args.json:
            args.json.parent.mkdir(parents=True, exist_ok=True)
            args.json.write_text(rendered, encoding="utf-8", newline="\n")
        print(f"CI_SOURCE_POLICY_OK sources={policy['library_sources']} headers={policy['public_headers']} "
              f"validators={policy['validators']} tests={policy['registered_tests']} "
              f"manifest={policy['source_and_header_manifest_sha256']}")
        return 0
    return windows_matrix(args)


if __name__ == "__main__":
    raise SystemExit(main())
