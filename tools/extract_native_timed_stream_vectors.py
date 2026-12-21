#!/usr/bin/env python3
"""Freeze one native forward run at the scheduler -> default processor boundary.

Usage:
  extract_native_timed_stream_vectors.py PHASE_LOG PROC_CALL_STREAM
                                      PROC_CLOCK_SIDECAR OUT_TSV

The research probe records the scheduler clock after each AddImage call, the
ProcDT call boundary, and a raw clock sidecar at that same boundary.  This tool
checks those independently captured views agree, recovers the integer QPC
ticks from the scheduler's measured double, and writes only the data needed by
the portable regression.  It never loads or runs the vendor DLL.
"""

import argparse
import pathlib
import struct


def f64_bits(value: float) -> int:
    return struct.unpack("<Q", struct.pack("<d", value))[0]


def f32_hex_from_u32_bits(raw: int) -> str:
    return f"{raw:08x}"


def parse_phase_line(line: str):
    fields = dict(token.split("=", 1) for token in line.split()[1:])
    return {name: float(fields[name]) for name in
            ("frequency", "baseline", "measured", "offset", "previous", "elapsed")}


def same_bits(a: float, b: float) -> bool:
    return f64_bits(a) == f64_bits(b)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("phase_log")
    parser.add_argument("proc_call_stream")
    parser.add_argument("proc_clock_sidecar")
    parser.add_argument("output_tsv")
    args = parser.parse_args()

    phase_lines = pathlib.Path(args.phase_log).read_text(encoding="ascii").splitlines()
    if not phase_lines or not phase_lines[0].startswith("after_new "):
        raise SystemExit("missing native clock initial snapshot")
    initial = parse_phase_line(phase_lines[0])
    if any(initial[name] != 0.0 for name in
           ("measured", "offset", "previous", "elapsed")):
        raise SystemExit("unexpected initial clock state")
    startup_lines = [line for line in phase_lines if line.startswith("after_start ")]
    if len(startup_lines) != 1:
        raise SystemExit("missing unique native startup clock snapshot")
    startup = parse_phase_line(startup_lines[0])
    forward_lines = [line for line in phase_lines if line.startswith("after_add ")]
    if len(forward_lines) != 61:
        raise SystemExit(f"expected 61 forward AddImage clock snapshots, got {len(forward_lines)}")
    forward = [parse_phase_line(line) for line in forward_lines]

    journal = pathlib.Path(args.proc_call_stream).read_bytes()
    if len(journal) < 32 or journal[:16] != b"VIBRAPROCSTRMST1":
        raise SystemExit("unexpected ProcDT journal header")
    call_count, call_size = struct.unpack_from("<QQ", journal, 16)
    if call_count < 61 or call_size != 624 or len(journal) != 32 + call_count * call_size:
        raise SystemExit("unexpected ProcDT journal dimensions")

    sidecar_path = pathlib.Path(args.proc_clock_sidecar)
    sidecar = sidecar_path.read_bytes()
    # The written magic has a little-endian count immediately after it.
    if len(sidecar) < 32 or sidecar[:16] != b"VIBRAPROCCLOCK01":
        raise SystemExit("unexpected ProcDT clock sidecar header")
    clock_count, clock_size = struct.unpack_from("<QQ", sidecar, 16)
    if (clock_count != call_count or clock_size != 72 or
            len(sidecar) != 32 + clock_count * clock_size):
        raise SystemExit("unexpected ProcDT clock sidecar dimensions")

    frequency = initial["frequency"]
    baseline = initial["baseline"]
    if not (frequency > 0.0 and frequency < 1.0e10):
        raise SystemExit("unsupported native counter scale")
    if (not same_bits(startup["frequency"], frequency) or
            not same_bits(startup["baseline"], baseline) or
            not same_bits(startup["previous"], 0.0) or
            not same_bits(startup["measured"], startup["offset"]) or
            not same_bits(startup["measured"], startup["elapsed"])):
        raise SystemExit("unexpected native startup clock snapshot")
    startup_ticks = round((startup["measured"] + baseline) * frequency)
    if not same_bits(float(startup_ticks) / frequency - baseline, startup["measured"]):
        raise SystemExit("cannot recover unique startup QPC ticks")

    rows = []
    for i in range(61):
        clock = forward[i]
        timestamp = i / 10.0
        if (not same_bits(clock["frequency"], frequency) or
                not same_bits(clock["baseline"], baseline) or
                not same_bits(clock["offset"], startup["measured"])):
            raise SystemExit(f"frame {i}: unexpected scheduler clock parameters")
        # A normal forward run retains the startup offset; the timestamp is the
        # exact public AddImage argument.
        if not same_bits(clock["previous"], timestamp):
            raise SystemExit(f"frame {i}: previous timestamp differs from i/10")
        ticks = round((clock["measured"] + baseline) * frequency)
        recomputed = float(ticks) / frequency - baseline
        if not same_bits(recomputed, clock["measured"]):
            raise SystemExit(f"frame {i}: cannot recover unique QPC ticks")

        rec = journal[32 + i * call_size:32 + (i + 1) * call_size]
        _, _, engine_time, seq, _, slot, input_bits, result, f6, f7, f8, f9, _ = \
            struct.unpack_from("<QQdIIiIiIIIII", rec, 0)
        if seq != i or slot != 0 or result not in (1, -255):
            raise SystemExit(f"frame {i}: unexpected ProcDT call record")
        if not same_bits(engine_time, clock["elapsed"]):
            raise SystemExit(f"frame {i}: ProcDT time differs from scheduler elapsed")

        side = struct.unpack_from("<Q6dIIi4x", sidecar, 32 + i * clock_size)
        qpc, side_time, side_freq, side_base, side_measured, side_offset, side_prev, \
            side_seq, _, side_slot = side
        del qpc  # Sampled after entry; measured, not this later QPC, gives entry ticks.
        if side_seq != i or side_slot != 0:
            raise SystemExit(f"frame {i}: unexpected sidecar record")
        for value, expected in ((side_time, clock["elapsed"]),
                                (side_freq, frequency), (side_base, baseline),
                                (side_measured, clock["measured"]),
                                (side_offset, clock["offset"]),
                                (side_prev, timestamp)):
            if not same_bits(value, expected):
                raise SystemExit(f"frame {i}: clock sidecar differs from phase log")
        if not (0 <= f6 < 2**32 and 0 <= f7 < 2**32 and
                0 <= f8 < 2**32 and 0 <= f9 < 2**32):
            raise SystemExit("unexpected report bits")
        rows.append((i, ticks, timestamp, engine_time, input_bits,
                     int(result == -255), f6, f7, f8, f9))

    out = pathlib.Path(args.output_tsv)
    publications = sum(row[5] for row in rows)
    with out.open("w", encoding="ascii", newline="\n") as stream:
        stream.write("# VIBRA_NATIVE_ENGINE_TIMED_STREAM_V1\n")
        stream.write("# Same-run scheduler clock -> ProcDT boundary; 61 forward raw-BGR frames.\n")
        stream.write("# clock<TAB>frequency_bits<TAB>baseline_bits<TAB>startup_ticks"
                     "<TAB>startup_timestamp_bits<TAB>startup_measured_bits<TAB>frame_count\n")
        stream.write(f"clock\t{f64_bits(frequency):016x}\t{f64_bits(baseline):016x}\t"
                     f"{startup_ticks}\t{f64_bits(0.0):016x}\t"
                     f"{f64_bits(startup['measured']):016x}\t{len(rows)}\n")
        stream.write("# frame<TAB>counter_ticks<TAB>timestamp_bits<TAB>elapsed_bits<TAB>"
                     "f1x_input_bits<TAB>published<TAB>retained_f6_bits<TAB>retained_f7_bits"
                     "<TAB>retained_f8_bits<TAB>retained_f9_bits\n")
        for i, ticks, timestamp, elapsed, input_bits, published, f6, f7, f8, f9 in rows:
            stream.write(f"{i}\t{ticks}\t{f64_bits(timestamp):016x}\t"
                         f"{f64_bits(elapsed):016x}\t{f32_hex_from_u32_bits(input_bits)}\t"
                         f"{published}\t{f6:08x}\t{f7:08x}\t{f8:08x}\t{f9:08x}\n")
    print(f"wrote {out}: frames={len(rows)} publications={publications}")


if __name__ == "__main__":
    main()
