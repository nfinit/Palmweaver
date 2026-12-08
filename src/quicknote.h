/*
 * quicknote.h - Where Quick Note keeps today's note (portable).
 *
 * A card can't be known by its name or its place in the list: CE 2.0
 * names cards "Storage Card", "Storage Card2" in an order that changes
 * with the soft reset (the 620LX gives the PCMCIA card the first name if
 * it is in at reset), and the owner's 2.11/3.0 devices have them renamed
 * in the registry (often "Disk"). So the chosen card is known by an ID:
 * a marker file in its Notes folder holds it, and the registry keeps the
 * same ID (QuickNoteCard). The app lists the root's volumes and reads
 * each card's marker; QNote_Choose decides from that.
 *
 * Owner rules (2026-12-08): notes go to the chosen card, else to device
 * memory, never to another card; nothing is asked, the status bar says
 * where the note went.
 */
#ifndef QUICKNOTE_H
#define QUICKNOTE_H

#include "pwport.h"

#define QNOTE_FOLDER        L"Notes"                /* on a card: \<card>\Notes */
#define QNOTE_DEVICE_FOLDER L"\\My Documents\\Notes"
#define QNOTE_MARKER        L"Palmweaver.id"        /* in a card's Notes folder */
#define QNOTE_MEMORY        L"memory"               /* stored choice: device memory */
#define QNOTE_ID_MAX        16                      /* an ID's chars, at most */
#define QNOTE_ID_CAP        (QNOTE_ID_MAX + 1)
#define QNOTE_NEW_ID_CHARS  8                       /* QNote_MakeId: hex digits */
#define QNOTE_MARKER_BYTES  (QNOTE_ID_MAX + 2)      /* QNote_MarkerBytes: ID + CRLF */

/* One folder in the root, as the app found it. */
typedef struct {
    const wchar_t *name;   /* its name, no backslashes ("Storage Card", "Disk") */
    int card;              /* a mounted card (CE: FILE_ATTRIBUTE_TEMPORARY) */
    int hasNotes;          /* it has a Notes folder */
    const wchar_t *id;     /* the ID in its marker; NULL or "" if none */
} QNoteVolume;

/* What QNote_Choose found. */
#define QNOTE_DEVICE   0   /* device memory: chosen so, or nothing to adopt */
#define QNOTE_CARD     1   /* the chosen card, found by its ID */
#define QNOTE_MISSING  2   /* the chosen card isn't in: device memory */
#define QNOTE_ADOPT    3   /* nothing chosen yet, and one card is the clear
                            * choice (the only one with a marker, else the
                            * only one with a Notes folder, as 0.3 left):
                            * use it, and store its ID (or write a marker) */
#define QNOTE_UNSURE   4   /* nothing chosen yet, and several cards qualify:
                            * device memory until the owner chooses */

/*
 * Choose where today's note goes. v[0..n): the root's folders. chosen:
 * the stored choice: NULL or "" = none yet, QNOTE_MEMORY = device memory,
 * else a card's ID (compared without case). Only cards count; a card
 * that copies another's marker (a cloned card) loses to the first listed.
 * *which: the card's index for QNOTE_CARD and QNOTE_ADOPT, else -1.
 */
int QNote_Choose(const QNoteVolume *v, int n, const wchar_t *chosen, int *which);

/* A card's notes folder, "\<name>\Notes", or the device's when name is
 * NULL. PW_OK; PW_EINVAL for an empty name or one with a backslash;
 * PW_ETOOBIG if cap is too small (out is then ""). */
int QNote_Folder(const wchar_t *name, wchar_t *out, int cap);

/* "<folder>\YYYY-MM-DD.txt". PW_OK; PW_EINVAL for a date out of range
 * (year 1601-9999, month 1-12, day 1-31) or no folder; PW_ETOOBIG as above. */
int QNote_FileName(const wchar_t *folder, int year, int month, int day,
                   wchar_t *out, int cap);

/* "<folder>\Palmweaver.id". Results as QNote_Folder. */
int QNote_MarkerPath(const wchar_t *folder, wchar_t *out, int cap);

/* A new ID from two seeds (the app: tick count, file time): eight
 * upper-case hex digits, never all zero. out: QNOTE_ID_CAP chars. */
void QNote_MakeId(unsigned long seedA, unsigned long seedB, wchar_t *out);

/* The ID in a marker file's bytes: one word of ASCII letters and digits
 * (1 to QNOTE_ID_MAX), blanks and line breaks around it allowed, a UTF-8
 * BOM skipped. Its length, written to out (QNOTE_ID_CAP chars); 0 if the
 * bytes hold no valid ID (out is then ""). */
int QNote_ParseId(const unsigned char *bytes, int n, wchar_t *out);

/* A marker file's bytes for id: the ID and CRLF, in ASCII. The count, or
 * 0 if id isn't a valid ID or cap (bytes) is under its length + 2. */
int QNote_MarkerBytes(const wchar_t *id, unsigned char *out, int cap);

#endif /* QUICKNOTE_H */
