# Palmweaver Bench (`pwbench`)

On-device validation, storage I/O, raw CE GDI, and real `EDIT` / `view.c`
performance benchmark for Windows CE 2.0 and later.

Links directly against Palmweaver's own core, storage, and view sources
(`src/*.c`) as a separate Visual C++ 6.0 project (`pwbench.dsp` in
`palmweaver.dsw`) so `Palmweaver.exe` remains a single standalone executable.

## Building in Visual C++ 6.0

1. Open `palmweaver.dsw`.
2. Select `pwbench` as the active project and choose your target CPU
   (SH3/MIPS/x86em on H/PC 2.0; SH4/ARM on H/PC Pro 2.11).
3. Build. Binaries land in `bin\pwbench\<config>\pwbench.exe` (separate
   from `bin\<config>\` so `tools\collect_release.bat` stays clean).

## What it measures

- **System fingerprint:** OEM device & platform (`SPI_GETOEMINFO` /
  `SPI_GETPLATFORMTYPE` where supported), OS version/build, decoded CPU
  name & architecture/revision, raw integer `CPU ALU` calibration rate
  (Mops/s), display resolution & bpp (color vs. grayscale), free/total RAM
  before and after, actual `GetTickCount()` step granularity,
  `QueryPerformanceFrequency`, and detected storage cards with free space
  (auto-selecting the card with the most free space).
- **Core engine (`src/bench/benchcore.c`):** deterministic synthetic corpus
  (Quick 64 KB / Standard 256 KB / Large 512 KB), `Pw_CopyW`/`Pw_MoveW`/
  `Pw_CountChar`, `Doc_Adopt` + line index, `Doc_LineFromPos`, typing burst
  + undo verification, scattered gap/step edits, in-memory UTF-8, UTF-16LE,
  and ANSI (`CP_ACP`) `Text_Save`/`Text_Load`, exact & case-folded
  `Search_Find`, `Search_ReplaceAll` + single-step undo, `Edit_Reflow`,
  `Slice_Render` + `Slice_Diff`, and `Layout_WrapLine` (0.5 custom-view
  wrap engine).
- **Storage I/O (flash-friendly):**
  - Object Store (`\Temp`): UTF-8 & UTF-16LE `File_SaveSafe` / `File_Load`
    (breaking out raw `ReadFile` vs. CPU decode time) plus a `15×2 KB`
    QuickNote small-file create/save/load/delete burst.
  - Storage Card: UTF-8 only (~269 KB in Standard, inside a temporary
    `\<card>\pwbench.tmp\` subfolder rather than the root directory) plus a
    gentle `8×2 KB` QuickNote burst. Uncheck `Options > Include Storage Card`
    for a pure-RAM, zero-flash-wear run.
- **Raw CE GDI microbenchmarks (on a live visible stage):**
  - `FillRect` full pane: solid brush vs. 8x8 `DotBrush` pattern vs.
    screen-wide `guideBrush` pattern (`SM_CXSCREEN + 2` x `8`).
  - 2 px reflow stripe: solid vs. 8x8 pattern (per-row vs. single rect).
  - `ExtTextOutW` direct to screen (Plain vs. Inverse) vs. off-screen
    `CreateCompatibleBitmap` + `BitBlt` (0.5 double-buffered view path).
  - `GetTextExtentPoint32W` (80-char line vs. single char).
  - Screen-to-screen `BitBlt` 1-row scroll + 1-row repaint.
- **CE `EDIT` & real `view.c` deep dive:**
  - Raw `EDIT` slice-size scaling (2 KB, 4 KB, 8 KB, 16 KB; Wrap on & off):
    `WM_SETTEXT`, `WM_GETTEXT`, `WM_CHAR`, Enter re-wrap, and per-row
    `EM_LINEINDEX`/`EM_LINELENGTH`/`EM_POSFROMCHAR` queries.
  - Real `view.c` visual-mode matrix (`Plain`, `Plain+Gutter`,
    `Plain+Gut+Guide`, `Inverse+Gut+Guide`, `NoWrap+Gut+Guide`, and
    proportional `Tahoma+Gut+Guide`): full repaint, typing, Enter,
    multi-row wrapped paragraph typing + Backspace (`20` ops), vertical
    scroll burst, and slice reloads, separating synchronous `UpdateWindow`
    time from asynchronous posted `VIEW_GUIDE_MSG` / `PaintGuide` settle
    time.
  - Optional `SetSysColors` focus-cascade test (restores original system
    colors immediately).

## Scorecard & sharing

At the end of each run, `pwbench` computes a **5-pillar normalized
scorecard** anchored to an **HP 620LX (75 MHz Hitachi SH-3, CE 2.0) = 100**
using pure 32-bit FPU-free geometric means over profile-independent rate
and per-op metrics:

- **CPU / Text** · **Object Store** · **Storage Card** (`N/A` if skipped) ·
  **Display / GDI** · **Editor Feel** · **Overall** (non-card pillars)

Use `Run > Copy Summary` (`Ctrl+C` with no text selected) to copy a
6-line forum-ready summary to the clipboard.

## Log files

You can save a complete UTF-8 CRLF report with a machine-readable
`--- CSV ---` section at any time via `Run > Save Log...` (`Ctrl+S`), or
enable `Options > Auto-save Log to \` (off by default) to write each run
automatically to:

    \pwbench_YYYYMMDD_HHMMSS.txt

(falling back to `\Temp\` or the storage card root if `\` is not writable).
