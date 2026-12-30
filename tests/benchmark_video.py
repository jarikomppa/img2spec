#!/usr/bin/env python3
"""End-to-end video pipeline benchmark for img2spec.

benchmark.py measures the processing core through --pipe with pre-generated
frames on stdin. This script measures the real three-stage export chain used
by the video workflow:

    ffmpeg (decode/scale -> raw RGB24) | img2spec --pipe | ffmpeg (encode)

It generates a synthetic source clip with ffmpeg (lavfi testsrc2) and times:

  decode_only  - ffmpeg decode alone (I/O + decoder baseline);
  process_only - decode -> img2spec --pipe -> null sink (processing share);
  full_pipeline - decode -> img2spec --pipe -> H.264 encode (end-to-end).

The reported fps and realtime factor (`clip_seconds / wall_seconds`) show
whether the processing stage keeps up with realtime video. Timings are machine
dependent, so this is a manual benchmark and not part of CTest.

Usage:
    python tests/benchmark_video.py --exe build/Release/img2spec_video.exe \
        --workspace tests/fixtures/workspaces/zx_base.isw \
        --seconds 4 --runs 2 --json out/video-benchmark.json

Exit code 77 means ffmpeg/ffprobe was not available (CTest skip convention).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent

DEVNULL = subprocess.DEVNULL
PROCESSED_RE = re.compile(r"processed (\d+) frames")


def ffmpeg_available() -> bool:
    return shutil.which("ffmpeg") is not None and shutil.which("ffprobe") is not None


def make_clip(path: Path, src_w: int, src_h: int, fps: int, seconds: float) -> None:
    cmd = [
        "ffmpeg", "-y", "-v", "error",
        "-f", "lavfi",
        "-i", f"testsrc2=size={src_w}x{src_h}:rate={fps}:duration={seconds}",
        "-c:v", "mpeg4", "-q:v", "2", "-pix_fmt", "yuv420p",
        str(path),
    ]
    subprocess.run(cmd, check=True, stdout=DEVNULL, stderr=subprocess.PIPE)


def build_commands(exe: Path, workspace: Path, clip: Path, in_w: int, in_h: int,
                   out_w: int, out_h: int, fps: int, mode: str,
                   out_path: Path):
    decode_in = [
        "ffmpeg", "-nostdin", "-v", "error", "-i", str(clip),
        "-map", "0:v:0",
        "-vf", f"fps={fps},scale={in_w}:{in_h}",
    ]
    if mode == "decode_only":
        return decode_in + ["-f", "null", "-"], None, None

    dec = decode_in + ["-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
    img = [
        str(exe), str(workspace), "--pipe",
        "--width", str(in_w), "--height", str(in_h),
    ]
    raw_in = [
        "ffmpeg", "-nostdin", "-v", "error",
        "-f", "rawvideo", "-pix_fmt", "rgba",
        "-s", f"{out_w}x{out_h}", "-framerate", str(fps), "-i", "-",
    ]
    if mode == "process_only":
        enc = raw_in + ["-f", "null", "-"]
    else:
        enc = raw_in + [
            "-c:v", "libx264", "-preset", "veryfast", "-crf", "20",
            "-pix_fmt", "yuv420p", "-y", str(out_path),
        ]
    return dec, img, enc


def run_once(exe: Path, workspace: Path, clip: Path, in_w: int, in_h: int,
             out_w: int, out_h: int, fps: int, mode: str, out_path: Path) -> dict:
    dec, img, enc = build_commands(
        exe, workspace, clip, in_w, in_h, out_w, out_h, fps, mode, out_path)

    start = time.perf_counter()
    if img is None:
        # decode_only: a single ffmpeg process
        p = subprocess.Popen(dec, stdout=DEVNULL, stderr=subprocess.PIPE)
        _, dec_err = p.communicate()
        elapsed = time.perf_counter() - start
        if p.returncode != 0:
            raise RuntimeError(
                f"decode failed ({p.returncode}): "
                f"{dec_err.decode('utf-8', errors='replace')[-1000:]}")
        return {"seconds": elapsed, "frames": None}

    p_dec = subprocess.Popen(dec, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    p_img = subprocess.Popen(img, stdin=p_dec.stdout, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE)
    p_enc = subprocess.Popen(enc, stdin=p_img.stdout, stdout=DEVNULL,
                             stderr=subprocess.PIPE)
    # Close our copies of the pipe ends so EOF propagates through the chain.
    p_dec.stdout.close()
    p_img.stdout.close()

    img_err = p_img.stderr.read()
    dec_err = p_dec.stderr.read()
    enc_err = p_enc.stderr.read()
    p_dec.wait()
    p_img.wait()
    p_enc.wait()
    elapsed = time.perf_counter() - start

    for name, proc, err in (("decode", p_dec, dec_err),
                            ("img2spec", p_img, img_err),
                            ("encode", p_enc, enc_err)):
        if proc.returncode != 0:
            raise RuntimeError(
                f"{name} failed ({proc.returncode}): "
                f"{err.decode('utf-8', errors='replace')[-1500:]}")

    text = img_err.decode("utf-8", errors="replace")
    m = PROCESSED_RE.search(text)
    if not m:
        raise RuntimeError(f"cannot parse frame count from img2spec stderr:\n{text[-1500:]}")
    return {"seconds": elapsed, "frames": int(m.group(1))}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--workspace", type=Path,
                        default=HERE / "fixtures" / "workspaces" / "zx_base.isw")
    parser.add_argument("--seconds", type=float, default=4.0, help="synthetic clip length")
    parser.add_argument("--fps", type=int, default=25)
    parser.add_argument("--src-width", type=int, default=320)
    parser.add_argument("--src-height", type=int, default=200)
    parser.add_argument("--out-width", type=int, default=256)
    parser.add_argument("--out-height", type=int, default=192)
    parser.add_argument("--runs", type=int, default=2)
    parser.add_argument("--json", type=Path, help="write results as JSON")
    args = parser.parse_args(argv)

    if not ffmpeg_available():
        print("SKIP: ffmpeg/ffprobe not found in PATH", file=sys.stderr)
        return 77
    exe = args.exe.resolve()
    workspace = args.workspace.resolve()
    if not exe.exists():
        print(f"error: executable not found: {exe}", file=sys.stderr)
        return 2
    if not workspace.exists():
        print(f"error: workspace not found: {workspace}", file=sys.stderr)
        return 2

    tmpdir = Path(tempfile.mkdtemp(prefix="img2spec_video_bench_"))
    try:
        clip = tmpdir / "clip.mp4"
        make_clip(clip, args.src_width, args.src_height, args.fps, args.seconds)
        clip_seconds = args.seconds

        results = []
        for mode in ("decode_only", "process_only", "full_pipeline"):
            out_path = tmpdir / "out.mp4"
            # warm-up (file cache, process binaries)
            run_once(exe, workspace, clip, args.src_width, args.src_height,
                     args.out_width, args.out_height, args.fps, mode, out_path)
            runs = []
            for _ in range(args.runs):
                runs.append(run_once(exe, workspace, clip, args.src_width,
                                     args.src_height, args.out_width,
                                     args.out_height, args.fps, mode, out_path))
            seconds = statistics.median(r["seconds"] for r in runs)
            frames = runs[0]["frames"]
            entry = {
                "name": mode,
                "runs": args.runs,
                "wall_median_s": seconds,
                "realtime_factor": (clip_seconds / seconds) if seconds > 0 else 0.0,
                "effective_fps": (frames / seconds) if (frames and seconds > 0) else None,
                "frames": frames,
                "samples": runs,
            }
            results.append(entry)
            fps_txt = f"{entry['effective_fps']:7.2f}" if entry["effective_fps"] else "    n/a"
            print(
                f"{mode:14s} wall={seconds:7.3f} s  "
                f"realtime={entry['realtime_factor']:6.2f}x  "
                f"fps={fps_txt}  clip={clip_seconds:g}s/{args.fps}fps"
            )

        report = {
            "exe": str(exe),
            "exe_bytes": exe.stat().st_size,
            "workspace": str(workspace),
            "clip": {
                "seconds": clip_seconds,
                "fps": args.fps,
                "src_size": [args.src_width, args.src_height],
                "out_size": [args.out_width, args.out_height],
            },
            "runs_per_case": args.runs,
            "results": results,
        }
        if args.json:
            args.json.parent.mkdir(parents=True, exist_ok=True)
            args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
            print(f"wrote {args.json}")
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
