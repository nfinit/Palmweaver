/*
 * fileio.c - Files by path: open into a PwDoc, and safe save.
 * See fileio.h.
 */
#include <windows.h>
#include "fileio.h"

#define TEMP_SUFFIX L".pw~"

static DWORD g_readMs;   /* time inside ReadFile during the last File_Load */

/* Text_HandleRead, timed (View > Show Timing reports it on open). 0.4.0.15
 * tried 32 KB reads through a buffer: CF took just as long (3409 vs 3343
 * ms), and copying out of the buffer cost ~200 ms, so reads stay 4 KB. */
static int TimedRead(void *ctx, void *buf, int want, int *got)
{
    DWORD t = GetTickCount();
    int st = Text_HandleRead(ctx, buf, want, got);

    g_readMs += GetTickCount() - t;
    return st;
}

DWORD File_LastReadMs(void)
{
    return g_readMs;
}

int File_Load(const wchar_t *path, PwDoc *doc, PwTextInfo *info)
{
    HANDLE h;
    DWORD size;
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

    st = Text_Load(doc, (int)size, TimedRead, Text_HandleRewind, (void *)h, info);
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

const wchar_t *File_ErrorText(int code, int saving)
{
    switch (code) {
    case FILE_ERR_OPEN:    return L"Could not open the file:";
    case FILE_ERR_TOOBIG:  return L"The file is too large to open:";
    case FILE_ERR_NOMEM:   return saving ? L"Not enough memory to save the file:"
                                         : L"Not enough memory to open the file:";
    case FILE_ERR_READ:    return L"Could not read the file:";
    case FILE_ERR_PATH:    return L"The file name is too long to save:";
    case FILE_ERR_CREATE:
    case FILE_ERR_WRITE:   return L"Could not save the file:";
    case FILE_ERR_REPLACE: return L"Could not replace the file:";
    case FILE_ERR_RENAME:  return L"Could not finish saving the file:";
    }
    return L"Could not open or save the file:";
}

const wchar_t *File_ErrorHint(int code)
{
    switch (code) {
    case FILE_ERR_OPEN:    return L"It may be in use, or it may have been moved or deleted.";
    case FILE_ERR_TOOBIG:  return L"Palmweaver can open files of up to 2 MB.";
    case FILE_ERR_NOMEM:   return L"Close other programs, and then try again.";
    case FILE_ERR_PATH:    return L"Choose a shorter name or folder.";
    case FILE_ERR_CREATE:  return L"A temporary file could not be created in its folder. The volume "
                                  L"may be full or write-protected. The original file is unchanged.";
    case FILE_ERR_WRITE:   return L"The volume may be full. The original file is unchanged.";
    case FILE_ERR_REPLACE: return L"It may be read-only or in use. The original file is unchanged.";
    case FILE_ERR_RENAME:  return L"The original was removed, but the new copy could not be renamed "
                                  L"into place. Your text is in:";
    }
    return NULL;
}
