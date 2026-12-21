"""Create small deterministic float32 luminance inputs for the F1X oracle.

These are raw Widened grayscale values (0..255), not normalized RGB floats.
The native expected outputs are frozen separately in native_f1x_vectors.tsv.
"""
from pathlib import Path
import struct
import sys


def write(name: str, values: list[float]) -> None:
    assert len(values) == 32 * 8
    Path(name).write_bytes(struct.pack("<" + "f" * len(values), *values))


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: make_f1x_synthetic_inputs.py OUTPUT_DIR")
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    a = []
    b = []
    for y in range(8):
        for x in range(32):
            # Exact integers exercise the 8.0 filter boundary. Alternating
            # bright neighbors exercise the 63/64 local-contrast thresholds.
            v = [0.0, 1.0, 7.0, 8.0, 9.0, 31.0, 63.0, 64.0, 65.0, 127.0, 255.0][
                (3 * x + 5 * y + x * y) % 11
            ]
            if (x + 2 * y) % 7 == 0:
                v = float((x * 13 + y * 23) % 256)
            a.append(v)
            # Quarter-step deltas around the threshold; distinct from a at
            # zero, positive and negative differences.
            d = [-64.0, -8.25, -8.0, -7.75, -7.0, 0.0, 7.0, 7.75, 8.0, 8.25, 64.0][
                (x + 3 * y) % 11
            ]
            b.append(max(0.0, min(255.0, v + d)))
    # Uniform bright frame: zero local contrast, so the contrast factor is
    # one and a difference from b is retained even at large magnitude.
    c = [100.0] * (32 * 8)
    write(str(out / "f1x_synth_a.f32"), a)
    write(str(out / "f1x_synth_b.f32"), b)
    write(str(out / "f1x_synth_c.f32"), c)
    # Uniform frames above the difference threshold at half steps exercise the
    # native vcvtps2dq round-to-nearest-even conversion into optional outputs.
    for name, value in (
        ("f1x_sink_110p5.f32", 110.5),
        ("f1x_sink_111p5.f32", 111.5),
        ("f1x_sink_112p5.f32", 112.5),
        ("f1x_sink_116.f32", 116.0),
    ):
        write(str(out / name), [value] * (32 * 8))


if __name__ == "__main__":
    main()
