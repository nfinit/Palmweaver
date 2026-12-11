/*
 * cabprobe.c - a test setup DLL: does CE 2.0's wceload run one?
 *
 * Not part of Palmweaver. mkcab.py --setup-dll puts it in a cabinet as
 * the .999 file. Each of the four calls wceload makes (names and
 * arguments as Microsoft's later ce_setup.h declares them; the H/PC 2.0
 * toolkit has no such header) shows a message box naming itself, the
 * install folder, and what is in HKLM\Software\PalmweaverCabTest, the
 * key mkcab.py --probe-registry writes. Every call lets setup go on.
 *
 * Build: VC6, a WCE Dynamic-Link Library project (empty) holding this
 * file and cabprobe.def (undecorated export names); SH3 Release.
 */
#include <windows.h>

#define TEXT_CAP 1024   /* message box text, characters with the NUL */

/* The return codes, as ce_setup.h numbers them. */
#define INSTALL_INIT_CONTINUE   0
#define INSTALL_EXIT_DONE       0
#define UNINSTALL_INIT_CONTINUE 0
#define UNINSTALL_EXIT_DONE     0

static wchar_t g_text[TEXT_CAP];

/* Appends s to g_text, cut at TEXT_CAP - 1 characters. */
static void Add(const wchar_t *s)
{
    int n = lstrlenW(g_text);

    if (!s) s = L"(null)";
    while (*s && n < TEXT_CAP - 1) g_text[n++] = *s++;
    g_text[n] = 0;
}

/* Appends v in decimal. */
static void AddNum(unsigned long v)
{
    wchar_t buf[12];   /* 4294967295 + NUL fits */
    int i = 11;

    buf[i] = 0;
    do {
        buf[--i] = (wchar_t)(L'0' + v % 10);
        v /= 10;
    } while (v && i > 0);
    Add(buf + i);
}

/* Appends one value of the test key: name=data, or name: why not. */
static void AddValue(HKEY key, const wchar_t *name, const wchar_t *label)
{
    BYTE data[2 * MAX_PATH + 4];   /* REG_SZ up to MAX_PATH characters */
    DWORD type = 0, size = sizeof(data) - 2;
    LONG r;

    Add(L"\n");
    Add(label);
    r = RegQueryValueExW(key, name, NULL, &type, data, &size);
    if (r != ERROR_SUCCESS) {
        Add(L": not there (");
        AddNum((unsigned long)r);
        Add(L")");
        return;
    }
    Add(L" = ");
    if (type == REG_SZ) {
        data[size] = 0;        /* closed, even if stored without its NUL */
        data[size + 1] = 0;
        Add((const wchar_t *)data);
    } else if (type == REG_DWORD && size == 4) {
        AddNum(*(DWORD *)data);
    } else {
        Add(L"type ");
        AddNum(type);
    }
    Add(L", ");
    AddNum(size);
    Add(L" bytes");
}

/* Appends what the test key holds. */
static void AddKey(void)
{
    HKEY key;
    LONG r;

    r = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\PalmweaverCabTest", 0, 0, &key);
    Add(L"\n\nHKLM\\Software\\PalmweaverCabTest: ");
    if (r != ERROR_SUCCESS) {
        Add(L"not there (");
        AddNum((unsigned long)r);
        Add(L")");
        return;
    }
    Add(L"there");
    AddValue(key, L"", L"(Default)");
    AddValue(key, L"Text", L"Text");
    AddValue(key, L"Integer", L"Integer");
    AddValue(key, L"Path", L"Path");
    RegCloseKey(key);
}

static void Show(HWND parent, const wchar_t *what)
{
    MessageBoxW(parent, g_text, what, MB_OK | MB_ICONINFORMATION);
}

int Install_Init(HWND parent, BOOL firstCall, BOOL previouslyInstalled,
                 LPCWSTR installDir)
{
    g_text[0] = 0;
    Add(L"First call: ");
    AddNum((unsigned long)firstCall);
    Add(L"\nInstalled before: ");
    AddNum((unsigned long)previouslyInstalled);
    Add(L"\nFolder: ");
    Add(installDir);
    AddKey();
    Show(parent, L"Install_Init");
    return INSTALL_INIT_CONTINUE;
}

int Install_Exit(HWND parent, LPCWSTR installDir, WORD failedDirs,
                 WORD failedFiles, WORD failedRegKeys, WORD failedRegVals,
                 WORD failedShortcuts)
{
    g_text[0] = 0;
    Add(L"Folder: ");
    Add(installDir);
    Add(L"\nFailed: folders ");
    AddNum(failedDirs);
    Add(L", files ");
    AddNum(failedFiles);
    Add(L", keys ");
    AddNum(failedRegKeys);
    Add(L", values ");
    AddNum(failedRegVals);
    Add(L", shortcuts ");
    AddNum(failedShortcuts);
    AddKey();
    Show(parent, L"Install_Exit");
    return INSTALL_EXIT_DONE;
}

int Uninstall_Init(HWND parent, LPCWSTR installDir)
{
    g_text[0] = 0;
    Add(L"Folder: ");
    Add(installDir);
    AddKey();
    Show(parent, L"Uninstall_Init");
    return UNINSTALL_INIT_CONTINUE;
}

int Uninstall_Exit(HWND parent)
{
    g_text[0] = 0;
    Add(L"Removed.");
    AddKey();
    Show(parent, L"Uninstall_Exit");
    return UNINSTALL_EXIT_DONE;
}

BOOL WINAPI DllMain(HANDLE dll, DWORD reason, LPVOID reserved)
{
    (void)dll;
    (void)reason;
    (void)reserved;
    return TRUE;
}
