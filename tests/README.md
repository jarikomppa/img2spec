# Compatibility tests (M0)

These tests are a black-box safety net around the v5.9 behaviour that must not
change during the refactoring. They use only the Python 3 standard library and
the built `img2spec_video` executable; no test code is linked into the product.

## Quick start

Windows (Visual Studio generator):

```powershell
cmake --build build --config Release --target img2spec_video
ctest --test-dir build -C Release --output-on-failure
```

Linux/macOS (single-config generator):

```bash
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Starting with M1, `--pipe` and one-shot CLI exports parse arguments and run
without initializing SDL/OpenGL, so Linux CI can run CTest without `xvfb-run`.
Only the interactive GUI path creates a window and GL context.

## Test suites

### `test_golden.py` — pipe-mode golden outputs

`golden_cases.json` defines 12 cases. Every case launches:

```
img2spec_video <workspace.isw> --pipe --width W --height H [--keys ...] [--interpolate]
```

and feeds deterministic raw RGB24 frames on stdin. It checks:

* exit code 0 and the `processed N frames` diagnostic;
* raw RGBA32 output size (`frames * device_width * device_height * 4`);
* fully opaque alpha and a non-uniform image;
* exact SHA-256 against `golden_manifest.json` when a baseline exists for the
  current platform;
* deterministic repeatability (two identical runs) when no platform baseline
  exists yet;
* dump files (`frame000000.scr`, `frame000000.png`) sizes, hashes and PNG
  signature for `--dump-scr` / `--dump-png`.

Coverage:

| Area | Cases |
| --- | --- |
| Devices | ZX Spectrum, ZX 3x64, ZX HalfTile, C64 HiRes, C64 Multicolor |
| Modifiers | Scale/Position, RGB, YIQ, HSV, Contrast, Superblack, Curve, Noise, Blur, Edge, Min/Max, Quantize, Ordered Dither, Error Diffusion Dither, Mono Dither |
| Video-style frame stream | 2-frame and 4-frame pipe runs |
| Keyframes | step switching and `--interpolate` with `--keys` |
| Exports via pipe | `--dump-scr`, `--dump-png` |
| Backward compatibility | workspace v4 fixture saved by v5.4 (`legacy_v54.isw`) |

All fixtures are checked in under `tests/fixtures/`.

### `test_cli.py` — one-shot CLI exports

Loads `fixtures/images/pattern.png` plus `fixtures/workspaces/zx_base.isw` and
runs each export flag in a separate process (the CLI parser keeps only the last
export flag):

| Flag | Checked output |
| --- | --- |
| `-p` | PNG signature, exact hash |
| `-h` | ASCII C array, exact hash |
| `-i` | ASCII `.db` include, exact hash |
| `-s` | 6912-byte binary ZX Spectrum dump, exact hash |

Text exports use CRLF on Windows because files are opened in text mode, so
baselines are recorded per platform (`win32`, `linux`, `darwin`).

### `test_keyframes.py` — keyframe semantics (M2)

Exercises keyframe edge cases through `--pipe` without golden baselines:

* keyframe file order does not change output (step and `--interpolate`);
* a present/absent modifier difference between surrounding keys falls back to
  step instead of partially interpolating matching modifiers;
* keyframes shifted by a range start (negative frames) reproduce the
  corresponding slice of the original timeline with the same input frames.

### `history_selftest` — Undo/Redo history (M4)

Runs `img2spec_video --history-selftest` (hidden flag, no window): checks that
adding a modifier and editing its parameter are separate undo steps, undo to
an empty stack and redo chain restore the values, and that a burst of edits
coalesces into a single undo entry. Registered in CTest.

### `preset_selftest` — presets list (M5)

Runs `img2spec_video --preset-selftest` (hidden flag, no window): saves a
preset into `presets/`, checks it appears in the presets listing, clears the
stack, loads it back and verifies the restored modifier parameter, then
removes the temporary file. Registered in CTest.

### `test_frame_loader.cpp` — async preview loader (M2)

Compiled C++ test for `video::FrameLoader`. It generates a short synthetic
clip with ffmpeg and checks sequential frames against synchronous
`video::decode_frame()`, request coalescing, superseded-token `wait_for()`,
backward seek, cached repeat, non-blocking `take()`, and stop/restart. Returns
CTest skip code 77 when ffmpeg is not available.

## Recording baselines for a new platform

Baselines are deliberately keyed by `sys.platform`. Build the reference v5.9
executable on that platform and record:

```bash
python tests/test_golden.py --exe path/to/img2spec_video --update
python tests/test_cli.py --exe path/to/img2spec_video --update
```

Review the manifest diff before committing. If a baseline changes because of an
intentional compatibility-affecting change, call it out in the commit/PR.

## Determinism note

`zx_dithers.isw` keeps `MonoDither.mNoise = 0`. In v5.9 the vendored libdither
uses wall-clock seeded `rand()` for noise/grid/Kallebach/variable-error paths
(`srand(time(NULL))`), so those configurations are not reproducible across
seconds and cannot be pinned bit-for-bit. The fixture still exercises all 15
modifiers, including MonoDither threshold, while remaining deterministic.
Making random dither paths seedable/deterministic is a deliberate follow-up
decision, not part of M0.

## Benchmark

`benchmark.py` measures the processing core through the same `--pipe` contract:

```bash
python tests/benchmark.py --exe build/Release/img2spec_video.exe \
    --runs 3 --frames 12 --json out/benchmark.json
```

For each case it reports one-frame process startup time and steady-state
ms/frame/fps derived from a longer run, separate from one-time startup cost.
It is intentionally not part of CTest because timings are machine dependent.

### Video pipeline benchmark (M3)

`benchmark_video.py` measures the real three-stage video export chain
(`ffmpeg decode -> img2spec --pipe -> ffmpeg encode`) on a synthetic clip
generated with ffmpeg:

```bash
python tests/benchmark_video.py --exe build/Release/img2spec_video.exe \
    --workspace tests/fixtures/workspaces/zx_base.isw \
    --seconds 4 --runs 2 --json out/video-benchmark.json
```

It reports `decode_only`, `process_only` (to a null sink) and `full_pipeline`
(H.264/libx264) wall time, realtime factor and effective fps. Exits with code
77 when ffmpeg/ffprobe are not in PATH. Also manual, not part of CTest.

M3 baseline comparison: `docs/m3-performance.md`.
