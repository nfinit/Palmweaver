/*
 * Palmweaver - Text Editor for Windows CE
 * filepicker.c - Keyboard-friendly file picker dialog
 *
 * Adapted from SQLite/CE Edit. Carried over from 0.3 (device-proven); 0.4
 * re-posts WM_QUIT from the modal loops, and 0.4.0.84 makes New Folder work
 * from the keyboard, takes folders and full paths typed in the name box,
 * keeps the picker open for a missing file or folder, starts Save As in the
 * document's folder, and tells entries apart by item data, not brackets.
 * 0.4.0.94 matches the .rc dialogs: Tahoma at PW_DLG_FONT, labels for the
 * name and type, the type list in words ("Text Documents (*.txt)"), no
 * Cancel button (Esc and the X cancel), the default outline on the button
 * that has focus, and New Folder's OK in its title bar. Still a hand-made
 * window (no dialog manager), so the labels have no access keys.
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

static HWND g_hwndPicker = NULL;
static HWND g_hwndList = NULL;
static HWND g_hwndPath = NULL;
static HWND g_hwndFilename = NULL;
static HWND g_hwndOK = NULL;
static HFONT g_pickerFont = NULL;   /* Tahoma, PW_DLG_FONT points; NULL: system */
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

/* x, y to centre a w x h window on owner, top-left kept on screen. */
static void CentreOn(HWND owner, int w, int h, int *x, int *y)
{
    RECT rc;

    GetWindowRect(owner, &rc);
    *x = rc.left + (rc.right - rc.left - w) / 2;
    *y = rc.top + (rc.bottom - rc.top - h) / 2;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
}

/* The .rc dialogs' font (Tahoma, PW_DLG_FONT points) for the picker's
 * controls, made once per picker; NULL leaves the system font. */
static HFONT MakePickerFont(void)
{
    static const LOGFONTW zero;   /* no ZeroMemory on CE */
    LOGFONTW lf;
    HDC dc = GetDC(NULL);

    lf = zero;
    lf.lfHeight = dc ? -(PW_DLG_FONT * GetDeviceCaps(dc, LOGPIXELSY) / 72) : -12;
    if (dc) ReleaseDC(NULL, dc);
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    Pw_StrCopy(lf.lfFaceName, LF_FACESIZE, L"Tahoma");
    return CreateFontIndirectW(&lf);
}

static void SetFont(HWND hwnd)
{
    if (hwnd && g_pickerFont) SendMessageW(hwnd, WM_SETFONT, (WPARAM)g_pickerFont, FALSE);
}

/* Height in pixels of a line of the picker's text (its rows are sized by it). */
static int FontHeight(void)
{
    TEXTMETRICW tm;
    HDC dc = GetDC(NULL);
    HFONT old = NULL;
    int h = 15;

    if (!dc) return h;
    if (g_pickerFont) old = (HFONT)SelectObject(dc, g_pickerFont);
    if (GetTextMetricsW(dc, &tm)) h = tm.tmHeight;
    if (old) SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    return h < 8 ? 8 : h;
}

/* Width in pixels of text in the picker's font. */
static int TextWidth(const wchar_t *text)
{
    SIZE sz;
    HDC dc = GetDC(NULL);
    HFONT old = NULL;
    int w = 8 * lstrlenW(text);

    if (!dc) return w;
    if (g_pickerFont) old = (HFONT)SelectObject(dc, g_pickerFont);
    if (GetTextExtentPoint32W(dc, text, lstrlenW(text), &sz)) w = sz.cx;
    if (old) SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    return w;
}

static void ShowPathTooLong(void)
{
    MessageBoxW(g_hwndPicker,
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
            SetFocus(g_hwndList);
            return;
        }
    }

    g_pickerOK = 1;
    PostMessage(g_hwndPicker, WM_CLOSE, 0, 0);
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
            SetFocus(g_hwndFilename);
            return;
        }
    }

    if (!*p) {
        sel = (int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0);
        kind = sel >= 0 ? ItemKind(sel) : PK_HERE;
        if (kind != PK_HERE) {
            OnItemActivate();
        } else {
            SetFocus(g_hwndFilename);
        }
        return;
    }
    if (lstrcmpW(p, L"..") == 0) {
        SetWindowTextW(g_hwndFilename, L"");
        GoUp();
        SetFocus(g_hwndFilename);   /* keep typing paths */
        return;
    }

    if (*p == L'\\') n = Pw_StrCopy(path, MAX_PATH, p);
    else n = JoinPathBounded(path, MAX_PATH, g_pickerDir, p);
    if (!n) {
        ShowPathTooLong();
        SetFocus(g_hwndFilename);
        return;
    }
    n = lstrlenW(path);
    while (n > 1 && path[n - 1] == L'\\') path[--n] = 0;

    if (IsFolder(path)) {   /* focus to the name box: keep typing paths (owner) */
        SetWindowTextW(g_hwndFilename, L"");
        GoTo(path);
        SetFocus(g_hwndFilename);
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
            SetFocus(g_hwndFilename);
            return;
        }
        if (IsFolder(path)) {
            SetWindowTextW(g_hwndFilename, L"");
            GoTo(path);
            SetFocus(g_hwndFilename);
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
            SetFocus(g_hwndFilename);
            return;
        }
    } else {
        if (q > path) {
            *q = 0;
            n = IsFolder(path);
            if (!n) ShowNotFound(L"folder", path);
            *q = L'\\';
            if (!n) {
                SetFocus(g_hwndFilename);
                return;
            }
        }
        if (attr != 0xFFFFFFFF && !ConfirmReplace(g_hwndPicker, path)) {
            SetFocus(g_hwndFilename);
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
    g_pickerOK = 1;
    PostMessage(g_hwndPicker, WM_CLOSE, 0, 0);
}

/*============================================================================
** New Folder dialog
**============================================================================*/

static wchar_t g_newFolderName[MAX_PATH];
static HWND g_hwndNewFolderDlg = NULL;
static HWND g_hwndNewFolderEdit = NULL;
static int g_newFolderOK = 0;
static WNDPROC g_pfnNewFolderEditProc = NULL;

/* No dialog manager here, so the name box does Enter and Esc itself. */
static LRESULT CALLBACK NewFolderEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_KEYDOWN && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
        SendMessageW(g_hwndNewFolderDlg, WM_COMMAND,
                     wParam == VK_RETURN ? IDOK : IDCANCEL, 0);
        return 0;
    }
    if (msg == WM_CHAR && (wParam == L'\r' || wParam == 27 || wParam == L'\t'))
        return 0;
    return CallWindowProc(g_pfnNewFolderEditProc, hwnd, msg, wParam, lParam);
}

/* The picker is enabled again before the box goes, so activation returns
 * to it rather than to another program. */
static void CloseNewFolder(HWND hwnd, int ok)
{
    if (ok) GetWindowTextW(g_hwndNewFolderEdit, g_newFolderName, MAX_PATH);
    g_newFolderOK = ok;
    EnableWindow(g_hwndPicker, TRUE);
    DestroyWindow(hwnd);
}

static LRESULT CALLBACK NewFolderDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    (void)lParam;
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
            CloseNewFolder(hwnd, LOWORD(wParam) == IDOK);
            return 0;
        }
        break;
    case WM_CLOSE:
        CloseNewFolder(hwnd, 0);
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
    MSG msg;
    wchar_t path[MAX_PATH], item[PICKER_ITEM_CHARS];
    int i, x, y;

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

    /* OK in the title bar beside the X (which cancels), as About and
     * Options; Enter and Esc in the name box do the same. */
    {
        RECT r;
        int fh = FontHeight(), rh = fh + 6, labW = TextWidth(L"Name:") + 2, editW = 10 * fh;
        r.left = 0; r.top = 0;
        r.right = 7 + labW + 4 + editW + 7;
        r.bottom = 7 + rh + 7;
        AdjustWindowRectEx(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE,
                           WS_EX_CAPTIONOKBTN);
        CentreOn(g_hwndPicker, r.right - r.left, r.bottom - r.top, &x, &y);
        g_hwndNewFolderDlg = CreateWindowExW(WS_EX_CAPTIONOKBTN,
            L"PalmweaverNewFolder", L"New Folder",
            WS_POPUP | WS_VISIBLE | WS_CAPTION | WS_SYSMENU,
            x, y, r.right - r.left, r.bottom - r.top,
            g_hwndPicker, NULL, g_hInst, NULL);

        SetFont(CreateWindowW(L"STATIC", L"Name:",
            WS_CHILD | WS_VISIBLE,
            7, 7 + (rh - fh) / 2, labW, fh, g_hwndNewFolderDlg, NULL, g_hInst, NULL));

        g_hwndNewFolderEdit = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            7 + labW + 4, 7, editW, rh, g_hwndNewFolderDlg, NULL, g_hInst, NULL);
        SetFont(g_hwndNewFolderEdit);
        g_pfnNewFolderEditProc = (WNDPROC)SetWindowLong(g_hwndNewFolderEdit,
            GWL_WNDPROC, (LONG)NewFolderEditProc);
    }

    SetFocus(g_hwndNewFolderEdit);

    /* Modal: the picker is disabled until the dialog closes */
    EnableWindow(g_hwndPicker, FALSE);
    while (g_hwndNewFolderDlg) {
        if (!PumpOne(&msg)) break;
    }
    EnableWindow(g_hwndPicker, TRUE);   /* again, if WM_QUIT ended the loop */
    SetForegroundWindow(g_hwndPicker);
    SetFocus(g_hwndList);

    if (!g_newFolderOK || !g_newFolderName[0]) return;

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
** Tab navigation
**============================================================================*/

/* List, name box, filter, New Folder (Save As only), Open/Save. */
static void TabNext(HWND from)
{
    if (from == g_hwndList) SetFocus(g_hwndFilename);
    else if (from == g_hwndFilename) SetFocus(g_hwndFilter);
    else if (from == g_hwndFilter) SetFocus(g_pickerSaveMode ? g_hwndNewFolder : g_hwndOK);
    else if (from == g_hwndNewFolder) SetFocus(g_hwndOK);
    else SetFocus(g_hwndList);
}

static void TabPrev(HWND from)
{
    if (from == g_hwndList) SetFocus(g_hwndOK);
    else if (from == g_hwndFilename) SetFocus(g_hwndList);
    else if (from == g_hwndFilter) SetFocus(g_hwndFilename);
    else if (from == g_hwndNewFolder) SetFocus(g_hwndFilter);
    else SetFocus(g_pickerSaveMode ? g_hwndNewFolder : g_hwndFilter);
}

/*============================================================================
** Subclass procedures
**============================================================================*/

static LRESULT CALLBACK PickerComboProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    /* With the list dropped down, Enter and Esc close the list only */
    if (msg == WM_KEYDOWN && (wParam == VK_RETURN || wParam == VK_ESCAPE) &&
            SendMessageW(hwnd, CB_GETDROPPEDSTATE, 0, 0)) {
        return CallWindowProc(g_pfnComboProc, hwnd, msg, wParam, lParam);
    }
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
    /* Enter presses New Folder while it has focus, so it takes the default
     * outline then (as the dialog manager would), and gives it back. */
    if (hwnd == g_hwndNewFolder && (msg == WM_SETFOCUS || msg == WM_KILLFOCUS)) {
        int has = (msg == WM_SETFOCUS);
        SendMessageW(g_hwndOK, BM_SETSTYLE, has ? BS_PUSHBUTTON : BS_DEFPUSHBUTTON, TRUE);
        SendMessageW(hwnd, BM_SETSTYLE, has ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
    }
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
            GoUp();
            return 0;
        }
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
** Dialog window procedure
**============================================================================*/

static LRESULT CALLBACK PickerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_COMMAND: {
        WORD cmd = LOWORD(wParam);
        WORD notify = HIWORD(wParam);

        if (cmd == IDOK) {
            OnOK();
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
            SyncName((int)SendMessageW(g_hwndList, LB_GETCURSEL, 0, 0));
            return 0;
        }
        if (cmd == 103 && notify == CBN_SELCHANGE) {
            PopulateFileList();
            if (g_pickerSaveMode) ReSuffix();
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
    int x, y;

    /* Initialize state */
    g_pickerResult[0] = 0;
    g_pickerFilter = filter;
    g_pickerDefExt = defExt;
    g_pickerSaveMode = saveMode;
    g_pickerOK = 0;
    g_pickerDone = 0;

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

    /* Sized from the font: rows a line plus 6 px, the list five lines,
     * 7-px margins, 4 between related rows and 7 before the buttons (the
     * .rc dialogs' spacing). Name and type on one row: two rows would pass
     * the 214-px work area on a 240-row screen. */
    g_pickerFont = MakePickerFont();
    {
        RECT r;
        const wchar_t *d;
        int fh = FontHeight();
        int rh = fh + 6, bh = fh + 8, ih, w;
        int nameLabW = TextWidth(L"File name:") + 2;
        int typeLabW = TextWidth(L"Type:") + 2;
        int bw = TextWidth(L"Open"), nfW = TextWidth(L"New Folder...") + 2 * fh;
        int filterW = TextWidth(L"All Files (*.*)");
        int cw, ch, listH, yList, yName, yBtn, xName, xFilter, xTypeLab, lab;

        /* Labels, buttons and the type box measured, not guessed */
        if (TextWidth(L"Save") > bw) bw = TextWidth(L"Save");
        bw += 3 * fh;
        if (bw < 4 * fh) bw = 4 * fh;
        for (d = filter; d && *d; ) {          /* "Desc\0*.ext\0...\0\0" */
            w = TextWidth(d);
            if (w > filterW) filterW = w;
            while (*d) d++;
            d++;
            if (!*d) break;
            while (*d) d++;
            d++;
        }
        filterW += GetSystemMetrics(SM_CXVSCROLL) + 10;

        /* Made first, then placed: the list's row height comes from the
         * list itself once it has the font. */
        g_hwndPicker = CreateWindowExW(0,
            L"PalmweaverFilePicker", title ? title : L"Select File",
            WS_POPUP | WS_CAPTION | WS_SYSMENU,
            0, 0, 100, 100, hwndOwner, NULL, g_hInst, NULL);
        g_hwndList = CreateWindowW(L"LISTBOX", NULL,
            WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            0, 0, 10, 10, g_hwndPicker, (HMENU)101, g_hInst, NULL);
        SetFont(g_hwndList);
        g_pfnListProc = (WNDPROC)SetWindowLong(g_hwndList, GWL_WNDPROC, (LONG)PickerListProc);
        ih = (int)SendMessageW(g_hwndList, LB_GETITEMHEIGHT, 0, 0);
        if (ih <= 0 || ih > 4 * fh) ih = fh;

        /* Rows a line plus 6 px, the list five rows (no partial row, no
         * gap: LBS_NOINTEGRALHEIGHT), 7-px margins, 4 between related rows,
         * 7 before the buttons. Name and type share a row: two rows would
         * pass the 214-px work area on a 240-row screen. */
        listH = 5 * ih + 2;
        yList = 7 + rh + 4;
        yName = yList + listH + 4;
        yBtn = yName + rh + 7;
        ch = yBtn + bh + 7;
        cw = 7 + nameLabW + 3 + 10 * fh + 7 + typeLabW + 3 + filterW + 7;
        xName = 7 + nameLabW + 3;
        xFilter = cw - 7 - filterW;
        xTypeLab = xFilter - 3 - typeLabW;
        lab = (rh - fh) / 2;

        r.left = 0; r.top = 0; r.right = cw; r.bottom = ch;
        AdjustWindowRectEx(&r, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, 0);
        /* Centred, as the H/PC's own Open and Save As are */
        CentreOn(hwndOwner, r.right - r.left, r.bottom - r.top, &x, &y);
        MoveWindow(g_hwndPicker, x, y, r.right - r.left, r.bottom - r.top, FALSE);
        MoveWindow(g_hwndList, 7, yList, cw - 14, listH, FALSE);

        /* Path display */
        g_hwndPath = CreateWindowW(L"EDIT", g_pickerDir,
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_READONLY | ES_AUTOHSCROLL,
            7, 7, cw - 14, rh, g_hwndPicker, NULL, g_hInst, NULL);
        SetFont(g_hwndPath);

        /* Filename edit */
        SetFont(CreateWindowW(L"STATIC", L"File name:", WS_CHILD | WS_VISIBLE,
            7, yName + lab, nameLabW, fh, g_hwndPicker, NULL, g_hInst, NULL));
        g_hwndFilename = CreateWindowW(L"EDIT", g_pickerResult,
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            xName, yName, xTypeLab - 7 - xName, rh, g_hwndPicker, (HMENU)102, g_hInst, NULL);
        SetFont(g_hwndFilename);
        g_pfnEditProc = (WNDPROC)SetWindowLong(g_hwndFilename, GWL_WNDPROC, (LONG)PickerEditProc);

        /* Filter combobox */
        SetFont(CreateWindowW(L"STATIC", L"Type:", WS_CHILD | WS_VISIBLE,
            xTypeLab, yName + lab, typeLabW, fh, g_hwndPicker, NULL, g_hInst, NULL));
        g_hwndFilter = CreateWindowW(L"COMBOBOX", NULL,
            WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | CBS_DROPDOWNLIST,
            xFilter, yName, filterW, rh + 6 * fh, g_hwndPicker, (HMENU)103, g_hInst, NULL);
        SetFont(g_hwndFilter);
        PopulateFilterCombo(filter);
        g_pfnComboProc = (WNDPROC)SetWindowLong(g_hwndFilter, GWL_WNDPROC, (LONG)PickerComboProc);

        /* Buttons: no Cancel (Esc and the X cancel, as in the .rc dialogs) */
        g_hwndNewFolder = CreateWindowW(L"BUTTON", L"New Folder...",
            WS_CHILD | (saveMode ? WS_VISIBLE : 0),
            7, yBtn, nfW, bh, g_hwndPicker, (HMENU)IDC_NEWFOLDER, g_hInst, NULL);
        SetFont(g_hwndNewFolder);
        g_hwndOK = CreateWindowW(L"BUTTON", saveMode ? L"Save" : L"Open",
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            cw - 7 - bw, yBtn, bw, bh, g_hwndPicker, (HMENU)IDOK, g_hInst, NULL);
        SetFont(g_hwndOK);
        g_pfnBtnProc = (WNDPROC)SetWindowLong(g_hwndOK, GWL_WNDPROC, (LONG)PickerBtnProc);
        SetWindowLong(g_hwndNewFolder, GWL_WNDPROC, (LONG)PickerBtnProc);
        ShowWindow(g_hwndPicker, SW_SHOW);
    }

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
    if (g_hwndPicker) DestroyWindow(g_hwndPicker);   /* WM_QUIT ended the loop */
    if (g_pickerFont) {   /* the window and its controls are gone */
        DeleteObject(g_pickerFont);
        g_pickerFont = NULL;
    }

    if (g_pickerOK && g_pickerResult[0]) {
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
