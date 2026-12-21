#!/usr/bin/env python3
"""Build and repeat the bounded lifecycle/concurrency validators with MSVC ASan.

This is a verification driver, not a library test replacement.  It deliberately
limits itself to Windows x64 / Visual Studio and refuses to report a pass when
the ASan runtime import or the expected PASS text is absent.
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


REPO = Path(__file__).resolve().parents[2]
PORTABLE = REPO / "portable"
EXPECTED = {
    "validate_concurrency_contract": (
        "PASS concurrency_contract threads_per_phase=8 phases=4 "
        "shared_operations=3456 stream_pushes=288 timed_pushes=96 "
        "bank_insertions=12800 mismatches=0 shared_inputs_unchanged=true "
        "different_configurations=4 all_exact=true"
    ),
    "validate_allocation_recovery": (
        "PASS allocation_recovery allocating_entry_points=8 allocation_stages=11 "
        "injected_failures=39 successful_recoveries=23 checks=306 "
        "live_allocations_zero=true caller_inputs_unchanged=true "
        "strong_state_verified=true"
    ),
    "validate_lifecycle_limits": (
        "PASS lifecycle_limits checks=90 invalid_geometry_rejected=true "
        "oversized_rejected=true repeated_reset_idempotent=true "
        "reuse_after_reset_exact=true rejected_calls_atomic=true "
        "independent_reference_exact=true"
    ),
    "validate_object_lifecycle": (
        "PASS object_lifecycle value_types=4 checks=328 copy_move_isolated=true "
        "reset_reuse_exact=true owner_repeated_reset_safe=true "
        "invalid_ctor_rejected=true"
    ),
}
TARGETS = tuple(EXPECTED)
ASAN_MARKERS = re.compile(
    rb"(?:AddressSanitizer|LeakSanitizer|ThreadSanitizer|UndefinedBehaviorSanitizer)"
)
DEFAULT_FLAGS = "/fsanitize=address /Z7 /EHsc /W4 /WX /permissive-"
DEFAULT_ASAN_OPTIONS = "halt_on_error=1:abort_on_error=1:detect_stack_use_after_return=1"
OBSERVATION_KEYS = (
    "shared_operations",
    "stream_pushes",
    "timed_pushes",
    "bank_insertions",
    "injected_failures",
    "successful_recoveries",
    "checks",
)


class HarnessError(RuntimeError):
    """An environment or invocation error, distinct from a failed test."""


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def classify(
    returncode: int,
    stdout: bytes,
    stderr: bytes,
    expected: str,
    timed_out: bool = False,
) -> list[str]:
    reasons: list[str] = []
    if timed_out:
        reasons.append("timeout")
    if returncode != 0:
        reasons.append("nonzero_exit")
    if stdout.rstrip(b"\r\n") != expected.encode("ascii"):
        reasons.append("unexpected_stdout")
    if stderr:
        reasons.append("nonempty_stderr")
    if ASAN_MARKERS.search(stdout + b"\n" + stderr):
        reasons.append("asan_marker")
    return reasons


def selftest() -> int:
    target = TARGETS[0]
    good = EXPECTED[target].encode("ascii") + b"\r\n"
    cases = [
        ("unchanged_accepted", 0, good, b"", False, []),
        ("nonzero_rejected", 3, good, b"", False, ["nonzero_exit"]),
        ("wrong_output_rejected", 0, b"PASS wrong\r\n", b"", False, ["unexpected_stdout"]),
        ("stderr_rejected", 0, good, b"runtime warning\n", False, ["nonempty_stderr"]),
        ("asan_marker_rejected", 0, good, b"==1==ERROR: AddressSanitizer\n", False,
         ["nonempty_stderr", "asan_marker"]),
        ("marker_on_stdout_rejected", 0, good + b"LeakSanitizer\n", b"", False,
         ["unexpected_stdout", "asan_marker"]),
        ("timeout_rejected", -1, good, b"", True, ["timeout", "nonzero_exit"]),
    ]
    for name, code, out, err, timeout, wanted in cases:
        got = classify(code, out, err, EXPECTED[target], timeout)
        if got != wanted:
            print(f"SANITIZER_STRESS_SELFTEST_FAIL case={name} got={got} wanted={wanted}")
            return 1
    print(
        f"SANITIZER_STRESS_SELFTEST_OK synthetic_cases={len(cases)} "
        "unchanged_accepted=true corruptions_rejected=true"
    )
    return 0


def find_cmake(requested: str | None) -> Path:
    name = requested or os.environ.get("VIBRA_CMAKE") or shutil.which("cmake")
    if not name:
        raise HarnessError("CMake not found; pass --cmake or set VIBRA_CMAKE")
    found = shutil.which(name)
    path = Path(found) if found else Path(name)
    if not path.is_file():
        raise HarnessError(f"CMake not found: {name}")
    return path.resolve()


def run_build_command(command: list[str], log_path: Path, timeout: float) -> tuple[int, str]:
    try:
        completed = subprocess.run(
            command,
            cwd=REPO,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        output = (exc.stdout or b"") + f"\nTIMEOUT after {timeout}s\n".encode("ascii")
        log_path.write_bytes(output)
        raise HarnessError(f"build command timed out; see {log_path}") from exc
    log_path.write_bytes(completed.stdout)
    return completed.returncode, completed.stdout.decode("utf-8", errors="replace")


def compiler_cache_value(cache: Path, key: str) -> str | None:
    pattern = re.compile(rf"^{re.escape(key)}(?::[A-Za-z]+)?=(.*)$")
    for line in cache.read_text(encoding="utf-8").splitlines():
        match = pattern.match(line)
        if match:
            return match.group(1).strip()
    return None


def find_compiler(build_dir: Path) -> str:
    cache = build_dir / "CMakeCache.txt"
    if cache.is_file():
        value = compiler_cache_value(cache, "CMAKE_CXX_COMPILER")
        if value:
            return value
    # Visual Studio generators keep the compiler in a per-compiler module.
    for module in sorted((build_dir / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake")):
        match = re.search(
            r'^set\(CMAKE_CXX_COMPILER "([^"]+)"\)$',
            module.read_text(encoding="utf-8", errors="replace"),
            flags=re.MULTILINE,
        )
        if match:
            return match.group(1)
    raise HarnessError("CMAKE_CXX_COMPILER missing from generated compiler metadata")


def observe_counts(output: str) -> dict[str, int]:
    totals = {key: 0 for key in OBSERVATION_KEYS}
    for token in output.split():
        if "=" not in token:
            continue
        key, value = token.split("=", 1)
        if key in totals and value.isdigit():
            totals[key] += int(value)
    return totals


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cmake", help="CMake executable; default VIBRA_CMAKE or PATH")
    parser.add_argument("--build-dir", default="unified/explore/asan_stress")
    parser.add_argument("--log-dir", help="evidence directory; default <build-dir>-logs")
    parser.add_argument("--iterations", type=int, default=25)
    parser.add_argument("--timeout", type=float, default=60.0, help="seconds per execution")
    parser.add_argument("--build-timeout", type=float, default=900.0)
    parser.add_argument("--config", default="Release")
    parser.add_argument("--generator", default="Visual Studio 17 2022")
    parser.add_argument("--asan-options", default=DEFAULT_ASAN_OPTIONS)
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--report", help="optional JSON report path")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        return selftest()
    if not 1 <= args.iterations <= 10000:
        print("SANITIZER_STRESS_ERROR iterations must be between 1 and 10000", file=sys.stderr)
        return 2
    if args.timeout <= 0 or args.build_timeout <= 0:
        print("SANITIZER_STRESS_ERROR timeouts must be positive", file=sys.stderr)
        return 2
    if os.name != "nt" or sys.platform != "win32":
        print("SANITIZER_STRESS_ERROR this driver implements only Windows x64 MSVC ASan", file=sys.stderr)
        return 2
    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = REPO / build_dir
    build_dir = build_dir.resolve()
    log_dir = Path(args.log_dir) if args.log_dir else build_dir.with_name(build_dir.name + "-logs")
    if not log_dir.is_absolute():
        log_dir = REPO / log_dir
    log_dir = log_dir.resolve()
    log_dir.mkdir(parents=True, exist_ok=True)
    started = time.perf_counter()
    try:
        cmake: Path | None = None
        if not args.skip_build:
            cmake = find_cmake(args.cmake)
            version = subprocess.run(
                [str(cmake), "--version"], capture_output=True, timeout=30, check=False
            )
            if version.returncode != 0:
                raise HarnessError("cmake --version failed")
            version_text = version.stdout.decode("utf-8", errors="replace").splitlines()[0].strip()
        else:
            version_text = "build reused; cmake version not queried"
        if not args.skip_build:
            assert cmake is not None
            configure = [
                str(cmake), "-S", str(PORTABLE), "-B", str(build_dir),
                "-G", args.generator, "-A", "x64",
                "-DBUILD_SHARED_LIBS=OFF", "-DVIBRA_REPRODUCIBLE_BUILD=OFF",
                f"-DCMAKE_CXX_FLAGS={DEFAULT_FLAGS}",
                "-DCMAKE_EXE_LINKER_FLAGS=/INCREMENTAL:NO /DEBUG",
            ]
            code, output = run_build_command(configure, log_dir / "configure.log", args.build_timeout)
            if code != 0:
                print("SANITIZER_STRESS_ERROR configure failed: " + output[-1000:], file=sys.stderr)
                return 2
            build = [
                str(cmake), "--build", str(build_dir), "--config", args.config,
                "--target", *TARGETS, "--", "/m:1", "/nologo",
            ]
            code, output = run_build_command(build, log_dir / "build.log", args.build_timeout)
            if code != 0:
                print("SANITIZER_STRESS_ERROR build failed: " + output[-1000:], file=sys.stderr)
                return 2
        bin_dir = build_dir / args.config
        compiler = find_compiler(build_dir)
        msvc_bin = Path(compiler).resolve().parent
        dbg = "debug" in args.config.lower()
        runtime_name = "clang_rt.asan_dbg_dynamic-x86_64.dll" if dbg else "clang_rt.asan_dynamic-x86_64.dll"
        if not (msvc_bin / runtime_name).is_file():
            raise HarnessError(f"ASan runtime not found beside compiler: {runtime_name}")
        executables: dict[str, dict[str, object]] = {}
        for target in TARGETS:
            exe = bin_dir / (target + ".exe")
            if not exe.is_file():
                raise HarnessError(f"built executable missing: {exe}")
            if runtime_name.encode("ascii") not in exe.read_bytes():
                raise HarnessError(f"executable lacks the ASan runtime import: {exe}")
            executables[target] = {"path": str(exe), "size": exe.stat().st_size, "sha256": sha256_file(exe)}
        env = os.environ.copy()
        env["PATH"] = str(msvc_bin) + os.pathsep + str(bin_dir) + os.pathsep + env.get("PATH", "")
        env["ASAN_OPTIONS"] = args.asan_options
        log_lines = [
            f"SANITIZER_STRESS_START cmake={version_text!r} config={args.config} "
            f"iterations={args.iterations} targets={len(TARGETS)} asan_options={args.asan_options!r}",
        ]
        execution_rows: list[dict[str, object]] = []
        aggregate = {key: 0 for key in OBSERVATION_KEYS}
        for iteration in range(1, args.iterations + 1):
            for target in TARGETS:
                exe = Path(str(executables[target]["path"]))
                start = time.perf_counter()
                timed_out = False
                try:
                    completed = subprocess.run(
                        [str(exe)], cwd=bin_dir, env=env, capture_output=True,
                        timeout=args.timeout, check=False,
                    )
                    returncode, stdout, stderr = completed.returncode, completed.stdout, completed.stderr
                except subprocess.TimeoutExpired as exc:
                    timed_out = True
                    returncode, stdout, stderr = -1, exc.stdout or b"", exc.stderr or b""
                elapsed_ms = (time.perf_counter() - start) * 1000.0
                reasons = classify(returncode, stdout, stderr, EXPECTED[target], timed_out)
                row = {
                    "target": target, "iteration": iteration, "returncode": returncode,
                    "reasons": reasons, "stdout_sha256": sha256_bytes(stdout),
                    "stderr_bytes": len(stderr), "elapsed_ms": round(elapsed_ms, 3),
                }
                execution_rows.append(row)
                log_lines.append(
                    f"RUN target={target} iteration={iteration} exit={returncode} "
                    f"stdout_sha256={row['stdout_sha256']} stderr_bytes={len(stderr)} "
                    f"elapsed_ms={elapsed_ms:.3f} status={'PASS' if not reasons else 'FAIL'}"
                )
                if reasons:
                    tail = (stderr + b"\n" + stdout)[-1500:].decode("utf-8", errors="replace")
                    log_lines.append(f"FAIL_DETAIL reasons={','.join(reasons)} output={tail!r}")
                    (log_dir / "stress.log").write_text("\n".join(log_lines) + "\n", encoding="utf-8", newline="\n")
                    print(f"SANITIZER_STRESS_FAIL target={target} iteration={iteration} reasons={','.join(reasons)}")
                    return 1
                parsed = observe_counts(stdout.decode("ascii"))
                for key, value in parsed.items():
                    aggregate[key] += value
        total_seconds = time.perf_counter() - started
        report = {
            "schema": "vibra_portable.sanitizer-stress.v1",
            "status": "passed", "platform": "windows-x64-msvc-asan",
            "cmake": version_text, "config": args.config, "iterations": args.iterations,
            "targets": list(TARGETS), "flags": DEFAULT_FLAGS, "asan_options": args.asan_options,
            "executions": len(execution_rows), "failures": 0, "asan_reports": 0,
            "exact_outputs": True, "stderr_empty": True, "aggregate_observations": aggregate,
            "executables": executables, "elapsed_seconds_including_build": round(total_seconds, 3),
            "logs": {name: {"size": (log_dir / name).stat().st_size, "sha256": sha256_file(log_dir / name)}
                     for name in ("configure.log", "build.log") if (log_dir / name).is_file()},
        }
        summary = (
            f"SANITIZER_STRESS_OK platform=windows-x64 targets={len(TARGETS)} "
            f"iterations={args.iterations} executions={len(execution_rows)} failures=0 "
            "asan_reports=0 exact_outputs=true stderr_empty=true"
        )
        log_lines.extend([
            "EXECUTABLE_DIGESTS " + " ".join(
                f"{name}={executables[name]['sha256']}({executables[name]['size']}B)" for name in TARGETS
            ),
            "AGGREGATE " + " ".join(f"{key}={aggregate[key]}" for key in OBSERVATION_KEYS),
            summary,
        ])
        (log_dir / "stress.log").write_text("\n".join(log_lines) + "\n", encoding="utf-8", newline="\n")
        if args.report:
            report_path = Path(args.report)
            if not report_path.is_absolute():
                report_path = REPO / report_path
            report_path.parent.mkdir(parents=True, exist_ok=True)
            report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8", newline="\n")
        print(summary)
        return 0
    except (HarnessError, OSError, subprocess.SubprocessError) as exc:
        print(f"SANITIZER_STRESS_ERROR {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
