# M3: processing performance (v5.9)

M3 targets the per-frame processing cost of the pipe/video/export path. All
optimizations are output-preserving: the 12 golden pipe cases, 4 CLI exports
and keyframe/frame-loader tests still pass against the existing `win32`
baselines, byte-for-byte. No file format, CLI option, workspace field or
`.scr`/`.keyframes.json` layout changed.

## Results (Windows x64, MSVC Release, `tests/benchmark.py --runs 2 --frames 8`)

Artifacts: `out/m3/benchmark-before.json` (branch base, v5.9 as merged in M2)
and `out/m3/benchmark-after.json`.

| Case | Before ms/frame | After ms/frame | Speedup | After fps |
| --- | ---: | ---: | ---: | ---: |
| `zx_base` | 2.89 | 1.65 | 1.75x | 604 |
| `zx_filters` | 12.18 | 6.82 | 1.79x | 147 |
| `zx_dithers` | 30.85 | 6.77 | 4.56x | 148 |
| `zx_mono_riemersma` | 9.31 | 2.89 | 3.22x | 346 |
| `zx3x64` | 19.30 | 5.17 | 3.73x | 193 |
| `zxhalftile` | 2.61 | 1.37 | 1.91x | 729 |
| `c64hires` | 4.54 | 1.80 | 2.52x | 557 |
| `c64multicolor` | 2.55 | 1.43 | 1.78x | 701 |
| `zx_rgb_keys_step` | 2.86 | 1.71 | 1.67x | 583 |
| `zx_rgb_keys_interp` | 2.99 | 1.66 | 1.80x | 604 |
| `legacy_v54` | 10.56 | 4.37 | 2.42x | 229 |

Per-modifier micro-benchmarks (`out/m3/bench/modifiers.json` before,
`out/m3/bench/after_filters_dither.json` after; 320x200 input -> 256x192
device, 8 frames):

| Case | Before ms/frame | After ms/frame | Speedup |
| --- | ---: | ---: | ---: |
| `d_ordered` | 16.60 | 3.70 | 4.49x |
| `d_errdiff` | 18.45 | 4.47 | 4.13x |
| `d_mono` | 6.29 | 2.15 | 2.93x |
| `f_scale` | 4.09 | 2.81 | 1.46x |
| `f_rgb` | 2.95 | 1.61 | 1.84x |
| `f_hsv` | 3.51 | 2.08 | 1.69x |
| `f_yiq` | 3.15 | 1.62 | 1.95x |
| `f_contrast` | 3.02 | 1.67 | 1.81x |
| `f_superblack` | 2.99 | 1.61 | 1.86x |
| `f_curve` | 3.43 | 1.97 | 1.75x |
| `f_noise` | 5.17 | 1.75 | 2.95x |
| `f_blur` | 3.36 | 2.03 | 1.65x |
| `f_edge` | 4.54 | 2.06 | 2.20x |
| `f_minmax` | 4.63 | 2.31 | 2.01x |
| `f_quantize` | 3.39 | 2.11 | 1.60x |

The fixed pipeline floor (`rgb24_to_word`, `bitmap_to_float`,
`float_to_bitmap`, `words_to_rgba_bytes`, pipe I/O) is ~1.4-1.6 ms/frame at
320x200, which is why single simple filters now hover near that floor.

## End-to-end video pipeline (`tests/benchmark_video.py`)

New benchmark `tests/benchmark_video.py` generates a synthetic clip with
ffmpeg and times the real three-stage export chain (decode -> `--pipe` ->
encode), plus `decode_only` and `process_only` variants. Artifacts:
`out/m3/video-benchmark.json` (`zx_base`) and
`out/m3/video-benchmark-filters.json` (`zx_filters`).

| Workspace | Stage | Wall (4 s clip, 100 frames) | Realtime factor | Effective fps |
| --- | --- | ---: | ---: | ---: |
| `zx_base` | decode_only | 0.025 s | 158x | - |
| `zx_base` | process_only | 0.250 s | 16.0x | 400 |
| `zx_base` | full_pipeline (H.264) | 0.258 s | 15.5x | 388 |
| `zx_filters` | process_only | 0.748 s | 5.35x | 134 |
| `zx_filters` | full_pipeline (H.264) | 0.748 s | 5.35x | 134 |

Both configurations process video far faster than realtime (25 fps source);
the encode stage is hidden behind processing in the full chain.

## What changed

### Generic LCG instead of CRT `rand()` (`NoiseModifier`)

`NoiseModifier` called `srand(mSeed)` + `rand()` from the C runtime, which is
slow and platform dependent. It now uses a local MSVC-compatible LCG
(`state = state*214013 + 2531011`, result `(state >> 16) & 0x7fff`) with the
same `% 1024 - 512` mapping. Output is bit-identical to the Windows baseline
(and now identical on Linux/macOS too). `f_noise`: 5.17 -> 1.75 ms.

### libdither bridge (`src/dither_bridge.h`, modifier headers)

* `LDJitterCache` caches the `LD_JitterFloat` noise field by `(n, sigma, seed)`
  for ordered/error-diffusion modifiers, so unchanged frames do not regenerate
  it.
* `LD_FillColorImage(..., wantLinear)` fills only the buffers the dither
  algorithm actually reads (ordered dither needs sRGB only; error diffusion
  needs both) and uses a precomputed `v / 255.0` table instead of divisions.
* Shared `LD_FillLuma`, `LD_ApplyIndices` helpers avoid repeated per-pixel
  loops in modifier `process()`.

### Ordered and error-diffusion dither (`src/libdither/dither_ordered.c`, `dither_errordiff.c`)

* Ordered: precomputed linear/dithered matrix row and direct `b_srgb` access
  instead of `DitherImage` accessor calls.
* Error diffusion: precomputed `weight / divisor` coefficients and palette
  linear colors, direct clamping, fewer indirect calls and per-frame
  allocations.
* `ditherimage.c`: gamma decode LUT for `DitherImage_set_pixel_rgba`.

### Flat palette lookup cache (`src/libdither/color_cachedpalette.c/.h`)

* `PaletteFlatCache` replaces the uthash per-entry allocations used by
  `CachedPalette` with a flat open-addressing table and generation tags
  (`CachedPalette_free_cache` is O(1) — bump the generation).
* `SRGB` mode compares squared distances (no per-entry `sqrt`) and uses planar
  precomputed palette components; an SSE2 path compares two entries per
  iteration with a scalar fallback for non-x86.
* `d_ordered`: 16.60 -> 3.70 ms, `d_errdiff`: 18.45 -> 4.47 ms.

### Device palette search (`src/zxspectrumdevice.h`, `zx3x64device.h`, `zxhalftiledevice.h`, `c64*device.h`)

* `rgb_to_speccy_pal` uses precomputed 16-bit channel tables, SSE2 `pmaddwd`
  to compute two squared channel differences for four palette entries per
  instruction, and a combined key `(dist << 8) | index` so the lowest index
  still wins ties. Scalar fallback for non-x86. `pick_from_2_*` uses the same
  component tables.
* `ZXSpectrumDevice::find_nearestcolor`, `ZX3x64Device::filter` and
  `ZXHalfTileDevice::filter` reuse the first pass nearest-palette index when
  it already lies inside the selected per-cell color group, skipping a second
  search (mathematically identical result).
* `C64Hires`/`C64Multicolor`: component tables, key encoding with lowest-index
  tie-break, and reuse of the first nearest-color pass in the cell loops.
  `c64hires`: 4.54 -> 1.80 ms, `c64multicolor`: 2.55 -> 1.43 ms.
* `zx3x64`: 19.30 -> 5.17 ms.

### Modifiers (`src/minmaxmodifier.h`, `edgemodifier.h`)

* `MinmaxModifier`: precomputes the rounded-kernel mask once per frame instead
  of calling `sqrt()` for every tap of every pixel, hoists row/column bounds,
  and keeps the exact same float accumulation order.
* `EdgeModifier`: interior fast path with fully unrolled Sobel taps in the
  original accumulation order; border pixels keep the general path.
  `f_edge`: 4.54 -> 2.06 ms, `f_minmax`: 4.63 -> 2.31 ms.

### Riemersma dither (`src/libdither/dither_riemersma.c`)

The space-filling curve is independent of pixel values, so the in-bounds
address traversal is built once per curve/dimensions and replayed every frame
instead of regenerating the L-system string and walking it. Error queue is a
fixed stack array instead of heap-allocated `Queue`. `zx_mono_riemersma`:
9.31 -> 2.89 ms.

### Pipe loop (`src/main.cpp`)

* Input RGB -> 32-bit word conversion uses the already planned buffer reused
  across frames (`sourceBuf` grown on demand) instead of `malloc/free` per
  frame, and the device-sized center copy is a `memcpy` when the input matches
  the device resolution (otherwise copied from the converted words rather
  than re-decoding the RGB bytes).
* `zx_base`: 2.89 -> 1.65 ms, affecting every case in the pipeline.

## Correctness / compatibility

* `ctest --test-dir build -C Release --output-on-failure`: 4/4 passed
  (`golden_pipe` 12/12 exact, `cli_export` 4/4 exact, `keyframes_semantics`,
  `frame_loader`).
* No baseline manifest was modified; all `win32` hashes are unchanged from
  v5.9.
* Linux/macOS CI matrix runs the same tests; the SSE2 paths are guarded by
  `_M_X64/_M_IX86/__SSE2__/__x86_64__/__i386__` with scalar fallbacks.

## Not changed / follow-ups

* `ScalePos` high-quality resampling (`stbir_resize_uint8`) still dominates the
  `f_scale`/`zx_filters` cases (~2.8 ms alone).
* `ZX3x64` nearest-color search over 208 palette entries is still the largest
  single device cost (~3.4 ms over `zx_base`); further gains would need a
  spatially/color-quantized lookup that risks tie-break changes.
* GUI rendering and preview pacing were not benchmarked in M3; they are
  addressed by M4 (UI foundation).
* Recording `linux`/`darwin` golden/CLI baselines still requires running the
  update commands on those platforms (CI deterministic mode covers the gap).
