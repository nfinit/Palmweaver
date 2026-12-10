/*
 * qnmerge.h - Merge Quick Notes (portable): which files are notes, the
 * order one day's notes are joined in, and what a merge will do. The
 * files themselves are mergedlg.c's.
 *
 * Owner rules (2026-12-08): every volume's notes go into one chosen
 * volume's notes folder. A day found in one place moves there; a day
 * found in several is joined into one file, oldest first, a blank line
 * between the parts. Originals are deleted once the destination is
 * saved. 0.3's \<card>\Notes folders count as sources too.
 */
#ifndef QNMERGE_H
#define QNMERGE_H

#include "pwport.h"
#include "doc.h"

#define QMERGE_MAX_PATHS 3   /* notes paths looked at in one volume */

/* One note file, as the app found it. */
typedef struct {
    int folder;                     /* the app's index of its folder */
    int year, month, day;           /* from its name */
    unsigned long timeHi, timeLo;   /* last written (a FILETIME's halves) */
} QMergeNote;

/* What merging into one folder will do. */
typedef struct {
    int notes;     /* notes found */
    int days;      /* days they cover */
    int moves;     /* days with one note, elsewhere: moved */
    int joins;     /* days with notes in more than one folder: joined */
    int joined;    /* the notes in those days */
    int inPlace;   /* days whose one note is in the destination already */
} QMergeSummary;

/* "YYYY-MM-DD.txt" (".txt" in any case, nothing else): 1 and the date
 * (year 1601-9999, month 1-12, day 1-31, as QNote_FileName takes);
 * 0 for any other name. */
int QMerge_ParseName(const wchar_t *name, int *year, int *month, int *day);

/* Notes into merge order: by day, then oldest written first, then by
 * folder. Stable. */
void QMerge_Sort(QMergeNote *notes, int n);

/* In sorted notes, the index after the last note of start's day. */
int QMerge_DayEnd(const QMergeNote *notes, int n, int start);

/* What merging sorted notes into folder `dest` does. */
void QMerge_Summarize(const QMergeNote *notes, int n, int dest, QMergeSummary *s);

/* Line breaks to add after text of len chars ending in beforeLast, last
 * (0 for chars that aren't there) so the next part starts after one
 * blank line: 2 after text, 1 after a line break, 0 after a blank line
 * or when there is no text. */
int QMerge_Separator(int len, wchar_t beforeLast, wchar_t last);

/* The notes paths to look in, in a volume: the notes path itself (stored
 * form), then 0.4's default and, on a card, 0.3's "\Notes", each once
 * (without case). The count; out holds QMERGE_MAX_PATHS pointers, to
 * path or to constants. */
int QMerge_VolumePaths(const wchar_t *path, int card, const wchar_t **out);

/* 1 when part's whole text appears in hay as whole lines (exact case; an
 * empty part always does), else 0. A note left behind by an earlier merge (its
 * delete failed) is already in the destination note: a join skips it
 * instead of adding it twice. part's gap may move (Doc_ContigPtr). */
int QMerge_Contains(const PwDoc *hay, PwDoc *part);

#endif /* QNMERGE_H */
