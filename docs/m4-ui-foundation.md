# M4: UI foundation — ImGui docking upgrade, history and presets (v5.9)

M4 starts the UI/UX work. The vendored ImGui 1.47 WIP (2016) has been
replaced with the current **Dear ImGui 1.93.2 WIP docking branch**, the main
window now uses a real DockSpace, and the first product-layer features are in
place: Undo/Redo history and presets/snapshots. Pipe mode, CLI exports,
workspaces and keyframes are untouched — the golden and CLI baselines still
match byte-for-byte.

## ImGui upgrade (1.47 WIP -> 1.93.2 WIP docking)

Vendored files in `src/imgui/` (replaced/added):

| File | Notes |
| --- | --- |
| `imgui.h`, `imgui.cpp`, `imgui_draw.cpp`, `imgui_widgets.cpp`, `imgui_tables.cpp`, `imgui_internal.h` | upstream 1.93.2 WIP docking |
| `imstb_rectpack.h`, `imstb_textedit.h`, `imstb_truetype.h` | upstream stb headers |
| `imconfig.h` | upstream default |
| `imgui_impl_sdl2.h/.cpp` | platform backend (replaces custom `imgui_impl_sdl.*`) |
| `imgui_impl_opengl2.h/.cpp` | OpenGL fixed-pipeline renderer backend (matches the SDL GL 2.2 context) |
| `imgui_user.h/.cpp` | rewritten `ImGui::Curve` / `CurveValue` widgets |

* The old custom `imgui_impl_sdl.*` backend (old ImGui API, `RenderDrawListsFn`)
  and `imgui_user.inl` (relied on ImGui 1.47 private members) were removed.
  `Curve()` was rewritten on the public API (`InvisibleButton` + `ImDrawList`);
  `CurveValue()` keeps the exact original arithmetic so image output is
  unchanged.
* `IMGUI_INCLUDE_IMGUI_USER_INL` is no longer defined; `imgui_user.cpp` is a
  normal translation unit in CMake.
* `main.cpp` initializes `ImGui::CreateContext()`, enables
  `ImGuiConfigFlags_DockingEnable`, uses classic colours, and drives
  `ImGui_ImplSDL2_*` + `ImGui_ImplOpenGL2_*` (`InitForOpenGL`, `NewFrame`,
  `ProcessEvent`, `RenderDrawData`, `Shutdown`, `DestroyContext`).
* API migrations: `ImGui::OpenNextNode(1)` -> `ImGui::SetNextItemOpen(true,
  ImGuiCond_Once)` in all modifier headers, 6-argument `ImGui::Image` ->
  `ImGui::ImageWithBg`, `SetTooltip`/`PlotHistogram`/`Combo`/`InputText` calls
  unchanged.

## Docked layout

* The main viewport hosts a DockSpace (`ImGui::DockSpaceOverViewport` with a
  stable ID). On the first run (no saved dockspace node) or via
  **Window -> Reset layout**, `build_default_dock_layout()` creates:
  * centre: `Image` with `Zoomed output`, `Zoomed modified`, `Zoomed input`
    as tabs;
  * right: `Modifiers`, `Export video`;
  * left: `Add Modifiers`, `Options`;
  * bottom: `Attrib/bitmap`, `Histograms`.
* All helper windows (`Add Modifiers`, `Options`, `Attrib/bitmap`, `Zoomed*`,
  `Histograms`, `Export video`, `About`, `Halp!`) are now dockable/resizable
  windows (the old `AlwaysAutoResize | NoResize` flags were dropped).
* `Modifiers` is its own dockable window; the old “Dock images” in-window
  split hack was removed. `gOptImagesDocked` is still read/written in
  `.isw` Config for compatibility but has no UI effect.
* Docking layout persists in `imgui.ini` (already git-ignored). Delete that
  file or use **Reset layout** to recover the default.

## Undo / Redo history

* Snapshot-based: each state is the same JSON produced by
  `serialize_snapshot_to_json()` (Device + Stack, no window/Config noise), so
  undo/redo also restores device changes and modifier add/remove/reorder.
* Debounced: rapid edits (slider drags, color picker) are coalesced into one
  undo step 500 ms after the last change; the stack keeps up to 64 steps.
* Shortcuts: `Ctrl+Z` undo, `Ctrl+Y` or `Ctrl+Shift+Z` redo (ignored while a
  text field has focus). **Edit** menu shows Undo/Redo and step counts.
* Loading a workspace resets history (`history_reset()`); loading a preset is
  recorded as an undoable edit. Video frame/keyframe application does not
  create history entries (`s_histSkipNextNote`).
* Fixed `deserialize_snapshot_from_json()` to also update `gDeviceId` so the
  Device menu state follows restored snapshots.

## Presets / snapshots

* **File -> Save preset...** writes a JSON file containing
  `About` (Magic/Version), `Config.gDeviceId`, `Device` options and the full
  `Stack` (same schema as `.isw` and keyframe snapshots, but without window
  layout).
* **File -> Load preset...** validates Magic `0x50534D49` / Version 4,
  replaces Device + Stack and is undoable.

## Tests and verification

Local environment: Windows x64, MSVC Release.

* `cmake --build build --config Release --target img2spec_video` — OK.
* `ctest --test-dir build -C Release --output-on-failure` — 5/5 passed:
  * `history_selftest` (new): runs the executable with hidden
    `--history-selftest` (no window); checks add/edit undo, undo to empty
    stack, redo chain, and that a burst of edits produces a single undo step.
  * `golden_pipe` 12/12 exact, `cli_export` 4/4 exact,
    `keyframes_semantics`, `frame_loader` — unchanged.
* GUI smoke: launched the GUI with and without
  `tests/fixtures/workspaces/zx_filters.isw`; verified dockspace with Image /
  Modifiers panels, all modifier blocks rendering, Edit menu present, process
  stays alive.

## Deferred to M5 (product layer)

* Dither pattern gallery with previews and cell inspector.
* Preview tabs / zoom polish and pipeline block presentation refinements.
* Autosave / recovery and batch workflow UX.
