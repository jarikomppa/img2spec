#!/usr/bin/env python3
"""CLI batch folder conversion test (P4): --batch in out --batch-format."""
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
    exe = args.exe.resolve()
    ws = HERE / "fixtures" / "workspaces" / "zx_base.isw"
    img = HERE / "fixtures" / "images" / "pattern.png"
    tmp = Path(tempfile.mkdtemp(prefix="img2spec_batch_"))
    try:
        ind = tmp / "in"
        outd = tmp / "out"
        ind.mkdir()
        shutil.copyfile(img, ind / "a.png")
        shutil.copyfile(img, ind / "b.png")
        for fmt, ext, min_size in (("scr", ".scr", 6912), ("png", ".png", 100)):
            out = outd / fmt
            r = subprocess.run([str(exe), str(ws), "--batch", str(ind), str(out),
                                "--batch-format", fmt], stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
            if r.returncode != 0:
                print("batch failed:", r.stderr.decode("utf-8", errors="replace"), file=sys.stderr)
                return 1
            files = sorted(p.name for p in out.iterdir())
            if files != ["a" + ext, "b" + ext]:
                print(f"unexpected outputs for {fmt}: {files}", file=sys.stderr)
                return 1
            for p in out.iterdir():
                if p.stat().st_size < min_size:
                    print(f"output too small: {p}", file=sys.stderr)
                    return 1
        print("PASS batch: scr/png batch conversion ok")
        return 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
