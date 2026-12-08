/*
 * pwutil.h - Shared status codes and small helpers for the portable core.
 *
 * No CRT: copies, case folding, bounded strings and number parsing are
 * implemented here on top of the pwport.h whitelist.
 */
#ifndef PWUTIL_H
#define PWUTIL_H

#include "pwport.h"

/* Status codes returned by every core module. */
#define PW_OK      0
#define PW_ENOMEM  1   /* allocation failed; the operation changed nothing */
#define PW_EINVAL  2   /* bad argument (range, NULL, ...) */
#define PW_EIO     3   /* read/write callback failed, or input changed */
#define PW_ETOOBIG 4   /* input over a configured limit */
#define PW_ERANGE  5   /* number out of the allowed range */

/* Largest character count any core buffer may hold. Keeps every
 * chars * sizeof(wchar_t) computation far from 32-bit overflow. */
#define PW_MAX_CHARS 0x10000000

/* Allocation (LMEM_FIXED). Return NULL on failure or bad count. */
wchar_t *Pw_AllocChars(int chars);
int     *Pw_AllocInts(int count);
void    *Pw_AllocBytes(int bytes);
void     Pw_Free(void *p);

/* Copies. Pw_CopyW must not overlap; Pw_MoveW handles overlap. */
void Pw_CopyW(wchar_t *dst, const wchar_t *src, int n);
void Pw_MoveW(wchar_t *dst, const wchar_t *src, int n);
void Pw_CopyInts(int *dst, const int *src, int n);
void Pw_MoveInts(int *dst, const int *src, int n);

/* How many times c occurs in text[0..n). */
int Pw_CountChar(const wchar_t *text, int n, wchar_t c);

/* Case folding for case-insensitive search. Folds ASCII, Latin-1,
 * basic Greek and Cyrillic upper case to lower case. Everything else is
 * returned unchanged (no NLS tables on the core side). */
wchar_t Pw_FoldCase(wchar_t c);

/* Bounded string helpers. dst is always NUL-terminated when dstChars > 0.
 * Return 1 if all of src fit, 0 if it was truncated (or bad args). */
int Pw_StrCopy(wchar_t *dst, int dstChars, const wchar_t *src);
int Pw_StrAppend(wchar_t *dst, int dstChars, const wchar_t *src);

/* Parse a decimal integer. Leading/trailing spaces allowed; anything else
 * that is not a digit is PW_EINVAL; overflow or outside [minVal, maxVal]
 * is PW_ERANGE. *out is written only on PW_OK. (CE ES_NUMBER does not
 * reliably filter input, so every numeric field goes through this.) */
int Pw_ParseInt(const wchar_t *s, int minVal, int maxVal, int *out);

/* Format a signed decimal. Returns characters written (excluding NUL),
 * or 0 if dstChars is too small (dst is then set to ""). */
int Pw_FormatInt(int value, wchar_t *dst, int dstChars);

/* Steps through a list of n values sorted ascending (font sizes): the
 * first value greater than `value` (dir > 0) or the last one smaller
 * (dir < 0). `value` need not be in the list. Returns `value` itself when
 * there is nothing further that way (or n < 1, or dir == 0). */
int Pw_StepInList(const int *list, int n, int value, int dir);

/* Index of value in list[0..n), or -1. */
int Pw_IndexInList(const int *list, int n, int value);

#endif /* PWUTIL_H */
