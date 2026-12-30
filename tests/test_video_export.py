#!/usr/bin/env python3
"""End-to-end video pipeline test: ffmpeg decode -> img2spec --pipe -> ffmpeg encode.

Skips with exit code 77 when ffmpeg/ffprobe are not available.
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True, type=Path)
    args = ap.parse_args()
    if not (shutil.which("ffmpeg") and shutil.which("ffprobe")):
        print("SKIP video_export: ffmpeg/ffprobe not found")
        return 77
    exe = args.exe.resolve()
    ws = HERE / "fixtures" / "workspaces" / "zx_base.isw"
    tmp = Path(tempfile.mkdtemp(prefix="img2spec_video_e2e_"))
    try:
        clip = tmp / "in.mp4"
        out = tmp / "out.mp4"
        gen = subprocess.run([
            "ffmpeg", "-y", "-v", "error", "-f", "lavfi",
            "-i", "testsrc=size=64x48:rate=10:duration=1",
            "-c:v", "mpeg4", "-q:v", "3", "-pix_fmt", "yuv420p", str(clip),
        ], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if gen.returncode != 0:
            print("SKIP video_export: cannot generate clip", file=sys.stderr)
            return 77
        dec = subprocess.Popen([
            "ffmpeg", "-nostdin", "-v", "error", "-i", str(clip),
            "-f", "rawvideo", "-pix_fmt", "rgb24", "-",
        ], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        img = subprocess.Popen([
            str(exe), str(ws), "--pipe", "--width", "64", "--height", "48",
        ], stdin=dec.stdout, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        enc = subprocess.Popen([
            "ffmpeg", "-nostdin", "-v", "error", "-y",
            "-f", "rawvideo", "-pix_fmt", "rgba", "-s", "256x192", "-framerate", "10",
            "-i", "-", "-c:v", "libx264", "-preset", "ultrafast", "-crf", "23",
            "-pix_fmt", "yuv420p", str(out),
        ], stdin=img.stdout, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        dec.stdout.close()
        img.stdout.close()
        img_err = img.stderr.read()
        dec_err = dec.stderr.read()
        enc_err = enc.stderr.read()
        dec.wait(); img.wait(); enc.wait()
        if dec.returncode != 0 or img.returncode != 0 or enc.returncode != 0:
            print("video_export pipeline failed:", (dec_err + img_err + enc_err).decode("utf-8", errors="replace")[-1500:], file=sys.stderr)
            return 1
        if "processed 10 frames" not in img_err.decode("utf-8", errors="replace"):
            print("video_export: unexpected frame count\n", img_err.decode("utf-8", errors="replace"), file=sys.stderr)
            return 1
        probe = subprocess.run([
            "ffprobe", "-v", "error", "-select_streams", "v:0",
            "-show_entries", "stream=width,height,nb_frames", "-of", "csv=p=0", str(out),
        ], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        info = probe.stdout.decode().strip()
        if probe.returncode != 0 or not info.startswith("256,192,"):
            print(f"video_export: bad output probe: {info!r} {probe.stderr.decode()}", file=sys.stderr)
            return 1
        print(f"PASS video_export: {info}")
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
