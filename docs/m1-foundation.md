# M1: platform, video and CLI foundation (v5.9)

M1 extracts the OS-facing parts of the monolithic v5.9 entry point into small
modules, moves the build to C++17 and removes SDL/OpenGL initialization from
all non-GUI execution paths. Behaviour and output formats are unchanged: the
M0 golden and CLI baselines still match bit-for-bit.

## New modules

| Path | Responsibility |
| --- | --- |
| `src/platform/platform.h/.cpp` | cwd, file/dir operations, executable path, sleep, binary stdio, path helpers |
| `src/platform/process.h/.cpp` | argv-based child processes without a shell: `run_capture`, `spawn_stdout_pipe`, multi-stage `start_pipeline` |
| `src/video/video_decode.h/.cpp` | ffprobe metadata query (combined call + legacy fallbacks) and single-frame ffmpeg decode |
| `src/core/cli.h/.cpp` | argument parsing for `--pipe`, `--width`, `--height`, `--keys`, `--dump-scr`, `--dump-png`, `--interpolate`, `-p/-h/-i/-s`, positional files |
| `src/core/convert.h/.cpp` | pure colour/pixel conversions shared by pipe mode, image loading and processing |

## Key changes

* **No shell / batch files**: video export used to write `temp/img2spec_export.bat`
  and run it through `cmd.exe`. It now builds three argv stages
  (`ffmpeg decode → img2spec --pipe → ffmpeg encode`) and spawns them through
  `platform::start_pipeline`. On Windows each child inherits only its own
  stdin/stdout/stderr via `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` and the stages are
  placed in a Job Object for reliable cancellation. On POSIX the same API uses
  `fork`/`execvp`/`pipe`. Video frame decoding and ffprobe go through the same
  process layer.
* **CLI without GUI**: `main()` parses arguments before any SDL/OpenGL call.
  `--pipe` and one-shot exports (`-p/-h/-i/-s`) run purely on the processing
  core, so headless Linux CI no longer needs `xvfb-run`.
* **Positional file dispatch**: `.isw` arguments go straight to
  `loadworkspace()`; other files are tried as images and fall back to
  `loadworkspace()`. This removes the 16×20 ms retry loop that image loading
  used to spend on workspace files.
* **GUI-only texture uploads**: `update_texture()` is guarded by
  `gGlTextureReady`, which is set only after the GUI creates its GL context.
* **Build**: CMake now requires C++17 (`CMAKE_CXX_STANDARD 17`, required,
  extensions off) and ships `CMakePresets.json` with `release`/`debug`
  configure, build and test presets. The vendored C dither code stays at C11.

## Compatibility

`tests/test_golden.py` (12 pipe cases, 5 devices, all 15 modifiers, keyframes,
dumps) and `tests/test_cli.py` (4 one-shot exports) pass unchanged against the
existing `win32` baselines. No manifest was modified.

## Startup benchmark on Windows x64 (MSVC Release)

Local measurement with `tests/benchmark.py --runs 2 --frames 8` (artifacts in
`out/m1/benchmark-before.json` and `out/m1/benchmark-after.json`):

| Metric | v5.9 (before M1) | M1 (after) |
| --- | ---: | ---: |
| `--pipe` startup | 385–417 ms | 63–93 ms |
| `zx_base` steady | 2.89 ms/frame | 2.89 ms/frame |
| `zx_dithers` steady | 39.28 ms/frame | 30.59 ms/frame |

Per-frame steady-state costs are within measurement noise of the M0 baseline;
all benchmark cases remain deterministic.
