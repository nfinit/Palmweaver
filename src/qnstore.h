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
    wchar_t folder[MAX_PATH];      /* the notes folder, made if it wasn't there */
    wchar_t path[MAX_PATH];        /* folder\YYYY-MM-DD.txt (local date) */
    wchar_t card[MAX_PATH];        /* the card's name for QNOTE_CARD/ADOPT, else "" */
    wchar_t adoptId[QNOTE_ID_CAP]; /* QNOTE_ADOPT: the ID to store as the
                                    * choice; "" if no marker could be
                                    * written (the card is used this time) */
} QnPlace;

/*
 * The root's cards now, into vols (QN_MAX_CARDS of them). Names and IDs
 * point into static storage: good until the next Qn_ call. A card's id
 * is "" without a Notes folder or a valid marker. Returns the count.
 */
int Qn_ListCards(QNoteVolume *vols);

/*
 * Make card `name` (a root folder) the place for notes: its Notes folder
 * is made if missing, and given a marker if it has none (an existing
 * marker's ID is kept). The ID into id (QNOTE_ID_CAP chars), to store as
 * QuickNoteCard. 1 on success; 0 if the card is gone or can't be written.
 */
int Qn_MarkCard(const wchar_t *name, wchar_t *id);

/*
 * Find where today's note goes, given the stored choice (QuickNoteCard:
 * "" none yet, QNOTE_MEMORY, or a card's ID). On QNOTE_ADOPT a card
 * without a marker gets one. The device's folder is made if missing,
 * with \My Documents if that is missing too. 1 on success; 0 if the
 * folder couldn't be made or a path is too long (place->folder names it).
 */
int Qn_Locate(const wchar_t *chosen, QnPlace *place);

#endif /* QNSTORE_H */
