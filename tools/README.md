Palmweaver tools
----------------

This directory hosts Palmweaver's non-CE external tooling for development
and testing. In here, you will find:

- `collect_release.bat`: A script to collect and organize batch-build
  artifacts for releases on a Windows development system
- `mkcab.py`: Checks a batch build (`mkcab.py check`), builds each CPU's
  `.cab` installer and `.zip` from the collected release builds, and
  decodes any CE cabinet (`mkcab.py dump`)
- `palmweaver-harness`: A Linux testing harness for agents to check their
  code against before sending to a Windows/VS6 development system

## Checking a batch build

The builds take two Batch Build passes in Visual C++ (SH3, MIPS and the
x86 emulator with the H/PC 2.0 platform selected, SH4 and ARM with H/PC Pro
2.11), so it is easy to miss one. Run the 2.0 pass last: the toolkit can
build SH3 and MIPS for 2.11 too, in the same folders. After copying the
Windows system's `bin\` over, to `bin/` or `bin/latest/` (looked in first,
if it exists):

    python3 tools/mkcab.py check

lists every configuration in `palmweaver.dsp` with its version, the CE
version it was built for and when it was linked, and fails if any is
missing, isn't the version in `src/resource.h`, is for the wrong CPU or
CE, has the debug tools in a Release build (or lacks them in Debug), or has
no matching `pwsetup.dll`. PPC and x86 are skipped when they aren't built.

## Making a release

On the Windows system, after a Rebuild All of both projects (`Palmweaver`
and `pwsetup`) in every Release configuration:

    collect_release 0.4.0

This copies each configuration's `Palmweaver.exe` and `pwsetup.dll` into
`bin\release\0.4.0\<cpu>\`. Then, anywhere with Python 3:

    python3 tools/mkcab.py release 0.4.0

which writes `Palmweaver-0.4.0-<cpu>.cab` and `.zip` beside them. Before it
writes anything, mkcab checks every program: that it is version 0.4.0, a
Release build (no debug tools), for the CPU its setup DLL is for, and built
for the right Windows CE (2.0 for SH3 and MIPS, so they run on the oldest
devices). It refuses to replace a package that already exists. It needs
nothing beyond Python's standard library.

## The test harness

Palmweaver is built in Visual C++ 6.0 on a Windows NT 4.0 machine and
tested on real handhelds, a loop of copying files, building, and syncing
over a serial cable. The harness catches most mistakes before that loop
starts, on Linux, in seconds.

It works because Palmweaver is split in two. The **core** (the document
and its undo history, loading and saving files in every encoding, search,
settings, Recent Files, and the rules for Quick Notes and merging them)
touches Windows only through a short, fixed list of functions. The **app**
(windows, menus, dialogs, the edit control) is everything else. The harness
compiles the core straight from `src/`, unchanged, against a stand-in that
provides just that list: memory allocation, wide-string functions, files
held in memory, and code-page conversion. It compiles the way the CE
compiler does: strict C89, with 16-bit wide characters.

    make test        # the core's tests, under AddressSanitizer and UBSan
    make wincheck    # the core against real Win32 headers (MinGW-w64)
    make appcheck    # the whole program, setup DLL and resources compile
    make mergetest   # merging and safe save against a pretend file system

What the tests do:

- **Over 700,000 checks** across a test file per module, with memory
  errors and undefined behaviour caught as they happen.
- **Allocations fail on purpose.** Handhelds have a few megabytes of
  memory, so every operation must either succeed or change nothing at all.
  The stand-in can make the next, or the nth, allocation fail, and the
  document, undo and file-loading tests use it to check that a failed
  operation left nothing half done.
- **Random edits against a simple model.** The document, undo, search and
  word wrap are each driven through thousands of seeded random operations
  and compared at every step with a plain array or a brute-force answer.
  The seeds are fixed, so a failure happens the same way every time.
- **Files survive byte for byte.** Text in UTF-8 (invalid bytes
  included), UTF-16 and ANSI, with any line endings, is loaded and saved,
  and must come back identical. The test files in `examples/` are included when present.
- **No note is ever lost.** Merging Quick Notes deletes files, so
  `mergetest` runs the real merge and save code against a pretend file
  system that fails moves and file creation on purpose, and checks that
  every note's text is still somewhere afterwards.

`appcheck` only compiles: it builds every source file, both build types,
with warnings as errors, plus the resource script, so VC6 should find
nothing to complain about. What the harness can't show is how things
behave on CE itself: drawing, the edit control, speed, device quirks.
That is what the emulator and the handhelds are for.

Requirements: `gcc`, `make`, and the ASan/UBSan libraries; MinGW-w64 for
`wincheck` and `appcheck`. Details, layout and rules are in
`palmweaver-harness/README.md`.
