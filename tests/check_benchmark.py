#!/usr/bin/env python3
"""Regression gate for tests/benchmark.py results.

Reads the JSON written by benchmark.py and fails when any known case exceeds
its (generous, machine-independent) steady-state ms/frame ceiling. Thresholds
are intentionally loose so CI runners do not flake; they catch real
regressions (e.g. accidental per-frame allocations or lost SSE paths).

Usage:
    python tests/check_benchmark.py --json build/benchmark.json
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

# Case -> max allowed steady-state ms/frame (generous ceilings).
LIMITS = {
    "zx_base": 12.0,
    "zx_filters": 30.0,
    "zx_dithers": 40.0,
    "zx_mono_riemersma": 20.0,
    "zx3x64": 25.0,
    "zxhalftile": 12.0,
    "c64hires": 15.0,
    "c64multicolor": 12.0,
    "zx_rgb_keys_step": 12.0,
    "zx_rgb_keys_interp": 12.0,
    "legacy_v54": 35.0,
}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--json", required=True, type=Path)
    args = parser.parse_args()
    report = json.loads(args.json.read_text(encoding="utf-8"))
    failures = []
    checked = 0
    for entry in report.get("results", []):
        name = entry.get("name")
        limit = LIMITS.get(name)
        if limit is None:
            continue
        ms = float(entry.get("steady_state_ms_per_frame", 0.0))
        checked += 1
        status = "ok" if ms <= limit else "FAIL"
        print(f"{name:24s} {ms:7.2f} ms/frame (limit {limit:.1f}) {status}")
        if ms > limit:
            failures.append((name, ms, limit))
    if checked == 0:
        print("check_benchmark: no known cases in report", file=sys.stderr)
        return 2
    if failures:
        for name, ms, limit in failures:
            print(f"BENCHMARK REGRESSION: {name} {ms:.2f} > {limit:.1f} ms/frame",
                  file=sys.stderr)
        return 1
    print(f"PASS benchmark gate: {checked} cases within thresholds")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
