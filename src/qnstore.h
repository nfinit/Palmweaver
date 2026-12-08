/*
 * qnstore.h - Quick Note's files on CE (app layer): the root's cards and
 * their markers, the notes folder, and where today's note goes. The
 * choosing itself is portable (QNote_Choose, quicknote.h).
 *
 * A card is a root folder with FILE_ATTRIBUTE_TEMPORARY, whatever its
 * name (Debug > List Volumes checks that on a device).
 */
#ifndef QNSTORE_H
#define QNSTORE_H

#include <windows.h>
#include "quicknote.h"

#define QN_MAX_CARDS 8   /* cards looked at; more are ignored */

/* Where today's note goes. */
typedef struct {
    int result;                    /* QNOTE_* (QNote_Choose) */
    wchar_t folder[MAX_PATH];      /* the notes folder, made if it wasn't there
                                    * (with the folders above it) */
    wchar_t path[MAX_PATH];        /* folder\YYYY-MM-DD.txt (local date) */
    wchar_t card[MAX_PATH];        /* the card's name for QNOTE_CARD/ADOPT, else "" */
    wchar_t adoptId[QNOTE_ID_CAP]; /* QNOTE_ADOPT: the ID to store as the
                                    * choice; "" if no marker could be
                                    * written (the card is used this time) */
} QnPlace;

/*
 * The root's cards now, into vols (QN_MAX_CARDS of them). path: the
 * notes path (QuickNotePath, as stored; the default if it isn't a
 * usable path): hasNotes says the card has that folder. Names and IDs
 * point into static storage: good until the next Qn_ call. A card's id
 * is "" without a valid marker at its root. Returns the count.
 */
int Qn_ListCards(const wchar_t *path, QNoteVolume *vols);

/*
 * Make card `name` (a root folder) the place for notes: it gets a marker
 * at its root if it has none (an existing marker's ID is kept). The ID
 * into id (QNOTE_ID_CAP chars), to store as QuickNoteCard. 1 on success;
 * 0 if the card is gone or can't be written. The notes folder is made
 * when a note goes there (Qn_Locate).
 */
int Qn_MarkCard(const wchar_t *name, wchar_t *id);

/*
 * Find where today's note goes, given the stored choice (QuickNoteCard:
 * "" none yet, QNOTE_MEMORY, or a card's ID) and the notes path
 * (QuickNotePath, inside whichever volume). On QNOTE_ADOPT a card
 * without a marker gets one. The folder is made if missing, with the
 * folders above it, but never a card's root. 1 on success; 0 if the
 * folder couldn't be made or a path is too long (place->folder names it).
 */
int Qn_Locate(const wchar_t *chosen, const wchar_t *path, QnPlace *place);

/*
 * Make folder (a notes folder: QNote_Folder) in card `card`, or in device
 * memory when card is NULL, with any missing folders above it but never
 * the card's root (a card taken out must not come back as a plain
 * folder). 1 if it exists afterwards.
 */
int Qn_MakeFolder(const wchar_t *card, const wchar_t *folder);

#endif /* QNSTORE_H */
