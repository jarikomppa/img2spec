# M0 baseline (v5.9)

Captured from the unmodified v5.9 Windows x64 MSVC Release build before M1
refactoring starts. This document records the compatibility and performance
baseline that later stages are compared against.

## Golden compatibility set

* Reference executable: `build/Release/img2spec_video.exe` (v5.9), copied to
  `out/m0/baseline/` during capture.
* 12 `--pipe` golden cases: 5 devices, all 15 modifiers, multi-frame streams,
  keyframe step + interpolation, `--dump-scr`/`--dump-png`, legacy v5.4 `.isw`.
* 4 one-shot CLI exports: `-p` PNG, `-h` C header, `-i` asm include, `-s` SCR.
* Baselines: `tests/golden_manifest.json`, `tests/cli_manifest.json` (`win32`).
  Linux/macOS baselines are recorded when CI first runs on those platforms.

A nondeterminism finding during baseline capture was fixed in the fixture
rather than the code: `zx_dithers.isw` initially left `MonoDither.mNoise` at
0.55, and libdither's `rand_float()` seeds itself with `time(NULL)`, so two runs
in different seconds produced different output. With `mNoise = 0` the fixture
covers all 15 modifiers and is bit-reproducible. Time-seeded paths (noise
threshold, grid, Kallebach, variable error diffusion) remain a known v5.9
limitation to address deliberately later.

## Pipe benchmark baseline

Environment: Windows x64, MSVC Release, 12-frame pipe runs, 3 timed runs per
size plus warmup. `steady` is derived by subtracting the median 1-frame
startup time from the median 12-frame run, i.e. it estimates per-frame core
cost once the process is running.

| Case | Startup (ms) | Steady (ms/frame) | Steady FPS |
| --- | ---: | ---: | ---: |
| zx_base | 387.0 | 2.99 | 334.9 |
| zx_filters | 396.1 | 12.31 | 81.2 |
| zx_dithers | 415.6 | 31.44 | 31.8 |
| zx_mono_riemersma | 392.8 | 9.44 | 106.0 |
| zx3x64 | 402.2 | 19.20 | 52.1 |
| zxhalftile | 386.1 | 2.71 | 368.7 |
| c64hires | 388.2 | 4.52 | 221.3 |
| c64multicolor | 385.8 | 2.89 | 345.7 |
| zx_rgb_keys_step | 386.7 | 3.02 | 330.6 |
| zx_rgb_keys_interp | 386.9 | 3.13 | 319.3 |
| legacy_v54 | 395.3 | 10.74 | 93.1 |

Key observations for later stages:

* The processing core is already fast enough for 25/30/60 fps at ZX
  resolution; the dominant `--pipe` cost is one-time startup (~0.39 s).
* Startup includes SDL2 DLL loading and, for a positional `.isw` argument, a
  failing `loadimg()` attempt to decode the `.isw` as an image (multiple
  ~16-20 ms retry delays). Removing that misparse is a cheap M1 win.
* `zx_filters` and `zx_dithers` are the expensive stacks: filter chain plus
  dithering (32 FPS steady at 256×192). Any SIMD/algorithm work should target
  these cases while preserving golden hashes.
* Full video timing (ffmpeg decode/encode, per-frame ffmpeg spawn, export
  pipeline) is not covered by this pipe core benchmark and must be measured in
  M2/M3.
