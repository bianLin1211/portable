"""Reproducible synthetic checks for run_soak_matrix.audit; reads no original logs."""
from __future__ import annotations
import importlib.util
from pathlib import Path

HERE = Path(__file__).resolve().parent


def load_audit():
    spec = importlib.util.spec_from_file_location("soak_matrix", HERE / "run_soak_matrix.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.audit


def trace():
    w, h, f, c = 640, 480, 4, 3
    lines = [f"R14_SOAK_ENV width={w} height={h} frames_per_cycle={f} cycles={c} handles=46 threads=4"]
    for i in range(1, c + 1):
        alloc = 4 * i * f + 2
        lines.append(f"R14_SOAK cycle={i} accepted_stream_frames={2*f} live_blocks_delta=2 "
                     f"allocation_calls={alloc} release_calls={alloc-2} requested_bytes=100 "
                     f"working_set_bytes=100 handles=46 threads=4 both_reset=1")
    alloc = 4 * c * f + 2
    lines.append(f"R14_SOAK_ALLOC_OK accepted_cycles={c} accepted_stream_frames={2*f*c} "
                 f"returned_live_blocks_delta=0 allocation_calls={alloc} release_calls={alloc} "
                 f"handles_delta=0 threads_delta=0 sampled_resources_not_acceptance_criteria=true")
    return ("\n".join(lines) + "\n").encode("ascii")


def main():
    audit = load_audit()
    args = (640, 480, 4, 3)
    raw = trace()
    accepted = audit(raw, *args)
    assert accepted["accepted_stream_frames"] == 24 and accepted["allocation_calls"] == 50
    changed = raw.replace(b"handles=46", b"handles=47").replace(b"threads=4", b"threads=9")
    assert audit(changed, *args)["observed_handle_samples"] == [47]
    rejected = []
    for label, bad, message in (
        ("accepted_frames", raw.replace(b"accepted_stream_frames=8", b"accepted_stream_frames=7", 1), "cycle acceptance"),
        ("terminal_release", raw.replace(b"release_calls=50", b"release_calls=49"), "terminal accounting"),
    ):
        try:
            audit(bad, *args)
        except ValueError as exc:
            assert str(exc) == message
            rejected.append(label)
        else:
            raise AssertionError(f"{label} was accepted")
    print("SOAK_AUDIT_SELFTEST_OK unchanged_accepted=true diagnostic_samples_changed_accepted=true "
          f"corruptions_rejected={len(rejected)} names={','.join(rejected)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
