/*
 * hostshim.h - Host-side (Linux/desktop) whitelist shim for Palmweaver core.
 *
 * This header is the COMPLETE list of Win32 surface the portable core is
 * allowed to touch. It is deliberately minimal: anything not here belongs
 * in the CE UI layer, behind an app-layer callback, or is a conscious
 * shim extension with a documented CE-fidelity note.
 *
 * BUILD REQUIREMENT: compile with -fshort-wchar so wchar_t is 16-bit
 * UTF-16, matching CE. The typedef guard below makes a wrong build fail
 * at compile time. Consequence: never call glibc wide-string functions
 * (wcslen, wprintf %ls, ...) anywhere in the host build -- they assume
 * 32-bit wchar_t. Use the lstr* implementations and the narrow-print
 * helpers in test/check.h instead.
 *
 * Known, deliberate divergences from real CE (documented, not hidden):
 *   - lstrcmpiW folds ASCII A-Z only (CE NLS case folding is broader).
 *   - MultiByte/WideChar conversion models CP_ACP as either an identity single-byte
 *     codepage or a synthetic DBCS (HostShim_SetAcpMode); real device ACP
 *     tables differ. The chunk/carry-byte LOGIC is what is under test,
 *     not the codepage mapping.
 *   - LONG is mapped to int (32-bit) to match Win32 width on LP64 hosts.
 */
#ifndef HOSTSHIM_H
#define HOSTSHIM_H

#include <stddef.h> /* wchar_t, size_t, NULL */

/* Compile-time guard: host build must use -fshort-wchar. */
typedef char pw_assert_wchar_is_16bit[(sizeof(wchar_t) == 2) ? 1 : -1];

/* ---- Win32 scalar types (widths matched to Win32, not host ABI) ---- */
typedef int            BOOL;
typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned int   DWORD; /* 32-bit unsigned, as on Win32 */
typedef unsigned int   UINT;
typedef int            INT;
typedef int            LONG;  /* Win32 LONG is 32-bit; int on LP64 hosts */
typedef unsigned long  ULONG_PTR;
typedef long           LONG_PTR;
typedef void          *HANDLE;
typedef void          *HLOCAL;
typedef wchar_t        WCHAR;
typedef const wchar_t *LPCWSTR;
typedef wchar_t       *LPWSTR;

#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif

#define CALLBACK
#define WINAPI

/* ---- Local memory (maps to malloc/calloc/free) ---- */
#define LMEM_FIXED    0x0000
#define LMEM_ZEROINIT 0x0040
HLOCAL LocalAlloc(UINT flags, size_t bytes);
HLOCAL LocalFree(HLOCAL mem); /* returns NULL on success, as on Win32 */

/* ---- lstr* string functions (16-bit wchar_t implementations) ---- */
int      lstrlenW(const wchar_t *s);
int      lstrcmpW(const wchar_t *a, const wchar_t *b);
int      lstrcmpiW(const wchar_t *a, const wchar_t *b); /* ASCII fold only */
wchar_t *lstrcpyW(wchar_t *dst, const wchar_t *src);

/* ---- File API over in-memory files (host/memfile.c creates HANDLEs) ---- */
#define INVALID_HANDLE_VALUE ((HANDLE)(ULONG_PTR)-1)
#define INVALID_FILE_SIZE    ((DWORD)0xFFFFFFFF)
#define FILE_BEGIN   0
#define NO_ERROR     0
BOOL  ReadFile(HANDLE h, void *buf, DWORD toRead, DWORD *bytesRead, void *ovl);
BOOL  WriteFile(HANDLE h, const void *buf, DWORD toWrite, DWORD *written, void *ovl);
DWORD SetFilePointer(HANDLE h, LONG dist, LONG *distHigh, DWORD method);
DWORD GetFileSize(HANDLE h, DWORD *sizeHigh);
BOOL  CloseHandle(HANDLE h);
DWORD GetLastError(void);

/* ---- MultiByteToWideChar / WideCharToMultiByte: CP_ACP modeled ----
 * (see header comment). WideCharToMultiByte: identity mode maps
 * U+0000-U+00FF to one byte and everything else to the default char '?';
 * fake-DBCS mode additionally maps U+3000-U+3FFF back to lead/trail pairs
 * (inverse of the decode model). lpDefaultChar/lpUsedDefaultChar must be
 * NULL: the core detects lossy conversion by round-tripping instead,
 * because CE support for those parameters is unverified. */
#define CP_ACP 0
int MultiByteToWideChar(UINT codePage, DWORD flags, const char *mb,
                        int cbMultiByte, wchar_t *wc, int cchWideChar);
int WideCharToMultiByte(UINT codePage, DWORD flags, const wchar_t *wc,
                        int cchWideChar, char *mb, int cbMultiByte,
                        const char *defaultChar, BOOL *usedDefaultChar);

/* ---- Host-only test knobs (never referenced by core code) ---- */
#define PW_ACP_IDENTITY 0 /* byte -> same code unit (Latin-1-ish) */
#define PW_ACP_FAKEDBCS 1 /* 0x81-0x9F are lead bytes; trailing lead fails
                             the conversion, exercising carry-byte retry */
void HostShim_SetAcpMode(int mode);

/* Allocation-failure injection: after `n` more successful LocalAlloc calls,
 * every further call fails (returns NULL) until reset with -1. Lets tests
 * prove that each core operation either succeeds or leaves state intact. */
void HostShim_FailAllocAfter(int n);

#endif /* HOSTSHIM_H */
