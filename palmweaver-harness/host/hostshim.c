/*
 * hostshim.c - Implementation of the host whitelist shim.
 *
 * Host-only file: free to use the C library. Core code never sees this.
 */
#include "hostshim.h"
#include "fakeedit.h"
#include "memfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Local memory ---- */

HLOCAL LocalAlloc(UINT flags, size_t bytes)
{
    if (bytes == 0) bytes = 1;
    if (flags & LMEM_ZEROINIT) return calloc(1, bytes);
    return malloc(bytes);
}

HLOCAL LocalFree(HLOCAL mem)
{
    free(mem);
    return NULL;
}

/* ---- lstr* ---- */

int lstrlenW(const wchar_t *s)
{
    int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

int lstrcmpW(const wchar_t *a, const wchar_t *b)
{
    while (*a && *a == *b) { a++; b++; }
    if (*a == *b) return 0;
    return (*a < *b) ? -1 : 1;
}

static wchar_t pw_fold(wchar_t c)
{
    if (c >= L'A' && c <= L'Z') return (wchar_t)(c + 32);
    return c;
}

int lstrcmpiW(const wchar_t *a, const wchar_t *b)
{
    wchar_t ca, cb;
    for (;;) {
        ca = pw_fold(*a);
        cb = pw_fold(*b);
        if (ca != cb) return (ca < cb) ? -1 : 1;
        if (ca == 0) return 0;
        a++; b++;
    }
}

wchar_t *lstrcpyW(wchar_t *dst, const wchar_t *src)
{
    wchar_t *d = dst;
    while ((*d++ = *src++) != 0) { /* copy */ }
    return dst;
}

/* ---- Window/edit routing ----
 * All HWNDs in the host build are fake edit controls. FakeEdit_*
 * functions validate a magic field and abort on mismatch, so a stray
 * memfile HANDLE or garbage pointer fails loudly instead of corrupting.
 */

LRESULT SendMessageW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return FakeEdit_SendMessage(hwnd, msg, wParam, lParam);
}

int GetWindowTextLengthW(HWND hwnd)
{
    return FakeEdit_Len(hwnd);
}

int GetWindowTextW(HWND hwnd, wchar_t *buf, int maxChars)
{
    return FakeEdit_GetText(hwnd, buf, maxChars);
}

BOOL SetWindowTextW(HWND hwnd, const wchar_t *text)
{
    FakeEdit_SetText(hwnd, text);
    return TRUE;
}

/* ---- File API routing ---- */

static DWORD g_lastError = 0;

void HostShim_SetLastError(DWORD e) { g_lastError = e; }
DWORD GetLastError(void) { return g_lastError; }

BOOL ReadFile(HANDLE h, void *buf, DWORD toRead, DWORD *bytesRead, void *ovl)
{
    (void)ovl;
    return MemFile_Read(h, buf, toRead, bytesRead);
}

BOOL WriteFile(HANDLE h, const void *buf, DWORD toWrite, DWORD *written, void *ovl)
{
    (void)ovl;
    return MemFile_Write(h, buf, toWrite, written);
}

DWORD SetFilePointer(HANDLE h, LONG dist, LONG *distHigh, DWORD method)
{
    if (distHigh) {
        fprintf(stderr, "hostshim: SetFilePointer distHigh not supported\n");
        abort();
    }
    if (method != FILE_BEGIN) {
        fprintf(stderr, "hostshim: SetFilePointer method %u not whitelisted\n",
                (unsigned)method);
        abort();
    }
    return MemFile_Seek(h, (DWORD)dist);
}

DWORD GetFileSize(HANDLE h, DWORD *sizeHigh)
{
    if (sizeHigh) *sizeHigh = 0;
    return MemFile_Size(h);
}

BOOL CloseHandle(HANDLE h)
{
    MemFile_Close(h);
    return TRUE;
}

/* ---- MultiByteToWideChar model ---- */

static int g_acpMode = PW_ACP_IDENTITY;

void HostShim_SetAcpMode(int mode) { g_acpMode = mode; }

static int AcpIsLead(unsigned char b)
{
    return (g_acpMode == PW_ACP_FAKEDBCS) && b >= 0x81 && b <= 0x9F;
}

/*
 * Identity mode: each byte -> same code unit (one char per byte).
 * Fake-DBCS mode: lead byte 0x81-0x9F + trail byte -> one code unit in
 * the 0x3000 block; a chunk ending on an unpaired lead byte FAILS the
 * whole conversion (returns 0), which is the behavior the core's
 * carry-byte retry path is built to handle.
 */
int MultiByteToWideChar(UINT codePage, DWORD flags, const char *mb,
                        int cbMultiByte, wchar_t *wc, int cchWideChar)
{
    int i, out;
    const unsigned char *u = (const unsigned char *)mb;

    (void)flags;
    if (codePage != CP_ACP) {
        fprintf(stderr, "hostshim: codepage %u not whitelisted\n",
                (unsigned)codePage);
        abort();
    }
    if (!mb || cbMultiByte < 0) return 0; /* core always passes explicit lengths */

    /* Pass 1: count output chars; detect unpaired trailing lead byte. */
    out = 0;
    for (i = 0; i < cbMultiByte; i++) {
        if (AcpIsLead(u[i])) {
            if (i + 1 >= cbMultiByte) return 0; /* split pair -> fail */
            i++;
        }
        out++;
    }

    if (cchWideChar == 0) return out; /* size query */
    if (!wc || cchWideChar < out) return 0;

    /* Pass 2: convert. */
    out = 0;
    for (i = 0; i < cbMultiByte; i++) {
        if (AcpIsLead(u[i])) {
            wc[out++] = (wchar_t)(0x3000 + ((u[i] & 0x1F) << 7) + (u[i + 1] & 0x7F));
            i++;
        } else {
            wc[out++] = (wchar_t)u[i];
        }
    }
    return out;
}
