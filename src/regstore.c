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

/* buf holds cap chars. The value must fit with its NUL (stored or not): a
 * longer one fails and the setting keeps its default. */
static int ReadStr(void *ctx, const wchar_t *name, wchar_t *buf, int cap)
{
    HKEY key;
    DWORD type, size;
    LONG r;

    (void)ctx;
    if (cap < 1) return 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, PW_REG_KEY, 0, 0, &key) != ERROR_SUCCESS) return 0;
    size = (DWORD)cap * sizeof(wchar_t);
    r = RegQueryValueExW(key, name, NULL, &type, (LPBYTE)buf, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_SZ) return 0;
    if (size / sizeof(wchar_t) >= (DWORD)cap) {
        if (buf[cap - 1] != 0) return 0;   /* full, with no room for a NUL */
    } else {
        buf[size / sizeof(wchar_t)] = 0;
    }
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

/*
 * CE's RegDeleteKey takes the values with the key; NT's (the desktop
 * build) does too, but refuses a key with subkeys. Values are deleted
 * first anyway, as 0.3 did; the loop stops if one won't go, so it can't
 * spin. 0.4 writes no subkeys.
 */
int Reg_Clear(void)
{
    HKEY key;
    wchar_t name[64];   /* our names are short; a longer one stops the loop */
    DWORD len;
    int i;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, PW_REG_KEY, 0, 0, &key) == ERROR_SUCCESS) {
        for (i = 0; i < 256; i++) {
            len = 64;
            if (RegEnumValueW(key, 0, name, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            if (RegDeleteValueW(key, name) != ERROR_SUCCESS) break;
        }
        RegCloseKey(key);
    }
    RegDeleteKeyW(HKEY_CURRENT_USER, PW_REG_KEY);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, PW_REG_KEY, 0, 0, &key) != ERROR_SUCCESS) return 1;
    RegCloseKey(key);
    return 0;
}

void Reg_GetStore(PwSettingsStore *out)
{
    out->ctx = NULL;
    out->readNum = ReadNum;
    out->readStr = ReadStr;
    out->writeNum = WriteNum;
    out->writeStr = WriteStr;
}
