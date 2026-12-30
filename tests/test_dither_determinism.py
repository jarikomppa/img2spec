#!/usr/bin/env python3
"""Checks that stochastic dither paths are deterministic across time.

The workspace uses MonoDither families backed by the libdither PRNG:
Threshold(noise), Grid, Kallebach(random) and Variable Error Diffusion.
The executable is run twice with a pause longer than one second between
runs, so the old wall-clock `srand(time(NULL))` seeding produced different
output. With the deterministic seedable RNG both outputs must match.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from test_golden import make_frame, sha256_hex  # noqa: E402


def run_once(exe: Path, workspace: Path, width: int, height: int, frames: int) -> bytes:
    payload = b"".join(make_frame(width, height, i) for i in range(frames))
    cmd = [str(exe), str(workspace), "--pipe", "--width", str(width), "--height", str(height)]
    proc = subprocess.run(cmd, input=payload, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if proc.returncode != 0:
        raise RuntimeError(proc.stderr.decode("utf-8", errors="replace")[-1500:])
    return proc.stdout


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True, type=Path)
    args = parser.parse_args()
    exe = args.exe.resolve()
    workspace = HERE / "fixtures" / "workspaces" / "mono_stochastic.isw"
    first = run_once(exe, workspace, 256, 192, 2)
    time.sleep(1.2)
    second = run_once(exe, workspace, 256, 192, 2)
    if len(first) != 2 * 256 * 192 * 4:
        print("FAIL dither_determinism: unexpected output size", file=sys.stderr)
        return 1
    h1 = sha256_hex(first)
    h2 = sha256_hex(second)
    if h1 != h2:
        print(f"FAIL dither_determinism: outputs differ over time ({h1} != {h2})",
              file=sys.stderr)
        return 1
    print(f"PASS dither_determinism: stable over time sha256={h1[:16]}...")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
