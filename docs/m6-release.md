# M6: Release packaging for Windows, Linux and macOS (v5.9)

M6 adds reproducible packaging and release automation on top of the CMake
build. Version remains **5.9** (`VERSION` in `src/main.cpp`); the package
version is set in `CMakeLists.txt` (`CPACK_PACKAGE_VERSION_*`).

## CMake install + CPack

`CMakeLists.txt` now configures:

* `install(TARGETS img2spec_video ...)` — the executable at the archive root.
* On Windows, if `SDL2::SDL2` imported target is available, `SDL2.dll` is
  installed next to the executable (so the ZIP is self-contained).
* `README.md`, `README_ru.md`, `CHANGELOG.md` are installed alongside.
* CPack generator: `ZIP` on Windows and macOS, `TGZ` on Linux.
  Package name: `img2spec_video`, version 5.9.0, vendor `nodeus`.

Local commands:

```powershell
# Windows (Visual Studio generator)
cmake -S . -B build -A x64 -DSDL2_DIR="<sdl2>\cmake"
cmake --build build --config Release --target img2spec_video
Copy-Item "<sdl2>\lib\x64\SDL2.dll" build\Release\
cpack --config build/CPackConfig.cmake -C Release -B dist
```

```bash
# Linux / macOS (single-config generator)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
cpack --config build/CPackConfig.cmake -B dist
```

## Release workflow (`.github/workflows/release.yml`)

Triggered by tags `v*` (e.g. `git tag v5.9.0 && git push origin v5.9.0`) or
manually via `workflow_dispatch`:

1. Builds Release on **Windows x64**, **Linux x64 (Ubuntu 22.04)** and
   **macOS 15 arm64** with the same dependency setup as `ci.yml`.
2. Runs the full CTest suite (golden/CLI baseline or deterministic mode,
   keyframes, frame_loader, history_selftest) on each platform.
3. Runs `cpack` and uploads `img2spec_video-5.9-win64.zip`,
   `img2spec_video-5.9-linux-x64.tar.gz`,
   `img2spec_video-5.9-macos-arm64.zip` as workflow artifacts.
4. On a tag push, attaches the three archives to the GitHub Release and
   generates release notes.

## Baselines for Linux/macOS

Golden and CLI baselines are per-platform (`tests/golden_manifest.json`,
`tests/cli_manifest.json`). Until `linux`/`darwin` entries are recorded, the
CI runs those suites in deterministic mode (two identical runs, SHA-256
printed). To record the baselines on each platform:

```bash
python3 tests/test_golden.py --exe build/img2spec_video --update
python3 tests/test_cli.py --exe build/img2spec_video --update
```

Review the diff and commit the manifests.

## Notes / follow-ups

* macOS bundle signing/notarization is not implemented; binaries are plain
  archives.
* Linux packages assume system SDL2/GTK3; no AppImage/deb yet.
* Tagging the release and pushing it (`v5.9.0`) is left to the maintainer.
