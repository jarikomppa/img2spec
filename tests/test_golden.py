#!/usr/bin/env python3
"""Black-box golden compatibility tests for the img2spec pipe protocol.

The tests launch the built executable, feed deterministic raw RGB24 frames
through --pipe, and compare the raw RGBA24 output plus optional --dump-scr /
--dump-png files with recorded baselines.

Only the Python standard library is required.

Baseline policy:
  * Every case always checks exit code, output size, alpha, non-uniformity,
    frame count from stderr, dump file names and PNG signatures.
  * If a baseline exists for the current platform in golden_manifest.json,
    the output bytes and hashes must match exactly.
  * If no baseline exists for the current platform yet, the case is run twice
    and must be deterministic; the observed hash is printed so it can be
    recorded with --update on that platform.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from functools import lru_cache
from pathlib import Path

HERE = Path(__file__).resolve().parent
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
TIMEOUT_SECONDS = 180


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


@lru_cache(maxsize=64)
def make_frame(width: int, height: int, frame_index: int) -> bytes:
    """Deterministic RGB24 test pattern: gradient, blocks, dark corner, motion."""
    data = bytearray(width * height * 3)
    idx = 0
    wm1 = max(1, width - 1)
    hm1 = max(1, height - 1)
    denom = max(1, width + height - 2)
    for y in range(height):
        gy = (y * 255) // hm1
        for x in range(width):
            gx = (x * 255) // wm1
            block = ((x // 32) + (y // 24) + frame_index) & 1
            r = (gx + frame_index * 17) & 255
            g = (gy + frame_index * 29) & 255
            b = (((x + y) * 255) // denom + frame_index * 43) & 255
            if block == 0:
                r = (r + 96) & 255
                g = (g + 32) & 255
            if x < width // 8 and y < height // 8:
                r = g = b = 8
            data[idx] = r
            data[idx + 1] = g
            data[idx + 2] = b
            idx += 3
    return bytes(data)


def run_pipe(exe: Path, case: dict, base: Path, dump_root: Path | None) -> tuple[bytes, str, dict]:
    width = int(case["width"])
    height = int(case["height"])
    frames = int(case["frames"])
    workspace = base / case["workspace"]

    cmd = [
        str(exe),
        str(workspace),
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

    dumps = case.get("dumps", {})
    if dumps:
        if dump_root is None:
            raise RuntimeError("internal error: dump_root is required for dump cases")
        for kind in dumps:
            target = dump_root / kind
            target.mkdir(parents=True, exist_ok=True)
            if kind == "scr":
                cmd += ["--dump-scr", str(target)]
            elif kind == "png":
                cmd += ["--dump-png", str(target)]
            else:
                raise ValueError(f"unknown dump kind in case {case['name']}: {kind}")

    payload = b"".join(make_frame(width, height, i) for i in range(frames))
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
        raise AssertionError(
            f"exit code {proc.returncode}; stderr tail:\n{stderr[-2000:]}"
        )
    if f"processed {frames} frames" not in stderr:
        raise AssertionError(
            f"pipe loop did not report {frames} processed frames; stderr tail:\n{stderr[-2000:]}"
        )

    outputs: dict[str, dict] = {}
    if dumps:
        for kind, expected_ext in dumps.items():
            folder = dump_root / kind
            files = sorted(p for p in folder.iterdir() if p.is_file())
            expected_names = [f"frame{i:06d}.{expected_ext}" for i in range(frames)]
            actual_names = [p.name for p in files]
            if actual_names != expected_names:
                raise AssertionError(
                    f"dump {kind}: expected files {expected_names}, got {actual_names}"
                )
            for path in files:
                data = path.read_bytes()
                if kind == "png" and not data.startswith(PNG_SIGNATURE):
                    raise AssertionError(f"dump {kind}: {path.name} is not a PNG")
                if len(data) == 0:
                    raise AssertionError(f"dump {kind}: {path.name} is empty")
                outputs[path.name] = {
                    "bytes": len(data),
                    "sha256": sha256_hex(data),
                }

    return proc.stdout, stderr, outputs


def check_stdout(case: dict, stdout: bytes) -> str:
    frames = int(case["frames"])
    out_w = int(case["out_width"])
    out_h = int(case["out_height"])
    expected_bytes = frames * out_w * out_h * 4
    if len(stdout) != expected_bytes:
        raise AssertionError(
            f"stdout: expected {expected_bytes} bytes, got {len(stdout)}"
        )

    pixels = frames * out_w * out_h
    if stdout[3::4] != b"\xff" * pixels:
        raise AssertionError("stdout: alpha channel is not fully opaque")

    first_pixel = stdout[:4]
    if stdout == first_pixel * pixels:
        raise AssertionError("stdout: output is a single uniform colour")

    return sha256_hex(stdout)


def comparable(outputs: dict) -> dict:
    return {name: {"bytes": v["bytes"], "sha256": v["sha256"]} for name, v in outputs.items()}


def verify_case(
    exe: Path,
    case: dict,
    base: Path,
    baseline: dict | None,
    platform: str,
    tmp: Path,
    update: bool,
) -> tuple[dict, bool, list[str]]:
    """Run one case. Returns (observed_baseline, recorded_platform_baseline, notes)."""
    notes: list[str] = []

    dump_root = tmp / case["name"] if case.get("dumps") else None
    stdout, _stderr, outputs = run_pipe(exe, case, base, dump_root)
    digest = check_stdout(case, stdout)
    observed = {"bytes": len(stdout), "sha256": digest}
    if outputs:
        observed["outputs"] = comparable(outputs)

    if baseline is not None:
        if baseline["bytes"] != observed["bytes"]:
            raise AssertionError(
                f"output size mismatch: expected {baseline['bytes']}, got {observed['bytes']}"
            )
        if baseline["sha256"] != observed["sha256"]:
            raise AssertionError(
                f"sha256 mismatch: expected {baseline['sha256']}, got {observed['sha256']}"
            )
        expected_outputs = baseline.get("outputs", {})
        if expected_outputs != observed.get("outputs", {}):
            raise AssertionError(
                "dump outputs mismatch:\n"
                f"expected {expected_outputs}\n"
                f"got      {observed.get('outputs', {})}"
            )
        return observed, False, notes

    if update:
        return observed, True, notes

    # No baseline for this platform yet: require deterministic repeatability.
    dump_root_2 = tmp / (case["name"] + "-repeat") if case.get("dumps") else None
    stdout_2, _stderr_2, outputs_2 = run_pipe(exe, case, base, dump_root_2)
    digest_2 = check_stdout(case, stdout_2)
    if stdout_2 != stdout or outputs_2 != outputs:
        raise AssertionError("output is not deterministic across two identical runs")
    notes.append(
        f"no {platform} baseline yet; observed sha256={digest} (deterministic across 2 runs)"
    )
    return observed, False, notes


def load_json(path: Path):
    with path.open("r", encoding="utf-8") as f:
        return json.load(f)


def save_json(path: Path, data) -> None:
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path, help="path to img2spec_video")
    parser.add_argument(
        "--cases",
        type=Path,
        default=HERE / "golden_cases.json",
        help="case definitions (default: tests/golden_cases.json)",
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=HERE / "golden_manifest.json",
        help="recorded baselines (default: tests/golden_manifest.json)",
    )
    parser.add_argument(
        "--platform",
        default=sys.platform,
        help="baseline platform key (default: sys.platform)",
    )
    parser.add_argument(
        "--filter",
        default="",
        help="only run cases whose name contains this substring",
    )
    parser.add_argument(
        "--update",
        action="store_true",
        help="record/replace baselines for the current platform",
    )
    args = parser.parse_args(argv)

    exe = args.exe.resolve()
    if not exe.is_file():
        print(f"FAIL: executable not found: {exe}", file=sys.stderr)
        return 2

    base = args.cases.resolve().parent
    cases = load_json(args.cases)
    if args.filter:
        cases = [c for c in cases if args.filter in c["name"]]
        if not cases:
            print(f"FAIL: no cases match filter {args.filter!r}", file=sys.stderr)
            return 2

    if args.manifest.is_file():
        manifest = load_json(args.manifest)
    else:
        manifest = {"version": 1, "baselines": {}}
    manifest.setdefault("version", 1)
    manifest.setdefault("baselines", {})
    platform_baselines = manifest["baselines"].setdefault(args.platform, {})
    if args.update:
        # Replace our platform's baseline with the selected cases only.
        for c in cases:
            platform_baselines.pop(c["name"], None)

    failures = 0
    recorded = 0
    with tempfile.TemporaryDirectory(prefix="img2spec-golden-") as td:
        tmp = Path(td)
        for case in cases:
            name = case["name"]
            baseline = None if args.update else platform_baselines.get(name)
            try:
                observed, should_record, notes = verify_case(
                    exe, case, base, baseline, args.platform, tmp / name, args.update
                )
                if should_record:
                    platform_baselines[name] = observed
                    recorded += 1
                mode = "SEMANTIC" if baseline is None and not args.update else "EXACT"
                print(
                    f"PASS {name} [{mode}] bytes={observed['bytes']} "
                    f"sha256={observed['sha256']}"
                )
                for note in notes:
                    print(f"     note: {note}")
            except Exception as exc:  # noqa: BLE001 - report every failing case
                failures += 1
                print(f"FAIL {name}: {exc}", file=sys.stderr)

    if args.update:
        save_json(args.manifest, manifest)
        print(
            f"Updated {args.manifest} for {args.platform}: {recorded} baseline(s) recorded"
        )
        return 1 if failures else 0

    print(
        f"{len(cases) - failures}/{len(cases)} golden cases passed "
        f"(platform={args.platform}, exact baselines={len(platform_baselines)})"
    )
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
