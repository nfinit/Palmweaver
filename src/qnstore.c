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

/*
 * Folder `path` and any missing folders above it, made only below its
 * first `keep` chars: "\<card>" (0 in device memory), which must exist
 * already. A card that was taken out must not come back as a plain
 * folder of its name (CE would then mount the card under another name).
 */
static int MakePath(const wchar_t *path, int keep)
{
    wchar_t part[MAX_PATH];
    int i;

    if (IsDir(path)) return 1;
    if (lstrlenW(path) >= MAX_PATH || keep >= MAX_PATH) return 0;
    for (i = 0; path[i]; i++) {
        if (path[i] == L'\\' && i > 0 && i >= keep) {
            part[i] = 0;
            if (i == keep ? !IsDir(part) : !MakeDir(part)) return 0;
        }
        part[i] = path[i];
    }
    return MakeDir(path);
}

/* The ID in the marker in folder (a card's root), into id ("" if none or not valid). */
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

/* Write a new marker (hidden) in folder (a card's root); its ID into id. 1 on success,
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

/* The notes path in stored form, into g_path: path normalized, or the
 * default if it isn't a usable path (the registry edited by hand). */
static wchar_t g_path[MAX_PATH];

static const wchar_t *UsePath(const wchar_t *path)
{
    if (QNote_NormalizePath(path, g_path, MAX_PATH) != PW_OK) {
        Pw_StrCopy(g_path, MAX_PATH, QNOTE_DEFAULT_PATH);
    }
    return g_path;
}

int Qn_ListCards(const wchar_t *path, QNoteVolume *vols)
{
    WIN32_FIND_DATAW fd;
    wchar_t notes[MAX_PATH], root[MAX_PATH];
    HANDLE h;
    int n = 0;

    path = UsePath(path);
    h = FindFirstFileW(L"\\*", &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            !(fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY)) {
            continue;
        }
        if (!Pw_StrCopy(g_names[n], MAX_PATH, fd.cFileName) ||
            QNote_Folder(g_names[n], L"", root, MAX_PATH) != PW_OK ||
            QNote_Folder(g_names[n], path, notes, MAX_PATH) != PW_OK) {
            continue;   /* can't name it: not usable */
        }
        vols[n].name = g_names[n];
        vols[n].card = 1;
        vols[n].hasNotes = IsDir(notes);
        ReadMarker(root, g_ids[n]);
        vols[n].id = g_ids[n];
        n++;
    } while (n < QN_MAX_CARDS && FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

int Qn_MarkCard(const wchar_t *name, wchar_t *id)
{
    wchar_t root[MAX_PATH];

    id[0] = 0;
    if (!name || QNote_Folder(name, L"", root, MAX_PATH) != PW_OK) return 0;
    if (!IsDir(root)) return 0;   /* taken out */
    ReadMarker(root, id);
    if (id[0]) return 1;   /* keep the ID it has */
    return WriteMarker(root, id);
}

int Qn_Locate(const wchar_t *chosen, const wchar_t *path, QnPlace *place)
{
    QNoteVolume vols[QN_MAX_CARDS];
    wchar_t root[MAX_PATH];
    SYSTEMTIME st;
    int n, which = -1;

    place->folder[0] = place->path[0] = place->card[0] = place->adoptId[0] = 0;
    n = Qn_ListCards(path, vols);
    path = g_path;   /* normalized by Qn_ListCards */
    place->result = QNote_Choose(vols, n, chosen, &which);

    if (which >= 0) {
        Pw_StrCopy(place->card, MAX_PATH, vols[which].name);
        /* Both fit: Qn_ListCards left out cards whose paths didn't. */
        QNote_Folder(vols[which].name, L"", root, MAX_PATH);
        QNote_Folder(vols[which].name, path, place->folder, MAX_PATH);
        if (place->result == QNOTE_ADOPT) {
            /* A 0.3 notes folder, or a marker whose ID the registry lost
             * (Reset All): keep its ID, or give it one. */
            if (vols[which].id && vols[which].id[0]) {
                Pw_StrCopy(place->adoptId, QNOTE_ID_CAP, vols[which].id);
            } else {
                WriteMarker(root, place->adoptId);
            }
        }
        if (!MakePath(place->folder, lstrlenW(root))) return 0;
    } else {
        QNote_Folder(NULL, path, place->folder, MAX_PATH);   /* path isn't the root */
        if (!MakePath(place->folder, 0)) return 0;
    }

    GetLocalTime(&st);
    return QNote_FileName(place->folder, st.wYear, st.wMonth, st.wDay,
                          place->path, MAX_PATH) == PW_OK;
}

int Qn_MakeFolder(const wchar_t *card, const wchar_t *folder)
{
    return MakePath(folder, card ? 1 + lstrlenW(card) : 0);   /* "\<card>" stays */
}
