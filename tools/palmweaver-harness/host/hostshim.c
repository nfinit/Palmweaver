/*
 * hostshim.c - Implementation of the host whitelist shim.
 *
 * Host-only file: free to use the C library. Core code never sees this.
 */
#include "hostshim.h"
#include "memfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Local memory ---- */

static int g_allocBudget = -1; /* -1 = unlimited */

void HostShim_FailAllocAfter(int n) { g_allocBudget = n; }

HLOCAL LocalAlloc(UINT flags, size_t bytes)
{
    if (g_allocBudget == 0) return NULL;
    if (g_allocBudget > 0) g_allocBudget--;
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

/*
 * Inverse of the decode model above. Unmappable characters become '?'
 * (the default char), exactly what the core's round-trip check must catch.
 */
int WideCharToMultiByte(UINT codePage, DWORD flags, const wchar_t *wc,
                        int cchWideChar, char *mb, int cbMultiByte,
                        const char *defaultChar, BOOL *usedDefaultChar)
{
    int i, out = 0, need;
    unsigned int c;

    (void)flags;
    if (codePage != CP_ACP) {
        fprintf(stderr, "hostshim: codepage %u not whitelisted\n",
                (unsigned)codePage);
        abort();
    }
    if (defaultChar || usedDefaultChar) {
        fprintf(stderr, "hostshim: WideCharToMultiByte default-char args "
                        "not whitelisted (unverified on CE)\n");
        abort();
    }
    if (!wc || cchWideChar < 0) return 0;

    for (i = 0; i < cchWideChar; i++) {
        c = (unsigned int)wc[i];
        need = (g_acpMode == PW_ACP_FAKEDBCS && c >= 0x3000 && c < 0x4000) ? 2 : 1;
        if (cbMultiByte == 0) { out += need; continue; }
        if (!mb || out + need > cbMultiByte) return 0;
        if (need == 2) {
            mb[out++] = (char)(0x80 + ((c - 0x3000) >> 7));
            mb[out++] = (char)(c & 0x7F);   /* decode keeps only 7 bits */
        } else if (c <= 0xFF && !(g_acpMode == PW_ACP_FAKEDBCS && c >= 0x81 && c <= 0x9F)) {
            mb[out++] = (char)c;
        } else {
            mb[out++] = '?';
        }
    }
    return out;
}
