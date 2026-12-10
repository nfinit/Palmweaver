/*
 * fileio.h - Files by path: open into a PwDoc, and safe save.
 *
 * App layer (CreateFileW, DeleteFileW, MoveFileW); the encoding work is
 * textio.c's. Compile-checked only (make appcheck); behavior is device
 * territory.
 */
#ifndef FILEIO_H
#define FILEIO_H

#include "textio.h"

/* Largest file opened: its text takes twice this as UTF-16, on devices
 * with a few MB of RAM (0.3 used the same limit). */
#define FILE_MAX_BYTES (2L * 1024L * 1024L)

#define FILE_OK          0
#define FILE_ERR_OPEN    1   /* could not open the file */
#define FILE_ERR_TOOBIG  2
#define FILE_ERR_NOMEM   3
#define FILE_ERR_READ    4
#define FILE_ERR_PATH    5   /* path too long for the temp file name */
#define FILE_ERR_CREATE  6   /* could not create the temp file */
#define FILE_ERR_WRITE   7   /* writing the temp file failed (disk full?) */
#define FILE_ERR_REPLACE 8   /* could not remove the old file */
#define FILE_ERR_RENAME  9   /* old file removed, temp file kept */

/* Replace doc's content with the file. On failure doc is unchanged. */
int File_Load(const wchar_t *path, PwDoc *doc, PwTextInfo *info);

/* Milliseconds the last File_Load spent reading the file (the rest was
 * decoding and indexing). For the timing readout. */
DWORD File_LastReadMs(void);

/* Save safely: write "<path>.pw~" (or .pw1 to .pw9 if there is one: a temp
 * file left by an earlier failure is never touched), then remove the original and rename
 * the temp file into place. Until the rename, a failure leaves the
 * original untouched. FILE_ERR_RENAME is the one case where the text is
 * only in the temp file (its name is in tempOut if not NULL). */
int File_SaveSafe(const wchar_t *path, const PwDoc *doc, int encoding,
                  int newline, wchar_t *tempOut, int tempChars);

/* An open or save error's first line, ending in a colon: the file's path
 * goes after it. saving: 1 when File_SaveSafe gave the code. */
const wchar_t *File_ErrorText(int code, int saving);

/* What may help, after the path; NULL for nothing to add. For
 * FILE_ERR_RENAME it ends "Your text is in:" for the temp file's path.
 * A save over an existing file adds that the original is unchanged
 * (FILE_ERR_CREATE, _WRITE, _REPLACE leave it as it was). */
const wchar_t *File_ErrorHint(int code);

#endif /* FILEIO_H */
