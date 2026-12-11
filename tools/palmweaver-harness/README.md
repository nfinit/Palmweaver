# Palmweaver Host Test Harness

Builds and tests Palmweaver's portable core on Linux, in seconds, under
AddressSanitizer and UBSan. The CE device and emulator are reserved for
UI and platform behavior.

The core is compiled **in place** from `../../src/` (no copies),
with the same flags discipline the CE build needs: `-std=c90 -pedantic
-Werror` and 16-bit `wchar_t`.

## Quick start

    make test        # build + run, sanitizers on (default)
    make test SAN=   # without sanitizers (run `make clean` when switching)
    make wincheck    # compile the core against real Win32 headers (mingw-w64)
    make mergetest   # Merge Quick Notes and safe save against pretend files
    make appcheck    # compile EVERY src/*.c against Win32 headers
    make clean

Exit code is nonzero on any failure.

Setup on AlmaLinux or RHEL 9 (other distributions: gcc, make, the ASan and
UBSan libraries, and MinGW-w64):

    sudo dnf install gcc make libasan libubsan
    sudo dnf --enablerepo=crb install mingw32-gcc mingw64-gcc   # wincheck/appcheck

## Layout

    ../../src/             The real sources. Core modules are listed in
                         CORE_NAMES in the Makefile; app/UI files are
                         only compile-checked by `make appcheck`.
    host/hostshim.{h,c}  The Win32 whitelist the core may use: types,
                         LocalAlloc/LocalFree, lstr*W, file I/O on
                         memory files, CP_ACP conversions.
    host/memfile.{h,c}   In-memory HANDLEs for ReadFile/WriteFile.
    test/                check.h (counting asserts), testutil.{h,c},
                         one test_*.c per module, main.c runner.
    wincheck/cecompat.h  CE-only declarations for `make appcheck`.

## Rules

1. **`-fshort-wchar` is mandatory.** CE `wchar_t` is 16-bit. A guard in
   hostshim.h fails the build otherwise. Never call glibc wide functions
   (`wcslen`, `%ls`) in the host build; use `pw_narrow()` for messages.
2. **The shim is a whitelist.** If the host build breaks after a core
   change, a Win32 dependency leaked into the core: move it to the app
   layer or extend the shim deliberately, with a CE-fidelity note.
3. **Every allocation can fail.** `HostShim_FailAllocAfter(n)` makes the
   (n+1)th LocalAlloc fail. Tests use it to prove each operation either
   succeeds or leaves state unchanged.
4. **Randomized tests compare against simple models.** doc, history,
   search and layout each have a `*_random` suite: thousands of seeded
   operations checked against a plain array, snapshots, brute force, or
   invariants. The seed is fixed, so a failure reproduces exactly.

## Known divergences from CE

- `lstrcmpiW` folds ASCII only.
- CP_ACP is modeled as Latin-1 identity or a synthetic DBCS
  (`HostShim_SetAcpMode`). Real device code pages differ; what is tested is
  the chunking and carry logic, not the mapping. On desktop Windows,
  MultiByteToWideChar does not fail on a split double-byte char, so the
  carry path is only proven against the model.
- WideCharToMultiByte's default-char arguments must be NULL. The core
  detects lossy conversion by converting back instead.

## Test corpus

Most corpora are built in the test files. `suite_text_examples` also loads
every file in `../../examples/` and requires a byte-exact save, skipping
quietly if the folder is missing.
