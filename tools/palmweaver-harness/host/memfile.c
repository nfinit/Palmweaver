/*
 * memfile.c - In-memory HANDLE implementation. Host-only.
 */
#include "memfile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MEMFILE_MAGIC 0x46494C45u /* 'FILE' */

typedef struct MemFile {
    unsigned magic;
    unsigned char *data;
    DWORD len;
    DWORD cap;
    DWORD pos;
    DWORD maxRead; /* 0 = unlimited */
    int writable;
} MemFile;

static MemFile *MF(HANDLE h)
{
    MemFile *f = (MemFile *)h;
    if (!f || h == INVALID_HANDLE_VALUE || f->magic != MEMFILE_MAGIC) {
        fprintf(stderr, "memfile: HANDLE %p is not a memfile\n", (void *)h);
        abort();
    }
    return f;
}

HANDLE MemFile_OpenRead(const void *data, DWORD len)
{
    MemFile *f = (MemFile *)calloc(1, sizeof(MemFile));
    if (!f) { fprintf(stderr, "memfile: out of memory\n"); abort(); }
    f->magic = MEMFILE_MAGIC;
    if (len > 0) {
        f->data = (unsigned char *)malloc(len);
        if (!f->data) { fprintf(stderr, "memfile: out of memory\n"); abort(); }
        memcpy(f->data, data, len);
    }
    f->len = len;
    f->cap = len;
    return (HANDLE)f;
}

HANDLE MemFile_CreateWrite(void)
{
    MemFile *f = (MemFile *)calloc(1, sizeof(MemFile));
    if (!f) { fprintf(stderr, "memfile: out of memory\n"); abort(); }
    f->magic = MEMFILE_MAGIC;
    f->writable = 1;
    return (HANDLE)f;
}

void MemFile_SetMaxRead(HANDLE h, DWORD maxPerCall)
{
    MF(h)->maxRead = maxPerCall;
}

const unsigned char *MemFile_DataPtr(HANDLE h) { return MF(h)->data; }

DWORD MemFile_Size(HANDLE h) { return MF(h)->len; }

BOOL MemFile_Read(HANDLE h, void *buf, DWORD toRead, DWORD *bytesRead)
{
    MemFile *f = MF(h);
    DWORD avail, n;
    if (!bytesRead) return FALSE;
    avail = (f->pos < f->len) ? (f->len - f->pos) : 0;
    n = toRead < avail ? toRead : avail;
    if (f->maxRead && n > f->maxRead) n = f->maxRead; /* short read */
    if (n > 0) memcpy(buf, f->data + f->pos, n);
    f->pos += n;
    *bytesRead = n;
    return TRUE;
}

BOOL MemFile_Write(HANDLE h, const void *buf, DWORD toWrite, DWORD *written)
{
    MemFile *f = MF(h);
    DWORD need;
    if (!f->writable) {
        fprintf(stderr, "memfile: WriteFile on read-mode handle\n");
        abort();
    }
    need = f->pos + toWrite;
    if (need > f->cap) {
        DWORD newCap = f->cap < 256 ? 256 : f->cap;
        unsigned char *nd;
        while (newCap < need) newCap *= 2;
        nd = (unsigned char *)realloc(f->data, newCap);
        if (!nd) { fprintf(stderr, "memfile: out of memory\n"); abort(); }
        f->data = nd;
        f->cap = newCap;
    }
    if (toWrite > 0) memcpy(f->data + f->pos, buf, toWrite);
    f->pos += toWrite;
    if (f->pos > f->len) f->len = f->pos;
    if (written) *written = toWrite;
    return TRUE;
}

DWORD MemFile_Seek(HANDLE h, DWORD pos)
{
    MemFile *f = MF(h);
    f->pos = pos; /* FILE_BEGIN only; hostshim enforces */
    return pos;
}

void MemFile_Close(HANDLE h)
{
    MemFile *f = MF(h);
    free(f->data);
    f->magic = 0;
    free(f);
}
