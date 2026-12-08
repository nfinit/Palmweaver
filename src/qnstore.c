/*
 * qnstore.c - Quick Note's files on CE. See qnstore.h.
 */
#include <windows.h>
#include "pwutil.h"
#include "quicknote.h"
#include "qnstore.h"

#define QN_MARKER_READ 64   /* bytes read from a marker (a valid one is under 20) */

#ifndef FILE_ATTRIBUTE_TEMPORARY
#define FILE_ATTRIBUTE_TEMPORARY 0x00000100   /* winnt.h; CE marks mounted cards with it */
#endif

/* The cards found (names and marker IDs), for one listing. Static:
 * 8 x MAX_PATH chars is too much for a CE stack frame. */
static wchar_t g_names[QN_MAX_CARDS][MAX_PATH];
static wchar_t g_ids[QN_MAX_CARDS][QNOTE_ID_CAP];

static int IsDir(const wchar_t *path)
{
    DWORD at = GetFileAttributesW(path);

    return at != 0xFFFFFFFF && (at & FILE_ATTRIBUTE_DIRECTORY);
}

/* The folder exists afterwards (made now, or already there). */
static int MakeDir(const wchar_t *path)
{
    if (IsDir(path)) return 1;
    CreateDirectoryW(path, NULL);
    return IsDir(path);   /* not CreateDirectory's result: a race is fine */
}

/* The ID in the marker in folder, into id ("" if none or not valid). */
static void ReadMarker(const wchar_t *folder, wchar_t *id)
{
    wchar_t path[MAX_PATH];
    unsigned char bytes[QN_MARKER_READ];
    HANDLE h;
    DWORD got = 0;

    id[0] = 0;
    if (QNote_MarkerPath(folder, path, MAX_PATH) != PW_OK) return;
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    if (ReadFile(h, bytes, QN_MARKER_READ, &got, NULL) && got < QN_MARKER_READ) {
        QNote_ParseId(bytes, (int)got, id);   /* a full buffer: not a marker */
    }
    CloseHandle(h);
}

/* Write a new marker (hidden) in folder; its ID into id. 1 on success,
 * else id is "" and no marker is left behind. */
static int WriteMarker(const wchar_t *folder, wchar_t *id)
{
    wchar_t path[MAX_PATH];
    unsigned char bytes[QNOTE_MARKER_BYTES];
    SYSTEMTIME st;
    FILETIME ft;
    HANDLE h;
    DWORD put = 0;
    int n, ok;

    GetSystemTime(&st);
    if (!SystemTimeToFileTime(&st, &ft)) ft.dwLowDateTime = 0;
    QNote_MakeId((unsigned long)GetTickCount(), (unsigned long)ft.dwLowDateTime, id);
    n = QNote_MarkerBytes(id, bytes, QNOTE_MARKER_BYTES);
    if (n == 0 || QNote_MarkerPath(folder, path, MAX_PATH) != PW_OK) {
        id[0] = 0;
        return 0;
    }
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_HIDDEN, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        id[0] = 0;
        return 0;
    }
    ok = WriteFile(h, bytes, (DWORD)n, &put, NULL) && put == (DWORD)n;
    if (!CloseHandle(h)) ok = 0;
    if (!ok) {
        DeleteFileW(path);
        id[0] = 0;
    }
    return ok;
}

int Qn_ListCards(QNoteVolume *vols)
{
    WIN32_FIND_DATAW fd;
    wchar_t notes[MAX_PATH];
    HANDLE h;
    int n = 0;

    h = FindFirstFileW(L"\\*", &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            !(fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY)) {
            continue;
        }
        if (!Pw_StrCopy(g_names[n], MAX_PATH, fd.cFileName) ||
            QNote_Folder(g_names[n], notes, MAX_PATH) != PW_OK) {
            continue;   /* can't name it: not usable */
        }
        vols[n].name = g_names[n];
        vols[n].card = 1;
        vols[n].hasNotes = IsDir(notes);
        g_ids[n][0] = 0;
        if (vols[n].hasNotes) ReadMarker(notes, g_ids[n]);
        vols[n].id = g_ids[n];
        n++;
    } while (n < QN_MAX_CARDS && FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

int Qn_MarkCard(const wchar_t *name, wchar_t *id)
{
    wchar_t folder[MAX_PATH];

    id[0] = 0;
    if (!name || QNote_Folder(name, folder, MAX_PATH) != PW_OK) return 0;
    if (!MakeDir(folder)) return 0;   /* also when the card was taken out */
    ReadMarker(folder, id);
    if (id[0]) return 1;   /* keep the ID it has (0.4 marked it before) */
    return WriteMarker(folder, id);
}

int Qn_Locate(const wchar_t *chosen, QnPlace *place)
{
    QNoteVolume vols[QN_MAX_CARDS];
    SYSTEMTIME st;
    int n, which = -1;

    place->folder[0] = place->path[0] = place->card[0] = place->adoptId[0] = 0;
    n = Qn_ListCards(vols);
    place->result = QNote_Choose(vols, n, chosen, &which);

    if (which >= 0) {
        Pw_StrCopy(place->card, MAX_PATH, vols[which].name);
        QNote_Folder(vols[which].name, place->folder, MAX_PATH);   /* fit in ListCards */
        if (place->result == QNOTE_ADOPT) {
            /* A 0.3 Notes folder, or a marker whose ID the registry lost
             * (Reset All): keep its ID, or give it one. */
            if (vols[which].id && vols[which].id[0]) {
                Pw_StrCopy(place->adoptId, QNOTE_ID_CAP, vols[which].id);
            } else if (MakeDir(place->folder)) {
                WriteMarker(place->folder, place->adoptId);
            }
        }
        if (!MakeDir(place->folder)) return 0;
    } else {
        QNote_Folder(NULL, place->folder, MAX_PATH);
        if (!MakeDir(L"\\My Documents") || !MakeDir(place->folder)) return 0;
    }

    GetLocalTime(&st);
    return QNote_FileName(place->folder, st.wYear, st.wMonth, st.wDay,
                          place->path, MAX_PATH) == PW_OK;
}
