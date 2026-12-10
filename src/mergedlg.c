/*
 * mergedlg.c - Tools > Manage Quick Notes (Merge Quick Notes until
 * 0.4.0.104; owner: the merge's "Mark as preferred volume" was a second
 * job it couldn't do alone, as Merge greys out with nothing to move). See
 * mergedlg.h; the rules (which files are notes, the order and the blank
 * line) are qnmerge.c's. Two pages, as Options: Location (Options' Quick
 * Note controls, by optdlg.c's Opt_Qn*) and Merge.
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
#include <commctrl.h>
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
#define QM_ERR_BIG  101                               /* the joined note would be over 2 MB */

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
    ManageArgs *a;
    HWND owner;                             /* the window that opened it */
    int done, result;                       /* the loop in Manage_Show stops; 1: merged */
    int v;                                  /* the volume Merge would go into; -1: none */
    int nVols;
    wchar_t vols[QM_VOLS][MAX_PATH];        /* "" for device memory, else the card */
    int destOf[QM_VOLS];                    /* each volume's notes-path folder */
    QmFolder folders[QM_FOLDERS];
    int nFolders;
    QMergeNote *notes;
    int nNotes, capNotes;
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

/* Volumes, their folders and the notes in them, for the notes path path
 * (stored form). 0 when out of memory. */
static int Scan(const wchar_t *path)
{
    QNoteVolume cards[QN_MAX_CARDS];
    const wchar_t *paths[QMERGE_MAX_PATHS];
    int nCards, v, i, j, n;

    M.nVols = 0;
    M.nFolders = 0;
    M.nNotes = 0;
    M.vols[0][0] = 0;
    M.nVols = 1;
    /* As Quick Note takes it: a path that isn't usable means the default. */
    if (QNote_NormalizePath(path ? path : L"", g_path, MAX_PATH) != PW_OK) {
        Pw_StrCopy(g_path, MAX_PATH, QNOTE_DEFAULT_PATH);
    }
    nCards = Qn_ListCards(g_path, cards);
    for (i = 0; i < nCards && M.nVols < QM_VOLS; i++) {
        Pw_StrCopy(M.vols[M.nVols], MAX_PATH, cards[i].name);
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
            /* Listed already? Device memory's path can name a card's
             * folder ("\\Storage Card\\Notes"). Twice, each note would be
             * its own duplicate, and deleted (0.4.0.74 to .106). */
            for (j = 0; j < M.nFolders; j++) {
                if (lstrcmpiW(M.folders[j].path, M.folders[M.nFolders].path) == 0) break;
            }
            if (j < M.nFolders) {
                if (i == 0) M.destOf[v] = j;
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

/* Counts what a save would write (Text_Save's callback). */
static int CountBytes(void *ctx, const void *buf, int n)
{
    (void)buf;
    *(long *)ctx += n;
    return PW_OK;
}

/* Join notes n[0..count) (one day, oldest first) into target. FILE_OK
 * or a FILE_ERR_*; bad names the file it stopped at (the folder for a
 * path too long, the temp file for FILE_ERR_RENAME). A part whose text
 * is already in the destination's own note (left behind by an earlier
 * merge whose delete failed) is skipped, not added twice; if every
 * other part is, the destination isn't rewritten. Stops rather than
 * replace a note the scan didn't list, or write one too big to open. */
static int Join(const QMergeNote *n, int count, int dest, const wchar_t *target,
                wchar_t *bad)
{
    static wchar_t temp[MAX_PATH];
    PwDoc all, part, mine;
    PwTextInfo info, keep;
    const wchar_t *text;
    wchar_t c2, c1;   /* the last two characters so far (0 if none) */
    int k, len, plen, sep, enc, st = FILE_OK, hasMine = 0, added = 0, stray = 0;
    long bytes = 0;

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
    } else if (GetFileAttributesW(target) != 0xFFFFFFFF) {
        st = FILE_ERR_READ;   /* there, but the folder's listing missed it */
        Pw_StrCopy(bad, MAX_PATH, target);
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
        if (info.badBytes) stray = 1;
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
        /* Without its BOM, one invalid byte has all of it read as ANSI. */
        if (enc == PW_ENC_UTF8 && stray) enc = PW_ENC_UTF8BOM;
        if (Text_Save(&all, enc, keep.newline, CountBytes, &bytes) != PW_OK) {
            st = FILE_ERR_NOMEM;
        } else if (bytes > (long)FILE_MAX_BYTES) {
            st = QM_ERR_BIG;
        } else {
            st = File_SaveSafe(target, &all, enc, keep.newline, temp, MAX_PATH);
        }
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
    case QM_ERR_BIG:
        return L"Merging stopped because this note would be larger than 2 MB:";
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
        return L"Choose a shorter note path on the Location page.";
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
                if (!NotePath(&M.notes[k], src)) {
                    undeleted++;
                } else if (lstrcmpiW(src, target) != 0 && !DeleteFileW(src)) {
                    undeleted++;   /* (never the merged note itself) */
                }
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

/* ---- pages ---------------------------------------------------------- */

#define QM_PAGES 2
static const wchar_t *const g_pageNames[QM_PAGES] = { L"Location", L"Merge" };
static const int g_locIds[] = {   /* Options' Quick Note controls */
    IDC_OPT_QNLABEL1, IDC_OPT_QNPLACE, IDC_OPT_QNLABEL2, IDC_OPT_QNPATH, IDC_OPT_QNFOLDER
};
static const int g_mergeIds[] = { IDC_QM_INTO, IDC_QM_SUMMARY, IDC_QM_MERGE };
#define QM_LOC_IDS   ((int)(sizeof(g_locIds) / sizeof(g_locIds[0])))
#define QM_MERGE_IDS ((int)(sizeof(g_mergeIds) / sizeof(g_mergeIds[0])))

static PwQnChoice g_q;   /* the Location page as read (~1 KB: not on the stack) */

static void ShowPlan(HWND dlg);

/* Show page's controls, hide the other's, select its tab; the Merge page
 * is worked out afresh each time it is shown (the Location may differ). */
static void ShowPage(HWND dlg, int page)
{
    int i;

    for (i = 0; i < QM_LOC_IDS; i++) {
        ShowWindow(GetDlgItem(dlg, g_locIds[i]), page == 0 ? SW_SHOW : SW_HIDE);
    }
    for (i = 0; i < QM_MERGE_IDS; i++) {
        ShowWindow(GetDlgItem(dlg, g_mergeIds[i]), page == 1 ? SW_SHOW : SW_HIDE);
    }
    SendMessageW(GetDlgItem(dlg, IDC_QM_PAGES), TCM_SETCURSEL, (WPARAM)page, 0);
    if (page == 1) ShowPlan(dlg);
}

/* Ctrl+Tab / Ctrl+Shift+Tab, as Options: the other page, focus on its
 * first control (the tab strip when Merge is greyed). */
static void NextPage(HWND dlg, int dir)
{
    HWND m;
    int page = (int)SendMessageW(GetDlgItem(dlg, IDC_QM_PAGES), TCM_GETCURSEL, 0, 0);

    page = (page + dir + QM_PAGES) % QM_PAGES;
    ShowPage(dlg, page);
    m = GetDlgItem(dlg, IDC_QM_MERGE);
    if (page == 0) SetFocus(GetDlgItem(dlg, IDC_OPT_QNPLACE));
    else SetFocus(IsWindowEnabled(m) ? m : GetDlgItem(dlg, IDC_QM_PAGES));
}

static void AddPages(HWND dlg)
{
    HWND tabs = GetDlgItem(dlg, IDC_QM_PAGES);
    TCITEMW t;
    int i;

    for (i = 0; i < QM_PAGES; i++) {
        t.mask = TCIF_TEXT;   /* only pszText is read */
        t.pszText = (wchar_t *)g_pageNames[i];
        SendMessageW(tabs, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&t);
    }
}

/* ---- the Merge page --------------------------------------------------- */

/* The scanned volume the Location page names; -1 if none (a card not in). */
static int VolumeOf(const PwQnChoice *q)
{
    int v;

    if (q->place == OPT_QN_DEVICE) return 0;
    if (q->place < 0) return -1;
    for (v = 1; v < M.nVols; v++) {
        if (lstrcmpiW(M.vols[v], q->card) == 0) return v;
    }
    return -1;
}

/* Why Merge is greyed, or what merging into the Location's volume does. */
static void ShowPlan(HWND dlg)
{
    QMergeSummary s;
    int v, dest, i, f, folders = 0, work = 0;

    M.v = -1;
    g_q = M.a->qn;   /* the card names */
    g_text[0] = 0;
    if (!Opt_QnTake(dlg, &g_q)) {
        SetDlgItemTextW(dlg, IDC_QM_INTO, L"Merge into: (not a valid note path)");
        Add(L"Correct the note path on the Location page.");
    } else if (!Scan(g_q.path)) {
        SetDlgItemTextW(dlg, IDC_QM_INTO, L"");
        Add(L"Not enough memory to list the Quick Notes. Close other programs, "
            L"and then try again.");
    } else if ((v = VolumeOf(&g_q)) < 0) {
        SetDlgItemTextW(dlg, IDC_QM_INTO, L"Merge into: (card not inserted)");
        Add(L"Insert the preferred card, or choose another volume on the Location page.");
    } else {
        Add(L"Merge into: ");
        Add(v ? M.vols[v] : L"Device memory");
        SetDlgItemTextW(dlg, IDC_QM_INTO, g_text);
        g_text[0] = 0;
        dest = M.destOf[v];
        QMerge_Summarize(M.notes, M.nNotes, dest, &s);
        for (f = 0; f < M.nFolders; f++) {
            for (i = 0; i < M.nNotes && M.notes[i].folder != f; i++) {}
            if (i < M.nNotes) folders++;
        }
        if (s.notes == 0) {
            Add(L"No Quick Notes found.");
        } else {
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
        }
        work = dest >= 0 && s.moves + s.joins > 0;
        if (work) M.v = v;
    }
    SetDlgItemTextW(dlg, IDC_QM_SUMMARY, g_text);
    if (!work && GetFocus() == GetDlgItem(dlg, IDC_QM_MERGE)) {
        SetFocus(GetDlgItem(dlg, IDC_QM_PAGES));   /* not left on a greyed button */
    }
    EnableWindow(GetDlgItem(dlg, IDC_QM_MERGE), work);
}

/* ---- saving and merging --------------------------------------------- */

/* The Location page read into g_q; 0 if its path isn't usable (said, on
 * that page). */
static int ReadLocation(HWND dlg)
{
    g_q = M.a->qn;
    if (Opt_QnTake(dlg, &g_q)) return 1;
    ShowPage(dlg, 0);
    Opt_QnSayBadPath(dlg, L"Manage Quick Notes");
    return 0;
}

/* g_q saved as where notes go, if it differs from what is; 0 if refused. */
static int SaveLocation(HWND dlg)
{
    int place = g_q.place != M.a->qn.place ||
                (g_q.place >= 0 && lstrcmpiW(g_q.card, M.a->qn.card) != 0);

    if (!place && lstrcmpW(g_q.path, M.a->qn.path) == 0) return 1;
    if (!M.a->save(dlg, &g_q, place)) return 0;
    M.a->qn.place = g_q.place;
    Pw_StrCopy(M.a->qn.card, MAX_PATH, g_q.card);
    Pw_StrCopy(M.a->qn.path, MAX_PATH, g_q.path);
    return 1;
}

/* Merge: not while a note is open; the Location saved first (the notes
 * will live there), then the merge, its outcome told, and the dialog
 * closes. */
static void OnMerge(HWND dlg)
{
    HWND w = M.a->other ? M.a->other() : NULL;
    int how;

    if (w) {
        MessageBoxW(dlg, L"A Quick Note is open in another window. Close it, and then "
                         L"try again.", L"Manage Quick Notes", MB_OK | MB_ICONEXCLAMATION);
        SetForegroundWindow(w);   /* the one to close */
        return;
    }
    if (!ReadLocation(dlg)) return;
    ShowPlan(dlg);   /* scanned afresh: the notes may have changed */
    if (M.v < 0) return;
    if (BusyNote()) {
        MessageBoxW(dlg, L"A Quick Note is open in this window. Open another file or "
                         L"create a new one, and then try again.",
                    L"Manage Quick Notes", MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    if (!SaveLocation(dlg)) return;
    EnableWindow(GetDlgItem(dlg, IDC_QM_MERGE), FALSE);
    how = Merge(dlg, M.v);   /* progress in the summary: no wait cursor (CE) */
    MessageBoxW(dlg, g_text, L"Manage Quick Notes",
                MB_OK | (how == QM_CLEAN ? MB_ICONINFORMATION :
                         how == QM_LEFT  ? MB_ICONEXCLAMATION : MB_ICONERROR));
    M.result = 1;
    M.done = 1;
}

/* ---- the dialog ------------------------------------------------------ */

static BOOL CALLBACK ManageProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG:
        CenterOnOwner(dlg);
        AddPages(dlg);
        Opt_QnFill(dlg, &M.a->qn);
        ShowPage(dlg, 0);
        SetFocus(GetDlgItem(dlg, IDC_OPT_QNPLACE));
        return FALSE;   /* focus set above */
    case WM_NOTIFY:
        if (((NMHDR *)lp)->idFrom == IDC_QM_PAGES && ((NMHDR *)lp)->code == TCN_SELCHANGE) {
            ShowPage(dlg, (int)SendMessageW(GetDlgItem(dlg, IDC_QM_PAGES), TCM_GETCURSEL, 0, 0));
            return TRUE;
        }
        break;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_OPT_QNPLACE:
            if (HIWORD(wp) == CBN_SELCHANGE) Opt_QnShowFolder(dlg);
            return TRUE;
        case IDC_OPT_QNPATH:
            if (HIWORD(wp) == EN_CHANGE) Opt_QnShowFolder(dlg);
            return TRUE;
        case IDC_QM_MERGE:
            if (HIWORD(wp) == BN_CLICKED) OnMerge(dlg);
            return TRUE;
        case IDOK:   /* the title bar's OK, or Enter */
            if (ReadLocation(dlg) && SaveLocation(dlg)) M.done = 1;
            return TRUE;
        case IDCANCEL:
            M.done = 1;
            return TRUE;
        }
        break;
    case WM_CLOSE:
        M.done = 1;
        return TRUE;
    }
    return FALSE;
}

/* Modal with its own loop, as Options: Ctrl+Tab turns the page. WM_QUIT
 * is posted again for the main loop; the owner is enabled before the
 * dialog goes, so activation returns to it. */
int Manage_Show(HWND owner, HINSTANCE inst, ManageArgs *a)
{
    HWND dlg;
    MSG msg;
    BOOL got;

    M.a = a;
    M.owner = owner;
    M.done = 0;
    M.result = 0;
    M.v = -1;
    M.nNotes = 0;
    dlg = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_QNMANAGE), owner,
                             (DLGPROC)ManageProc, 0);
    if (!dlg) {
        MessageBoxW(owner, L"Could not open the Manage Quick Notes dialog box.", APP_NAME,
                    MB_OK | MB_ICONERROR);
        M.a = NULL;
        return 0;
    }
    EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    while (!M.done) {
        got = GetMessageW(&msg, NULL, 0, 0);
        if (got == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (got < 0) break;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB &&
                GetKeyState(VK_CONTROL) < 0 && (msg.hwnd == dlg || IsChild(dlg, msg.hwnd))) {
            NextPage(dlg, GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
            continue;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    DestroyWindow(dlg);
    Pw_Free(M.notes);
    M.notes = NULL;
    M.nNotes = M.capNotes = 0;
    M.a = NULL;
    return M.result;
}
