"""A process that exits with background work pending keeps its exit status.

usage: exit_status.py <prism_exit_status_test>
"""
import subprocess
import sys
import time

exe = sys.argv[1]
failed = False


def run(mode, status, work_ms, max_seconds):
    global failed
    start = time.monotonic()
    result = subprocess.run([exe, mode, str(status), str(work_ms)], capture_output=True, text=True, timeout=120)
    seconds = time.monotonic() - start
    ok = result.returncode == status and seconds < max_seconds
    print(f"{mode} status {status} work {work_ms} ms: exit {result.returncode} after {seconds:.1f} s "
          f"{'ok' if ok else 'FAILED'}")
    failed |= not ok


# Work that outlasts the guard's first wait (2 s): a host still exits with its own status.
run("host", 3, 4000, 25)
run("host", 0, 4000, 25)
# A program that gave its status ends at once with it.
run("program", 5, 20000, 15)
# No work pending.
run("host", 7, 0, 10)
sys.exit(1 if failed else 0)
