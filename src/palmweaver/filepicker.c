/*
 * Palmweaver - Text Editor for Windows CE
 * filepicker.c - Keyboard-friendly file picker dialog
 *
 * Adapted from SQLite/CE Edit. Carried over from 0.3 (device-proven) with
 * one fix for 0.4: the modal loops re-post WM_QUIT instead of losing it.
 */

#include <windows.h>
#include "main.h"
#include "filepicker.h"

/* Default directory for file operations */
static const wchar_t *g_defaultDir = L"\\My Documents";

/*============================================================================
** File Picker State
**============================================================================*/

static HWND g_hwndPicker = NULL;
static HWND g_hwndList = NULL;
static HWND g_hwndPath = NULL;
static HWND g_hwndFilename = NULL;
static HWND g_hwndOK = NULL;
static HWND g_hwndCancel = NULL;
static HWND g_hwndNewFolder = NULL;
static HWND g_hwndFilter = NULL;
static wchar_t g_pickerDir[MAX_PATH];
static wchar_t g_pickerResult[MAX_PATH];
static const wchar_t *g_pickerFilter = NULL;
static const wchar_t *g_pickerDefExt = NULL;
static int g_pickerSaveMode = 0;
static int g_pickerOK = 0;
static int g_pickerDone = 0;
static WNDPROC g_pfnListProc = NULL;
static WNDPROC g_pfnEditProc = NULL;
static WNDPROC g_pfnComboProc = NULL;
static WNDPROC g_pfnBtnProc = NULL;

/* Type-ahead buffer */
#define TYPEAHEAD_TIMER_ID 1
#define TYPEAHEAD_TIMEOUT 800
#define TYPEAHEAD_MAX 16
#define PICKER_ITEM_CHARS (MAX_PATH + 2)
static wchar_t g_typeAhead[TYPEAHEAD_MAX + 1];
static int g_typeAheadLen = 0;

/* Session memory for last directory */
static wchar_t g_lastDir[MAX_PATH] = L"";

/* Forward declarations */
static void PopulateFilterCombo(const wchar_t *filter);
static void PopulateFileList(void);
static void OnItemActivate(void);
static void OnNewFolder(void);
static void TabNext(HWND from);
static void TabPrev(HWND from);

#define IDC_NEWFOLDER 104

/*============================================================================
** Modal loop helper
**============================================================================*/

/* One message for a nested modal loop. Returns 0 when the loop must stop:
 * WM_QUIT arrived (it is posted again so the main loop sees it too) or
 * GetMessage failed. */
static int PumpOne(MSG *msg)
{
    BOOL got = GetMessageW(msg, NULL, 0, 0);
    if (got == 0) {
        PostQuitMessage((int)msg->wParam);
        return 0;
    }
    if (got < 0) return 0;
    TranslateMessage(msg);
    DispatchMessageW(msg);
    return 1;
}

/*============================================================================
** Bounded string/path helpers
**============================================================================*/

static int CopyStringBounded(wchar_t *dst, int dstChars, const wchar_t *src)
{
    int i;

    if (!dst || dstChars <= 0) return 0;
    if (!src) {
        dst[0] = 0;
        return 1;
    }

    for (i = 0; i < dstChars - 1 && src[i]; i++) {
        dst[i] = src[i];
    }
    dst[i] = 0;
    return src[i] == 0;
}

static int AppendStringBounded(wchar_t *dst, int dstChars, const wchar_t *src)
{
    int pos;
    int i;

    if (!dst || dstChars <= 0) return 0;
    pos = 0;
    while (pos < dstChars && dst[pos]) pos++;
    if (pos >= dstChars) {
        dst[dstChars - 1] = 0;
        return 0;
    }
    if (!src) return 1;

    for (i = 0; pos < dstChars - 1 && src[i]; i++) {
        dst[pos++] = src[i];
    }
    dst[pos] = 0;
    return src[i] == 0;
}

static int JoinPathBounded(wchar_t *dst, int dstChars, const wchar_t *dir, const wchar_t *name)
{
    if (!dst || dstChars <= 0) return 0;
    dst[0] = 0;

    if (!dir || !dir[0] || lstrcmpW(dir, L"\\") == 0) {
        if (!CopyStringBounded(dst, dstChars, L"\\")) return 0;
        return AppendStringBounded(dst, dstChars, name);
    }

    if (!CopyStringBounded(dst, dstChars, dir)) return 0;
    if (!AppendStringBounded(dst, dstChars, L"\\")) return 0;
    return AppendStringBounded(dst, dstChars, name);
}

static int BuildFindPatternBounded(wchar_t *dst, int dstChars, const wchar_t *dir, const wchar_t *ext)
{
    wchar_t wildcard[40];

    if (ext && ext[0]) {
        if (!CopyStringBounded(wildcard, 40, L"*.")) return 0;
        if (!AppendStringBounded(wildcard, 40, ext)) return 0;
    } else {
        if (!CopyStringBounded(wildcard, 40, L"*.*")) return 0;
    }

    return JoinPathBounded(dst, dstChars, dir, wildcard);
}

static int AppendExtBounded(wchar_t *path, int pathChars, const wchar_t *ext)
{
    if (!ext || !ext[0]) return 1;
    if (!AppendStringBounded(path, pathChars, L".")) return 0;
    return AppendStringBounded(path, pathChars, ext);
}

static void ShowPathTooLong(void)
{
    MessageBoxW(g_hwndPicker,
        L"Path is too long.",
        L"Palmweaver",
        MB_OK | MB_ICONEXCLAMATION);
}

/*============================================================================
** Helper: Get extension from current filter selection
**============================================================================*/

static void GetCurrentFilterExt(wchar_t *ext, int maxLen)
{
    wchar_t item[64];
    const wchar_t *p;
    int i;

    ext[0] = 0;
    if (!g_hwndFilter) return;

    GetWindowTextW(g_hwndFilter, item, 64);
    /* Item is like "*.txt" or "*.*" */
    if (item[0] == L'*' && item[1] == L'.') {
        i = 0;
        p = item + 2;
        while (*p && i < maxLen - 1) {
            if (*p == L'*') { ext[0] = 0; return; }
            ext[i++] = *p++;
        }
        ext[i] = 0;
    }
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

    /* Filter format: "Desc\0*.ext\0Desc2\0*.ext2\0\0" */
    while (*p) {
        while (*p) p++;  /* Skip description */
        p++;
        if (!*p) break;
        SendMessageW(g_hwndFilter, CB_ADDSTRING, 0, (LPARAM)p);
        if (p[0] == '*' && p[1] == '.' && p[2] == '*' && p[3] == 0)
            hasAllFiles = 1;
        while (*p) p++;
        p++;
    }

    if (!hasAllFiles)
        SendMessageW(g_hwndFilter, CB_ADDSTRING, 0, (LPARAM)L"*.*");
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
            if (!CopyStringBounded(item + 1, PICKER_ITEM_CHARS - 1, cur) ||
                    !AppendStringBounded(item, PICKER_ITEM_CHARS, L"]")) {
                continue;
            }
            SendMessageW(g_hwndList, LB_ADDSTRING, 0, (LPARAM)item);
        } else {
            SendMessageW(g_hwndList, LB_ADDSTRING, 0, (LPARAM)cur);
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

    if (g_pickerSaveMode) {
        SendMessageW(g_hwndList, LB_ADDSTRING, 0, (LPARAM)L"[.]");
    }

    if (!atRoot) {
        SendMessageW(g_hwndList, LB_ADDSTRING, 0, (LPARAM)L"[..]");
    }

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
                fd.cFileName[0] != L'.') {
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
            L"Directory listing truncated due to low memory.",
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

static void OnItemActivate(void)
{
    int sel;
    wchar_t item[PICKER_ITEM_CHARS];
    wchar_t newPath[MAX_PATH];
    wchar_t *p;

    sel = (int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0);
    if (sel < 0) return;

    SendMessageW(g_hwndList, LB_GETTEXT, sel, (LPARAM)item);

    if (item[0] == L'[') {
        if (lstrcmpW(item, L"[.]") == 0) {
            SendMessageW(g_hwndPicker, WM_COMMAND, IDOK, 0);
            return;
        }
        if (lstrcmpW(item, L"[..]") == 0) {
            p = g_pickerDir + lstrlenW(g_pickerDir) - 1;
            while (p > g_pickerDir && *p != L'\\') p--;
            if (p == g_pickerDir) {
                CopyStringBounded(g_pickerDir, MAX_PATH, L"\\");
            } else {
                *p = 0;
            }
        } else {
            /* Enter subdirectory - strip brackets */
            wchar_t dirName[MAX_PATH];
            int i = 0;
            const wchar_t *q = item + 1;
            while (*q && *q != L']' && i < MAX_PATH - 1) dirName[i++] = *q++;
            dirName[i] = 0;
            if (*q != L']') {
                ShowPathTooLong();
                return;
            }

            if (!JoinPathBounded(newPath, MAX_PATH, g_pickerDir, dirName)) {
                ShowPathTooLong();
                return;
            }
            CopyStringBounded(g_pickerDir, MAX_PATH, newPath);
        }
        PopulateFileList();
    } else {
        /* File selected */
        SetWindowTextW(g_hwndFilename, item);

        if (!JoinPathBounded(g_pickerResult, MAX_PATH, g_pickerDir, item)) {
            ShowPathTooLong();
            return;
        }

        if (g_pickerSaveMode) {
            if (MessageBoxW(g_hwndPicker, L"File exists. Overwrite?",
                    L"Confirm", MB_YESNO | MB_ICONQUESTION) != IDYES) {
                SetFocus(g_hwndList);
                return;
            }
        }

        g_pickerOK = 1;
        PostMessage(g_hwndPicker, WM_CLOSE, 0, 0);
    }
}

/*============================================================================
** New Folder dialog
**============================================================================*/

static wchar_t g_newFolderName[MAX_PATH];
static HWND g_hwndNewFolderDlg = NULL;
static HWND g_hwndNewFolderEdit = NULL;
static int g_newFolderOK = 0;

static LRESULT CALLBACK NewFolderDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            GetWindowTextW(g_hwndNewFolderEdit, g_newFolderName, MAX_PATH);
            g_newFolderOK = 1;
            DestroyWindow(hwnd);
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            g_newFolderOK = 0;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        g_newFolderOK = 0;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_hwndNewFolderDlg = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void OnNewFolder(void)
{
    static int classRegistered = 0;
    WNDCLASSW wc;
    RECT rc;
    MSG msg;
    wchar_t path[MAX_PATH];

    if (!classRegistered) {
        wc.style = 0;
        wc.lpfnWndProc = NewFolderDlgProc;
        wc.cbClsExtra = 0;
        wc.cbWndExtra = 0;
        wc.hInstance = g_hInst;
        wc.hIcon = NULL;
        wc.hCursor = NULL;
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszMenuName = NULL;
        wc.lpszClassName = L"PalmweaverNewFolder";
        RegisterClassW(&wc);
        classRegistered = 1;
    }

    g_newFolderName[0] = 0;
    g_newFolderOK = 0;

    GetWindowRect(g_hwndPicker, &rc);
    g_hwndNewFolderDlg = CreateWindowExW(0, L"PalmweaverNewFolder", L"New Folder",
        WS_POPUP | WS_VISIBLE | WS_CAPTION | WS_SYSMENU,
        rc.left + 30, rc.top + 40, 200, 95,
        g_hwndPicker, NULL, g_hInst, NULL);

    CreateWindowW(L"STATIC", L"Name:",
        WS_CHILD | WS_VISIBLE,
        10, 10, 40, 18, g_hwndNewFolderDlg, NULL, g_hInst, NULL);

    g_hwndNewFolderEdit = CreateWindowW(L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
        50, 8, 135, 20, g_hwndNewFolderDlg, NULL, g_hInst, NULL);

    CreateWindowW(L"BUTTON", L"OK",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        40, 35, 55, 22, g_hwndNewFolderDlg, (HMENU)IDOK, g_hInst, NULL);

    CreateWindowW(L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE,
        105, 35, 55, 22, g_hwndNewFolderDlg, (HMENU)IDCANCEL, g_hInst, NULL);

    SetFocus(g_hwndNewFolderEdit);

    /* Modal loop - don't disable picker, just process messages */
    while (g_hwndNewFolderDlg) {
        if (!PumpOne(&msg)) break;
    }
    SetForegroundWindow(g_hwndPicker);

    if (!g_newFolderOK || !g_newFolderName[0]) return;

    /* Build full path */
    if (!JoinPathBounded(path, MAX_PATH, g_pickerDir, g_newFolderName)) {
        ShowPathTooLong();
        return;
    }

    if (CreateDirectoryW(path, NULL)) {
        PopulateFileList();
    } else {
        MessageBoxW(g_hwndPicker, L"Could not create folder.", L"Error", MB_OK | MB_ICONERROR);
    }
}

/*============================================================================
** Type-ahead: jump to first file matching typed prefix
**============================================================================*/

static int MatchPrefix(const wchar_t *item, const wchar_t *prefix, int prefixLen)
{
    const wchar_t *p = item;
    int i;
    wchar_t ic, pc;

    if (*p == L'[') p++;

    for (i = 0; i < prefixLen && *p; i++, p++) {
        ic = *p; pc = prefix[i];
        if (ic >= L'a' && ic <= L'z') ic -= 32;
        if (pc >= L'a' && pc <= L'z') pc -= 32;
        if (ic != pc) return 0;
    }
    return (i == prefixLen);
}

static void OnTypeAhead(wchar_t ch)
{
    int count, i, start;
    wchar_t item[MAX_PATH];

    if (g_typeAheadLen < TYPEAHEAD_MAX) {
        g_typeAhead[g_typeAheadLen++] = ch;
        g_typeAhead[g_typeAheadLen] = 0;
    }

    KillTimer(g_hwndPicker, TYPEAHEAD_TIMER_ID);
    SetTimer(g_hwndPicker, TYPEAHEAD_TIMER_ID, TYPEAHEAD_TIMEOUT, NULL);

    count = (int)SendMessageW(g_hwndList, LB_GETCOUNT, 0, 0);
    start = (int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0);
    if (start < 0) start = 0;

    for (i = 0; i < count; i++) {
        int idx = (start + i) % count;
        SendMessageW(g_hwndList, LB_GETTEXT, idx, (LPARAM)item);
        if (MatchPrefix(item, g_typeAhead, g_typeAheadLen)) {
            SendMessageW(g_hwndList, LB_SETCURSEL, idx, 0);
            return;
        }
    }
}

/*============================================================================
** Tab navigation
**============================================================================*/

static void TabNext(HWND from)
{
    if (from == g_hwndList) SetFocus(g_hwndFilename);
    else if (from == g_hwndFilename) SetFocus(g_hwndFilter);
    else if (from == g_hwndFilter) SetFocus(g_hwndOK);
    else if (from == g_hwndOK) SetFocus(g_hwndCancel);
    else SetFocus(g_hwndList);
}

static void TabPrev(HWND from)
{
    if (from == g_hwndList) SetFocus(g_hwndCancel);
    else if (from == g_hwndFilename) SetFocus(g_hwndList);
    else if (from == g_hwndFilter) SetFocus(g_hwndFilename);
    else if (from == g_hwndOK) SetFocus(g_hwndFilter);
    else SetFocus(g_hwndOK);
}

/*============================================================================
** Subclass procedures
**============================================================================*/

static LRESULT CALLBACK PickerComboProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_TAB) {
            if (GetKeyState(VK_SHIFT) & 0x8000) TabPrev(hwnd);
            else TabNext(hwnd);
            return 0;
        }
        if (wParam == VK_RETURN) {
            SendMessageW(g_hwndPicker, WM_COMMAND, IDOK, 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            g_pickerOK = 0;
            PostMessage(g_hwndPicker, WM_CLOSE, 0, 0);
            return 0;
        }
    }
    if (msg == WM_CHAR && (wParam == L'\t' || wParam == L'\r'))
        return 0;
    return CallWindowProc(g_pfnComboProc, hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK PickerEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_TAB) {
            if (GetKeyState(VK_SHIFT) & 0x8000) TabPrev(hwnd);
            else TabNext(hwnd);
            return 0;
        }
        if (wParam == VK_RETURN) {
            SendMessageW(g_hwndPicker, WM_COMMAND, IDOK, 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            g_pickerOK = 0;
            PostMessage(g_hwndPicker, WM_CLOSE, 0, 0);
            return 0;
        }
    }
    if (msg == WM_CHAR && (wParam == L'\t' || wParam == L'\r'))
        return 0;
    return CallWindowProc(g_pfnEditProc, hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK PickerBtnProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_TAB) {
            if (GetKeyState(VK_SHIFT) & 0x8000) TabPrev(hwnd);
            else TabNext(hwnd);
            return 0;
        }
        if (wParam == VK_RETURN) {
            SendMessageW(g_hwndPicker, WM_COMMAND, GetDlgCtrlID(hwnd), 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            g_pickerOK = 0;
            PostMessage(g_hwndPicker, WM_CLOSE, 0, 0);
            return 0;
        }
    }
    if (msg == WM_CHAR && wParam == L'\r')
        return 0;
    return CallWindowProc(g_pfnBtnProc, hwnd, msg, wParam, lParam);
}

static LRESULT CALLBACK PickerListProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_TAB) {
            if (GetKeyState(VK_SHIFT) & 0x8000) TabPrev(hwnd);
            else TabNext(hwnd);
            return 0;
        }
        if (wParam == VK_RETURN) {
            OnItemActivate();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            g_pickerOK = 0;
            PostMessage(g_hwndPicker, WM_CLOSE, 0, 0);
            return 0;
        }
        if (wParam == VK_BACK) {
            if (lstrcmpW(g_pickerDir, L"\\") != 0) {
                wchar_t *p = g_pickerDir + lstrlenW(g_pickerDir) - 1;
                while (p > g_pickerDir && *p != L'\\') p--;
                if (p == g_pickerDir) {
                    CopyStringBounded(g_pickerDir, MAX_PATH, L"\\");
                } else {
                    *p = 0;
                }
                PopulateFileList();
            }
            return 0;
        }
    }
    if (msg == WM_CHAR) {
        if ((wParam >= L'A' && wParam <= L'Z') ||
            (wParam >= L'a' && wParam <= L'z') ||
            (wParam >= L'0' && wParam <= L'9')) {
            OnTypeAhead((wchar_t)wParam);
            return 0;
        }
        if (wParam == L'\r') return 0;
    }
    return CallWindowProc(g_pfnListProc, hwnd, msg, wParam, lParam);
}

/*============================================================================
** Dialog window procedure
**============================================================================*/

static LRESULT CALLBACK PickerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_COMMAND: {
        WORD cmd = LOWORD(wParam);
        WORD notify = HIWORD(wParam);

        if (cmd == IDOK) {
            wchar_t filename[MAX_PATH];
            GetWindowTextW(g_hwndFilename, filename, MAX_PATH);

            if (filename[0]) {
                wchar_t *p;
                wchar_t ext[32];
                int hasExt = 0;

                if (!JoinPathBounded(g_pickerResult, MAX_PATH, g_pickerDir, filename)) {
                    ShowPathTooLong();
                    SetFocus(g_hwndFilename);
                    return 0;
                }

                /* Add extension if missing */
                p = g_pickerResult + lstrlenW(g_pickerResult);
                while (p > g_pickerResult && *p != L'\\') {
                    if (*p == L'.') { hasExt = 1; break; }
                    p--;
                }
                if (!hasExt) {
                    GetCurrentFilterExt(ext, 32);
                    if (ext[0]) {
                        if (!AppendExtBounded(g_pickerResult, MAX_PATH, ext)) {
                            ShowPathTooLong();
                            SetFocus(g_hwndFilename);
                            return 0;
                        }
                    } else if (g_pickerDefExt && g_pickerDefExt[0]) {
                        if (!AppendExtBounded(g_pickerResult, MAX_PATH, g_pickerDefExt)) {
                            ShowPathTooLong();
                            SetFocus(g_hwndFilename);
                            return 0;
                        }
                    }
                }

                /* Confirm overwrite in save mode */
                if (g_pickerSaveMode) {
                    HANDLE hTest = CreateFileW(g_pickerResult, 0, 0, NULL,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (hTest != INVALID_HANDLE_VALUE) {
                        CloseHandle(hTest);
                        if (MessageBoxW(hwnd, L"File exists. Overwrite?",
                                L"Confirm", MB_YESNO | MB_ICONQUESTION) != IDYES) {
                            SetFocus(g_hwndFilename);
                            return 0;
                        }
                    }
                }

                g_pickerOK = 1;
            }
            PostMessage(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        if (cmd == IDCANCEL) {
            g_pickerOK = 0;
            PostMessage(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        if (cmd == 101 && notify == LBN_DBLCLK) {
            OnItemActivate();
            return 0;
        }
        if (cmd == 101 && notify == LBN_SELCHANGE) {
            int sel = (int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                wchar_t item[PICKER_ITEM_CHARS];
                SendMessageW(g_hwndList, LB_GETTEXT, sel, (LPARAM)item);
                if (item[0] != L'[') {
                    SetWindowTextW(g_hwndFilename, item);
                }
            }
            return 0;
        }
        if (cmd == 103 && notify == CBN_SELCHANGE) {
            PopulateFileList();
            return 0;
        }
        if (cmd == IDC_NEWFOLDER) {
            OnNewFolder();
            return 0;
        }
        break;
    }
    case WM_TIMER:
        if (wParam == TYPEAHEAD_TIMER_ID) {
            KillTimer(hwnd, TYPEAHEAD_TIMER_ID);
            g_typeAheadLen = 0;
            g_typeAhead[0] = 0;
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_hwndPicker = NULL;
        g_pickerDone = 1;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/*============================================================================
** Public API
**============================================================================*/

int FilePicker(HWND hwndOwner, wchar_t *filePath, int maxPath,
               const wchar_t *title, const wchar_t *filter,
               const wchar_t *defExt, const wchar_t *initialDir,
               int saveMode)
{
    static int classRegistered = 0;
    WNDCLASSW wc;
    MSG msg;
    RECT rc;
    int dlgW = 360, dlgH = 195;
    int filterW = 70;

    /* Initialize state */
    g_pickerResult[0] = 0;
    g_pickerFilter = filter;
    g_pickerDefExt = defExt;
    g_pickerSaveMode = saveMode;
    g_pickerOK = 0;
    g_pickerDone = 0;

    /* Use last directory if available, otherwise default directory, otherwise root */
    if (g_lastDir[0]) {
        CopyStringBounded(g_pickerDir, MAX_PATH, g_lastDir);
    } else if (initialDir && initialDir[0]) {
        if (!CopyStringBounded(g_pickerDir, MAX_PATH, initialDir)) {
            CopyStringBounded(g_pickerDir, MAX_PATH, L"\\");
        }
    } else {
        DWORD attr = GetFileAttributesW(g_defaultDir);
        if (attr != 0xFFFFFFFF && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            CopyStringBounded(g_pickerDir, MAX_PATH, g_defaultDir);
        } else {
            CopyStringBounded(g_pickerDir, MAX_PATH, L"\\");
        }
    }

    /* Verify directory exists, fall back to default then root */
    if (lstrcmpW(g_pickerDir, L"\\") != 0 && lstrcmpW(g_pickerDir, g_defaultDir) != 0) {
        DWORD attr = GetFileAttributesW(g_pickerDir);
        if (attr == 0xFFFFFFFF || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            g_lastDir[0] = 0;  /* Clear invalid saved directory */
            /* Try default directory */
            attr = GetFileAttributesW(g_defaultDir);
            if (attr != 0xFFFFFFFF && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
                CopyStringBounded(g_pickerDir, MAX_PATH, g_defaultDir);
            } else {
                CopyStringBounded(g_pickerDir, MAX_PATH, L"\\");
            }
        }
    }

    /* Pre-fill filename if provided */
    if (filePath && filePath[0]) {
        const wchar_t *fn = filePath;
        const wchar_t *p = filePath;
        while (*p) {
            if (*p == L'\\') fn = p + 1;
            p++;
        }
        CopyStringBounded(g_pickerResult, MAX_PATH, fn);
    }

    /* Register window class once */
    if (!classRegistered) {
        wc.style = 0;
        wc.lpfnWndProc = PickerWndProc;
        wc.cbClsExtra = 0;
        wc.cbWndExtra = 0;
        wc.hInstance = g_hInst;
        wc.hIcon = NULL;
        wc.hCursor = NULL;
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszMenuName = NULL;
        wc.lpszClassName = L"PalmweaverFilePicker";
        RegisterClassW(&wc);
        classRegistered = 1;
    }

    GetWindowRect(hwndOwner, &rc);
    g_hwndPicker = CreateWindowExW(0,
        L"PalmweaverFilePicker", title ? title : L"Select File",
        WS_POPUP | WS_VISIBLE | WS_CAPTION | WS_SYSMENU,
        rc.left + 20, rc.top + 10, dlgW, dlgH,
        hwndOwner, NULL, g_hInst, NULL);

    /* Path display */
    g_hwndPath = CreateWindowW(L"EDIT", g_pickerDir,
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_READONLY | ES_AUTOHSCROLL,
        10, 10, dlgW - 20, 22, g_hwndPicker, NULL, g_hInst, NULL);

    /* File listbox */
    g_hwndList = CreateWindowW(L"LISTBOX", NULL,
        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
        10, 34, dlgW - 20, 80, g_hwndPicker, (HMENU)101, g_hInst, NULL);
    g_pfnListProc = (WNDPROC)SetWindowLong(g_hwndList, GWL_WNDPROC, (LONG)PickerListProc);

    /* Filename edit */
    g_hwndFilename = CreateWindowW(L"EDIT", g_pickerResult,
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
        10, 116, dlgW - filterW - 25, 22, g_hwndPicker, (HMENU)102, g_hInst, NULL);
    g_pfnEditProc = (WNDPROC)SetWindowLong(g_hwndFilename, GWL_WNDPROC, (LONG)PickerEditProc);

    /* Filter combobox */
    g_hwndFilter = CreateWindowW(L"COMBOBOX", NULL,
        WS_CHILD | WS_VISIBLE | WS_BORDER | CBS_DROPDOWNLIST,
        dlgW - filterW - 10, 116, filterW, 100, g_hwndPicker, (HMENU)103, g_hInst, NULL);
    PopulateFilterCombo(filter);
    g_pfnComboProc = (WNDPROC)SetWindowLong(g_hwndFilter, GWL_WNDPROC, (LONG)PickerComboProc);

    /* Buttons */
    g_hwndNewFolder = CreateWindowW(L"BUTTON", L"New folder",
        WS_CHILD | (saveMode ? WS_VISIBLE : 0),
        10, 140, 75, 22, g_hwndPicker, (HMENU)IDC_NEWFOLDER, g_hInst, NULL);
    g_hwndOK = CreateWindowW(L"BUTTON", saveMode ? L"Save" : L"Open",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        dlgW - 160, 140, 70, 22, g_hwndPicker, (HMENU)IDOK, g_hInst, NULL);
    g_hwndCancel = CreateWindowW(L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE,
        dlgW - 80, 140, 70, 22, g_hwndPicker, (HMENU)IDCANCEL, g_hInst, NULL);
    g_pfnBtnProc = (WNDPROC)SetWindowLong(g_hwndOK, GWL_WNDPROC, (LONG)PickerBtnProc);
    SetWindowLong(g_hwndCancel, GWL_WNDPROC, (LONG)PickerBtnProc);
    SetWindowLong(g_hwndNewFolder, GWL_WNDPROC, (LONG)PickerBtnProc);

    PopulateFileList();

    /* Bring to front (needed for full-screen mode) */
    SetForegroundWindow(g_hwndPicker);

    SetFocus(g_hwndList);

    /* Modal loop */
    EnableWindow(hwndOwner, FALSE);

    while (!g_pickerDone) {
        if (!PumpOne(&msg)) break;
    }

    EnableWindow(hwndOwner, TRUE);
    SetForegroundWindow(hwndOwner);

    if (g_pickerOK && g_pickerResult[0]) {
        if (!CopyStringBounded(filePath, maxPath, g_pickerResult)) {
            ShowPathTooLong();
            return 0;
        }
        /* Remember directory for session */
        CopyStringBounded(g_lastDir, MAX_PATH, g_pickerDir);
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

void FilePickerSetLastDir(const wchar_t *dir)
{
    if (dir && dir[0]) {
        CopyStringBounded(g_lastDir, MAX_PATH, dir);
    }
}
