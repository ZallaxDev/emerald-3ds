"""Optional CI wall-clock profiling for voxel generator subphases.

Timings are wall-clock durations, not exclusive CPU time. Nested subphases
are included in their parents; independent generators can overlap under make.
Do not add their durations to estimate total CI runtime.
Compare like-for-like profiles from multiple runs; a shared runner's speed
can vary even when the generator and its inputs are unchanged. The TSV
records durations in milliseconds and a zero/nonzero completion status.
"""
from contextlib import contextmanager
import os
import time


@contextmanager
def profile(label):
    path = os.environ.get("CI_PROFILE_PATH")
    if not path:
        yield
        return
    start = time.perf_counter_ns()
    status = 0
    try:
        yield
    except BaseException:
        status = 1
        raise
    finally:
        # Each worker writes a single small record. Diagnostics must not
        # change the result of a successful run or hide the original error.
        try:
            with open(path, "a", encoding="utf-8") as output:
                output.write(f"subphase: {label}\t{(time.perf_counter_ns() - start) // 1_000_000}\t{status}\n")
        except OSError:
            pass


def configuration(label):
    """Record counts/worker configuration without changing generator behavior."""
    path = os.environ.get("CI_PROFILE_PATH")
    if path:
        try:
            with open(path, "a", encoding="utf-8") as output:
                output.write(f"configuration: {label}\t0\t0\n")
        except OSError:
            pass
