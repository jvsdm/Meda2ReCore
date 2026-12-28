"""Runs every test_*.py of this folder with the test tree as argument; prints PASS/FAIL per test (in name order) and
exits 1 if any failed. The tests run side by side (each has its own temp folder or only reads), --jobs N at a time
(default: the cores less 2, at most 6); --jobs 1 runs them one after the other.
Usage: py -3.12 tools/native/tests/run_all.py <tree> [--jobs N] [extra args passed to each test]"""
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent


def run(t, argv):
    r = subprocess.run([sys.executable, str(t)] + argv, capture_output=True, text=True, encoding="utf-8",
                       errors="replace")
    return t, r


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    jobs = max(1, min(6, (os.cpu_count() or 4) - 2))
    if "--jobs" in argv:
        i = argv.index("--jobs")
        jobs = max(1, int(argv[i + 1]))
        argv = argv[:i] + argv[i + 2:]
    sys.stdout.reconfigure(errors="replace")  # a test's output may hold what the console cannot show
    start = time.time()
    tests = sorted(HERE.glob("test_*.py"))
    with ThreadPoolExecutor(jobs) as pool:
        results = list(pool.map(lambda t: run(t, argv), tests))
    failed = []
    for t, r in results:
        last = (r.stdout.strip().splitlines() or ["(no output)"])[-1]
        ok = r.returncode == 0
        print(f"{'PASS' if ok else 'FAIL'}  {t.name}: {last}")
        if not ok:
            failed.append(t.name)
            if r.stderr.strip():
                print("   " + r.stderr.strip().splitlines()[-1])
    print(f"{len(tests)} tests, {jobs} at a time, {time.time() - start:.0f} s")
    print(f"{len(failed)} failed" if failed else "all passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
