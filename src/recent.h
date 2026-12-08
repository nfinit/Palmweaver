/*
 * recent.h - The Recent Files list (portable).
 *
 * The list is n fixed slots of cap chars each (the settings table's
 * strings, Recent0..Recent4), most recent first, "" for an empty slot.
 * Filled slots come first; Recent_Compact restores that after a load
 * (the registry can hold gaps or repeats if edited by hand).
 *
 * Paths compare without case (Pw_FoldCase), as CE's file system does;
 * 0.3 used lstrcmpiW, ASCII only on CE. The app checks whether a file
 * still exists and drops it if not (0.3 kept it: V03_LESSONS 25).
 */
#ifndef RECENT_H
#define RECENT_H

#include "pwport.h"

#define PW_RECENT_MAX       5    /* slots, as 0.3 */
#define PW_RECENT_NAME_MAX  32   /* a menu label shows this much of the name */
#define PW_RECENT_PATH_MAX  60   /* ...or of the full path (Show full file paths) */
#define PW_RECENT_LABEL_CAP 128  /* always enough for Recent_Label: 3 + 2 * 60 + 3 + 1 */

/* How many slots are filled (the leading non-empty ones). */
int Recent_Count(wchar_t *const *items, int n);

/* The slot holding path (any case), or -1. */
int Recent_Find(wchar_t *const *items, int n, const wchar_t *path);

/* Put path first; an existing copy moves up (taking the new spelling),
 * and a full list drops its last. 1 if the list changed; 0 if it was
 * already first as spelt, or path is empty or doesn't fit in cap. */
int Recent_Add(wchar_t **items, int n, int cap, const wchar_t *path);

/* Take path (any case) out; later entries move up. 1 if it was there. */
int Recent_Remove(wchar_t **items, int n, const wchar_t *path);

/* Close gaps and drop repeats (the first copy stays). 1 if changed. */
int Recent_Compact(wchar_t **items, int n, int cap);

/* Menu text for entry `number` (1-9): "&1 name.txt". The name is the part
 * after the last backslash (the whole path if that is empty); '&' is
 * doubled so it shows; a name longer than PW_RECENT_NAME_MAX is cut there
 * and ends "...". With full, the whole path instead: over
 * PW_RECENT_PATH_MAX it loses folders after the first (Pw_FitPath:
 * "\A\...\C\name.txt"), and what still doesn't fit is cut the same way.
 * Returns its length, or -1 if cap is too small (3 + 2 * max + 3 + 1, max
 * being the mode's limit). */
int Recent_Label(const wchar_t *path, int number, int full, wchar_t *out, int cap);

#endif /* RECENT_H */
