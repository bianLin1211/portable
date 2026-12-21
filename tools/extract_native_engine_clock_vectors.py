#!/usr/bin/env python3
"""Freeze native scheduler clock snapshots without retaining process addresses.

The input is the research-only clock_phase.log written by ViImageProbe.cpp.
QPC ticks are recovered from the native measured double (10 MHz makes each
tick unambiguous).  The fixture checks that the recovered integer reproduces
the captured measured bits before writing the portable test vector.
"""

import argparse
import pathlib
import struct


def bits(value: float) -> int:
    return struct.unpack("<Q", struct.pack("<d", value))[0]


def parse(line: str):
    fields = dict(token.split("=", 1) for token in line.split()[1:])
    return {
        "frequency": float(fields["frequency"]),
        "baseline": float(fields["baseline"]),
        "measured": float(fields["measured"]),
        "offset": float(fields["offset"]),
        "previous": float(fields["previous"]),
        "elapsed": float(fields["elapsed"]),
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("phase_log")
    parser.add_argument("output_tsv")
    args = parser.parse_args()
    lines = pathlib.Path(args.phase_log).read_text(encoding="ascii").splitlines()
    if not lines or not lines[0].startswith("after_new "):
        raise ValueError("missing initial native clock snapshot")
    initial = parse(lines[0])
    if any(initial[name] != 0.0 for name in ("measured", "offset", "previous", "elapsed")):
        raise ValueError("unexpected native clock initial state")

    frame_index = 0
    rewind_index = 0
    rewind_stamps = (0.25, 0.40, 0.30, 0.30, -0.10, 0.0)
    rows = []
    for line in lines[1:]:
        tag = line.split()[0]
        if tag == "after_start":
            timestamp = 0.0
        elif tag == "after_add":
            timestamp = frame_index / 10.0
            frame_index += 1
        elif tag == "rewind_add":
            timestamp = rewind_stamps[rewind_index]
            rewind_index += 1
            # The duplicate 0.30 line did not advance the native measured
            # counter. Its entry conditions are covered synthetically below;
            # it is not evidence for a fresh scheduler update.
            if rewind_index == 4:
                continue
        else:
            continue
        native = parse(line)
        recovered = round((native["measured"] + native["baseline"]) * native["frequency"])
        recomputed = float(recovered) / native["frequency"] - native["baseline"]
        if bits(recomputed) != bits(native["measured"]):
            raise ValueError(f"cannot recover unique QPC ticks for {tag}")
        rows.append((tag, recovered, timestamp, native))
    if frame_index != 61 or rewind_index != 6:
        raise ValueError(f"incomplete capture: frames={frame_index}, rewind={rewind_index}")
    initial_fields = [initial["frequency"], initial["baseline"], initial["measured"],
                      initial["offset"], initial["previous"], initial["elapsed"]]
    header = ("kind\tlabel\tcounter_ticks\ttimestamp_bits\tfrequency_bits\tbaseline_bits\t"
              "measured_bits\toffset_bits\tprevious_bits\telapsed_bits\n")
    with pathlib.Path(args.output_tsv).open("w", encoding="ascii", newline="\n") as out:
        out.write("# VIBRA_NATIVE_ENGINE_CLOCK_V1\n")
        out.write(header)
        out.write("initial\tafter_new\t0\t0000000000000000\t" +
                  "\t".join(f"{bits(x):016x}" for x in initial_fields) + "\n")
        for tag, ticks, timestamp, native in rows:
            fields = [native["frequency"], native["baseline"], native["measured"],
                      native["offset"], native["previous"], native["elapsed"]]
            out.write(f"update\t{tag}\t{ticks}\t{bits(timestamp):016x}\t" +
                      "\t".join(f"{bits(x):016x}" for x in fields) + "\n")
    print(f"wrote {args.output_tsv}: updates={len(rows)}")


if __name__ == "__main__":
    main()
