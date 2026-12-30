#!/usr/bin/env python3
"""Repeatable pipe-mode throughput benchmark for img2spec.

This measures the processing core through the public --pipe contract, i.e.
the same path used by the video exporter and by the black-box golden tests.
It does not measure GUI frame pacing or ffmpeg decoding (those benchmarks are
part of the video work).

Each case is measured with 1 frame and with N frames. The difference gives
the steady-state per-frame cost, separate from one-time process startup
(SDL2 DLL load, workspace parsing, etc.).

Usage:
    python tests/benchmark.py --exe build/Release/img2spec_video.exe \
        --json out/benchmark.json --runs 3 --frames 12
"""

from __future__ import annotations

import argparse
import json
import statistics
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from test_golden import make_frame, sha256_hex  # noqa: E402


def load_json(path: Path):
    with path.open("r", encoding="utf-8") as f:
        return json.load(f)


def run_once(exe: Path, base: Path, case: dict, frames: int) -> dict:
    width = int(case["width"])
    height = int(case["height"])
    payload = b"".join(make_frame(width, height, i) for i in range(frames))
    cmd = [
        str(exe),
        str(base / case["workspace"]),
        "--pipe",
        "--width",
        str(width),
        "--height",
        str(height),
    ]
    if case.get("keys"):
        cmd += ["--keys", str(base / case["keys"])]
    if case.get("interpolate"):
        cmd += ["--interpolate"]

    start = time.perf_counter()
    proc = subprocess.run(
        cmd,
        input=payload,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    elapsed = time.perf_counter() - start
    if proc.returncode != 0:
        raise RuntimeError(
            f"case {case['name']} failed with exit code {proc.returncode}:\n"
            f"{proc.stderr.decode('utf-8', errors='replace')[-2000:]}"
        )
    expected = frames * int(case["out_width"]) * int(case["out_height"]) * 4
    if len(proc.stdout) != expected:
        raise RuntimeError(
            f"case {case['name']}: expected {expected} output bytes, got {len(proc.stdout)}"
        )
    return {
        "seconds": elapsed,
        "sha256": sha256_hex(proc.stdout),
    }


def bench_case(exe: Path, base: Path, case: dict, frames: int, runs: int) -> dict:
    # Warm up once (file cache, first-run allocations), then time runs.
    run_once(exe, base, case, 1)
    run_once(exe, base, case, frames)

    short_runs = [run_once(exe, base, case, 1) for _ in range(runs)]
    long_runs = [run_once(exe, base, case, frames) for _ in range(runs)]

    startup_s = statistics.median(r["seconds"] for r in short_runs)
    long_s = statistics.median(r["seconds"] for r in long_runs)
    if frames > 1:
        steady_s = max(0.0, (long_s - startup_s) / (frames - 1))
    else:
        steady_s = long_s
    steady_ms = steady_s * 1000.0
    return {
        "name": case["name"],
        "frames": frames,
        "runs": runs,
        "startup_median_s": startup_s,
        "long_run_median_s": long_s,
        "steady_state_ms_per_frame": steady_ms,
        "steady_state_fps": (1.0 / steady_s) if steady_s > 0 else 0.0,
        "total_ms_per_frame_median": long_s * 1000.0 / frames,
        "deterministic": len({r["sha256"] for r in long_runs}) == 1,
        "short_runs": short_runs,
        "long_runs": long_runs,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument(
        "--cases", type=Path, default=HERE / "golden_cases.json"
    )
    parser.add_argument("--runs", type=int, default=3, help="timed runs per size")
    parser.add_argument(
        "--frames",
        type=int,
        default=0,
        help="frames in the long run (default: max(8, case frames))",
    )
    parser.add_argument("--filter", default="", help="substring filter on case names")
    parser.add_argument("--json", type=Path, help="write results as JSON")
    args = parser.parse_args(argv)

    exe = args.exe.resolve()
    base = args.cases.resolve().parent
    cases = [
        c
        for c in load_json(args.cases)
        if not c.get("dumps") and (not args.filter or args.filter in c["name"])
    ]
    if not cases:
        print("no matching benchmark cases", file=sys.stderr)
        return 2

    results = []
    for case in cases:
        frames = args.frames if args.frames > 0 else max(8, int(case["frames"]))
        entry = bench_case(exe, base, case, frames, args.runs)
        results.append(entry)
        print(
            f"{case['name']:24s} startup={entry['startup_median_s'] * 1000.0:8.1f} ms "
            f"steady={entry['steady_state_ms_per_frame']:7.2f} ms/frame "
            f"fps={entry['steady_state_fps']:7.2f} "
            f"total={entry['total_ms_per_frame_median']:7.2f} ms/frame "
            f"deterministic={entry['deterministic']}"
        )

    report = {
        "exe": str(exe),
        "exe_bytes": exe.stat().st_size,
        "runs_per_size": args.runs,
        "results": results,
    }
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(f"wrote {args.json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
