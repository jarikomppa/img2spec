#!/usr/bin/env python3
"""GUI smoke test: opens the window for a few frames with a moving synthetic
cursor and fails if Dear ImGui reports visible items with conflicting IDs.

Returns 77 (CTest skip) when no display is available (headless Linux CI).
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--frames", type=int, default=40)
    args = parser.parse_args()
    exe = args.exe.resolve()

    if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or
                                                  os.environ.get("WAYLAND_DISPLAY")):
        print("SKIP ui_smoke: no display")
        return 77

    workspace = HERE / "fixtures" / "workspaces" / "legacy_v54.isw"
    cmd = [str(exe), str(workspace), "--ui-smoke", "--ui-smoke-frames", str(args.frames)]
    proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    err = proc.stderr.decode("utf-8", errors="replace")
    if proc.returncode != 0 or "PASS ui_smoke" not in err:
        print(f"FAIL ui_smoke: exit={proc.returncode}\n{err[-2000:]}", file=sys.stderr)
        return 1
    line = [l for l in err.splitlines() if "PASS ui_smoke" in l][-1]
    print(line)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
