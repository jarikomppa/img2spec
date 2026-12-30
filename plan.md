# План доработок img2spec_video (после M0–M6)

Составлен по итогам инспекции приложения и кода на ветке `develop` (v5.9).
Приоритеты: **P0** — исправить/защитить от регрессий, **P1** — UX и
надёжность, **P2** — производительность, **P3** — кроссплатформенность и
релизы, **P4** — крупные продуктовые фичи. Пункты отмечать `[x]` по мере
выполнения; для каждого этапа — сборка, CTest, новый baseline/тест при
необходимости, коммит в `feature/*`, вливание в `develop` через `--no-ff`.

---

## P0. Баги и детерминизм

- [x] **Единый seedable RNG в libdither вместо `srand(time(NULL))`**
  (сделано: xorshift32 в `random.c`, `dither_rng_seed()`, `MonoDither.mSeed`,
  тест `dither_determinism`)
  - Файлы: `src/libdither/random.c`, `dither_grid.c`, `dither_kallebach.c`,
    `dither_varerrdiff.c` (и все пути с `sigma`/`Noise`/`box_muller`).
  - Сделать локальный RNG (LCG/xorshift) с seed-параметром, не зависящим от
    времени; прокинуть seed из модификаторов (`MonoDither`, ordered/errordiff
    jitter) или фиксированный контекст-сид; сохранить формируемые seed в
    `.isw` (новые поля опционально, со значениями по умолчанию для старых
    файлов).
  - Проверка: golden-кейсы с `MonoDither.mNoise > 0`, Grid, Kallebach,
    Variable Error Diffusion, jitter дают одинаковый SHA-256 между запусками
    и не зависят от времени; видео-кадры без «замороженного» паттерна в
    пределах секунды.
- [x] **Undo/Redo и keyframes** — при загруженных keyframes работает
  отдельный undo/redo таблицы ключей (стек снапшотов до 32, Ctrl+Z/Y,
  Edit → Undo/Redo keyframe, кнопки в окне Keyframes); undo live-стека при
  этом отключён, правки уходят в keyframe
  - `history_*` в `src/main.cpp` не знает о keyframes: в видео-режиме
    `Ctrl+Z` меняет live-stack, но не keyframe кадра.
  - Вариант A: включать keyframe-состояние (или ключи целиком) в историю.
  - Вариант B: явно отключать Undo/Redo в видео-режиме с keyframes и
    показывать пометку в меню Edit.
  - Проверка: selftest `--history-selftest` + сценарий в
    `tests/test_keyframes.py`.
- [x] **Пути пользовательских данных не в cwd** (сделано:
  `platform::user_config_dir()`, `IMG2SPEC_CONFIG_DIR` override; presets,
  autosave, `imgui.ini`, crash log)
  - `presets/`, `img2spec_autosave.isw`, `imgui.ini`, `img2spec_crash.log`
    пишутся в каталог запуска; при read-only/Program Files молча не работают.
  - Ввести `platform::user_config_dir()`:
    `%APPDATA%/img2spec`, `~/.config/img2spec`,
    `~/Library/Application Support/img2spec` (fallback: каталог exe → cwd).
  - Для `imgui.ini` задать `io.IniFilename` в этом каталоге.
  - Проверка: запуск из read-only каталога; создание/загрузка пресета и
    автосейва работают.
- [x] **UI-фидбек на ошибки и подтверждения** (сделано: статус в меню-баре
  для пресетов/ошибок, двухшаговое подтверждение Del; расширять по мере
  надобности)
  - Статус-строка/toast для ошибок: save/load workspace, save/load preset,
    load image/video, ffmpeg not found, ошибки экспорта; сейчас только
    stderr.
  - Подтверждение удаления пресета (`Del`) и перезаписи файла.
  - Проверка: ошибки видны в UI, `preset_selftest`/`history_selftest` живы.
- [x] **Автотест GUI против конфликтов ImGui ID** (сделано: `--ui-smoke`,
  CTest `ui_smoke`, skip 77 без дисплея; проходит на legacy_v54.isw)
  - Скрытый `--ui-smoke --frames N`: открыть окно, прогнать N кадров,
    эмулировать наведение/клики по ключевым зонам (панель Image, режимы
    превью, Modifiers, Presets, галереи, Export), проверять `ImGui` asserts и
    диагностику ID-конфликтов; код возврата ≠0 при ошибке. CTest с
    `SKIP_RETURN_CODE 77` при недоступности дисплея.
  - Проверка: регрессия с дублирующимися `Selectable`/`Checkbox` ловится
    тестом.
- [x] **Кнопка Error Diffusion Dither в Add Modifiers не растягивалась**
  - Исправлено: `Button("Error Diffusion Dither", ImVec2(-1, 0))`, как у
    остальных кнопок панели.
- [ ] **Мелкие UI-баги по итогам ручной проверки**
  - Проверить все окна на одинаковое поведение кнопок при растяжении,
    обрезание подписей, читаемость значений слайдеров, порядок открытия окон
    после Reset layout.

---

## P1. UX/UI и надёжность

- [x] **Превью-режимы как вкладки** — tab-стиль кнопок с акцентом,
  выбор сохраняется в `Config.gOptPreviewMode`, в режиме All остались
  чекбоксы (дублирование подписей минимально).
- [x] **Инспектор ячейки**
  - Сделано: `Device::cell_height()`, обновление `gHoverCell*` на основных
    превью Original/Modified/Result и Zoomed-окнах, учёт `mOptCellSize`.
  - Осталось: пиксель под курсором вместо центра ячейки, атрибуты C64.
- [ ] **Галереи dither**
  - Сделано частично: ordered-галерея учитывает текущие
    `mVarStep/mGradSize/mGradA/B/C` (кэш перестраивается при изменении).
  - Осталось: подписи имён под миниатюрами, крупный предпросмотр выбранного
    паттерна, учёт `mSigma`/смещений.
- [ ] **Тултипы/подсказки параметров**
  - Сделано: color distance, режим конвертации ZX, энкодер/качество
    экспорта, scrub skip, семейства MonoDither.
  - Осталось: подсказки GIF/форматов и отдельных параметров MonoDither.
- [x] **Пресеты** — встроенные стартовые пресеты (ZX Spectrum default,
  ZX 3x64, C64 HiRes) создаются в `presets/` при старте; переименование (Ren),
  подтверждение перезаписи/удаления, импорт/экспорт через File → Load/Save
  preset; статус-сообщения. (`gOptAutosave` пока runtime-only.)
- [x] **Горячие клавиши и несохранённые изменения** — Space/←/→ в видео,
  Ctrl+O (workspace), Ctrl+S (сохранить), Ctrl+E (экспорт видео), модальное
  предупреждение о несохранённых изменениях при выходе (Save/Discard/Cancel).
  (Ctrl+P не назначен.)
- [x] **Видео-превью** — Loop (повтор In–Out), индикатор "loading..." при
  ожидании кадра, время последней обработки в тултипе, «Video scrub frame
  skip» (N кадров, сохранён в Config), кнопки In/Out для быстрого перехода.
- [ ] **Keyframes UX**
  - Сделано: окно Keyframes (список ключей с переходом по клику,
    Add/Update, Delete, Copy/Paste, Interpolate; dockable, Config
    gWindowKeyframes).
  - Сделано также: easing интерполяции (Linear / Ease in-out, Config),
    число модификаторов в списке ключей, отмена/повтор правок ключей
    (Undo key / Redo key, Ctrl+Z/Y в режиме keyframes), индикация «live
    state differs from keyframe» (предупреждение + * в списке).
  - Осталось: превью ключей.
- [x] **Кэширование окон** — `attr_bitm()` кэширует текстуры по
  `gImageEpoch`; Zoomed-окна рисуются одним `InvisibleButton` + `DrawList::AddImage`
  (`Device::zoomed_cells_draw`, ZX/ZX3x64/ZXHalfTile/C64Hires/C64Multicolor).
- [x] **Темы/масштаб** — тема Classic/Dark/Light и масштаб UI/шрифтов
  0.75–2.0x в Options (Config.gOptTheme/gOptUiScale); раскладка хранится в
  imgui.ini в конфиг-каталоге.

---

## P2. Производительность

- [ ] **ScalePos / stbir**
  - Сделано: identity fast-path (mHQ && mScale==1 && mX==0 && mY==0 &&
    источник совпадает с разрешением устройства) — memcpy вместо stbir;
    golden/CLI byte-identical, CTest 12/12.
  - Осталось: кэш resample для повторяющихся кадров/превью, ускорение
    самого stbir на 320x200→256x192 (~2.8 мс/кадр).
- [ ] **ZX3x64**
  - Поиск по 208 цветам (~3.4 мс сверх `zx_base`): ускорение без изменения
    tie-break (кэш/пространственное разбиение/квантование с проверкой).
- [ ] **Многопоточная обработка кадров `--pipe`/экспорта**
  - N воркеров с сохранением порядка вывода; ускорение экспорта видео.
- [ ] **Асинхронная обработка в GUI**
  - Тяжёлые стеки не должны ронять отзывчивость превью (drop/frame-skip или
    worker-поток).
- [x] **Бенчмарк-регрессии в CI** — `tests/check_benchmark.py` с щедрыми
  потолками ms/frame, добавлен в Linux CI шаг после `benchmark.py`
  (проверено локально: 11/11 ok).

---

## P3. Кроссплатформенность и релиз (M6+)

- [ ] **Baseline-манифесты linux/darwin**
  - Прогнать `tests/test_golden.py --update` и `tests/test_cli.py --update`
    на Ubuntu/macOS, закоммитить `linux`/`darwin` секции манифестов.
- [x] **Единая версия** — `project(Img2Spec VERSION 5.9.0)`, VERSION из
  CMake, `win_version.rc` (FileVersion/ProductVersion в exe),
  `CPACK_PACKAGE_VERSION_*` и имена артефактов `release.yml` из версии/тега
  (+ `.sha256` в релизе).
- [ ] **Релизные артефакты**
  - macOS: `.app` bundle, `arm64` + `x86_64`/universal, codesign/notarization
    (или явно задокументировать отсутствие);
  - Linux: self-contained вариант (AppImage или `.deb` с зависимостями);
  - Windows: опционально комплектовать ffmpeg/ffprobe в portable-сборку;
    `SHA256SUMS` в релизе;
  - Release workflow: проверка соответствия тега версии, E2E-тест экспорта.
- [x] **Проверка окружения** — окно Export video показывает статус
  `ffmpeg / ffprobe: OK` или ошибку с кнопкой Recheck.

---

## P4. Продуктовые доработки

- [x] **CLI/batch** — `--batch <in> <out> --batch-format png|scr|h|inc
  [--batch-recursive]`, `--batch-stdin` (JSON-строки input/output/format),
  `--preset <file>`; CTest `batch_cli` (папка, рекурсия, stdin).
- [ ] **Пресеты/workspace**
  - Библиотека встроенных пресетов, привязка пресетов к видео/keyframes,
    MRU последних файлов, автосейв рядом с видео.
- [ ] **Видео**
  - Сделано: пресеты экспорта (Custom / MP4 x1 CRF20 / MP4 x4 CRF17 /
    MKV x2 CRF18 / GIF x2); A/B split-view; очередь экспорта (Add to
    queue / Start queue / Clear queue); оценка Output WxH, числа кадров и
    примерного времени обработки по последнему кадру.
  - Оценка размера файла до старта: эвристика по CRF/QP, разрешению и
    длительности (без аудио), подписана как rough.
- [ ] **Кастомные палитры/устройства**
  - Импорт/редактор палитры, пользовательские форматы дампов.

---

## Технический долг и тесты

- [ ] Разбить `main.cpp` (~3000 строк): панели Image, Modifiers/Presets,
      Keyframes, Options, Export, History — в отдельные модули по образцу
      `platform/`, `video/`, `core/`; убрать дублирование `#ifdef _WIN32`.
- [ ] Почистить предупреждения MSVC (`C4312` GLuint→ImTextureID, `C4244`,
      `LNK4217`), мёртвый код и закомментированные блоки; убрать legacy
      `gOptImagesDocked` из Config или явно документировать.
- [ ] Инвентаризация тестов: `golden_pipe`, `cli_export`,
      `keyframes_semantics`, `frame_loader`, `history_selftest`,
      `preset_selftest`, `cell_selftest`, `autosave_selftest`,
      `dither_determinism`, `ui_smoke`, `batch_cli`, `video_export_e2e`
      (skip 77 без ffmpeg) — 12 CTest-тестов, все зелёные.
- [ ] Обновить документацию:
  - `README.md`/`README_ru.md`: убрать «GUI export only on Windows»,
    устаревший раздел Visual Studio/v120;
  - `CHANGELOG.md`: описать M0–M6 и будущий релиз; актуализировать
    `TODO.md`/`AGENTS.md`;
  - `tests/README.md`: новые тесты/бенчмарки.

---

## Быстрая проверка перед релизом (чек-лист)

1. `ctest --test-dir build -C Release --output-on-failure` — все тесты
   зелёные (Windows; Linux/macOS — в CI).
2. `tests/benchmark.py --runs 2 --frames 8` — без регрессий к
   `out/m3/benchmark-after.json`.
3. `tests/benchmark_video.py` — realtime-фактор ≥ 1 на типовых пресетах.
4. Ручной смоук: Scale/Pos на сгенерированном изображении и файле, Undo/Redo,
   пресеты (save/list/load/del), вкладки превью, галереи, инспектор ячейки,
   загрузка видео, keyframes, экспорт mp4/mkv/gif и диапазона.
5. Сборка тестового релиза: `cpack` ZIP/TGZ + проверка содержимого
   (exe, SDL2.dll на Windows, README/CHANGELOG).
