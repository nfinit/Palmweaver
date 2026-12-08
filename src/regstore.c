/*
 * regstore.c - The settings store in the registry. See regstore.h.
 *
 * CE: pass 0 for the access and security arguments (V03_LESSONS).
 */
#include <windows.h>
#include "regstore.h"

static int ReadNum(void *ctx, const wchar_t *name, long *out)
{
    HKEY key;
    DWORD type, value, size = sizeof(value);
    LONG r;

    (void)ctx;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, PW_REG_KEY, 0, 0, &key) != ERROR_SUCCESS) return 0;
    r = RegQueryValueExW(key, name, NULL, &type, (LPBYTE)&value, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(value)) return 0;
    *out = (long)value;
    return 1;
}

/* buf holds cap chars. The value must fit with room for a NUL: a longer
 * one fails (ERROR_MORE_DATA) and the setting keeps its default. */
static int ReadStr(void *ctx, const wchar_t *name, wchar_t *buf, int cap)
{
    HKEY key;
    DWORD type, size;
    LONG r;

    (void)ctx;
    if (cap < 1) return 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, PW_REG_KEY, 0, 0, &key) != ERROR_SUCCESS) return 0;
    size = (DWORD)(cap - 1) * sizeof(wchar_t);
    r = RegQueryValueExW(key, name, NULL, &type, (LPBYTE)buf, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_SZ) return 0;
    buf[size / sizeof(wchar_t)] = 0;   /* at most cap - 1: terminated either way */
    return 1;
}

static int Write(const wchar_t *name, DWORD type, const BYTE *data, DWORD size)
{
    HKEY key;
    DWORD disp;
    LONG r;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, PW_REG_KEY, 0, NULL, 0, 0, NULL,
                        &key, &disp) != ERROR_SUCCESS) {
        return 0;
    }
    r = RegSetValueExW(key, name, 0, type, data, size);
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

static int WriteNum(void *ctx, const wchar_t *name, long value)
{
    DWORD v = (DWORD)value;

    (void)ctx;
    return Write(name, REG_DWORD, (const BYTE *)&v, sizeof(v));
}

static int WriteStr(void *ctx, const wchar_t *name, const wchar_t *value)
{
    (void)ctx;
    return Write(name, REG_SZ, (const BYTE *)value,
                 (DWORD)(lstrlenW(value) + 1) * sizeof(wchar_t));
}

void Reg_GetStore(PwSettingsStore *out)
{
    out->ctx = NULL;
    out->readNum = ReadNum;
    out->readStr = ReadStr;
    out->writeNum = WriteNum;
    out->writeStr = WriteStr;
}
