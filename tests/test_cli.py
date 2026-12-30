#!/usr/bin/env python3
"""Black-box compatibility tests for the command-line export modes.

The tests load a deterministic PNG image and a ZX Spectrum workspace, then
exercise every one-shot export flag:

    -p out.png   PNG (device-resolution rendered image)
    -h out.h     C array with bitmap + attributes
    -i out.inc   assembler .db include
    -s out.scr   binary ZX Spectrum screen dump (6912 bytes)

Each export is launched as a separate process because the CLI parser keeps
only the last export flag. On Windows the text exports use CRLF because the
files are opened in text mode; baselines are therefore recorded per platform.

Only the Python standard library is required. On Linux run the tests under
xvfb-run, because the legacy CLI initialises SDL/OpenGL before parsing the
export flag (this will be removed in M1).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
TIMEOUT_SECONDS = 120

IMAGE = "fixtures/images/pattern.png"
WORKSPACE = "fixtures/workspaces/zx_base.isw"

EXPORTS = [
    {"name": "png", "flag": "-p", "ext": "png"},
    {"name": "h", "flag": "-h", "ext": "h"},
    {"name": "inc", "flag": "-i", "ext": "inc"},
    {"name": "scr", "flag": "-s", "ext": "scr"},
]


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def validate_output(export: dict, data: bytes) -> None:
    name = export["name"]
    if len(data) == 0:
        raise AssertionError(f"{name}: output file is empty")
    if name == "png":
        if not data.startswith(PNG_SIGNATURE):
            raise AssertionError("png: missing PNG signature")
    elif name == "scr":
        if len(data) != 6912:
            raise AssertionError(f"scr: expected 6912 bytes, got {len(data)}")
    else:
        try:
            text = data.decode("ascii")
        except UnicodeDecodeError as exc:
            raise AssertionError(f"{name}: output is not ASCII text: {exc}") from exc
        if name == "inc" and ".db #0x" not in text:
            raise AssertionError("inc: expected assembler .db #0x directives")
        if name == "h" and "," not in text:
            raise AssertionError("h: expected comma-separated byte values")


def run_export(exe: Path, base: Path, export: dict, out_path: Path) -> dict:
    cmd = [
        str(exe),
        str(base / IMAGE),
        str(base / WORKSPACE),
        export["flag"],
        str(out_path),
    ]
    proc = subprocess.run(
        cmd,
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
    if not out_path.is_file():
        raise AssertionError(
            f"export {export['flag']} did not create {out_path.name}; "
            f"stderr tail:\n{stderr[-2000:]}"
        )
    data = out_path.read_bytes()
    validate_output(export, data)
    return {"bytes": len(data), "sha256": sha256_hex(data)}


def verify_export(
    exe: Path,
    base: Path,
    export: dict,
    baseline: dict | None,
    platform: str,
    tmp: Path,
    update: bool,
) -> tuple[dict, bool, list[str]]:
    notes: list[str] = []
    out_path = tmp / f"{export['name']}.{export['ext']}"
    observed = run_export(exe, base, export, out_path)

    if baseline is not None:
        if baseline["bytes"] != observed["bytes"]:
            raise AssertionError(
                f"output size mismatch: expected {baseline['bytes']}, got {observed['bytes']}"
            )
        if baseline["sha256"] != observed["sha256"]:
            raise AssertionError(
                f"sha256 mismatch: expected {baseline['sha256']}, got {observed['sha256']}"
            )
        return observed, False, notes

    if update:
        return observed, True, notes

    # No baseline for this platform yet: require deterministic repeatability.
    out_path_2 = tmp / f"{export['name']}-repeat.{export['ext']}"
    observed_2 = run_export(exe, base, export, out_path_2)
    if observed_2 != observed:
        raise AssertionError("export is not deterministic across two identical runs")
    notes.append(
        f"no {platform} baseline yet; observed sha256={observed['sha256']} "
        "(deterministic across 2 runs)"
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
        "--manifest",
        type=Path,
        default=HERE / "cli_manifest.json",
        help="recorded baselines (default: tests/cli_manifest.json)",
    )
    parser.add_argument(
        "--platform",
        default=sys.platform,
        help="baseline platform key (default: sys.platform)",
    )
    parser.add_argument(
        "--filter",
        default="",
        help="only run exports whose name contains this substring",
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

    base = HERE
    exports = [e for e in EXPORTS if args.filter in e["name"]]
    if not exports:
        print(f"FAIL: no exports match filter {args.filter!r}", file=sys.stderr)
        return 2

    if args.manifest.is_file():
        manifest = load_json(args.manifest)
    else:
        manifest = {"version": 1, "baselines": {}}
    manifest.setdefault("version", 1)
    manifest.setdefault("baselines", {})
    platform_baselines = manifest["baselines"].setdefault(args.platform, {})
    if args.update:
        for export in exports:
            platform_baselines.pop(export["name"], None)

    failures = 0
    recorded = 0
    with tempfile.TemporaryDirectory(prefix="img2spec-cli-") as td:
        tmp = Path(td)
        for export in exports:
            name = export["name"]
            baseline = None if args.update else platform_baselines.get(name)
            try:
                observed, should_record, notes = verify_export(
                    exe, base, export, baseline, args.platform, tmp, args.update
                )
                if should_record:
                    platform_baselines[name] = observed
                    recorded += 1
                mode = "SEMANTIC" if baseline is None and not args.update else "EXACT"
                print(
                    f"PASS cli_{name} [{mode}] bytes={observed['bytes']} "
                    f"sha256={observed['sha256']}"
                )
                for note in notes:
                    print(f"     note: {note}")
            except Exception as exc:  # noqa: BLE001 - report every failing export
                failures += 1
                print(f"FAIL cli_{name}: {exc}", file=sys.stderr)

    if args.update:
        save_json(args.manifest, manifest)
        print(
            f"Updated {args.manifest} for {args.platform}: {recorded} baseline(s) recorded"
        )
        return 1 if failures else 0

    print(
        f"{len(exports) - failures}/{len(exports)} CLI export cases passed "
        f"(platform={args.platform}, exact baselines={len(platform_baselines)})"
    )
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
