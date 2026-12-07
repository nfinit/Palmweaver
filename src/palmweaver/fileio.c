/*
 * fileio.c - Files by path: open into a PwDoc, and safe save.
 * See fileio.h.
 */
#include <windows.h>
#include "fileio.h"

#define TEMP_SUFFIX L".pw~"

#define READ_AHEAD  32768   /* bytes per ReadFile while opening */

static DWORD g_readMs;   /* time inside ReadFile during the last File_Load */

/*
 * The decoder asks for 4 KB at a time. Reading the file in bigger blocks
 * means fewer trips through the file system: on the 620LX, reading a
 * 568 KB file from CF in 4 KB reads took 3.3 s (0.4.0.14). Without the
 * buffer (no memory) it reads straight through.
 */
typedef struct Reader {
    HANDLE h;
    unsigned char *buf;   /* READ_AHEAD bytes, or NULL */
    int pos, len;         /* unread bytes are buf[pos, len) */
} Reader;

static int TimedRead(void *ctx, void *buf, int want, int *got)
{
    Reader *r = (Reader *)ctx;
    unsigned char *dst = (unsigned char *)buf;
    DWORD t, n = 0;
    int st, i;

    if (!got || want < 0) return PW_EINVAL;
    *got = 0;
    t = GetTickCount();
    if (!r->buf) {
        st = Text_HandleRead((void *)r->h, buf, want, got);
        g_readMs += GetTickCount() - t;
        return st;
    }
    if (r->pos == r->len) {
        r->pos = r->len = 0;
        if (!ReadFile(r->h, r->buf, READ_AHEAD, &n, NULL)) {
            g_readMs += GetTickCount() - t;
            return PW_EIO;
        }
        r->len = (int)n;
        g_readMs += GetTickCount() - t;
    }
    if (want > r->len - r->pos) want = r->len - r->pos;
    for (i = 0; i < want; i++) dst[i] = r->buf[r->pos + i];
    r->pos += want;
    *got = want;
    return PW_OK;
}

static int ReaderRewind(void *ctx)
{
    Reader *r = (Reader *)ctx;

    r->pos = r->len = 0;
    return Text_HandleRewind((void *)r->h);
}

DWORD File_LastReadMs(void)
{
    return g_readMs;
}

int File_Load(const wchar_t *path, PwDoc *doc, PwTextInfo *info)
{
    HANDLE h;
    DWORD size;
    Reader rd;
    int st;

    g_readMs = 0;
    if (!path || !path[0] || !doc) return FILE_ERR_OPEN;
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FILE_ERR_OPEN;

    size = GetFileSize(h, NULL);
    if (size == 0xFFFFFFFF) {
        CloseHandle(h);
        return FILE_ERR_READ;
    }
    if (size > (DWORD)FILE_MAX_BYTES) {
        CloseHandle(h);
        return FILE_ERR_TOOBIG;
    }

    rd.h = h;
    rd.pos = rd.len = 0;
    rd.buf = (unsigned char *)LocalAlloc(LMEM_FIXED, READ_AHEAD);
    st = Text_Load(doc, (int)size, TimedRead, ReaderRewind, (void *)&rd, info);
    if (rd.buf) LocalFree(rd.buf);
    CloseHandle(h);
    if (st == PW_OK) return FILE_OK;
    if (st == PW_ENOMEM) return FILE_ERR_NOMEM;
    if (st == PW_ETOOBIG) return FILE_ERR_TOOBIG;
    return FILE_ERR_READ;
}

int File_SaveSafe(const wchar_t *path, const PwDoc *doc, int encoding,
                  int newline, wchar_t *tempOut, int tempChars)
{
    wchar_t temp[MAX_PATH];
    HANDLE h;
    int st, closed;

    if (tempOut && tempChars > 0) tempOut[0] = 0;
    if (!path || !path[0] || !doc) return FILE_ERR_CREATE;
    if (!Pw_StrCopy(temp, MAX_PATH, path) || !Pw_StrAppend(temp, MAX_PATH, TEMP_SUFFIX)) {
        return FILE_ERR_PATH;
    }

    DeleteFileW(temp);   /* a stale one from an earlier failed save */
    h = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FILE_ERR_CREATE;

    st = Text_Save(doc, encoding, newline, Text_HandleWrite, (void *)h);
    closed = CloseHandle(h);
    if (st != PW_OK || !closed) {
        DeleteFileW(temp);
        return FILE_ERR_WRITE;
    }

    /* The temp file is complete. Only now touch the original. MoveFileW
     * won't overwrite, so the original goes first. */
    if (GetFileAttributesW(path) != 0xFFFFFFFF) {
        if (!DeleteFileW(path)) {
            DeleteFileW(temp);
            return FILE_ERR_REPLACE;
        }
    }
    if (!MoveFileW(temp, path)) {
        if (tempOut) Pw_StrCopy(tempOut, tempChars, temp);
        return FILE_ERR_RENAME;
    }
    return FILE_OK;
}

const wchar_t *File_ErrorText(int code)
{
    switch (code) {
    case FILE_OK:          return L"OK.";
    case FILE_ERR_OPEN:    return L"The file could not be opened.";
    case FILE_ERR_TOOBIG:  return L"The file is too large to open on this device (2 MB at most).";
    case FILE_ERR_NOMEM:   return L"There is not enough memory to open the file.";
    case FILE_ERR_READ:    return L"The file could not be read.";
    case FILE_ERR_PATH:    return L"The file name is too long to save safely.";
    case FILE_ERR_CREATE:  return L"The file could not be saved: a temporary file could not be created there. The original is unchanged.";
    case FILE_ERR_WRITE:   return L"The file could not be saved (is the storage full?). The original is unchanged.";
    case FILE_ERR_REPLACE: return L"The file could not be replaced (is it read-only or in use?). The original is unchanged.";
    case FILE_ERR_RENAME:  return L"The old file was removed but the new one could not be renamed into place. Your text is in the temporary file:";
    }
    return L"Unknown error.";
}
