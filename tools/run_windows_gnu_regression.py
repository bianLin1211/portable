#!/usr/bin/env python3
"""Build and run the portable regressions with Zig's Windows GNU target.

This is an independent toolchain/smoke check on a Windows x86-64 host.  It does
not run Linux or ARM binaries, and it does not replace the native-Windows MSVC
baseline.  Only Python's standard library is used.  The Zig executable/sysroot
is supplied by the caller (--zig, VIBRA_ZIG, or zig on PATH).
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import time

TARGET = "x86_64-windows-gnu"


def command_text(argv: list[str]) -> str:
    return subprocess.list2cmdline(argv)


def invoke(argv: list[str], cwd: Path, log, timeout: int):
    started = time.monotonic()
    log.write("COMMAND " + command_text(argv) + "\n")
    log.flush()
    proc = subprocess.run(argv, cwd=cwd, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, timeout=timeout)
    elapsed = time.monotonic() - started
    text = proc.stdout.decode("utf-8", "replace")
    log.write(text)
    if not text.endswith("\n") and text:
        log.write("\n")
    log.write(f"EXIT {proc.returncode} SECONDS {elapsed:.3f}\n\n")
    log.flush()
    return proc.returncode, text, elapsed


def main() -> int:
    here = Path(__file__).resolve().parent
    root = here.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", default=os.environ.get("VIBRA_ZIG", "zig"))
    parser.add_argument("--output", type=Path, default=root / ".verification" / TARGET)
    parser.add_argument("--timeout", type=int, default=120)
    args = parser.parse_args()
    zig = str(Path(args.zig).resolve()) if Path(args.zig).exists() else args.zig
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    objdir = output / "obj"
    objdir.mkdir(exist_ok=True)
    (output / "exe").mkdir(exist_ok=True)
    env = os.environ.copy()
    env.setdefault("ZIG_LOCAL_CACHE_DIR", str(output / "cache-local"))
    env.setdefault("ZIG_GLOBAL_CACHE_DIR", str(output / "cache-global"))

    cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
    libmatch = re.search(r"add_library\s*\(\s*vibra_portable\s+STATIC\s+(.*?)\)", cmake, re.S)
    if not libmatch:
        raise SystemExit("cannot find vibra_portable source list")
    sources = re.findall(r"src/[\w.]+\.cpp", libmatch.group(1))
    tests = re.findall(r"add_executable\s*\(\s*(validate_\w+)\s+(tests/[\w.]+\.cpp)\s*\)", cmake)
    runs = {}
    script = (root / "build_windows.cmd").read_text(encoding="utf-8")
    for line in script.splitlines():
        match = re.match(r"\s*build\\(validate_\w+)\.exe(?:\s+(.*))?\s*$", line)
        if match:
            runs[match.group(1)] = match.group(2).split() if match.group(2) else []
    if not sources or len(sources) != 15 or len(tests) != 32 or set(runs) != {t[0] for t in tests}:
        raise SystemExit(f"manifest mismatch sources={len(sources)} tests={len(tests)} runs={len(runs)}")

    version = subprocess.run([zig, "version"], env=env, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, check=True).stdout.decode().strip()
    summary = {"zig": zig, "zig_version": version, "target": TARGET,
               "library_sources": len(sources), "tests": len(tests), "results": []}
    common = [zig, "c++", "-target", TARGET, "-std=c++17", "-O2", "-I", str(root / "include")]
    with (output / "build-and-run.log").open("w", encoding="utf-8") as log:
        log.write(f"ZIG {zig}\nVERSION {version}\nTARGET {TARGET}\n")
        objects = []
        for source in sources:
            obj = objdir / (Path(source).stem + ".o")
            rc, _, _ = invoke(common + ["-c", str(root / source), "-o", str(obj)], root, log, args.timeout)
            if rc != 0:
                print(f"BUILD_FAIL {source}", flush=True)
                return rc
            objects.append(obj)
        archive = output / "libvibra_portable.a"
        rc, _, _ = invoke([zig, "ar", "rcs", str(archive)] + [str(x) for x in objects], root, log, args.timeout)
        if rc != 0:
            print("ARCHIVE_FAIL", flush=True)
            return rc
        for index, (name, source) in enumerate(tests, 1):
            exe = output / "exe" / (name + ".exe")
            rc, _, _ = invoke(common + ["-static", str(root / source), str(archive), "-o", str(exe)], root, log, args.timeout)
            if rc != 0:
                summary["results"].append({"test": name, "status": "link-failed"})
                print(f"LINK_FAIL {name}", flush=True)
                continue
            try:
                rc, text, elapsed = invoke([str(exe)] + runs[name], root, log, args.timeout)
            except subprocess.TimeoutExpired:
                rc, text, elapsed = 124, "TIMEOUT\n", float(args.timeout)
            passes = sum(1 for line in text.splitlines() if line.startswith("PASS"))
            record = {"test": name, "status": "pass" if rc == 0 else "failed",
                      "exit_code": rc, "pass_lines": passes, "seconds": round(elapsed, 3)}
            summary["results"].append(record)
            print(f"[{index:02d}/{len(tests)}] {record['status'].upper():6s} {name} PASS={passes}", flush=True)

    summary["passed"] = sum(x["status"] == "pass" for x in summary["results"])
    summary["failed"] = sum(x["status"] != "pass" for x in summary["results"])
    summary["pass_lines"] = sum(x.get("pass_lines", 0) for x in summary["results"])
    (output / "results.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"SUMMARY target={TARGET} zig={version} tests={len(tests)} passed={summary['passed']} failed={summary['failed']} pass_lines={summary['pass_lines']}")
    return 0 if summary["failed"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
