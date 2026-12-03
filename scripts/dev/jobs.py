#!/usr/bin/env python3
"""Print a parallel build job count: about 2 GB of available memory per job, capped at the CPU count.

An unbounded -j runs out of memory, which looks like a compiler error. Use it as
`cmake --build build -j "$(python3 scripts/dev/jobs.py)"`. Without /proc/meminfo (not Linux) it
prints the CPU count.
"""

from __future__ import annotations

import argparse
import os
import sys


def available_gib() -> float | None:
    try:
        with open("/proc/meminfo") as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    return int(line.split()[1]) / 1024 / 1024
    except OSError:
        pass
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.parse_args()

    cpus = os.cpu_count() or 1
    gib = available_gib()
    jobs = cpus if gib is None else max(1, min(cpus, int(gib / 2)))
    print(jobs)
    return 0


if __name__ == "__main__":
    sys.exit(main())
