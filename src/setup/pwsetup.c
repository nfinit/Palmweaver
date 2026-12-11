/*
 * pwsetup.c - Palmweaver's setup DLL: .txt files, and settings at removal.
 *
 * mkcab.py puts it in the cabinet as the .999 file; wceload calls it when
 * installing and when Remove Programs takes Palmweaver away (CE 2.0 does:
 * tested with tools/cabprobe on the 620LX, 2026-12-10). The cabinet itself
 * writes the classes Palmweaver.txt and Palmweaver.md and points .md at
 * its class. This DLL does what a cabinet can't undo by itself:
 *
 *   Install_Exit   saves the class .txt names now (Pocket Word's "txtfile"
 *                  on the 620LX) in HKLM\Software\Palmweaver, then points
 *                  .txt at Palmweaver.txt. Not again on a reinstall.
 *   Uninstall_Init asks whether to keep the settings (HKCU\Software\
 *                  Palmweaver; Yes keeps them), and gives .txt back to the
 *                  saved class, if .txt still names Palmweaver.txt.
 *   Uninstall_Exit removes the classes and .md's class, if Remove
 *                  Programs left them.
 *
 * After installing and after removing, Explorer is told the file types
 * changed (SHChangeNotify, looked up at run time: CE 2.0's shlobj.h
 * declares it, but whether coredll exports it is untested, and a missing
 * import would stop the DLL loading at all). Without it, icons change
 * at the next soft reset (620LX, 2026-12-11).
 *
 * The names and arguments are those of Microsoft's later ce_setup.h (the
 * H/PC 2.0 toolkit has none). Every call lets setup go on: nothing here
 * is worth stopping an install or a removal for.
 *
 * Build: pwsetup.dsp at the repo root, beside palmweaver.dsp and in the
 * same workspace (a WCE Dynamic-Link Library: this file and pwsetup.def,
 * for undecorated names); SH3 and MIPS Release. Output and objects go
 * where Palmweaver's do: bin\<config>\pwsetup.dll, obj\<config>\pwsetup\
 * (both projects write vc60.pdb/.idb). C89, W APIs only; shares no code
 * with the program.
 */
#include <windows.h>

#define CLASS_TXT  L"Palmweaver.txt"           /* the cabinet writes both */
#define CLASS_MD   L"Palmweaver.md"
#define PREV_KEY   L"Software\\Palmweaver"      /* HKLM: setup's own */
#define PREV_TXT   L"PreviousTxt"              /* .txt's class before us; "" if none */
#define PREV_TXT_GUESS L"txtfile"              /* if that was lost: CE's own name */
#define SETTINGS   L"Software\\Palmweaver"      /* HKCU: the program's settings */
#define NAME_CAP   MAX_PATH                    /* a class name, NUL included */
#define APP_NAME   L"Palmweaver"

/* From CE 2.0's shlobj.h. */
#define SHCNE_ASSOCCHANGED 0x08000000L
#define SHCNF_IDLIST       0x0000

typedef void (WINAPI *ChangeNotifyFn)(LONG event, UINT flags, LPCVOID item1, LPCVOID item2);

/* The return codes, as ce_setup.h numbers them. */
#define INSTALL_INIT_CONTINUE   0
#define INSTALL_EXIT_DONE       0
#define UNINSTALL_INIT_CONTINUE 0
#define UNINSTALL_EXIT_DONE     0

/* The default value of root\path, a string, into out (NAME_CAP): 1, or 0
 * (out "") if the key or value isn't there or isn't a string that fits. */
static int ReadDefault(HKEY root, const wchar_t *path, wchar_t *out)
{
    HKEY key;
    DWORD type = 0, size = (NAME_CAP - 1) * sizeof(wchar_t);
    LONG r;

    out[0] = 0;
    if (RegOpenKeyExW(root, path, 0, 0, &key) != ERROR_SUCCESS) return 0;
    r = RegQueryValueExW(key, NULL, NULL, &type, (BYTE *)out, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_SZ) {
        out[0] = 0;
        return 0;
    }
    out[size / sizeof(wchar_t)] = 0;   /* closed, even if stored without its NUL */
    return 1;
}

/* Sets root\path's value name (NULL: the default) to the string s,
 * making the key if need be. 1, or 0. */
static int WriteString(HKEY root, const wchar_t *path, const wchar_t *name,
                       const wchar_t *s)
{
    HKEY key;
    DWORD how;
    LONG r;

    if (RegCreateKeyExW(root, path, 0, NULL, 0, 0, NULL, &key, &how) != ERROR_SUCCESS) {
        return 0;
    }
    r = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)s,
                       (lstrlenW(s) + 1) * sizeof(wchar_t));
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

static int KeyExists(HKEY root, const wchar_t *path)
{
    HKEY key;

    if (RegOpenKeyExW(root, path, 0, 0, &key) != ERROR_SUCCESS) return 0;
    RegCloseKey(key);
    return 1;
}

/* HKCR\cls and the subkeys the cabinet gives it, deepest first (whether
 * CE 2.0's RegDeleteKeyW takes subkeys too isn't known). */
static void DeleteClass(const wchar_t *cls)
{
    static const wchar_t *const subs[] = {
        L"\\Shell\\Open\\Command", L"\\Shell\\Open", L"\\Shell", L"\\DefaultIcon", L""
    };
    wchar_t path[NAME_CAP + 24];   /* cls + the longest sub, 20 characters */
    int i;

    if (lstrlenW(cls) >= NAME_CAP) return;
    for (i = 0; i < (int)(sizeof(subs) / sizeof(subs[0])); i++) {
        lstrcpyW(path, cls);
        lstrcatW(path, subs[i]);
        RegDeleteKeyW(HKEY_CLASSES_ROOT, path);
    }
}

/* Tells Explorer the file types changed, if this CE can. */
static void AssocChanged(void)
{
    HMODULE dll = LoadLibraryW(L"coredll.dll");
    ChangeNotifyFn notify;

    if (!dll) return;
    notify = (ChangeNotifyFn)(void (*)(void))GetProcAddressW(dll, L"SHChangeNotify");
    if (notify) notify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    FreeLibrary(dll);
}

/* Every value of HKCU\Software\Palmweaver, then the key (as the
 * program's Reg_Clear does; it has no subkeys). */
static void DeleteSettings(void)
{
    HKEY key;
    wchar_t name[64];   /* the program's names are short */
    DWORD len;
    int i;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, SETTINGS, 0, 0, &key) == ERROR_SUCCESS) {
        for (i = 0; i < 256; i++) {
            len = 64;
            if (RegEnumValueW(key, 0, name, &len, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            if (RegDeleteValueW(key, name) != ERROR_SUCCESS) break;
        }
        RegCloseKey(key);
    }
    RegDeleteKeyW(HKEY_CURRENT_USER, SETTINGS);
}

int Install_Init(HWND parent, BOOL firstCall, BOOL previouslyInstalled,
                 LPCWSTR installDir)
{
    (void)parent;
    (void)firstCall;
    (void)previouslyInstalled;
    (void)installDir;
    return INSTALL_INIT_CONTINUE;
}

/* Points .txt at Palmweaver.txt, its class before saved first. Only for
 * a complete install whose class is there; not again on a reinstall. */
static void TakeTxt(int complete)
{
    wchar_t prev[NAME_CAP];

    if (!complete || !KeyExists(HKEY_CLASSES_ROOT, CLASS_TXT L"\\Shell\\Open\\Command")) {
        return;
    }
    ReadDefault(HKEY_CLASSES_ROOT, L".txt", prev);   /* "" if none */
    if (lstrcmpiW(prev, CLASS_TXT) == 0) return;      /* ours already */
    if (!WriteString(HKEY_LOCAL_MACHINE, PREV_KEY, PREV_TXT, prev)) return;   /* not saved: not taken */
    WriteString(HKEY_CLASSES_ROOT, L".txt", NULL, CLASS_TXT);
}

int Install_Exit(HWND parent, LPCWSTR installDir, WORD failedDirs,
                 WORD failedFiles, WORD failedRegKeys, WORD failedRegVals,
                 WORD failedShortcuts)
{
    (void)parent;
    (void)installDir;
    (void)failedDirs;
    (void)failedRegKeys;
    (void)failedShortcuts;
    TakeTxt(failedFiles == 0 && failedRegVals == 0);
    AssocChanged();   /* .md's class too, whatever .txt did */
    return INSTALL_EXIT_DONE;
}

int Uninstall_Init(HWND parent, LPCWSTR installDir)
{
    wchar_t now[NAME_CAP], prev[NAME_CAP];
    HKEY key;
    int saved;

    (void)installDir;
    if (KeyExists(HKEY_CURRENT_USER, SETTINGS) &&
        MessageBoxW(parent, L"Keep your Palmweaver settings?", APP_NAME,
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1) == IDNO) {
        DeleteSettings();
    }

    /* .txt back, unless something else has taken it since. */
    ReadDefault(HKEY_CLASSES_ROOT, L".txt", now);
    if (lstrcmpiW(now, CLASS_TXT) == 0) {
        saved = 0;
        prev[0] = 0;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, PREV_KEY, 0, 0, &key) == ERROR_SUCCESS) {
            DWORD type = 0, size = (NAME_CAP - 1) * sizeof(wchar_t);

            if (RegQueryValueExW(key, PREV_TXT, NULL, &type, (BYTE *)prev, &size) ==
                    ERROR_SUCCESS && type == REG_SZ) {
                prev[size / sizeof(wchar_t)] = 0;
                saved = 1;
            }
            RegCloseKey(key);
        }
        if (!saved && KeyExists(HKEY_CLASSES_ROOT, PREV_TXT_GUESS)) {
            lstrcpyW(prev, PREV_TXT_GUESS);   /* the record is lost: CE's own */
        }
        if (prev[0]) {
            WriteString(HKEY_CLASSES_ROOT, L".txt", NULL, prev);
        } else if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L".txt", 0, 0, &key) == ERROR_SUCCESS) {
            RegDeleteValueW(key, NULL);   /* .txt had no class before us */
            RegCloseKey(key);
        }
    }
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, PREV_KEY, 0, 0, &key) == ERROR_SUCCESS) {
        RegDeleteValueW(key, PREV_TXT);
        RegCloseKey(key);
    }
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, PREV_KEY);   /* setup's alone */
    return UNINSTALL_INIT_CONTINUE;
}

int Uninstall_Exit(HWND parent)
{
    wchar_t md[NAME_CAP];

    (void)parent;
    /* What Remove Programs should have taken already: no harm if it did. */
    ReadDefault(HKEY_CLASSES_ROOT, L".md", md);
    if (lstrcmpiW(md, CLASS_MD) == 0) RegDeleteKeyW(HKEY_CLASSES_ROOT, L".md");
    DeleteClass(CLASS_TXT);
    DeleteClass(CLASS_MD);
    AssocChanged();
    return UNINSTALL_EXIT_DONE;
}

BOOL WINAPI DllMain(HANDLE dll, DWORD reason, LPVOID reserved)
{
    (void)dll;
    (void)reason;
    (void)reserved;
    return TRUE;
}
