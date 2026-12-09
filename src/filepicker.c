/*
 * Palmweaver - Text Editor for Windows CE
 * filepicker.c - Keyboard-friendly file picker dialog
 *
 * Adapted from SQLite/CE Edit. Carried over from 0.3 (device-proven); 0.4
 * re-posts WM_QUIT from the modal loops, and 0.4.0.84 makes New Folder work
 * from the keyboard, takes folders and full paths typed in the name box,
 * keeps the picker open for a missing file or folder, starts Save As in the
 * document's folder, and tells entries apart by item data, not brackets.
 * 0.4.0.97 makes it and New Folder .rc dialogs (IDD_PICKER, IDD_NEWFOLDER)
 * run by the dialog manager, as every other dialog is: Tab order, Enter,
 * Esc, access keys and the default button are its, and the hand-made
 * window, its font and layout code and three subclasses are gone. The list
 * keeps its subclass for type-ahead and Backspace; Enter there opens the
 * selected entry (IDOK asks where the focus is).
 */

#include <windows.h>
#include "main.h"
#include "filepicker.h"
#include "resource.h" /* PW_DLG_FONT, WS_EX_CAPTIONOKBTN */
#include "pwutil.h"   /* Pw_StrCopy/Pw_StrAppend (were private copies here) */

/* Default directory for file operations */
static const wchar_t *g_defaultDir = L"\\My Documents";

/*============================================================================
** File Picker State
**============================================================================*/

static HWND g_hwndPicker = NULL;   /* the dialog, while it is open */
static HWND g_hwndList = NULL;
static HWND g_hwndPath = NULL;
static HWND g_hwndFilename = NULL;
static HWND g_hwndFilter = NULL;
static HWND g_pickerOwner = NULL;
static const wchar_t *g_pickerTitle = NULL;
static wchar_t g_pickerDir[MAX_PATH];
static wchar_t g_pickerResult[MAX_PATH];
static const wchar_t *g_pickerFilter = NULL;
static const wchar_t *g_pickerDefExt = NULL;
static int g_pickerSaveMode = 0;
static WNDPROC g_pfnListProc = NULL;

/* Type-ahead buffer */
#define TYPEAHEAD_TIMER_ID 1
#define TYPEAHEAD_TIMEOUT 800
#define TYPEAHEAD_MAX 16
#define PICKER_ITEM_CHARS (MAX_PATH + 2)   /* "[" name "]": name < MAX_PATH */

/* What a list entry is, kept as its item data (a file may be named
 * "[x].txt", so the text can't tell). */
#define PK_FILE   0
#define PK_FOLDER 1
#define PK_UP     2   /* [..] */
#define PK_HERE   3   /* [.]: Save As saves here */
static wchar_t g_typeAhead[TYPEAHEAD_MAX + 1];
static int g_typeAheadLen = 0;

/* Session memory for last directory */
static wchar_t g_lastDir[MAX_PATH] = L"";

/* Forward declarations */
static void PopulateFilterCombo(const wchar_t *filter);
static void PopulateFileList(void);
static void OnItemActivate(void);
static void OnOK(void);
static void OnNewFolder(void);
static void GoUp(void);

/*============================================================================
** Bounded string/path helpers
**============================================================================*/

static int JoinPathBounded(wchar_t *dst, int dstChars, const wchar_t *dir, const wchar_t *name)
{
    if (!dst || dstChars <= 0) return 0;
    dst[0] = 0;

    if (!dir || !dir[0] || lstrcmpW(dir, L"\\") == 0) {
        if (!Pw_StrCopy(dst, dstChars, L"\\")) return 0;
        return Pw_StrAppend(dst, dstChars, name);
    }

    if (!Pw_StrCopy(dst, dstChars, dir)) return 0;
    if (!Pw_StrAppend(dst, dstChars, L"\\")) return 0;
    return Pw_StrAppend(dst, dstChars, name);
}

static int BuildFindPatternBounded(wchar_t *dst, int dstChars, const wchar_t *dir, const wchar_t *ext)
{
    wchar_t wildcard[40];

    if (ext && ext[0]) {
        if (!Pw_StrCopy(wildcard, 40, L"*.")) return 0;
        if (!Pw_StrAppend(wildcard, 40, ext)) return 0;
    } else {
        if (!Pw_StrCopy(wildcard, 40, L"*.*")) return 0;
    }

    return JoinPathBounded(dst, dstChars, dir, wildcard);
}

static int AppendExtBounded(wchar_t *path, int pathChars, const wchar_t *ext)
{
    if (!ext || !ext[0]) return 1;
    if (!Pw_StrAppend(path, pathChars, L".")) return 0;
    return Pw_StrAppend(path, pathChars, ext);
}

/* Centres dlg on owner, kept on the screen. On the owner it was given, not
 * GW_OWNER: on x86em that gave no window, and Merge opened off-screen
 * (0.4.0.92). */
static void CentreOn(HWND dlg, HWND owner)
{
    RECT o, d;
    int w, h, x, y;
    int cx = GetSystemMetrics(SM_CXSCREEN), cy = GetSystemMetrics(SM_CYSCREEN);

    if (!owner || !GetWindowRect(owner, &o)) {
        o.left = o.top = 0;
        o.right = cx;
        o.bottom = cy;
    }
    GetWindowRect(dlg, &d);
    w = d.right - d.left;
    h = d.bottom - d.top;
    x = o.left + (o.right - o.left - w) / 2;
    y = o.top + (o.bottom - o.top - h) / 2;
    if (x > cx - w) x = cx - w;
    if (y > cy - h) y = cy - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    MoveWindow(dlg, x, y, w, h, FALSE);
}

/* Focus to a control the dialog manager's way, so the default button
 * outline follows (SetFocus alone can leave it on New Folder). */
static void FocusOn(HWND ctl)
{
    if (g_hwndPicker) SendMessageW(g_hwndPicker, WM_NEXTDLGCTL, (WPARAM)ctl, TRUE);
}

static void ShowPathTooLong(void)
{
    MessageBoxW(g_hwndPicker ? g_hwndPicker : g_pickerOwner,
        L"The path is too long. Choose a shorter name or folder.",
        L"Palmweaver",
        MB_OK | MB_ICONEXCLAMATION);
}

/* "<path> already exists. Do you want to replace it?" as Windows asks,
 * titled as the picker is (Save As); No is the default (owner). 1 to go
 * ahead. */
static int ConfirmReplace(HWND owner, const wchar_t *path)
{
    wchar_t m[MAX_PATH + 48], title[64];

    if (!GetWindowTextW(g_hwndPicker, title, 64)) Pw_StrCopy(title, 64, L"Save As");
    Pw_StrCopy(m, MAX_PATH + 48, path);
    Pw_StrAppend(m, MAX_PATH + 48, L" already exists.\nDo you want to replace it?");
    return MessageBoxW(owner, m, title, MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2) == IDYES;
}

/* 1 if path is a folder; the root always is. */
static int IsFolder(const wchar_t *path)
{
    DWORD attr;

    if (lstrcmpW(path, L"\\") == 0) return 1;
    attr = GetFileAttributesW(path);
    return attr != 0xFFFFFFFF && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

/* "Palmweaver cannot find the <what>:\n<path>\n\nCheck the name, and then
 * try again." titled as the picker is. */
static void ShowNotFound(const wchar_t *what, const wchar_t *path)
{
    wchar_t m[MAX_PATH + 96], title[64];

    if (!GetWindowTextW(g_hwndPicker, title, 64)) Pw_StrCopy(title, 64, L"Palmweaver");
    Pw_StrCopy(m, MAX_PATH + 96, L"Palmweaver cannot find the ");
    Pw_StrAppend(m, MAX_PATH + 96, what);
    Pw_StrAppend(m, MAX_PATH + 96, L":\n");
    Pw_StrAppend(m, MAX_PATH + 96, path);
    Pw_StrAppend(m, MAX_PATH + 96, L"\n\nCheck the name, and then try again.");
    MessageBoxW(g_hwndPicker, m, title, MB_OK | MB_ICONEXCLAMATION);
}

static int ItemKind(int index)
{
    LRESULT k = SendMessageW(g_hwndList, LB_GETITEMDATA, index, 0);
    return k == LB_ERR ? PK_FILE : (int)k;
}

static void AddItem(const wchar_t *text, int kind)
{
    int i = (int)SendMessageW(g_hwndList, LB_ADDSTRING, 0, (LPARAM)text);
    if (i >= 0) SendMessageW(g_hwndList, LB_SETITEMDATA, i, kind);
}

/* A file selected in the list puts its name in the name box. */
static void SyncName(int index)
{
    wchar_t item[PICKER_ITEM_CHARS];

    if (index < 0 || ItemKind(index) != PK_FILE) return;
    SendMessageW(g_hwndList, LB_GETTEXT, index, (LPARAM)item);
    SetWindowTextW(g_hwndFilename, item);
}

/* Shows the folder path (already checked) and lists it. */
static void GoTo(const wchar_t *path)
{
    Pw_StrCopy(g_pickerDir, MAX_PATH, path);
    PopulateFileList();
}

/*============================================================================
** Helper: Get extension from current filter selection
**============================================================================*/

/* The pattern ("*.txt") of the filter's index'th type; "*.*" past the end
 * (the All Files that PopulateFilterCombo adds when the filter has none). */
static const wchar_t *FilterPattern(int index)
{
    const wchar_t *p = g_pickerFilter;

    if (p) {
        while (*p) {
            while (*p) p++;   /* the description */
            p++;
            if (!*p) break;
            if (index-- == 0) return p;
            while (*p) p++;
            p++;
        }
    }
    return L"*.*";
}

static void GetCurrentFilterExt(wchar_t *ext, int maxLen)
{
    const wchar_t *p;
    int i, sel;

    ext[0] = 0;
    if (!g_hwndFilter) return;

    sel = (int)SendMessageW(g_hwndFilter, CB_GETCURSEL, 0, 0);
    if (sel < 0) sel = 0;
    p = FilterPattern(sel);
    /* "*.txt" -> "txt"; "*.*" -> "" */
    if (p[0] == L'*' && p[1] == L'.') {
        i = 0;
        p += 2;
        while (*p && i < maxLen - 1) {
            if (*p == L'*') { ext[0] = 0; return; }
            ext[i++] = *p++;
        }
        ext[i] = 0;
    }
}

/* 1 if ext (no dot) is one of the filter's own ("*.txt" -> txt). */
static int IsFilterExt(const wchar_t *ext)
{
    const wchar_t *p = g_pickerFilter;

    if (!p) return 0;
    while (*p) {
        while (*p) p++;   /* the description */
        p++;
        if (!*p) break;
        if (p[0] == L'*' && p[1] == L'.' && lstrcmpiW(p + 2, ext) == 0) return 1;
        while (*p) p++;
        p++;
    }
    return 0;
}

/* Save As: choosing a type changes the name's extension to match ("x.txt"
 * with Markdown becomes "x.md"), when the name has one of the list's own.
 * All Files, or another extension, leaves the name as typed (owner,
 * 2026-12-09: the type alone didn't change what was saved). */
static void ReSuffix(void)
{
    wchar_t name[MAX_PATH], ext[32];
    wchar_t *p, *dot = NULL;

    GetCurrentFilterExt(ext, 32);
    if (!ext[0]) return;
    GetWindowTextW(g_hwndFilename, name, MAX_PATH);
    for (p = name; *p; p++) {
        if (*p == L'.') dot = p;
        else if (*p == L'\\') dot = NULL;
    }
    if (!dot || lstrcmpiW(dot + 1, ext) == 0 || !IsFilterExt(dot + 1)) return;
    dot[1] = 0;
    if (!Pw_StrAppend(name, MAX_PATH, ext)) return;
    SetWindowTextW(g_hwndFilename, name);
}

/*============================================================================
** Populate filter combobox from filter string
**============================================================================*/

static void PopulateFilterCombo(const wchar_t *filter)
{
    const wchar_t *p = filter;
    int hasAllFiles = 0;

    if (!filter || !g_hwndFilter) return;

    SendMessageW(g_hwndFilter, CB_RESETCONTENT, 0, 0);

    /* Filter format: "Desc\0*.ext\0Desc2\0*.ext2\0\0". The combo shows
     * the descriptions, in order (no CBS_SORT): index n is FilterPattern(n). */
    while (*p) {
        const wchar_t *desc = p;
        while (*p) p++;  /* Skip description */
        p++;
        if (!*p) break;
        SendMessageW(g_hwndFilter, CB_ADDSTRING, 0, (LPARAM)desc);
        if (p[0] == '*' && p[1] == '.' && p[2] == '*' && p[3] == 0)
            hasAllFiles = 1;
        while (*p) p++;
        p++;
    }

    if (!hasAllFiles)
        SendMessageW(g_hwndFilter, CB_ADDSTRING, 0, (LPARAM)L"All Files (*.*)");
    SendMessageW(g_hwndFilter, CB_SETCURSEL, 0, 0);
}

/*============================================================================
** Populate file list for current directory
**============================================================================*/

static int EnsureEntryCapacity(wchar_t **entries, int *capacity, int required, int keepCount)
{
    int newCap;
    int i;
    int copyChars;
    wchar_t *newEntries;

    if (!entries || !capacity) return 0;
    if (required <= *capacity) return 1;

    newCap = *capacity;
    if (newCap < 64) newCap = 64;
    while (newCap < required) {
        if (newCap > 16384) {
            newCap = required;
            break;
        }
        newCap *= 2;
    }

    newEntries = (wchar_t *)LocalAlloc(LMEM_FIXED, newCap * MAX_PATH * sizeof(wchar_t));
    if (!newEntries) return 0;

    if (*entries && keepCount > 0) {
        copyChars = keepCount * MAX_PATH;
        for (i = 0; i < copyChars; i++) newEntries[i] = (*entries)[i];
    }
    if (*entries) LocalFree(*entries);

    *entries = newEntries;
    *capacity = newCap;
    return 1;
}

static int EntryListAdd(wchar_t **entries, int *count, int *capacity, const wchar_t *name)
{
    int i;
    wchar_t *slot;

    if (!entries || !count || !capacity || !name) return 0;
    if (!EnsureEntryCapacity(entries, capacity, *count + 1, *count)) return 0;

    slot = (*entries) + ((*count) * MAX_PATH);
    for (i = 0; i < MAX_PATH - 1 && name[i]; i++) slot[i] = name[i];
    slot[i] = 0;
    (*count)++;
    return 1;
}

static void CopyEntrySlot(wchar_t *dst, const wchar_t *src)
{
    int i;

    for (i = 0; i < MAX_PATH - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

static void InsertionSortEntries(wchar_t *entries, int count)
{
    int i, j;
    wchar_t temp[MAX_PATH];
    wchar_t *cur;
    wchar_t *prev;
    wchar_t *dst;

    for (i = 1; i < count; i++) {
        cur = entries + (i * MAX_PATH);
        CopyEntrySlot(temp, cur);
        j = i - 1;
        while (j >= 0) {
            prev = entries + (j * MAX_PATH);
            if (lstrcmpiW(prev, temp) <= 0) break;
            dst = entries + ((j + 1) * MAX_PATH);
            CopyEntrySlot(dst, prev);
            j--;
        }
        dst = entries + ((j + 1) * MAX_PATH);
        CopyEntrySlot(dst, temp);
    }
}

static void MergeEntryRuns(wchar_t *entries, wchar_t *scratch, int left, int mid, int right)
{
    int i;
    int j;
    int k;
    wchar_t *dst;
    wchar_t *src;

    i = left;
    j = mid;
    k = left;

    while (i < mid && j < right) {
        if (lstrcmpiW(entries + (i * MAX_PATH), entries + (j * MAX_PATH)) <= 0) {
            dst = scratch + (k * MAX_PATH);
            src = entries + (i * MAX_PATH);
            CopyEntrySlot(dst, src);
            i++;
        } else {
            dst = scratch + (k * MAX_PATH);
            src = entries + (j * MAX_PATH);
            CopyEntrySlot(dst, src);
            j++;
        }
        k++;
    }

    while (i < mid) {
        dst = scratch + (k * MAX_PATH);
        src = entries + (i * MAX_PATH);
        CopyEntrySlot(dst, src);
        i++;
        k++;
    }

    while (j < right) {
        dst = scratch + (k * MAX_PATH);
        src = entries + (j * MAX_PATH);
        CopyEntrySlot(dst, src);
        j++;
        k++;
    }

    for (i = left; i < right; i++) {
        dst = entries + (i * MAX_PATH);
        src = scratch + (i * MAX_PATH);
        CopyEntrySlot(dst, src);
    }
}

static int MergeSortEntries(wchar_t *entries, int count)
{
    int width;
    int left;
    int mid;
    int right;
    int nextWidth;
    wchar_t *scratch;

    if (!entries || count < 2) return 1;

    scratch = (wchar_t *)LocalAlloc(LMEM_FIXED, count * MAX_PATH * sizeof(wchar_t));
    if (!scratch) return 0;

    width = 1;
    while (width < count) {
        left = 0;
        while (left < count) {
            mid = left + width;
            right = mid + width;
            if (mid > count) mid = count;
            if (right > count) right = count;
            if (mid < right) MergeEntryRuns(entries, scratch, left, mid, right);
            left += width * 2;
        }

        if (width > (count / 2)) break;
        nextWidth = width * 2;
        if (nextWidth <= width) break;
        width = nextWidth;
    }

    LocalFree(scratch);
    return 1;
}

static void SortAndAdd(wchar_t *entries, int count, int bracket)
{
    int i;
    wchar_t *cur;

    if (!entries || count <= 0) return;

    /* Prefer O(N log N) merge sort for large directories; fall back safely on low memory. */
    if (!MergeSortEntries(entries, count)) {
        InsertionSortEntries(entries, count);
    }

    /* Add to listbox */
    for (i = 0; i < count; i++) {
        cur = entries + (i * MAX_PATH);
        if (bracket) {
            wchar_t item[PICKER_ITEM_CHARS];
            item[0] = L'[';
            if (!Pw_StrCopy(item + 1, PICKER_ITEM_CHARS - 1, cur) ||
                    !Pw_StrAppend(item, PICKER_ITEM_CHARS, L"]")) {
                continue;
            }
            AddItem(item, PK_FOLDER);
        } else {
            AddItem(cur, PK_FILE);
        }
    }
}

static void PopulateFileList(void)
{
    WIN32_FIND_DATAW fd;
    HANDLE hFind;
    wchar_t pattern[MAX_PATH];
    wchar_t ext[32];
    int atRoot;
    wchar_t *entries = NULL;
    int capacity = 0;
    int count;
    int outOfMemory = 0;

    g_typeAheadLen = 0;
    g_typeAhead[0] = 0;

    SendMessageW(g_hwndList, LB_RESETCONTENT, 0, 0);

    atRoot = (lstrcmpW(g_pickerDir, L"\\") == 0);

    if (g_pickerSaveMode) AddItem(L"[.]", PK_HERE);
    if (!atRoot) AddItem(L"[..]", PK_UP);

    /* Collect subdirectories */
    count = 0;
    if (!JoinPathBounded(pattern, MAX_PATH, g_pickerDir, L"*")) {
        ShowPathTooLong();
        return;
    }

    hFind = FindFirstFileW(pattern, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                lstrcmpW(fd.cFileName, L".") != 0 &&
                lstrcmpW(fd.cFileName, L"..") != 0) {
                if (!EntryListAdd(&entries, &count, &capacity, fd.cFileName)) {
                    outOfMemory = 1;
                    break;
                }
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    SortAndAdd(entries, count, 1);

    /* Collect files matching filter */
    count = 0;
    GetCurrentFilterExt(ext, 32);
    if (!BuildFindPatternBounded(pattern, MAX_PATH, g_pickerDir, ext)) {
        if (entries) LocalFree(entries);
        ShowPathTooLong();
        return;
    }

    hFind = FindFirstFileW(pattern, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                if (!EntryListAdd(&entries, &count, &capacity, fd.cFileName)) {
                    outOfMemory = 1;
                    break;
                }
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    SortAndAdd(entries, count, 0);

    if (entries) LocalFree(entries);

    if (outOfMemory) {
        MessageBoxW(g_hwndPicker,
            L"Not enough memory to list every file in this folder. "
            L"Close other programs, and then try again.",
            L"Palmweaver",
            MB_OK | MB_ICONEXCLAMATION);
    }

    SetWindowTextW(g_hwndPath, g_pickerDir);

    if (SendMessageW(g_hwndList, LB_GETCOUNT, 0, 0) > 0) {
        SendMessageW(g_hwndList, LB_SETCURSEL, 0, 0);
    }
}

/*============================================================================
** Navigate to selected item (folder) or select file
**============================================================================*/

static void GoUp(void)
{
    wchar_t *p;

    if (lstrcmpW(g_pickerDir, L"\\") == 0) return;
    p = g_pickerDir + lstrlenW(g_pickerDir) - 1;
    while (p > g_pickerDir && *p != L'\\') p--;
    if (p == g_pickerDir) {
        Pw_StrCopy(g_pickerDir, MAX_PATH, L"\\");
    } else {
        *p = 0;
    }
    PopulateFileList();
}

static void OnItemActivate(void)
{
    int sel, kind, n;
    wchar_t item[PICKER_ITEM_CHARS];
    wchar_t newPath[MAX_PATH];

    sel = (int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0);
    if (sel < 0) return;

    SendMessageW(g_hwndList, LB_GETTEXT, sel, (LPARAM)item);
    kind = ItemKind(sel);

    if (kind == PK_HERE) {
        OnOK();
        return;
    }
    if (kind == PK_UP) {
        GoUp();
        return;
    }
    if (kind == PK_FOLDER) {
        /* "[name]": drop the brackets */
        n = lstrlenW(item);
        if (n < 2) return;
        item[n - 1] = 0;
        if (!JoinPathBounded(newPath, MAX_PATH, g_pickerDir, item + 1)) {
            ShowPathTooLong();
            return;
        }
        GoTo(newPath);
        return;
    }

    /* File selected */
    SetWindowTextW(g_hwndFilename, item);

    if (!JoinPathBounded(g_pickerResult, MAX_PATH, g_pickerDir, item)) {
        ShowPathTooLong();
        return;
    }

    if (g_pickerSaveMode) {
        if (!ConfirmReplace(g_hwndPicker, g_pickerResult)) {
            FocusOn(g_hwndList);
            return;
        }
    }

    EndDialog(g_hwndPicker, 1);
}

/* OK, Enter in the name box or filter, or [.]. What the name box holds
 * decides:
 *  - nothing: open the selected folder or file, else stay;
 *  - "..", or a folder (relative, or a full path from "\\"): go there;
 *  - a file: with no extension the filter's (or the default) is added,
 *    except that Open takes an existing name as typed. Open needs the file
 *    to exist; Save As needs its folder to, and asks before replacing.
 * Nothing closes the picker unless a file was chosen. */
static void OnOK(void)
{
    wchar_t name[MAX_PATH], path[MAX_PATH], ext[32];
    wchar_t *p, *q;
    int n, sel, kind, hasExt;
    DWORD attr;

    GetWindowTextW(g_hwndFilename, name, MAX_PATH);
    /* trim spaces at both ends */
    p = name;
    while (*p == L' ') p++;
    n = lstrlenW(p);
    while (n > 0 && p[n - 1] == L' ') p[--n] = 0;

    /* "/" is no part of a CE name: take it as the "\\" that was meant
     * (owner: "test/test.md" tried to save a file of that name). */
    for (q = p; *q; q++) {
        if (*q == L'/') *q = L'\\';
    }
    /* Characters no file name may hold (WIG 95 wording, shortened) */
    for (q = p; *q; q++) {
        if (*q == L':' || *q == L'*' || *q == L'?' || *q == L'"' ||
                *q == L'<' || *q == L'>' || *q == L'|') {
            wchar_t title[64];

            if (!GetWindowTextW(g_hwndPicker, title, 64)) Pw_StrCopy(title, 64, L"Palmweaver");
            MessageBoxW(g_hwndPicker, L"A file name cannot contain any of these characters:\n"
                        L": * ? \" < > |", title, MB_OK | MB_ICONEXCLAMATION);
            FocusOn(g_hwndFilename);
            return;
        }
    }

    if (!*p) {
        sel = (int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0);
        kind = sel >= 0 ? ItemKind(sel) : PK_HERE;
        if (kind != PK_HERE) {
            OnItemActivate();
        } else {
            FocusOn(g_hwndFilename);
        }
        return;
    }
    if (lstrcmpW(p, L"..") == 0) {
        SetWindowTextW(g_hwndFilename, L"");
        GoUp();
        FocusOn(g_hwndFilename);   /* keep typing paths */
        return;
    }

    if (*p == L'\\') n = Pw_StrCopy(path, MAX_PATH, p);
    else n = JoinPathBounded(path, MAX_PATH, g_pickerDir, p);
    if (!n) {
        ShowPathTooLong();
        FocusOn(g_hwndFilename);
        return;
    }
    n = lstrlenW(path);
    while (n > 1 && path[n - 1] == L'\\') path[--n] = 0;

    if (IsFolder(path)) {   /* focus to the name box: keep typing paths (owner) */
        SetWindowTextW(g_hwndFilename, L"");
        GoTo(path);
        FocusOn(g_hwndFilename);
        return;
    }

    /* Add the extension if the name has none */
    attr = GetFileAttributesW(path);
    hasExt = 0;
    for (q = path + n; q > path && *q != L'\\'; q--) {
        if (*q == L'.') { hasExt = 1; break; }
    }
    if (!hasExt && !(!g_pickerSaveMode && attr != 0xFFFFFFFF)) {
        GetCurrentFilterExt(ext, 32);
        if (!ext[0] && g_pickerDefExt) Pw_StrCopy(ext, 32, g_pickerDefExt);
        if (!AppendExtBounded(path, MAX_PATH, ext)) {
            ShowPathTooLong();
            FocusOn(g_hwndFilename);
            return;
        }
        if (IsFolder(path)) {
            SetWindowTextW(g_hwndFilename, L"");
            GoTo(path);
            FocusOn(g_hwndFilename);
            return;
        }
        attr = GetFileAttributesW(path);
    }

    /* The file's folder: "\\x.txt" is in the root */
    q = path + lstrlenW(path);
    while (q > path && *q != L'\\') q--;

    if (!g_pickerSaveMode) {
        if (attr == 0xFFFFFFFF) {
            ShowNotFound(L"file", path);
            FocusOn(g_hwndFilename);
            return;
        }
    } else {
        if (q > path) {
            *q = 0;
            n = IsFolder(path);
            if (!n) ShowNotFound(L"folder", path);
            *q = L'\\';
            if (!n) {
                FocusOn(g_hwndFilename);
                return;
            }
        }
        if (attr != 0xFFFFFFFF && !ConfirmReplace(g_hwndPicker, path)) {
            FocusOn(g_hwndFilename);
            return;
        }
    }

    Pw_StrCopy(g_pickerResult, MAX_PATH, path);
    /* Remember the file's own folder (it may have been typed) */
    if (q == path) {
        Pw_StrCopy(g_pickerDir, MAX_PATH, L"\\");
    } else {
        *q = 0;
        Pw_StrCopy(g_pickerDir, MAX_PATH, path);
    }
    EndDialog(g_hwndPicker, 1);
}

/*============================================================================
** New Folder dialog
**============================================================================*/

static wchar_t g_newFolderName[MAX_PATH];
static WNDPROC g_pfnNfEditProc = NULL;

/* The name box takes Enter and Esc itself: with no buttons in the dialog,
 * CE's dialog manager sends no IDOK or IDCANCEL for them (owner, x86em,
 * 0.4.0.97). DLGC_WANTALLKEYS has the keys come here either way. */
static LRESULT CALLBACK NfEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_GETDLGCODE)
        return CallWindowProc(g_pfnNfEditProc, hwnd, msg, wParam, lParam) | DLGC_WANTALLKEYS;
    if (msg == WM_KEYDOWN && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
        PostMessageW(GetParent(hwnd), WM_COMMAND, wParam == VK_RETURN ? IDOK : IDCANCEL, 0);
        return 0;
    }
    if (msg == WM_CHAR && (wParam == L'\r' || wParam == 27 || wParam == L'\t'))
        return 0;   /* no beep, no tab character */
    return CallWindowProc(g_pfnNfEditProc, hwnd, msg, wParam, lParam);
}

/* OK (title bar or Enter) takes the name; the X or Esc cancels. */
static BOOL CALLBACK NewFolderProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg) {
    case WM_INITDIALOG:
        CentreOn(dlg, g_hwndPicker);
        SendDlgItemMessageW(dlg, IDC_NF_NAME, EM_LIMITTEXT, MAX_PATH - 1, 0);
        g_pfnNfEditProc = (WNDPROC)SetWindowLong(GetDlgItem(dlg, IDC_NF_NAME),
                                                 GWL_WNDPROC, (LONG)NfEditProc);
        return TRUE;   /* focus to the name box */
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            GetDlgItemTextW(dlg, IDC_NF_NAME, g_newFolderName, MAX_PATH);
            EndDialog(dlg, 1);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

static void OnNewFolder(void)
{
    wchar_t path[MAX_PATH], item[PICKER_ITEM_CHARS];
    int i, ok;

    g_newFolderName[0] = 0;
    ok = (int)DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_NEWFOLDER), g_hwndPicker,
                              (DLGPROC)NewFolderProc, 0);
    FocusOn(g_hwndList);

    if (ok != 1 || !g_newFolderName[0]) return;

    /* Build full path */
    if (!JoinPathBounded(path, MAX_PATH, g_pickerDir, g_newFolderName)) {
        ShowPathTooLong();
        return;
    }

    if (CreateDirectoryW(path, NULL)) {
        PopulateFileList();
        /* select it, so Enter goes in */
        item[0] = L'[';
        if (Pw_StrCopy(item + 1, PICKER_ITEM_CHARS - 1, g_newFolderName) &&
                Pw_StrAppend(item, PICKER_ITEM_CHARS, L"]")) {
            i = (int)SendMessageW(g_hwndList, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)item);
            if (i >= 0) SendMessageW(g_hwndList, LB_SETCURSEL, i, 0);
        }
    } else {
        MessageBoxW(g_hwndPicker, L"Could not create the folder. A file or folder "
                                  L"with that name may already exist, or the volume "
                                  L"may be full or write-protected.", L"New Folder",
                    MB_OK | MB_ICONERROR);
    }
}

/*============================================================================
** Type-ahead: jump to first file matching typed prefix
**============================================================================*/

/* item starts with prefix, ignoring case; a folder's "[" is skipped. */
static int MatchPrefix(const wchar_t *item, int folder, const wchar_t *prefix, int prefixLen)
{
    const wchar_t *p = item;
    int i;

    if (folder && *p == L'[') p++;

    for (i = 0; i < prefixLen && *p; i++, p++) {
        if (Pw_FoldCase(*p) != Pw_FoldCase(prefix[i])) return 0;
    }
    return (i == prefixLen);
}

/* Typing in the list jumps to the next entry starting with what was typed
 * in the last TYPEAHEAD_TIMEOUT ms. The same letter again moves on to the
 * next entry starting with it. */
static void OnTypeAhead(wchar_t ch)
{
    int count, i, sel, start, kind;
    wchar_t item[PICKER_ITEM_CHARS];

    sel = (int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0);
    if (g_typeAheadLen == 1 && Pw_FoldCase(g_typeAhead[0]) == Pw_FoldCase(ch)) {
        start = sel + 1;
    } else {
        if (g_typeAheadLen < TYPEAHEAD_MAX) {
            g_typeAhead[g_typeAheadLen++] = ch;
            g_typeAhead[g_typeAheadLen] = 0;
        }
        start = g_typeAheadLen == 1 ? sel + 1 : sel;
    }
    if (start < 0) start = 0;

    KillTimer(g_hwndPicker, TYPEAHEAD_TIMER_ID);
    SetTimer(g_hwndPicker, TYPEAHEAD_TIMER_ID, TYPEAHEAD_TIMEOUT, NULL);

    count = (int)SendMessageW(g_hwndList, LB_GETCOUNT, 0, 0);
    for (i = 0; i < count; i++) {
        int idx = (start + i) % count;
        kind = ItemKind(idx);
        if (kind == PK_UP || kind == PK_HERE) continue;
        SendMessageW(g_hwndList, LB_GETTEXT, idx, (LPARAM)item);
        if (MatchPrefix(item, kind == PK_FOLDER, g_typeAhead, g_typeAheadLen)) {
            SendMessageW(g_hwndList, LB_SETCURSEL, idx, 0);
            SyncName(idx);
            return;
        }
    }
}

/*============================================================================
** The list's own keys
**============================================================================*/

/* Typing goes to type-ahead and Backspace goes up a folder; the dialog
 * manager has Tab, Enter and Esc before they get here. */
static LRESULT CALLBACK PickerListProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_KEYDOWN && wParam == VK_BACK) {
        GoUp();
        return 0;
    }
    if (msg == WM_CHAR) {
        /* any printable character; a space only inside a search */
        if ((wParam > L' ' && wParam != 0x7F) ||
            (wParam == L' ' && g_typeAheadLen > 0)) {
            OnTypeAhead((wchar_t)wParam);
            return 0;
        }
        if (wParam == L'\r' || wParam == L'\b') return 0;
    }
    return CallWindowProc(g_pfnListProc, hwnd, msg, wParam, lParam);
}

/*============================================================================
** The dialog
**============================================================================*/

static BOOL CALLBACK PickerProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg) {
    case WM_INITDIALOG:
        g_hwndPicker = dlg;
        g_hwndList = GetDlgItem(dlg, IDC_PK_LIST);
        g_hwndPath = GetDlgItem(dlg, IDC_PK_PATH);
        g_hwndFilename = GetDlgItem(dlg, IDC_PK_NAME);
        g_hwndFilter = GetDlgItem(dlg, IDC_PK_TYPE);
        SetWindowTextW(dlg, g_pickerTitle ? g_pickerTitle : L"Select File");
        SetDlgItemTextW(dlg, IDOK, g_pickerSaveMode ? L"Save" : L"Open");
        if (!g_pickerSaveMode) {   /* Tab skips it too */
            ShowWindow(GetDlgItem(dlg, IDC_PK_NEWFOLDER), SW_HIDE);
            EnableWindow(GetDlgItem(dlg, IDC_PK_NEWFOLDER), FALSE);
        }
        SendMessageW(g_hwndFilename, EM_LIMITTEXT, MAX_PATH - 1, 0);
        SetWindowTextW(g_hwndFilename, g_pickerResult);
        PopulateFilterCombo(g_pickerFilter);
        g_pfnListProc = (WNDPROC)SetWindowLong(g_hwndList, GWL_WNDPROC, (LONG)PickerListProc);
        PopulateFileList();
        /* Centred, as the H/PC's own Open and Save As are */
        CentreOn(dlg, g_pickerOwner);
        SetForegroundWindow(dlg);   /* needed in full screen */
        SetFocus(g_hwndList);
        return FALSE;   /* focus set above */

    case WM_COMMAND: {
        WORD cmd = LOWORD(wParam);
        WORD notify = HIWORD(wParam);

        if (cmd == IDOK) {
            /* Enter in the list opens what it has selected; anywhere else
             * (and the button) the name box decides */
            if (GetFocus() == g_hwndList) OnItemActivate();
            else OnOK();
            return TRUE;
        }
        if (cmd == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        if (cmd == IDC_PK_LIST && notify == LBN_DBLCLK) {
            OnItemActivate();
            return TRUE;
        }
        if (cmd == IDC_PK_LIST && notify == LBN_SELCHANGE) {
            SyncName((int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0));
            return TRUE;
        }
        if (cmd == IDC_PK_TYPE && notify == CBN_SELCHANGE) {
            PopulateFileList();
            if (g_pickerSaveMode) ReSuffix();
            return TRUE;
        }
        if (cmd == IDC_PK_NEWFOLDER && notify == BN_CLICKED) {
            OnNewFolder();
            return TRUE;
        }
        break;
    }
    case WM_TIMER:
        if (wParam == TYPEAHEAD_TIMER_ID) {
            KillTimer(dlg, TYPEAHEAD_TIMER_ID);
            g_typeAheadLen = 0;
            g_typeAhead[0] = 0;
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    case WM_DESTROY:
        KillTimer(dlg, TYPEAHEAD_TIMER_ID);
        if (g_pfnListProc) {
            SetWindowLong(g_hwndList, GWL_WNDPROC, (LONG)g_pfnListProc);
            g_pfnListProc = NULL;
        }
        g_hwndPicker = NULL;
        return TRUE;
    }
    return FALSE;
}

/*============================================================================
** Public API
**============================================================================*/

int FilePicker(HWND hwndOwner, wchar_t *filePath, int maxPath,
               const wchar_t *title, const wchar_t *filter,
               const wchar_t *defExt, const wchar_t *initialDir,
               int saveMode)
{
    int r;

    /* Initialize state */
    g_pickerResult[0] = 0;
    g_pickerFilter = filter;
    g_pickerDefExt = defExt;
    g_pickerSaveMode = saveMode;
    g_pickerOwner = hwndOwner;
    g_pickerTitle = title;

    /* Start in the given file's folder (Save As), else the last folder
     * used, else initialDir, else \\My Documents, else the root. A last
     * folder that's gone is forgotten. */
    g_pickerDir[0] = 0;
    if (filePath && filePath[0]) {
        const wchar_t *fn = filePath, *p;
        for (p = filePath; *p; p++) {
            if (*p == L'\\') fn = p + 1;
        }
        if (fn > filePath && Pw_StrCopy(g_pickerDir, MAX_PATH, filePath)) {
            g_pickerDir[fn - filePath == 1 ? 1 : fn - filePath - 1] = 0;
            if (!IsFolder(g_pickerDir)) g_pickerDir[0] = 0;
        } else {
            g_pickerDir[0] = 0;
        }
    }
    if (!g_pickerDir[0] && g_lastDir[0]) {
        if (IsFolder(g_lastDir)) Pw_StrCopy(g_pickerDir, MAX_PATH, g_lastDir);
        else g_lastDir[0] = 0;
    }
    if (!g_pickerDir[0] && initialDir && initialDir[0] && IsFolder(initialDir)) {
        Pw_StrCopy(g_pickerDir, MAX_PATH, initialDir);
    }
    if (!g_pickerDir[0]) {
        Pw_StrCopy(g_pickerDir, MAX_PATH, IsFolder(g_defaultDir) ? g_defaultDir : L"\\");
    }

    /* Pre-fill filename if provided */
    if (filePath && filePath[0]) {
        const wchar_t *fn = filePath;
        const wchar_t *p = filePath;
        while (*p) {
            if (*p == L'\\') fn = p + 1;
            p++;
        }
        Pw_StrCopy(g_pickerResult, MAX_PATH, fn);
    }

    r = (int)DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_PICKER), hwndOwner,
                             (DLGPROC)PickerProc, 0);
    g_hwndPicker = NULL;

    if (r == 1 && g_pickerResult[0]) {
        if (!Pw_StrCopy(filePath, maxPath, g_pickerResult)) {
            ShowPathTooLong();
            return 0;
        }
        /* Remember directory for session */
        Pw_StrCopy(g_lastDir, MAX_PATH, g_pickerDir);
        return 1;
    }
    return 0;
}

/*============================================================================
** Last directory getter/setter for settings persistence
**============================================================================*/

void FilePickerGetLastDir(wchar_t *buf, int maxLen)
{
    if (g_lastDir[0] && maxLen > 0) {
        int i;
        for (i = 0; i < maxLen - 1 && g_lastDir[i]; i++)
            buf[i] = g_lastDir[i];
        buf[i] = 0;
    } else if (maxLen > 0) {
        buf[0] = 0;
    }
}

/* "" forgets the folder (Options > Reset All). */
void FilePickerSetLastDir(const wchar_t *dir)
{
    if (dir) {
        Pw_StrCopy(g_lastDir, MAX_PATH, dir);
    }
}
