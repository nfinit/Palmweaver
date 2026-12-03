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
 *   - MultiByteToWideChar models CP_ACP as either an identity single-byte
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
typedef ULONG_PTR      WPARAM; /* pointer-sized, as on Win32 */
typedef LONG_PTR       LPARAM; /* pointer-sized, as on Win32 */
typedef LONG_PTR       LRESULT;
typedef void          *HANDLE;
typedef void          *HWND;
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

/* ---- Edit control messages (values match winuser.h) ----
 * SendMessageW routes to the fake edit control (host/fakeedit.c).
 * The fake edit implements ONLY: EM_GETSEL, EM_SETSEL, EM_SCROLLCARET
 * (no-op), EM_REPLACESEL. Any other message aborts loudly -- line-layout
 * messages (EM_LINEINDEX on visual lines, wrap behavior) are deliberately
 * device-test-only and must not be half-modeled here.
 */
#define EM_GETSEL              0x00B0
#define EM_SETSEL              0x00B1
#define EM_SCROLLCARET         0x00B7
#define EM_GETLINECOUNT        0x00BA
#define EM_LINEINDEX           0x00BB
#define EM_LINELENGTH          0x00C1
#define EM_REPLACESEL          0x00C2
#define EM_GETLINE             0x00C4
#define EM_LINEFROMCHAR        0x00C9
#define EM_GETFIRSTVISIBLELINE 0x00CE

LRESULT SendMessageW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
int     GetWindowTextLengthW(HWND hwnd);
int     GetWindowTextW(HWND hwnd, wchar_t *buf, int maxChars);
BOOL    SetWindowTextW(HWND hwnd, const wchar_t *text);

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

/* ---- MultiByteToWideChar: CP_ACP modeled (see header comment) ---- */
#define CP_ACP 0
int MultiByteToWideChar(UINT codePage, DWORD flags, const char *mb,
                        int cbMultiByte, wchar_t *wc, int cchWideChar);

/* ---- Host-only test knobs (never referenced by core code) ---- */
#define PW_ACP_IDENTITY 0 /* byte -> same code unit (Latin-1-ish) */
#define PW_ACP_FAKEDBCS 1 /* 0x81-0x9F are lead bytes; trailing lead fails
                             the conversion, exercising carry-byte retry */
void HostShim_SetAcpMode(int mode);

#endif /* HOSTSHIM_H */
