# Palmweaver Host Test Harness

Host-side (Linux/desktop) build-and-test environment for the Palmweaver
portable core. Companion to `palmweaver-refactor-handoff.md` Section 5.

The premise: the deploy/test cycle to CE hardware (or the NT4/eVC emulator)
is the velocity bottleneck for both CE projects. The portable core modules
depend on a tiny Win32 surface, so they can build and run on `cascade` (or
any Linux box) in seconds — which is where the page-boundary, undo-rebase,
and encoding logic gets verified. Device testing is reserved for UI glue.

**Status: verified green.** 77 checks across 9 suites, running the real,
byte-identical project `undo.c` (the only diff in `undo.h` is one include
line) under AddressSanitizer + UBSan, strict `-std=c90 -pedantic -Werror`,
and `-fshort-wchar`.

## Quick start

    make test           # build + run, sanitizers on (default)
    make test SAN=      # without sanitizers
    make wincheck       # compile core against real Win32 headers (mingw-w64)
    make clean

Exit code is nonzero on any failure — loopable by agents, usable as a git
hook.

On AlmaLinux 9:

    dnf install gcc make libasan libubsan      # test build
    dnf install epel-release mingw64-gcc       # optional, for wincheck

All objects/binaries land under `build/` and `bin/`, never inside `src/` —
so the NT4 VM's overwrite-src-from-the-share ritual never picks up host
build artifacts, and the VM never sees `host/`, `test/`, or the Makefile
at all (they live outside `src/`).

## Layout

    src/core/   Portable core modules + pwport.h (the platform seam).
                undo.c is byte-identical to the project copy; undo.h's
                include of <windows.h> becomes "pwport.h" (upstream this).
    host/       hostshim.{h,c}  - the Win32 whitelist (types, LocalAlloc,
                                  lstr*, message routing, file API, MB2WC)
                fakeedit.{h,c}  - minimal in-memory EDIT control model
                memfile.{h,c}   - in-memory HANDLEs for the file API
    test/       check.h + suites + main.c runner
    Makefile

## The three load-bearing rules

1. **`-fshort-wchar` is mandatory.** CE wchar_t is 16-bit UTF-16; Linux
   default is 32-bit. A guard typedef in hostshim.h makes a wrong build
   fail at compile time ("size of array ... is negative"). Consequence:
   never call glibc wide functions (wcslen, %ls printing) anywhere in the
   host build — the shim provides lstr*, and check.h provides pw_narrow()
   for diagnostics.

2. **The shim is a whitelist, not a compatibility layer.** Portable core
   code may use exactly the APIs hostshim.h declares. If the host build
   breaks after a change, a Win32 dependency leaked into the core — route
   it through the app layer, or extend the shim deliberately with a
   documented CE-fidelity note. This makes the host build a free
   architectural linter on every commit. (Deliberately absent: wsprintfW
   and MessageBoxW. Core modules return error codes; the app layer
   formats and displays. fileio extraction note: GetLoadFileSizeGuarded's
   MessageBox must be lifted to the caller during Phase 1.)

3. **The fake edit stays minimal.** It models only EM_GETSEL / EM_SETSEL /
   EM_REPLACESEL / EM_SCROLLCARET plus the GetWindowText* family, with
   semantics pinned by suite_fakeedit. Any other message aborts with a
   named error. Line-layout behavior (EM_LINEINDEX over wrapped visual
   lines, EM_GETLINE) is deliberately NOT modeled — that stays in the
   on-device test column. Resist filling in messages "to be helpful";
   half-modeled CE quirks are worse than loud gaps.

## What the suites demonstrate

- `suite_shim` / `suite_fakeedit` / `suite_memfile` — harness sanity;
  pins the modeled EDIT and file semantics so harness drift fails loudly.
  Includes the fake-DBCS ACP mode (split lead byte fails the conversion),
  which is what the core's carry-byte retry path exists to handle.
- `suite_undo_*` — real project code under scenario test: typing
  coalescing, grouped replace atomicity, redo invalidation, and
  **suite_undo_page_shift**: the executable model of the 2026-03-07
  CODE_REVIEW bug class (record in one page window, window slides,
  Undo_ShiftPositions rebases, playback lands correctly).

## Test-corpus convention

Embed corpora as C byte arrays in test files (see test_harness.c) and feed
them through MemFile_OpenRead. No file-path dependencies; the binary is
self-contained. MemFile_SetMaxRead forces short reads so encoding
sequences and DBCS pairs can be placed exactly on read-chunk boundaries
without constructing 4 KB inputs.

## Next steps (tracked in the handoff doc)

1. Phase 1: extract fileio.c + search.c into src/core; add the encoding
   round-trip and search suites (handoff Section 5, scenarios 1, 2, 7).
2. Phase 2: document.c lands here first, with the page-window and
   line-index suites (scenarios 3-6), before any palmweaver.c surgery.
3. Sanitizer dividend: `-fsanitize=address,undefined` is already on;
   page-boundary off-by-ones become immediate named failures instead of
   delayed CE corruption. When fileio.c lands, add a libFuzzer target for
   ReadFileToUnicodeScratch (the BOM-less heuristic residual risk from
   CODE_REVIEW retires overnight on the RTX-3080 box's idle CPU).
4. `make wincheck` (mingw-w64 cross-compile, no Microsoft tooling needed)
   before the Phase 3 flip, as a semantics cross-check against real Win32
   headers; verified working. The eVC build in the NT4 VM remains the
   authoritative Windows/CE check, as it always was.
