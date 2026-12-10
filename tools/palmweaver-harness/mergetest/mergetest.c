/*
 * mergetest.c - Manage Quick Notes' file work and safe save, run for real
 * against a pretend file system. Merging deletes the user's files, so what
 * is checked is that no text is ever lost: each note's words must be in
 * some file afterwards, whatever fails on the way.
 *
 * mergepart.inc is src/mergedlg.c up to its "the dialog" line (made by the
 * Makefile); fileio.c is linked as it is. From a review of 0.4.0.106.
 */
#include "mergepart.inc"
#undef CloseHandle
#include "memfile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the pretend file system ---------------------------------------- */

#define MAXF 32
typedef struct { wchar_t path[MAX_PATH]; unsigned char *b; int n; int used; int hidden; int readOnly; } File;
static File F[MAXF];
static wchar_t g_wpath[MAX_PATH];
static HANDLE g_writer;
static int g_failMoves, g_failCreates;      /* the next so many fail */
static wchar_t g_find[MAX_PATH];
static int g_at;

static int Find(LPCWSTR p)
{
    int i;
    for (i = 0; i < MAXF; i++) if (F[i].used && lstrcmpiW(F[i].path, p) == 0) return i;
    return -1;
}

static void Put(LPCWSTR p, const void *b, int n)
{
    int i = Find(p);
    if (i < 0) for (i = 0; F[i].used; i++) {}
    else free(F[i].b);
    memset(&F[i], 0, sizeof F[i]);
    lstrcpyW(F[i].path, p);
    F[i].b = (unsigned char *)malloc((size_t)n + 1);
    memcpy(F[i].b, b, (size_t)n);
    F[i].n = n;
    F[i].used = 1;
}

static void Drop(int i) { free(F[i].b); memset(&F[i], 0, sizeof F[i]); }

static void Wipe(void)
{
    int i;
    for (i = 0; i < MAXF; i++) if (F[i].used) Drop(i);
    g_failMoves = g_failCreates = 0;
}

HANDLE FakeCreateFile(LPCWSTR p, DWORD access, DWORD how)
{
    int i = Find(p);
    if (access == GENERIC_READ) return i < 0 ? INVALID_HANDLE_VALUE : MemFile_OpenRead(F[i].b, (DWORD)F[i].n);
    if (g_failCreates > 0) { g_failCreates--; return INVALID_HANDLE_VALUE; }
    if (how == CREATE_NEW && i >= 0) return INVALID_HANDLE_VALUE;
    Put(p, "", 0);
    lstrcpyW(g_wpath, p);
    g_writer = MemFile_CreateWrite();
    return g_writer;
}

BOOL FakeCloseHandle(HANDLE h)
{
    if (h == g_writer) {
        Put(g_wpath, MemFile_DataPtr(h), (int)MemFile_Size(h));
        g_writer = NULL;
    }
    return CloseHandle(h);
}

BOOL DeleteFileW(LPCWSTR p)
{
    int i = Find(p);
    if (i < 0 || F[i].readOnly) return FALSE;
    Drop(i);
    return TRUE;
}

BOOL MoveFileW(LPCWSTR from, LPCWSTR to)
{
    int i = Find(from);
    if (g_failMoves > 0) { g_failMoves--; return FALSE; }
    if (i < 0 || Find(to) >= 0) return FALSE;
    lstrcpyW(F[i].path, to);
    return TRUE;
}

BOOL CopyFileW(LPCWSTR from, LPCWSTR to, BOOL failIfExists)
{
    int i = Find(from);
    if (i < 0 || (failIfExists && Find(to) >= 0)) return FALSE;
    Put(to, F[i].b, F[i].n);
    return TRUE;
}

DWORD GetFileAttributesW(LPCWSTR p) { return Find(p) < 0 ? 0xFFFFFFFFu : FILE_ATTRIBUTE_NORMAL; }

static BOOL Next(WIN32_FIND_DATAW *fd)
{
    int n = lstrlenW(g_find), i;
    wchar_t dir[MAX_PATH];
    for (; g_at < MAXF; g_at++) {
        if (!F[g_at].used || F[g_at].hidden || lstrlenW(F[g_at].path) <= n) continue;
        lstrcpyW(dir, F[g_at].path);
        dir[n] = 0;
        if (lstrcmpiW(dir, g_find) != 0) continue;
        for (i = n; F[g_at].path[i] && F[g_at].path[i] != L'\\'; i++) {}
        if (F[g_at].path[i]) continue;
        memset(fd, 0, sizeof *fd);
        lstrcpyW(fd->cFileName, F[g_at].path + n);
        fd->ftLastWriteTime.dwLowDateTime = (DWORD)g_at + 1;
        g_at++;
        return TRUE;
    }
    return FALSE;
}

HANDLE FindFirstFileW(LPCWSTR pattern, WIN32_FIND_DATAW *fd)
{
    lstrcpyW(g_find, pattern);
    g_find[lstrlenW(g_find) - 1] = 0;   /* the '*' */
    g_at = 0;
    return Next(fd) ? (HANDLE)F : INVALID_HANDLE_VALUE;
}
BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW *fd) { (void)h; return Next(fd); }
BOOL FindClose(HANDLE h) { (void)h; return TRUE; }
DWORD GetTickCount(void) { return 0; }
HWND GetDlgItem(HWND w, int id) { (void)w; (void)id; return NULL; }
BOOL SetWindowTextW(HWND w, LPCWSTR s) { (void)w; (void)s; return TRUE; }
BOOL UpdateWindow(HWND w) { (void)w; return TRUE; }
int Qn_ListCards(const wchar_t *path, QNoteVolume *v) { (void)path; v[0].name = L"Storage Card"; return 1; }
int Qn_MakeFolder(const wchar_t *card, const wchar_t *path) { (void)card; (void)path; return 1; }

/* ---- checks ---------------------------------------------------------- */

static int g_bad, g_n;
static void Check(int ok, const char *what)
{
    g_n++;
    if (!ok) { g_bad++; printf("FAILED: %s\n", what); }
}

/* Files holding these bytes, and how often in all. */
static int Holding(const char *t)
{
    int i, k, n = (int)strlen(t), hits = 0;
    for (i = 0; i < MAXF; i++) {
        if (!F[i].used) continue;
        for (k = 0; k + n <= F[i].n; k++) if (memcmp(F[i].b + k, t, (size_t)n) == 0) hits++;
    }
    return hits;
}

static int Run(const wchar_t *path, int vol)
{
    M.notes = NULL;
    M.nNotes = M.capNotes = 0;
    if (!Scan(path)) return -1;
    return Merge(NULL, vol);
}
static void Done(void) { Pw_Free(M.notes); M.notes = NULL; M.nNotes = M.capNotes = 0; Wipe(); }

#define DAY  L"\\2026-12-09.txt"
#define DEV  L"\\My Documents\\Notes" DAY
#define CARD L"\\Storage Card\\My Documents\\Notes" DAY
#define OLD  L"\\Storage Card\\Notes" DAY
#define PUT(p, s) Put(p, s, (int)sizeof(s) - 1)

int main(void)
{
    int st, i;
    PwDoc d;
    PwTextInfo info;
    wchar_t temp[MAX_PATH];

    /* An ordinary merge of three. */
    PUT(DEV, "alpha"); PUT(CARD, "bravo"); PUT(OLD, "charlie");
    st = Run(L"\\My Documents\\Notes", 1);
    Check(st == QM_CLEAN && Holding("alpha") == 1 && Holding("bravo") == 1 && Holding("charlie") == 1,
          "ordinary merge keeps all three once");
    Check(Find(CARD) >= 0 && Find(DEV) < 0 && Find(OLD) < 0, "ordinary merge: one file, on the card");
    Done();

    /* The card's folder typed as device memory's note path. */
    for (i = 0; i < 2; i++) {
        PUT(OLD, "only copy"); PUT(CARD, "other copy");
        st = Run(i ? L"\\Storage Card\\My Documents\\Notes" : L"\\Storage Card\\Notes", 0);
        Check(Holding("only copy") == 1 && Holding("other copy") == 1, "a folder listed twice: notes survive, once each");
        Done();
        PUT(i ? CARD : OLD, "only copy");
        st = Run(i ? L"\\Storage Card\\My Documents\\Notes" : L"\\Storage Card\\Notes", 0);
        Check(Holding("only copy") == 1, "a folder listed twice, one note: it survives");
        Done();
    }

    /* The listing misses the destination's own note. */
    PUT(CARD, "KEEP"); F[Find(CARD)].hidden = 1;
    PUT(DEV, "xray"); PUT(OLD, "yankee");
    st = Run(L"\\My Documents\\Notes", 1);
    Check(Holding("KEEP") == 1 && Holding("xray") == 1 && Holding("yankee") == 1, "an unlisted destination isn't replaced");
    Check(st == QM_STOPPED, "...and the merge says it stopped");
    Done();

    /* A short note that is part of a word elsewhere; and one merged before. */
    PUT(CARD, "Notes for 100 people\r\n"); PUT(DEV, "10");
    Run(L"\\My Documents\\Notes", 1);
    Check(Holding("10") == 2, "\"10\" isn't taken for part of \"100\"");
    Done();
    PUT(CARD, "first\r\n\r\nsecond\r\n"); PUT(DEV, "second\r\n");
    Run(L"\\My Documents\\Notes", 1);
    Check(Holding("second") == 1 && Find(DEV) < 0, "a note merged before isn't added twice");
    Done();

    /* The rename fails, then merging again. */
    PUT(DEV, "alpha"); PUT(CARD, "bravo"); PUT(OLD, "charlie");
    g_failMoves = 1;
    st = Run(L"\\My Documents\\Notes", 1);
    Check(st == QM_STOPPED && Holding("bravo") >= 1, "a failed rename leaves the text in the temp file");
    Pw_Free(M.notes);
    Run(L"\\My Documents\\Notes", 1);
    Check(Holding("alpha") >= 1 && Holding("bravo") >= 1 && Holding("charlie") >= 1, "merging again loses nothing");
    Done();

    /* A stray byte in one part mustn't change how the rest is read. */
    PUT(CARD, "\xC3\xA9t\xC3\xA9"); PUT(DEV, "\xEF\xBB\xBFR\xFF");
    Run(L"\\My Documents\\Notes", 1);
    Doc_Init(&d);
    Check(File_Load(CARD, &d, &info) == FILE_OK && info.encoding != PW_ENC_ACP, "joined UTF-8 is still read as UTF-8");
    Doc_Free(&d);
    Done();

    /* Two notes that fit, joined into one that wouldn't open. */
    {
        int n = 1050000, k;
        unsigned char *a = (unsigned char *)malloc((size_t)n), *b = (unsigned char *)malloc((size_t)n);
        for (k = 0; k < n; k += 3) { a[k] = b[k] = 0xE4; a[k+1] = b[k+1] = 0xB8; a[k+2] = 0x80; b[k+2] = 0x81; }
        Put(CARD, a, n); Put(DEV, b, n);
        st = Run(L"\\My Documents\\Notes", 1);
        Check(st == QM_STOPPED && Find(DEV) >= 0 && F[Find(CARD)].n == n, "a join over 2 MB stops, both notes kept");
        free(a); free(b);
        Done();
    }

    /* Safe save: a failed rename, then a retry that can't even start. */
    Doc_Init(&d);
    Doc_Replace(&d, 0, 0, L"precious", 8);
    PUT(DEV, "before");
    g_failMoves = 1;
    st = File_SaveSafe(DEV, &d, PW_ENC_ACP, PW_NL_CRLF, temp, MAX_PATH);
    Check(st == FILE_ERR_RENAME && Find(temp) >= 0, "save: the failed rename names the temp file");
    g_failCreates = 1;
    st = File_SaveSafe(DEV, &d, PW_ENC_ACP, PW_NL_CRLF, NULL, 0);
    Check(st == FILE_ERR_CREATE && Holding("precious") == 1, "save: a retry that fails keeps the recovery copy");
    st = File_SaveSafe(DEV, &d, PW_ENC_ACP, PW_NL_CRLF, NULL, 0);
    Check(st == FILE_OK && Find(DEV) >= 0, "save: the next retry works");
    Wipe();
    PUT(DEV, "before"); F[Find(DEV)].readOnly = 1;
    st = File_SaveSafe(DEV, &d, PW_ENC_ACP, PW_NL_CRLF, NULL, 0);
    Check(st == FILE_ERR_REPLACE && Holding("before") == 1 && Holding("precious") == 0, "save: read-only, original kept, no litter");
    Wipe();
    for (i = 0; i < 3; i++) st = File_SaveSafe(DEV, &d, PW_ENC_ACP, PW_NL_CRLF, NULL, 0);
    Check(st == FILE_OK && Holding("precious") == 1, "save: three saves, one file");
    Wipe();
    Doc_Free(&d);

    printf("mergetest: %d checks, %d failures\n", g_n, g_bad);
    return g_bad != 0;
}
