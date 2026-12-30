# M5: Product layer (v5.9) — preview modes, autosave; fix for Scale/Position

This increment starts M5 with two workflow features and fixes a long-standing
Scale/Position bug discovered during UI testing.

## Fix: Scale/Position on the generated image

`ScalePosModifier::process()` resamples from `gSourceImageData`, which was
only allocated for images loaded from disk (or video frames). The startup
fractal filled `gBitmapOrig` directly, so on a fresh launch (no loaded image)
changing **Scale** / **X/Y offset** had no visible effect in the viewport.

* `generateimg()` now registers the generated fractal as the source image
  (`gSourceImageData`, `gSourceImageX/Y`) via the same RGBA buffer layout as
  `loadimg()`.
* The GUI `gDirtyPic` refresh checks `gSourceImageName && gSourceImageData`
  before reloading from disk, otherwise it regenerates the fractal, so
  adjusting Scale/Position on the generated image no longer touches the file
  dialog and updates live.
* Loaded images keep the previous behaviour (reload from disk + resample).

## Preview modes in the Image window

A mode selector row (`All | Original | Modified | Result`) sits at the top of
the Image window:

* **All** (default) keeps the original side-by-side layout with the three
  `Original` / `Modified` / `Result` checkboxes.
* **Original**, **Modified**, **Result** show a single enlarged view (with the
  existing hover magnifier tooltip) — convenient in narrow docked layouts.
* The checkboxes are hidden in single-view modes; the preview mode is a
  runtime UI state (not stored in `.isw`).

## Autosave and recovery

* `saveworkspace_to(path)` factors the workspace writer out of
  `saveworkspace()` (same `.isw` v4 format, including window flags).
* While settings change (`history` edit tracking), the workspace is written to
  `<startup dir>/img2spec_autosave.isw` at most once every 60 seconds; it is
  skipped during active video export.
* **File → Recover autosave** loads that file if it exists.
* **Options → Autosave every 60 s** toggles the behaviour (enabled by
  default). Autosave is not triggered by a clean startup without edits.

## Tests

* CTest 5/5 (history_selftest, golden_pipe 12/12 exact, cli_export 4/4 exact,
  keyframes_semantics, frame_loader) — unchanged baselines.
* GUI smoke: default fractal + `zx_filters.isw` shows Modified scaled/shifted
  (ScalePos working), preview mode row renders; window with `pattern.png`
  keeps working for loaded images.

## Dither pattern gallery with previews

`src/dither_gallery.h` adds a gallery panel to **Ordered Dither** (43
matrices) and **Error Diffusion Dither** (19 kernels):

* A `Gallery` button next to the pattern selector toggles a grid of 64x40
  preview thumbnails. Each thumbnail is produced by running the corresponding
  libdither kernel on a grayscale ramp with the current device palette and
  color-distance mode, so the preview matches real output.
* Clicking a thumbnail selects that pattern (sets `gDirty`), hovering shows
  the pattern name, the selected cell has a highlight border.
* The atlas texture is cached per kind/device/palette/compare and rebuilt only
  when the device or comparison mode changes. Generation is one-shot and runs
  in a few milliseconds; it requires a GL context (GUI only).
* `src/dither_gallery.h` is listed in CMake sources; thumbnails are not
  recomputed per frame.

## Cell inspector

* `Device::cell_inspect()` (default in `device.h`, ZX override in
  `zxspectrumdevice.h`) formats the hovered cell/pixel: device and resolution,
  cell and pixel coordinates, current view (Result/Modified/Original), result
  RGB plus modified/original RGB. The ZX override adds the attribute byte,
  ink/paper palette colors, bright and flash flags.
* Hovering a cell in any `Zoomed output` / `Zoomed modified` / `Zoomed input`
  view updates `gHoverCellX/Y/View` and shows the same info in the tooltip.
* New dockable **Cell inspector** window (Window menu, persisted in
  `Config.gWindowCellInspector`, docked at the bottom with Histograms) shows
  the inspector text for the last hovered cell.

## Mono-dither family gallery

`MonoDitherModifier` now has the same `Gallery` toggle (kind 2 in
`dither_gallery.h`): 11 cells (4 columns) preview the monochrome families —
Threshold, Grid, Pattern, Dot Diffusion, Dot Lippens, Variable Error
Diffusion, DBS, Kallebach, Riemersma, mono Error Diffusion and mono Ordered
— rendered as black/white thumbnails from a 64x40 ramp through the real
libdither routines with the modifier defaults. No palette or comparison-mode
dependency; the atlas is cached once.

## Presets list in the Modifiers panel

The top of the Modifiers window now shows a compact presets bar backed by
`<startup dir>/presets/*.json` (created on first save):

* Combo box listing saved presets (alphabetical), **Load** applies the
  selected preset (undoable, same as File → Load preset), **Del** removes the
  selected file, **Refresh** rescans the folder (tooltip on "Presets" shows the
  folder path).
* Text field + **Save as** writes the current Device + Stack snapshot as
  `<sanitized name>.json` (only letters/digits/space/`_`/`-`); the list
  refreshes automatically.
* File → Load/Save preset… dialogs remain for arbitrary locations.
* Hidden `--preset-selftest` (CTest `preset_selftest`) checks save → list →
  load roundtrip and cleans up its file.

## Still open for M5/M6

* Optional Linux TGZ/macOS zip smoke in CI; release tag.
* Workspace autosave restore prompt and preset quick-access polish.
* Release packaging/baselines for Linux/macOS (M6).
