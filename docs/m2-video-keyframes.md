# M2: responsive video preview and keyframe correctness (v5.9)

M2 targets the primary use case — working with video, tuning modifiers per
keyframe and exporting. The GUI preview no longer spawns a synchronous ffmpeg
process per frame, keyframe lookups/loading are deterministic for arbitrary
files, and range exports map keyframes to the exported timeline correctly.
Processing output formats and the `.isw` / `.keyframes.json` formats are
unchanged.

## Async video preview (`src/video/frame_loader.*`)

`video::FrameLoader` runs one worker thread that owns a persistent ffmpeg
stdout pipe:

* **Sequential playback / stepping** reads the next frame from the already
  running ffmpeg process instead of spawning a new process per frame. Only
  first requests, backward/forward seeks and EOF recovery restart ffmpeg with
  `-ss`.
* **Request coalescing**: `request(frame)` keeps only the newest pending
  request; results for superseded tokens are dropped instead of queued, so
  scrubbing a slider never builds up a backlog.
* **Correct seek semantics**: a request whose frame is not the decoder's next
  frame closes the old stream and restarts at the requested time.
* **Clean shutdown**: `stop()` sets the stop flag, terminates the active ffmpeg
  child (so a blocked pipe read cannot hang exit or video switching) and joins
  the worker. `wait_for(oldToken)` returns `false` promptly when superseded.

`src/videopipeline.h` now shares `video_apply_frame()` between the synchronous
`get_video_frame()` fallback and the async path (`request_video_frame()` /
`poll_video_frame()`). In the GUI loop, pending scrub requests are still
submitted after `ImGui::Render()`, completed frames are polled without
blocking, and playback only schedules the next frame after the previous one
arrived. The keyframe sidecar is loaded before the first frame, so a key at
frame 0 is applied to the initial preview.

## Keyframe semantics (`src/keyframemanager.h`)

* **Invariant**: `gKeyframes[0..gKeyframeCount-1]` is sorted by frame with at
  most one key per frame. Lookups (`effective`, `next`, `exact`) use binary
  search instead of linear scans.
* **Loading**: sidecar and `--keys` files are sorted and deduplicated after
  parsing (later duplicate wins), so file order no longer changes step or
  interpolation results. `pipe_loop()` uses the shared
  `keyframe_load_keys_file()` helper.
* **Interpolation full-stack check**: interpolated snapshots are only built
  when device id, modifier count and every modifier type match between the
  surrounding keys; otherwise the frame falls back to step (hold) instead of
  partially interpolating a matching prefix.
* **Cache invalidation**: insert/update/delete/load/replace invalidate both the
  step and interpolation caches. Keyframe paste and upsert go through
  `keyframe_set_snapshot()`, which maintains sorted order.
* **Range-shifted keys**: negative frames are valid during range export and
  resolve as the effective key at the start of the range.

## Video export (`src/exportmanager.h`)

* Keyframes written to `temp/img2spec_export_keys.json` are shifted by
  `-rangeIn`, matching the `--pipe` frame counter which starts at 0 for the
  exported range. Keys before the range become negative and still provide the
  initial state; interpolation ratios stay identical because both keys shift
  equally.
* Progress reaches 1.0 and `Export complete` is reported only on exit code 0;
  failures reset progress and report `Export failed (exit code N)`. The Export
  window keeps a persistent status line (success/error/info) after the job
  finishes, and cancellation reports `Export cancelled`.

## Build changes

* `find_package(Threads REQUIRED)` and `Threads::Threads` link for the loader
  worker thread.
* `frame_loader_test` target added (links `process.cpp` / `platform.cpp`).
* Removed `src/platform` from global include directories: its `process.h`
  shadowed the C runtime `<process.h>` needed by `<thread>` on MSVC
  (`_beginthreadex` not found). All product code already includes platform
  headers as `platform/...`.

## Tests and verification

Local environment: Windows x64, MSVC Release.

* `ctest --test-dir build -C Release --output-on-failure` — 4/4 passed:
  * `golden_pipe` — 12/12 unchanged `win32` baselines.
  * `cli_export` — 4/4 unchanged `win32` baselines.
  * `keyframes_semantics` (`tests/test_keyframes.py`) — key order independence
    (step and interpolate), modifier-stack mismatch falls back to step,
    range-shifted keys reproduce the original timeline slice.
  * `frame_loader` (`tests/test_frame_loader.cpp`) — sequential frames match
    the synchronous `video::decode_frame()` pixels, coalescing, superseded
    token handling, backward seek, cached repeat, `take()`, stop/restart.
    Skips with code 77 when ffmpeg is unavailable.
* GUI smoke: interactive executable stays alive after startup.
* Benchmark (`tests/benchmark.py --runs 2 --frames 8`, artifact
  `out/m2/benchmark-after.json`): startup 63–92 ms, steady state within noise
  of M1 (`zx_base` 2.88 ms/frame, `zx_dithers` 30.66 ms/frame,
  `zx_rgb_keys_step` 2.95 ms/frame, `zx_rgb_keys_interp` 2.95 ms/frame); all
  cases deterministic.

Linux/macOS builds and tests run in the existing CI matrix (not run locally on
this Windows machine).
