#!/usr/bin/env python3
"""Black-box keyframe semantics tests for --pipe.

Differences from golden cases (no baselines required):
  * keyframe file order must not matter (loader sorts by frame);
  * interpolation falls back to step when modifier stacks differ instead of
    partially interpolating matching prefixes;
  * keyframes shifted by an export range start (negative frames) reproduce
    the same frames as the corresponding slice of the original timeline.

Only the Python standard library is required.
"""

from __future__ import annotations

import argparse
import copy
import json
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from test_golden import make_frame  # noqa: E402

W = 256
H = 192
FRAME_BYTES = W * H * 4
TIMEOUT_SECONDS = 120


def load_json(path: Path):
    with path.open("r", encoding="utf-8") as f:
        return json.load(f)


def run_pipe(
    exe: Path,
    workspace: Path,
    keys_path: Path,
    frames: int,
    interpolate: bool = False,
    start_frame: int = 0,
) -> bytes:
    cmd = [
        str(exe),
        str(workspace),
        "--pipe",
        "--width",
        str(W),
        "--height",
        str(H),
        "--keys",
        str(keys_path),
    ]
    if interpolate:
        cmd.append("--interpolate")
    payload = b"".join(make_frame(W, H, i) for i in range(start_frame, start_frame + frames))
    proc = subprocess.run(
        cmd,
        input=payload,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=TIMEOUT_SECONDS,
        check=False,
    )
    stderr = proc.stderr.decode("utf-8", errors="replace")
    if proc.returncode != 0:
        raise AssertionError(f"exit code {proc.returncode}; stderr tail:\n{stderr[-2000:]}")
    if f"processed {frames} frames" not in stderr:
        raise AssertionError(f"expected {frames} frames; stderr tail:\n{stderr[-2000:]}")
    expected = frames * FRAME_BYTES
    if len(proc.stdout) != expected:
        raise AssertionError(f"stdout size {len(proc.stdout)} != {expected}")
    return proc.stdout


def write_json(path: Path, data) -> None:
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path, help="path to img2spec_video")
    args = parser.parse_args(argv)

    exe = args.exe.resolve()
    if not exe.is_file():
        print(f"FAIL: executable not found: {exe}", file=sys.stderr)
        return 2

    base = HERE / "fixtures"
    workspace = base / "workspaces" / "zx_rgb_keys.isw"
    keys_fixture = load_json(base / "keys" / "zx_rgb_keys.keyframes.json")
    failures = 0

    def check(name: str, fn) -> None:
        nonlocal failures
        try:
            fn()
            print(f"PASS {name}")
        except Exception as exc:  # noqa: BLE001 - report all failures
            failures += 1
            print(f"FAIL {name}: {exc}", file=sys.stderr)

    with tempfile.TemporaryDirectory(prefix="img2spec-keys-") as td:
        tmp = Path(td)

        def order_independent() -> None:
            # Three keys, same contents in different file orders.
            sorted_keys = copy.deepcopy(keys_fixture)
            third = copy.deepcopy(sorted_keys["Keys"][-1])
            third["frame"] = 3
            third["Stack"]["Item[0]"]["mR"] = 0.4
            sorted_keys["Keys"].append(third)
            unsorted_keys = copy.deepcopy(sorted_keys)
            unsorted_keys["Keys"] = [
                unsorted_keys["Keys"][2],
                unsorted_keys["Keys"][0],
                unsorted_keys["Keys"][1],
            ]
            p_sorted = tmp / "sorted.keys.json"
            p_unsorted = tmp / "unsorted.keys.json"
            write_json(p_sorted, sorted_keys)
            write_json(p_unsorted, unsorted_keys)
            for interp in (False, True):
                a = run_pipe(exe, workspace, p_sorted, 5, interp)
                b = run_pipe(exe, workspace, p_unsorted, 5, interp)
                if a != b:
                    raise AssertionError(
                        f"output depends on key order (interpolate={interp})"
                    )

        def mismatch_falls_back_to_step() -> None:
            # Key 0 has RGB + Contrast; key 2 has RGB only. A partial
            # interpolation of RGB would differ from hold/step semantics.
            mismatch = copy.deepcopy(keys_fixture)
            mismatch["Keys"][0]["Stack"]["Item[1]"] = {
                "Name": "Contrast",
                "Type": 8,
                "mEnabled": 1,
                "mR_en": 1,
                "mG_en": 1,
                "mB_en": 1,
                "mC": 1.2,
                "mB": 0.0,
                "mP": 0.5,
            }
            p_mismatch = tmp / "mismatch.keys.json"
            write_json(p_mismatch, mismatch)
            step = run_pipe(exe, workspace, p_mismatch, 4, False)
            interp = run_pipe(exe, workspace, p_mismatch, 4, True)
            if step != interp:
                raise AssertionError(
                    "present/absent modifier stack should fall back to step"
                )

        def shifted_range_matches_original() -> None:
            original = tmp / "original.keys.json"
            write_json(original, keys_fixture)
            shifted_keys = copy.deepcopy(keys_fixture)
            for entry in shifted_keys["Keys"]:
                entry["frame"] -= 1
            shifted = tmp / "shifted.keys.json"
            write_json(shifted, shifted_keys)
            for interp in (False, True):
                orig_out = run_pipe(exe, workspace, original, 5, interp)
                # Export range starting at frame 1 feeds input frames 1..4
                # with keys shifted by -1.
                shifted_out = run_pipe(exe, workspace, shifted, 4, interp, start_frame=1)
                if shifted_out != orig_out[FRAME_BYTES:]:
                    raise AssertionError(
                        f"shifted keyframes differ from original frames 1..4 (interpolate={interp})"
                    )

        check("key_order_independent", order_independent)
        check("stack_mismatch_falls_back_to_step", mismatch_falls_back_to_step)
        check("shifted_range_matches_original", shifted_range_matches_original)

    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
