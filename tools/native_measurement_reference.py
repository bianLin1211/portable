#!/usr/bin/env python3
"""Run the opt-in Windows vendor reference bridge on a local video.

This is an isolated reference-capture runner, not a portable detector and not
the default upload/live route. It starts the unchanged vendor high-level engine
in a child process, dismisses only debug-assertion dialogs owned by that child,
and requires the engine to deliver both raw callback payloads before retiring
the temporary files. The vendor DLLs and vendor samples are never modified.
"""
from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

REPO = Path(__file__).resolve().parents[2]
DEFAULT_BRIDGE = REPO / "portable/build/Release/vibra_native_measurement_bridge.exe"
VENDOR_RUN = REPO / "Vibraimage_SDK/run"
M_XML = "native_M.xml"
HIST_STREAM = "native_hist_h_callback_stream.txt"
BM_CLICK = 0x00F5
CREATE_NO_WINDOW = 0x08000000


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


class DialogDismisser:
    """Dismiss only the vendor child's MFC debug assertion via button ID 5."""

    def __init__(self, pid: int) -> None:
        if os.name != "nt":
            raise RuntimeError("the vendor reference bridge is Windows-only")
        self.pid = pid
        self.windows_seen: set[int] = set()
        self.clicks = 0
        self.user32 = ctypes.WinDLL("user32", use_last_error=True)
        self.enum_callback = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        self.user32.EnumWindows.argtypes = [self.enum_callback, wintypes.LPARAM]
        self.user32.EnumChildWindows.argtypes = [wintypes.HWND, self.enum_callback, wintypes.LPARAM]
        self.user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
        self.user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
        self.user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
        self.user32.GetDlgCtrlID.argtypes = [wintypes.HWND]
        self.user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]

    def _text(self, handle: int) -> str:
        buffer = ctypes.create_unicode_buffer(1024)
        self.user32.GetWindowTextW(handle, buffer, len(buffer))
        return buffer.value

    def _class(self, handle: int) -> str:
        buffer = ctypes.create_unicode_buffer(128)
        self.user32.GetClassNameW(handle, buffer, len(buffer))
        return buffer.value

    def _owned(self, handle: int) -> bool:
        owner = wintypes.DWORD()
        self.user32.GetWindowThreadProcessId(handle, ctypes.byref(owner))
        return owner.value == self.pid

    def poll(self) -> int:
        roots: list[int] = []

        @self.enum_callback
        def collect(handle, _):
            if self._owned(handle):
                roots.append(handle)
            return True

        self.user32.EnumWindows(collect, 0)
        clicked_here = 0
        for root in roots:
            title = self._text(root)
            if "Microsoft Visual C++ Runtime Library" not in title:
                continue
            self.windows_seen.add(root)
            ignore: int | None = None

            @self.enum_callback
            def children(handle, _):
                nonlocal ignore
                if self._class(handle).lower() == "button" and self.user32.GetDlgCtrlID(handle) == 5:
                    ignore = handle
                return True

            self.user32.EnumChildWindows(root, children, 0)
            if ignore is not None and self.user32.PostMessageW(ignore, BM_CLICK, 0, 0):
                clicked_here += 1
                self.clicks += 1
        return clicked_here


def run_reference(video: Path, output: Path, bridge: Path = DEFAULT_BRIDGE,
                  *, start: float = 1.0, period: float = 2.0, timeout: float = 90.0) -> dict[str, object]:
    if os.name != "nt":
        raise RuntimeError("the vendor reference bridge is Windows-only")
    video = Path(video).resolve(strict=True)
    output = Path(output).resolve()
    bridge = Path(bridge).resolve(strict=True)
    if not video.is_file() or not VENDOR_RUN.is_dir():
        raise ValueError("video or vendor run directory is missing")
    if not (0 <= start <= 86400 and 0 < period <= 600 and 1 <= timeout <= 600):
        raise ValueError("start, period, or timeout is outside the bounded domain")
    output.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    env["PATH"] = str(VENDOR_RUN) + os.pathsep + env.get("PATH", "")
    args = [str(bridge), str(video), str(output), str(start), str(period), str(timeout), str(output / "bridge.log")]
    started = time.monotonic()
    proc = subprocess.Popen(args, cwd=VENDOR_RUN, env=env, creationflags=CREATE_NO_WINDOW,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    dismisser = DialogDismisser(proc.pid)
    timed_out = False
    try:
        while proc.poll() is None:
            dismisser.poll()
            if time.monotonic() - started > timeout + 8:
                timed_out = True
                proc.kill()
                break
            time.sleep(0.05)
        returncode = proc.wait(timeout=5)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)
    elapsed_ms = round((time.monotonic() - started) * 1000)
    if timed_out:
        raise RuntimeError(f"vendor reference bridge exceeded its outer deadline; dismissals={dismisser.clicks}")
    if returncode != 0:
        log = (output / "bridge.log").read_text(encoding="utf-8", errors="replace")
        raise RuntimeError(f"vendor reference bridge exited {returncode}: {log[-800:]}")
    result: dict[str, object] = {"schema": "vibra.native-reference-capture/v1", "elapsed_ms": elapsed_ms,
                                 "assertion_dialogs_dismissed": dismisser.clicks, "files": {}}
    for name in (M_XML, HIST_STREAM, "bridge.log"):
        path = output / name
        if not path.is_file() or path.stat().st_size == 0:
            raise RuntimeError(f"bridge omitted required output: {name}")
        result["files"][name] = {"bytes": path.stat().st_size, "sha256": sha256(path)}
    result["video"] = {"name": video.name, "bytes": video.stat().st_size, "sha256": sha256(video)}
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--video", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True, help="a new directory for this capture")
    parser.add_argument("--bridge", type=Path, default=DEFAULT_BRIDGE)
    parser.add_argument("--start", type=float, default=1.0)
    parser.add_argument("--period", type=float, default=2.0)
    parser.add_argument("--timeout", type=float, default=90.0)
    args = parser.parse_args(argv)
    try:
        result = run_reference(args.video, args.output, args.bridge, start=args.start, period=args.period, timeout=args.timeout)
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    (args.output / "capture.json").write_text(text, encoding="utf-8")
    print(json.dumps(result, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
