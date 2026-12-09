/*
 * mergedlg.c - Tools > Merge Quick Notes. See mergedlg.h; the rules
 * (which files are notes, the order and the blank line) are qnmerge.c's.
 *
 * Every volume (device memory and each card in now) is looked in at the
 * notes path, 0.4's default and, on a card, 0.3's \Notes. A day found in
 * one folder only is copied to the destination, then its original is
 * deleted; a day found in several is joined, saved safely, then the
 * others are deleted. Each day is finished before the next, so an error
 * stops the merge with every earlier day done and that day unchanged.
 * Text follows the Windows guidelines (1999): whole sentences, no
 * contractions, the problem, then what may help.
 */
#include <windows.h>
#include "pwutil.h"
#include "doc.h"
#include "textio.h"
#include "fileio.h"
#include "quicknote.h"
#include "qnstore.h"
#include "qnmerge.h"
#include "mergedlg.h"
#include "resource.h"

#define QM_VOLS     (1 + QN_MAX_CARDS)               /* device memory, then cards */
#define QM_FOLDERS  (QM_VOLS * QMERGE_MAX_PATHS)
#define QM_FIRST    64                                /* notes room at first; doubles */
#define QM_TEXT     (3 * MAX_PATH + 160)              /* the summary and the outcome */
#define APP_NAME    L"Palmweaver"
#define QM_ERR_COPY 100                               /* beside FILE_ERR_*: a copy failed */

/* How a merge ended. */
#define QM_CLEAN    0                                 /* every day done */
#define QM_LEFT     1                                 /* done, some originals still there */
#define QM_STOPPED  2                                 /* an error stopped it */

typedef struct {
    int vol;                   /* 0: device memory; 1..: cards */
    wchar_t path[MAX_PATH];    /* the folder */
} QmFolder;

/* Static: ~20 KB of paths is too much for a CE stack frame. */
static struct {
    MergeArgs *a;
    HWND owner;                             /* the window that opened it */
    int nVols;
    wchar_t vols[QM_VOLS][MAX_PATH];        /* "" for device memory, else the card */
    wchar_t ids[QM_VOLS][QNOTE_ID_CAP];     /* cards' marker IDs ("" none) */
    int destOf[QM_VOLS];                    /* each volume's notes-path folder */
    QmFolder folders[QM_FOLDERS];
    int nFolders;
    QMergeNote *notes;
    int nNotes, capNotes;
    int preferred;                          /* the volume offered first */
} M;

static wchar_t g_text[QM_TEXT];
static wchar_t g_path[MAX_PATH];   /* the notes path, stored form */

/* ---- finding notes --------------------------------------------------- */

static int AddNote(int folder, int y, int mo, int d, const FILETIME *ft)
{
    QMergeNote *more;
    int i;

    if (M.nNotes == M.capNotes) {
        int cap = M.capNotes ? 2 * M.capNotes : QM_FIRST;

        more = (QMergeNote *)Pw_AllocBytes(cap * (int)sizeof(QMergeNote));
        if (!more) return 0;
        for (i = 0; i < M.nNotes; i++) more[i] = M.notes[i];
        Pw_Free(M.notes);
        M.notes = more;
        M.capNotes = cap;
    }
    M.notes[M.nNotes].folder = folder;
    M.notes[M.nNotes].year = y;
    M.notes[M.nNotes].month = mo;
    M.notes[M.nNotes].day = d;
    M.notes[M.nNotes].timeHi = (unsigned long)ft->dwHighDateTime;
    M.notes[M.nNotes].timeLo = (unsigned long)ft->dwLowDateTime;
    M.nNotes++;
    return 1;
}

/* The notes in folder f. 0 only when out of memory. */
static int ScanFolder(int f)
{
    WIN32_FIND_DATAW fd;
    wchar_t pattern[MAX_PATH];
    HANDLE h;
    int y, mo, d, ok = 1;

    if (!Pw_StrCopy(pattern, MAX_PATH, M.folders[f].path) ||
        !Pw_StrAppend(pattern, MAX_PATH, L"\\*")) {
        return 1;   /* too long to hold notes we could name */
    }
    h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 1;   /* not there: nothing in it */
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!QMerge_ParseName(fd.cFileName, &y, &mo, &d)) continue;
        if (!AddNote(f, y, mo, d, &fd.ftLastWriteTime)) ok = 0;
    } while (ok && FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

/* Volumes, their folders and the notes in them. 0 when out of memory. */
static int Scan(void)
{
    QNoteVolume cards[QN_MAX_CARDS];
    const wchar_t *paths[QMERGE_MAX_PATHS];
    int nCards, v, i, n;

    M.nVols = 0;
    M.nFolders = 0;
    M.nNotes = 0;
    M.vols[0][0] = 0;
    M.ids[0][0] = 0;
    M.nVols = 1;
    /* As Quick Note takes it: a path that isn't usable means the default. */
    if (QNote_NormalizePath(M.a->path ? M.a->path : L"", g_path, MAX_PATH) != PW_OK) {
        Pw_StrCopy(g_path, MAX_PATH, QNOTE_DEFAULT_PATH);
    }
    nCards = Qn_ListCards(g_path, cards);
    for (i = 0; i < nCards && M.nVols < QM_VOLS; i++) {
        Pw_StrCopy(M.vols[M.nVols], MAX_PATH, cards[i].name);
        Pw_StrCopy(M.ids[M.nVols], QNOTE_ID_CAP, cards[i].id ? cards[i].id : L"");
        M.nVols++;
    }
    for (v = 0; v < M.nVols; v++) {
        M.destOf[v] = -1;
        n = QMerge_VolumePaths(g_path, v > 0, paths);
        for (i = 0; i < n; i++) {
            if (QNote_Folder(v ? M.vols[v] : NULL, paths[i], M.folders[M.nFolders].path,
                             MAX_PATH) != PW_OK) {
                continue;
            }
            M.folders[M.nFolders].vol = v;
            if (i == 0) M.destOf[v] = M.nFolders;   /* the notes path itself */
            M.nFolders++;
        }
    }
    for (i = 0; i < M.nFolders; i++) {
        if (!ScanFolder(i)) return 0;
    }
    QMerge_Sort(M.notes, M.nNotes);

    /* Offer the chosen volume first (a card not in: device memory). */
    M.preferred = 0;
    for (v = 1; v < M.nVols; v++) {
        if (M.ids[v][0] && lstrcmpiW(M.ids[v], M.a->chosen) == 0) M.preferred = v;
    }
    return 1;
}

/* A note's full path into out (MAX_PATH). */
static int NotePath(const QMergeNote *n, wchar_t *out)
{
    return QNote_FileName(M.folders[n->folder].path, n->year, n->month, n->day,
                          out, MAX_PATH) == PW_OK;
}

/*
 * Is the file this window has open a note, in any notes folder? Not only
 * the notes found: today's note before its first save isn't a file yet,
 * and a note merged into its place would be saved over.
 */
static int BusyNote(void)
{
    wchar_t dir[MAX_PATH];
    const wchar_t *name = NULL, *p;
    int i, y, mo, d;

    if (!M.a->busy || !M.a->busy[0]) return 0;
    for (p = M.a->busy; *p; p++) {
        if (*p == L'\\') name = p;
    }
    if (!name || !QMerge_ParseName(name + 1, &y, &mo, &d)) return 0;
    if (name - M.a->busy >= MAX_PATH) return 0;
    for (i = 0; i < (int)(name - M.a->busy); i++) dir[i] = M.a->busy[i];
    dir[i] = 0;
    for (i = 0; i < M.nFolders; i++) {
        if (lstrcmpiW(dir, M.folders[i].path) == 0) return 1;
    }
    return 0;
}

/* ---- merging --------------------------------------------------------- */

/* Load note nt into d; FILE_OK, or a FILE_ERR_* with bad naming the
 * file (the folder for a path too long). */
static int LoadNote(const QMergeNote *nt, PwDoc *d, PwTextInfo *info, wchar_t *bad)
{
    static wchar_t path[MAX_PATH];
    int st;

    if (!NotePath(nt, path)) {
        Pw_StrCopy(bad, MAX_PATH, M.folders[nt->folder].path);
        return FILE_ERR_PATH;
    }
    st = File_Load(path, d, info);
    if (st != FILE_OK) Pw_StrCopy(bad, MAX_PATH, path);
    return st;
}

/* Join notes n[0..count) (one day, oldest first) into target. FILE_OK
 * or a FILE_ERR_*; bad names the file it stopped at (the folder for a
 * path too long, the temp file for FILE_ERR_RENAME). A part whose text
 * is already in the destination's own note (left behind by an earlier
 * merge whose delete failed) is skipped, not added twice; if every
 * other part is, the destination isn't rewritten. */
static int Join(const QMergeNote *n, int count, int dest, const wchar_t *target,
                wchar_t *bad)
{
    static wchar_t temp[MAX_PATH];
    PwDoc all, part, mine;
    PwTextInfo info, keep;
    const wchar_t *text;
    wchar_t c2, c1;   /* the last two characters so far (0 if none) */
    int k, len, plen, sep, enc, st = FILE_OK, hasMine = 0, added = 0;

    bad[0] = 0;
    if (Doc_Init(&all) != PW_OK) return FILE_ERR_NOMEM;
    if (Doc_Init(&part) != PW_OK) {
        Doc_Free(&all);
        return FILE_ERR_NOMEM;
    }
    if (Doc_Init(&mine) != PW_OK) {
        Doc_Free(&part);
        Doc_Free(&all);
        return FILE_ERR_NOMEM;
    }
    for (k = 0; k < count && n[k].folder != dest; k++) {}
    if (k < count) {   /* the destination's own note, to compare against */
        st = LoadNote(&n[k], &mine, &info, bad);
        hasMine = (st == FILE_OK);
    }
    keep.encoding = PW_ENC_ACP;   /* as a new Quick Note */
    keep.newline = PW_NL_CRLF;
    for (k = 0; k < count && st == FILE_OK; k++) {
        st = LoadNote(&n[k], &part, &info, bad);
        if (st != FILE_OK) break;
        /* Saved as the destination's own note was, else as the oldest. */
        if (k == 0 || n[k].folder == dest) keep = info;
        if (n[k].folder != dest) {
            if (hasMine && QMerge_Contains(&mine, &part)) continue;   /* merged before */
            added++;
        }
        plen = Doc_Length(&part);
        if (plen == 0) continue;
        len = Doc_Length(&all);
        /* locals, not ?: (which makes an int VC6 warns about narrowing) */
        c2 = 0;
        c1 = 0;
        if (len > 1) c2 = Doc_CharAt(&all, len - 2);
        if (len > 0) c1 = Doc_CharAt(&all, len - 1);
        sep = QMerge_Separator(len, c2, c1);
        text = Doc_ContigPtr(&part, 0, plen);
        if (!text || Doc_Replace(&all, len, len, L"\n\n", sep) != PW_OK ||
            Doc_Replace(&all, len + sep, len + sep, text, plen) != PW_OK) {
            st = FILE_ERR_NOMEM;
        }
    }
    if (st == FILE_OK && (added > 0 || !hasMine)) {
        enc = keep.encoding;
        if (enc == PW_ENC_ACP && Text_CountUnencodable(&all, PW_ENC_ACP) != 0) {
            enc = PW_ENC_UTF8BOM;   /* a part's characters ANSI can't hold */
        }
        st = File_SaveSafe(target, &all, enc, keep.newline, temp, MAX_PATH);
        if (st != FILE_OK) Pw_StrCopy(bad, MAX_PATH, st == FILE_ERR_RENAME ? temp : target);
    } else if (st == FILE_ERR_NOMEM) {
        Pw_StrCopy(bad, MAX_PATH, target);
    }
    Doc_Free(&mine);
    Doc_Free(&part);
    Doc_Free(&all);
    return st;
}

static void Add(const wchar_t *s)
{
    Pw_StrAppend(g_text, QM_TEXT, s);
}

static void AddInt(int v)
{
    wchar_t n[16];

    Pw_FormatInt(v, n, 16);
    Add(n);
}

/* Why a merge stopped, ahead of the path it stopped at. */
static const wchar_t *StopText(int st)
{
    switch (st) {
    case FILE_ERR_TOOBIG:
        return L"Merging stopped because this note is larger than 2 MB:";
    case FILE_ERR_NOMEM:
        return L"Merging stopped because there is not enough memory to merge the notes for this day:";
    case FILE_ERR_PATH:
        return L"Merging stopped because the path of a note in this folder is too long:";
    case QM_ERR_COPY:
        return L"Merging stopped because this note could not be copied:";
    case FILE_ERR_CREATE:
    case FILE_ERR_WRITE:
    case FILE_ERR_REPLACE:
        return L"Merging stopped because this note could not be saved:";
    case FILE_ERR_RENAME:
        return L"Merging stopped because the merged note could not be renamed. Its text is in:";
    default:   /* FILE_ERR_OPEN, FILE_ERR_READ */
        return L"Merging stopped because this note could not be read:";
    }
}

/* What may help, after the path; NULL for nothing to add. */
static const wchar_t *StopHint(int st)
{
    switch (st) {
    case FILE_ERR_NOMEM:
        return L"Close other programs, and then try again.";
    case FILE_ERR_PATH:
        return L"Choose a shorter note path in Options.";
    case QM_ERR_COPY:
    case FILE_ERR_CREATE:
    case FILE_ERR_WRITE:
        return L"The volume may be full or write-protected.";
    case FILE_ERR_REPLACE:
        return L"The note may be read-only or in use.";
    }
    return NULL;
}

/* "Moved: ..." and "Merged: ..." lines into g_text (none for a zero). */
static void AddCounts(int moved, int mergedNotes, int mergedDays)
{
    if (moved) {
        Add(L"Moved: ");
        AddInt(moved);
        Add(moved == 1 ? L" note" : L" notes");
    }
    if (mergedDays) {
        if (moved) Add(L"\n");
        Add(L"Merged: ");
        AddInt(mergedNotes);
        Add(L" notes from ");
        AddInt(mergedDays);
        Add(mergedDays == 1 ? L" day" : L" days");
    }
}

/* Merge into volume v; the outcome into g_text. A QM_* code. */
static int Merge(HWND dlg, int v)
{
    static wchar_t target[MAX_PATH], src[MAX_PATH], bad[MAX_PATH];
    const wchar_t *card = v ? M.vols[v] : NULL;
    int dest = M.destOf[v], i, k, end, st = FILE_OK;
    int moved = 0, joinedDays = 0, joinedNotes = 0, undeleted = 0, days = 0;
    HWND say = GetDlgItem(dlg, IDC_QM_SUMMARY);
    QMergeSummary s;

    g_text[0] = 0;
    bad[0] = 0;
    QMerge_Summarize(M.notes, M.nNotes, dest, &s);
    if (dest < 0) {
        Add(L"The note path is too long to use on this volume. No notes were changed.");
        return QM_STOPPED;
    }
    if (!Qn_MakeFolder(card, M.folders[dest].path)) {
        Add(L"Could not create the Quick Note folder:\n");
        Add(M.folders[dest].path);
        Add(L"\n\nThe volume may be full or write-protected. No notes were changed.");
        return QM_STOPPED;
    }
    for (i = 0; i < M.nNotes; i = end) {
        end = QMerge_DayEnd(M.notes, M.nNotes, i);
        if (end - i == 1 && M.notes[i].folder == dest) continue;   /* there already */
        days++;
        if ((days & 7) == 1) {   /* now and then: the screen is slow */
            g_text[0] = 0;
            Add(L"Merging day ");
            AddInt(days);
            Add(L" of ");
            AddInt(s.moves + s.joins);
            Add(L"...");
            SetWindowTextW(say, g_text);
            UpdateWindow(say);
        }
        if (QNote_FileName(M.folders[dest].path, M.notes[i].year, M.notes[i].month,
                           M.notes[i].day, target, MAX_PATH) != PW_OK) {
            st = FILE_ERR_PATH;
            Pw_StrCopy(bad, MAX_PATH, M.folders[dest].path);
            break;
        }
        if (end - i == 1) {   /* one note: copied, then the original goes */
            if (!NotePath(&M.notes[i], src)) {
                st = FILE_ERR_PATH;
                Pw_StrCopy(bad, MAX_PATH, M.folders[M.notes[i].folder].path);
                break;
            }
            if (!CopyFileW(src, target, TRUE)) {   /* never over a file */
                st = QM_ERR_COPY;
                Pw_StrCopy(bad, MAX_PATH, src);
                break;
            }
            if (!DeleteFileW(src)) undeleted++;
            moved++;
        } else {              /* several: joined, saved, then the others go */
            st = Join(&M.notes[i], end - i, dest, target, bad);
            if (st != FILE_OK) break;
            for (k = i; k < end; k++) {
                if (M.notes[k].folder == dest) continue;
                if (!NotePath(&M.notes[k], src) || !DeleteFileW(src)) undeleted++;
            }
            joinedDays++;
            joinedNotes += end - i;
        }
    }
    g_text[0] = 0;
    if (moved == 0 && joinedDays == 0) {
        Add(L"No notes were moved or merged.");
    } else {
        AddCounts(moved, joinedNotes, joinedDays);
    }
    if (undeleted) {
        Add(L"\n");
        AddInt(undeleted);
        Add(undeleted == 1 ? L" original was copied but could not be deleted."
                           : L" originals were copied but could not be deleted.");
    }
    if (st != FILE_OK) {
        Add(L"\n\n");
        Add(StopText(st));
        if (bad[0]) {
            Add(L"\n");
            Add(bad);
        }
        if (StopHint(st)) {
            Add(L"\n\n");
            Add(StopHint(st));
        }
        return QM_STOPPED;
    }
    return undeleted ? QM_LEFT : QM_CLEAN;
}

/* ---- the dialog ------------------------------------------------------ */

static void CenterOnOwner(HWND dlg)
{
    RECT o, d;
    int w, h, x, y;

    /* The owner we were given, not GetWindow(GW_OWNER): on x86em that
     * gave no window, so the dialog was centred far off the CE screen
     * (owner, 0.4.0.90: open but invisible, the editor beeping). */
    if (!GetWindowRect(M.owner, &o)) {
        o.left = o.top = 0;
        o.right = GetSystemMetrics(SM_CXSCREEN);
        o.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    GetWindowRect(dlg, &d);
    w = d.right - d.left;
    h = d.bottom - d.top;
    x = o.left + (o.right - o.left - w) / 2;
    y = o.top + (o.bottom - o.top - h) / 2;
    if (x > GetSystemMetrics(SM_CXSCREEN) - w) x = GetSystemMetrics(SM_CXSCREEN) - w;
    if (y > GetSystemMetrics(SM_CYSCREEN) - h) y = GetSystemMetrics(SM_CYSCREEN) - h;
    if (x < 0) x = 0;   /* then the top left, caption included, on screen */
    if (y < 0) y = 0;
    MoveWindow(dlg, x, y, w, h, FALSE);
}

static int Chosen(HWND dlg)
{
    int v = (int)SendMessageW(GetDlgItem(dlg, IDC_QM_INTO), CB_GETCURSEL, 0, 0);

    return (v >= 0 && v < M.nVols) ? v : 0;
}

/* What merging into the chosen volume does; Merge only when it does
 * something; the Preferred box only when it would change it. */
static void ShowPlan(HWND dlg)
{
    QMergeSummary s;
    int v = Chosen(dlg), dest = M.destOf[v], i, f, folders = 0, work, other;

    QMerge_Summarize(M.notes, M.nNotes, dest, &s);
    for (f = 0; f < M.nFolders; f++) {
        for (i = 0; i < M.nNotes && M.notes[i].folder != f; i++) {}
        if (i < M.nNotes) folders++;
    }
    g_text[0] = 0;
    Add(L"Found: ");
    AddInt(s.notes);
    Add(s.notes == 1 ? L" note in " : L" notes in ");
    AddInt(folders);
    Add(folders == 1 ? L" folder" : L" folders");
    if (dest < 0) {
        Add(L"\r\nThe note path is too long to use on this volume.");
    } else if (s.moves + s.joins == 0) {
        Add(L"\r\nNo notes to move or merge.");
    } else {
        if (s.moves) {
            Add(L"\r\nTo move: ");
            AddInt(s.moves);
            Add(s.moves == 1 ? L" note" : L" notes");
        }
        if (s.joins) {
            Add(L"\r\nTo merge: ");
            AddInt(s.joined);
            Add(L" notes from ");
            AddInt(s.joins);
            Add(s.joins == 1 ? L" day" : L" days");
        }
    }
    SetDlgItemTextW(dlg, IDC_QM_SUMMARY, g_text);

    work = dest >= 0 && s.moves + s.joins > 0;
    EnableWindow(GetDlgItem(dlg, IDOK), work);
    other = (v != M.preferred);
    EnableWindow(GetDlgItem(dlg, IDC_QM_PREFER), other);
    SendMessageW(GetDlgItem(dlg, IDC_QM_PREFER), BM_SETCHECK,
                 other ? BST_CHECKED : BST_UNCHECKED, 0);
}

static BOOL CALLBACK MergeProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    HWND box;
    HCURSOR was;
    int v, how;

    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        CenterOnOwner(dlg);
        box = GetDlgItem(dlg, IDC_QM_INTO);
        for (v = 0; v < M.nVols; v++) {
            SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)(v ? M.vols[v] : L"Device memory"));
        }
        SendMessageW(box, CB_SETCURSEL, (WPARAM)M.preferred, 0);
        ShowPlan(dlg);
        SetFocus(box);   /* the first control; Enter still merges (default) */
        return FALSE;   /* focus set above */
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_QM_INTO:
            if (HIWORD(wp) == CBN_SELCHANGE) ShowPlan(dlg);
            return TRUE;
        case IDOK:
            v = Chosen(dlg);
            M.a->prefer = (v != M.preferred) &&
                          SendMessageW(GetDlgItem(dlg, IDC_QM_PREFER), BM_GETCHECK, 0, 0) == BST_CHECKED;
            Pw_StrCopy(M.a->card, MAX_PATH, M.vols[v]);
            EnableWindow(GetDlgItem(dlg, IDOK), FALSE);
            was = SetCursor(LoadCursor(NULL, IDC_WAIT));
            how = Merge(dlg, v);
            SetCursor(was);
            if (how == QM_STOPPED) M.a->prefer = 0;   /* the user decides again, knowing */
            MessageBoxW(dlg, g_text, L"Merge Quick Notes",
                        MB_OK | (how == QM_CLEAN ? MB_ICONINFORMATION :
                                 how == QM_LEFT  ? MB_ICONEXCLAMATION : MB_ICONERROR));
            EndDialog(dlg, 1);
            return TRUE;
        case IDCANCEL:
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

int Merge_Show(HWND owner, HINSTANCE inst, MergeArgs *a)
{
    int r = 0;

    M.a = a;
    M.owner = owner;
    a->prefer = 0;
    a->card[0] = 0;
    if (!Scan()) {
        MessageBoxW(owner, L"Not enough memory to list the Quick Notes. "
                           L"Close other programs, and then try again.", APP_NAME,
                    MB_OK | MB_ICONERROR);
    } else if (M.nNotes == 0) {
        MessageBoxW(owner, L"No Quick Notes to merge.", APP_NAME, MB_OK | MB_ICONINFORMATION);
    } else if (BusyNote()) {
        MessageBoxW(owner, L"A Quick Note is open in this window. Open another file or "
                           L"create a new one, and then try again.",
                    APP_NAME, MB_OK | MB_ICONEXCLAMATION);
    } else {
        r = (int)DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_QNMERGE), owner,
                                 (DLGPROC)MergeProc, 0);
        if (r < 0) {
            MessageBoxW(owner, L"Could not open the Merge Quick Notes dialog box.", APP_NAME,
                        MB_OK | MB_ICONERROR);
            r = 0;
        }
    }
    Pw_Free(M.notes);
    M.notes = NULL;
    M.nNotes = M.capNotes = 0;
    M.a = NULL;
    return r;
}
