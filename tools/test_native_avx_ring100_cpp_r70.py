"""Exercise the compiled C++ ring validator with changed, uncertified inputs.

No vendor code is loaded or modified.  All mutations are made in a temporary
directory against the frozen R68 text evidence.
"""

from __future__ import annotations

import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "portable/build/Release/validate_native_avx_ring100.exe"
TRACE = ROOT / "analysis/native_avx_callers_r68/avx_return_trace.tsv"
LIVE = ROOT / "analysis/native_avx_callers_r68/live.tsv"


def run_validator(trace: Path, live: Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [str(EXE), str(trace), str(live)],
        check=False,
        capture_output=True,
        text=True,
    )


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    require(EXE.is_file(), "build validate_native_avx_ring100 first")
    baseline = run_validator(TRACE, LIVE)
    require(baseline.returncode == 0, baseline.stderr)
    require(
        "mean_returns=1018/1018 accepted_publications=230 change_runs=231/230/231/230 "
        "exact_return_seeds=100/100 exact_stat_seeds=1 exact_seed=92" in baseline.stdout,
        baseline.stdout,
    )
    print("ok baseline: C++ replay matches the frozen raw observations")

    trace_lines = TRACE.read_text(encoding="ascii").splitlines()
    live_lines = LIVE.read_text(encoding="ascii").splitlines()
    with tempfile.TemporaryDirectory(prefix="vibra-r70-") as directory:
        temp = Path(directory)

        mismatch_trace = list(trace_lines)
        for index, line in enumerate(mismatch_trace[1:], 1):
            cells = line.split("\t")
            if cells[2] == "2":
                cells[3] = str(int(cells[3]) ^ 1)
                mismatch_trace[index] = "\t".join(cells)
                break
        else:
            raise AssertionError("no nonzero mean-return row")
        trace_path = temp / "return_changed.tsv"
        trace_path.write_text("\n".join(mismatch_trace) + "\n", encoding="ascii")
        changed = run_validator(trace_path, LIVE)
        require(changed.returncode == 1, f"changed return rc={changed.returncode}")
        require("FAIL native mean return replay 1017/1018" in changed.stderr, changed.stderr)
        print("rejected changed return: 1 binary32 bit -> 1017/1018 return matches")

        malformed_trace = list(trace_lines)
        for index, line in enumerate(malformed_trace[1:], 1):
            cells = line.split("\t")
            if cells[2] == "1":
                cells[3] = "1"
                malformed_trace[index] = "\t".join(cells)
                break
        else:
            raise AssertionError("no zero-return row")
        trace_path = temp / "zero_tag_malformed.tsv"
        trace_path.write_text("\n".join(malformed_trace) + "\n", encoding="ascii")
        malformed = run_validator(trace_path, LIVE)
        require(malformed.returncode == 2, f"malformed return rc={malformed.returncode}")
        require("FAIL invalid or changed native evidence" in malformed.stderr, malformed.stderr)
        print("rejected malformed trace: zero-return kind with nonzero payload")

        mismatch_live = list(live_lines)
        for index, line in enumerate(mismatch_live[1:], 1):
            cells = line.split("\t")
            if cells[2] == "191" and cells[3] == "0" and cells[4] != "0":
                cells[4] = str(int(cells[4]) ^ 1)
                mismatch_live[index] = "\t".join(cells)
                break
        else:
            raise AssertionError("no nonzero direct 191 row")
        live_path = temp / "direct191_changed.tsv"
        live_path.write_text("\n".join(mismatch_live) + "\n", encoding="ascii")
        changed = run_validator(TRACE, live_path)
        require(changed.returncode == 1, f"changed observed rc={changed.returncode}")
        require("FAIL native direct getter change-run replay" in changed.stderr, changed.stderr)
        print("rejected changed observation: 1 binary32 bit of direct 191 breaks publication equality")

    print("PASS r70 negative input checks 3/3; baseline still uses frozen evidence")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
